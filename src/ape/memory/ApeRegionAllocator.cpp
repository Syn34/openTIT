// openTIT - Allocator managing a caller-supplied memory region.
#include "ape/memory/ApeRegionAllocator.h"

#include <cerrno>

namespace ape {

// Every block starts with this header; free blocks also link themselves
// into the free list through their payload.
struct RegionAllocator::Chunk {
    size_t prevSize;    // size of the chunk before (0 for the first)
    size_t size;        // whole chunk in bytes, bit 0 = in use
    // Free chunks only:
    Chunk* nextFree;
    Chunk* prevFree;

    size_t Size() const { return size & ~size_t(1); }
    bool InUse() const { return (size & 1) != 0; }
    Chunk* Next() const
    {
        return reinterpret_cast<Chunk*>(reinterpret_cast<uintptr_t>(this) + Size());
    }
    Chunk* Prev() const
    {
        return reinterpret_cast<Chunk*>(reinterpret_cast<uintptr_t>(this) - prevSize);
    }
    void* Payload() { return reinterpret_cast<uint8_t*>(this) + RegionAllocator::kAlign; }
};

namespace {

// The header (prevSize and size) fills one granule.
constexpr size_t kHeader = RegionAllocator::kAlign;
static_assert(2 * sizeof(size_t) <= kHeader, "chunk header must fit one granule");
// Smallest chunk: header plus the two free list links.
constexpr size_t kMinChunk = (kHeader + 2 * sizeof(void*) + RegionAllocator::kAlign - 1) &
                             ~(RegionAllocator::kAlign - 1);

uintptr_t AlignUp(uintptr_t value, size_t align)
{
    return (value + align - 1) & ~uintptr_t(align - 1);
}

} // namespace

// @func 0x0054F6FC RegionAllocator::GetParams
// dlmalloc's ensure_initialization: the page size and allocation
// granularity (4 KiB) and the trim threshold, set up once.
const RegionAllocator::Params& RegionAllocator::GetParams()
{
    static const Params params;
    return params;
}

// @func 0x005504F4 RegionAllocator::Create
// create_mspace_with_base / init_user_mstate: the whole region (from its
// first aligned address) becomes one free chunk, followed by a sentinel.
bool RegionAllocator::Create(void* base, size_t size)
{
    Reset();
    (void)GetParams();
    if (!base)
        return false;
    const uintptr_t start = AlignUp(reinterpret_cast<uintptr_t>(base), kAlign);
    const uintptr_t end = (reinterpret_cast<uintptr_t>(base) + size) & ~uintptr_t(kAlign - 1);
    if (end <= start || end - start < kMinChunk + kHeader)
        return false;

    m_first = reinterpret_cast<Chunk*>(start);
    m_first->prevSize = 0;
    m_first->size = (end - start) - kHeader;
    m_end = m_first->Next();
    m_end->prevSize = m_first->Size();
    m_end->size = 1;   // size 0, in use: never merged
    m_freeList = nullptr;
    InsertFree(m_first);
    m_regionSize = size;
    return true;
}

void RegionAllocator::Reset()
{
    m_first = m_end = m_freeList = nullptr;
    m_regionSize = 0;
}

void RegionAllocator::Unlink(Chunk* chunk)
{
    if (chunk->prevFree)
        chunk->prevFree->nextFree = chunk->nextFree;
    else
        m_freeList = chunk->nextFree;
    if (chunk->nextFree)
        chunk->nextFree->prevFree = chunk->prevFree;
}

void RegionAllocator::InsertFree(Chunk* chunk)
{
    chunk->size &= ~size_t(1);
    Chunk* prev = nullptr;
    Chunk* next = m_freeList;
    while (next && next < chunk) {
        prev = next;
        next = next->nextFree;
    }
    chunk->prevFree = prev;
    chunk->nextFree = next;
    if (prev)
        prev->nextFree = chunk;
    else
        m_freeList = chunk;
    if (next)
        next->prevFree = chunk;
}

// @func 0x0054F7A8 RegionAllocator::FindFreeChunk
// tmalloc_large: the free chunk to serve a request from, and where its
// payload goes. With an alignment the payload may start later in the chunk
// as long as the gap in front can stand as a free chunk of its own.
RegionAllocator::Chunk* RegionAllocator::FindFreeChunk(size_t need, size_t align, uintptr_t* payload) const
{
    for (Chunk* chunk = m_freeList; chunk; chunk = chunk->nextFree) {
        const uintptr_t first = reinterpret_cast<uintptr_t>(chunk) + kHeader;
        uintptr_t user = AlignUp(first, align);
        if (user != first && user - first < kMinChunk)
            user = AlignUp(first + kMinChunk, align);
        const uintptr_t chunkEnd = reinterpret_cast<uintptr_t>(chunk) + chunk->Size();
        if (user - kHeader + need <= chunkEnd) {
            *payload = user;
            return chunk;
        }
    }
    return nullptr;
}

// Cuts 'frontSize' bytes off the front of a free chunk (they stay free);
// returns the rest, unlinked.
RegionAllocator::Chunk* RegionAllocator::SplitFront(Chunk* chunk, size_t frontSize)
{
    Chunk* rest = reinterpret_cast<Chunk*>(reinterpret_cast<uintptr_t>(chunk) + frontSize);
    rest->size = chunk->Size() - frontSize;
    rest->prevSize = frontSize;
    rest->Next()->prevSize = rest->Size();
    chunk->size = frontSize;   // stays in the free list
    return rest;
}

// Keeps 'keep' bytes of an in-use chunk and frees the tail when it is big
// enough to be a chunk.
void RegionAllocator::SplitBack(Chunk* chunk, size_t keep)
{
    const size_t total = chunk->Size();
    if (total - keep < kMinChunk)
        return;
    Chunk* tail = reinterpret_cast<Chunk*>(reinterpret_cast<uintptr_t>(chunk) + keep);
    tail->size = total - keep;
    tail->prevSize = keep;
    chunk->size = keep | 1;
    Chunk* after = tail->Next();
    after->prevSize = tail->Size();
    if (!after->InUse()) {
        Unlink(after);
        tail->size += after->Size();
        tail->Next()->prevSize = tail->Size();
    }
    InsertFree(tail);
}

// Serves 'need' bytes (header included, granular) at an 'align'ed payload
// from the first free chunk that holds them; the leading gap (alignment)
// stays free and the unused tail goes back. On failure errno is ENOMEM, as
// dlmalloc's MALLOC_FAILURE_ACTION sets it.
void* RegionAllocator::AllocateChunk(size_t need, size_t align)
{
    uintptr_t user = 0;
    Chunk* chunk = FindFreeChunk(need, align, &user);
    if (!chunk) {
        errno = ENOMEM;
        return nullptr;
    }
    const size_t gap = user - kHeader - reinterpret_cast<uintptr_t>(chunk);
    if (gap != 0)
        chunk = SplitFront(chunk, gap);
    else
        Unlink(chunk);
    chunk->size |= 1;
    SplitBack(chunk, need);
    return chunk->Payload();
}

namespace {
size_t ChunkSizeFor(size_t size)
{
    const size_t need = (size + kHeader + RegionAllocator::kAlign - 1) & ~(RegionAllocator::kAlign - 1);
    return need < kMinChunk ? kMinChunk : need;
}
} // namespace

// @func 0x0054FDF4 RegionAllocator::Allocate
// mspace_malloc: the request plus header, rounded to the granularity.
void* RegionAllocator::Allocate(size_t size)
{
    if (!IsValid())
        return nullptr;
    return AllocateChunk(ChunkSizeFor(size), kAlign);
}

// @func 0x00550690 RegionAllocator::AllocateAligned
// internal_memalign: alignments up to the granularity are plain
// allocations; larger ones (rounded up to a power of two) place the payload
// on the boundary.
void* RegionAllocator::AllocateAligned(size_t size, size_t align)
{
    if (!IsValid())
        return nullptr;
    if (align <= kAlign)
        return Allocate(size);
    while (align & (align - 1))
        align += align & (~align + 1);
    return AllocateChunk(ChunkSizeFor(size), align);
}

// @func 0x0054EE9C RegionAllocator::Free
// mspace_free: the chunk merges with free neighbours on both sides.
void RegionAllocator::Free(void* ptr)
{
    if (!ptr || !IsValid())
        return;
    Chunk* chunk = reinterpret_cast<Chunk*>(static_cast<uint8_t*>(ptr) - kHeader);
    if (!chunk->InUse())
        return;   // double free: ignored (dlmalloc aborts)
    chunk->size &= ~size_t(1);

    Chunk* next = chunk->Next();
    if (!next->InUse()) {
        Unlink(next);
        chunk->size += next->Size();
    }
    if (chunk != m_first) {
        Chunk* prev = chunk->Prev();
        if (!prev->InUse()) {
            Unlink(prev);
            prev->size += chunk->Size();
            chunk = prev;
        }
    }
    chunk->Next()->prevSize = chunk->Size();
    InsertFree(chunk);
}

size_t RegionAllocator::BlockSize(const void* ptr)
{
    if (!ptr)
        return 0;
    const Chunk* chunk = reinterpret_cast<const Chunk*>(static_cast<const uint8_t*>(ptr) - kHeader);
    return chunk->Size();
}

} // namespace ape

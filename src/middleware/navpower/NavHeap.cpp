#include "middleware/navpower/NavHeap.h"

#include <algorithm>
#include <cerrno>
#include <cstdlib>
#include <new>

namespace navpower::mem {

// Memory in front of every block. Chunks of a segment lie back to back; each knows the size
// of the chunk before it, so freed neighbours can be merged.
struct alignas(16) Heap::Chunk {
    size_t size;      // whole chunk, header included; low bit: in use
    size_t previous;  // size of the chunk before (0 for the first of a segment)

    static constexpr size_t kUsed = 1;
    size_t Bytes() const { return size & ~kUsed; }
    bool Used() const { return (size & kUsed) != 0; }
    Chunk* Next() { return reinterpret_cast<Chunk*>(reinterpret_cast<uint8_t*>(this) + Bytes()); }
    Chunk* Previous() { return reinterpret_cast<Chunk*>(reinterpret_cast<uint8_t*>(this) - previous); }
    void* Block() { return this + 1; }
    static Chunk* Of(void* block) { return static_cast<Chunk*>(block) - 1; }
    static const Chunk* Of(const void* block) { return static_cast<const Chunk*>(block) - 1; }
    void Resize(size_t bytes, bool used) {
        size = bytes | (used ? kUsed : 0);
        Next()->previous = bytes;
    }
};

struct Heap::FreeChunk : Heap::Chunk {
    FreeChunk* newer;
    FreeChunk* older;
};

// Start of every segment. The last chunk is an empty used one that stops merging.
struct alignas(16) Heap::Segment {
    Segment* next;
    size_t bytes;
    bool owned;  // mapped by the heap (goes back to the system)
    Chunk* First() { return reinterpret_cast<Chunk*>(this + 1); }
};

namespace {
constexpr size_t kMinChunk = 32;
constexpr int BitWidth(size_t value) {
    int width = 0;
    for (; value; value >>= 1) ++width;
    return width;
}
constexpr size_t RoundUp(size_t value, size_t unit) { return (value + unit - 1) & ~(unit - 1); }
}  // namespace

// @func 0x00680900 Heap::MapSegment
// The console reserves 256 MiB of address space once and maps 1 MiB pages into free slots of
// it; here a segment comes straight from the host.
void* Heap::MapSegment(size_t bytes) {
    return ::operator new(bytes, std::align_val_t(kAlignment), std::nothrow);
}

void Heap::UnmapSegment(void* memory, size_t) { ::operator delete(memory, std::align_val_t(kAlignment)); }

std::unique_lock<std::mutex> Heap::Guard() {
    return m_locked ? std::unique_lock<std::mutex>(m_mutex) : std::unique_lock<std::mutex>();
}

// Size classes: one per 32 bytes up to 512, then one per power of two.
int Heap::BinOf(size_t size) {
    if (size < 512) return int(size / 32);
    return std::min(16 + int(BitWidth(size)) - 10, kBinCount - 1);
}

void Heap::Insert(Chunk* chunk) {
    auto* entry = static_cast<FreeChunk*>(chunk);
    FreeChunk*& head = m_bins[BinOf(chunk->Bytes())];
    entry->newer = nullptr;
    entry->older = head;
    if (head) head->newer = entry;
    head = entry;
}

void Heap::Remove(FreeChunk* chunk) {
    (chunk->newer ? chunk->newer->older : m_bins[BinOf(chunk->Bytes())]) = chunk->older;
    if (chunk->older) chunk->older->newer = chunk->newer;
}

void Heap::AddSegment(void* memory, size_t bytes, bool owned) {
    auto* segment = new (memory) Segment{m_segments, bytes, owned};
    m_segments = segment;
    m_footprint += bytes;
    const size_t room = (bytes - sizeof(Segment) - sizeof(Chunk)) & ~(kAlignment - 1);
    Chunk* first = segment->First();
    first->previous = 0;
    first->Resize(room, false);
    first->Next()->size = sizeof(Chunk) | Chunk::kUsed;
    if (owned) m_emptyGrown += bytes;
    Insert(first);
}

// @func 0x00680B44 Heap::CreateOnBuffer
Heap* Heap::CreateOnBuffer(void* base, size_t size, bool locked) {
    const uintptr_t start = RoundUp(reinterpret_cast<uintptr_t>(base), alignof(std::max_align_t));
    const size_t lost = start - reinterpret_cast<uintptr_t>(base);
    const size_t head = RoundUp(sizeof(Heap), kAlignment);
    if (size < lost + head + sizeof(Segment) + sizeof(Chunk) + 2 * kMinChunk) return nullptr;
    Heap* heap = new (reinterpret_cast<void*>(start)) Heap();
    heap->m_locked = locked;
    heap->m_footprint = lost + head;
    heap->AddSegment(reinterpret_cast<uint8_t*>(start) + head, size - lost - head, false);
    return heap;
}

// @func 0x00680DA8 Heap::Create
Heap* Heap::Create(size_t capacity) {
    const size_t overhead = RoundUp(sizeof(Heap), kAlignment) + sizeof(Segment) + 2 * sizeof(Chunk);
    if (capacity > SIZE_MAX / 2) return nullptr;
    const size_t bytes = RoundUp(capacity + overhead, kGranularity);
    void* memory = MapSegment(bytes);
    if (!memory) return nullptr;
    Heap* heap = CreateOnBuffer(memory, bytes, true);
    heap->m_ownMemory = memory;
    heap->m_ownBytes = bytes;
    return heap;
}

// The first free chunk that fits: its size class may hold smaller ones, any later class
// holds only big enough ones (after the 32-byte classes, only from the next power of two on).
Heap::Chunk* Heap::Take(size_t chunkSize) {
    for (int bin = BinOf(chunkSize); bin < kBinCount; ++bin) {
        for (FreeChunk* chunk = m_bins[bin]; chunk; chunk = chunk->older) {
            if (chunk->Bytes() < chunkSize) continue;
            Remove(chunk);
            return chunk;
        }
    }
    return nullptr;
}

// Keeps `chunkSize` bytes of a used chunk; the rest becomes a free chunk when it can be one.
void Heap::SplitTail(Chunk* chunk, size_t chunkSize) {
    const size_t rest = chunk->Bytes() - chunkSize;
    if (rest < kMinChunk) return;
    chunk->Resize(chunkSize, true);
    Chunk* tail = chunk->Next();
    tail->Resize(rest, false);
    Insert(Coalesce(tail));
}

// Merges a free chunk (in no list) with its free neighbours.
Heap::Chunk* Heap::Coalesce(Chunk* chunk) {
    if (Chunk* next = chunk->Next(); !next->Used()) {
        Remove(static_cast<FreeChunk*>(next));
        chunk->Resize(chunk->Bytes() + next->Bytes(), false);
    }
    if (chunk->previous != 0) {
        if (Chunk* previous = chunk->Previous(); !previous->Used()) {
            Remove(static_cast<FreeChunk*>(previous));
            previous->Resize(previous->Bytes() + chunk->Bytes(), false);
            chunk = previous;
        }
    }
    return chunk;
}

void* Heap::AllocateUnlocked(size_t size) {
    if (size > SIZE_MAX / 2) return nullptr;
    const size_t chunkSize = std::max(RoundUp(size + sizeof(Chunk), kAlignment), kMinChunk);
    Chunk* chunk = Take(chunkSize);
    if (!chunk) {
        const size_t bytes = RoundUp(chunkSize + sizeof(Segment) + sizeof(Chunk), kGranularity);
        void* memory = MapSegment(bytes);
        if (!memory) {
            errno = ENOMEM;
            return nullptr;
        }
        AddSegment(memory, bytes, true);
        chunk = Take(chunkSize);
    }
    // A grown segment that stood empty is in use again.
    if (chunk->previous == 0 && chunk->Next()->Bytes() == sizeof(Chunk)) {
        const Segment* segment = reinterpret_cast<Segment*>(chunk) - 1;
        if (segment->owned) m_emptyGrown -= segment->bytes;
    }
    chunk->size |= Chunk::kUsed;
    SplitTail(chunk, chunkSize);
    return chunk->Block();
}

// @func 0x00681010 Heap::Allocate
void* Heap::Allocate(size_t size) {
    const auto guard = Guard();
    return AllocateUnlocked(size);
}

// @func 0x00683630 Heap::AllocateAligned
// Takes a bigger block and gives the parts in front of and behind the aligned one back.
void* Heap::AllocateAligned(size_t alignment, size_t size) {
    alignment = size_t(1) << BitWidth(std::max(alignment, kAlignment) - 1);
    if (alignment == kAlignment) return Allocate(size);
    if (size > SIZE_MAX / 4 || alignment > SIZE_MAX / 4) {
        errno = ENOMEM;
        return nullptr;
    }
    const auto guard = Guard();
    void* block = AllocateUnlocked(size + alignment + kMinChunk);
    if (!block) return nullptr;
    Chunk* chunk = Chunk::Of(block);
    const uintptr_t address = reinterpret_cast<uintptr_t>(block);
    uintptr_t aligned = RoundUp(address, alignment);
    if (aligned != address) {
        // The gap has to hold a chunk of its own.
        if (aligned - address < kMinChunk) aligned += alignment;
        const size_t gap = aligned - address;
        const size_t rest = chunk->Bytes() - gap;
        Chunk* front = chunk;
        front->Resize(gap, false);
        chunk = front->Next();
        chunk->Resize(rest, true);
        Insert(Coalesce(front));
    }
    SplitTail(chunk, std::max(RoundUp(size + sizeof(Chunk), kAlignment), kMinChunk));
    return chunk->Block();
}

// @func 0x006826CC Heap::Trim
// `chunk` was just freed and merged. When it fills a whole grown segment that segment counts
// as empty; with more than the threshold standing empty, they all go back to the system.
void Heap::Trim(Chunk* chunk) {
    if (chunk->previous != 0 || chunk->Next()->Bytes() != sizeof(Chunk)) return;
    const Segment* freed = reinterpret_cast<Segment*>(chunk) - 1;
    if (!freed->owned) return;
    m_emptyGrown += freed->bytes;
    if (m_emptyGrown <= kTrimThreshold) return;
    for (Segment** link = &m_segments; *link;) {
        Segment* segment = *link;
        Chunk* first = segment->First();
        if (!segment->owned || first->Used() || first->Next()->Bytes() != sizeof(Chunk)) {
            link = &segment->next;
            continue;
        }
        Remove(static_cast<FreeChunk*>(first));
        *link = segment->next;
        m_footprint -= segment->bytes;
        UnmapSegment(segment, segment->bytes);
    }
    m_emptyGrown = 0;
}

void Heap::FreeUnlocked(void* block) {
    Chunk* chunk = Chunk::Of(block);
    if (!chunk->Used()) return;  // freed twice: ignored, as on the console
    chunk->size &= ~Chunk::kUsed;
    chunk = Coalesce(chunk);
    Insert(chunk);
    Trim(chunk);
}

// @func 0x00682E00 Heap::Free
void Heap::Free(void* block) {
    if (!block) return;
    const auto guard = Guard();
    FreeUnlocked(block);
}

// @func 0x00680750 Heap::UsableSize
size_t Heap::UsableSize(const void* block) {
    return block ? Chunk::Of(block)->Bytes() - sizeof(Chunk) : 0;
}

// @func 0x006807B0 Heap::VisitBlocks
void Heap::VisitBlocks(void (*visit)(const void* block, void* user), void* user) {
    const auto guard = Guard();
    for (Segment* segment = m_segments; segment; segment = segment->next)
        for (Chunk* chunk = segment->First(); chunk->Bytes() != sizeof(Chunk); chunk = chunk->Next())
            if (chunk->Used()) visit(chunk->Block(), user);
}

// @func 0x00683928 Heap::Destroy
size_t Heap::Destroy() {
    size_t returned = 0;
    for (Segment* segment = m_segments; segment;) {
        Segment* next = segment->next;
        if (segment->owned) {
            returned += segment->bytes;
            UnmapSegment(segment, segment->bytes);
        }
        segment = next;
    }
    void* own = m_ownMemory;
    const size_t ownBytes = m_ownBytes;
    this->~Heap();
    if (own) {
        returned += ownBytes;
        UnmapSegment(own, ownBytes);
    }
    return returned;
}

// @func 0x0066F28C OpenHeap
Heap* OpenHeap(void* base, size_t size) {
    return base ? Heap::CreateOnBuffer(base, size, true) : Heap::Create(size);
}

// @func 0x0066F268 CloseHeap
void CloseHeap(Heap* heap) { heap->Destroy(); }

}  // namespace navpower::mem

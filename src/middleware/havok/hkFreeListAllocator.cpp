// Havok heap allocators for the PC port (see hkFreeListAllocator.h).
#include "middleware/havok/hkFreeListAllocator.h"

#include <algorithm>
#include <cstring>
#include <mutex>
#include <vector>

namespace hk {

namespace {

std::uintptr_t addr(const void* p) { return reinterpret_cast<std::uintptr_t>(p); }

template <class T> T* alignUp(T* p, int align)
{
    const std::uintptr_t a = std::uintptr_t(align);
    return reinterpret_cast<T*>((addr(p) + a - 1) & ~(a - 1));
}

int roundUp(int value, int align) { return (value + align - 1) & ~(align - 1); }

// Singly linked lists whose link is the first member (free elements, block headers).
template <class Node> Node* mergeLists(Node* a, Node* b)
{
    Node head{};
    Node* tail = &head;
    while (a && b) {
        Node*& smaller = addr(a) <= addr(b) ? a : b;
        tail->next = smaller;
        tail = smaller;
        smaller = smaller->next;
    }
    tail->next = a ? a : b;
    return head.next;
}

} // namespace

// Sorts a singly linked list by node address (bottom-up merge sort).
// @func 0x007FE448 hkFreeList::sortByAddress
template <class Node> static Node* sortListByAddress(Node* list)
{
    if (!list || !list->next)
        return list;
    // Split in halves with a slow/fast walk, sort both, merge.
    Node* slow = list;
    Node* fast = list->next;
    while (fast && fast->next) {
        slow = slow->next;
        fast = fast->next->next;
    }
    Node* second = slow->next;
    slow->next = nullptr;
    return mergeLists(sortListByAddress(list), sortListByAddress(second));
}

// Address order used by the sorts below.
// @func 0x007FB0B8 hkAlgorithm::less<hkFreeList::Element*>
static bool addressLess(const void* a, const void* b) { return addr(a) < addr(b); }

// Quick sort of an address array (used to look free-list blocks up during a memory walk).
// @func 0x007F2050 hkAlgorithm::quickSortRecursive<void*>
// @func 0x007FBA18 hkAlgorithm::quickSortRecursive<hkFreeList::Element*>
void quickSortAddresses(void** items, int lo, int hi)
{
    while (lo < hi) {
        void* const pivotItem = items[(lo + hi) / 2];
        int i = lo;
        int j = hi;
        while (i <= j) {
            while (addressLess(items[i], pivotItem)) ++i;
            while (addressLess(pivotItem, items[j])) --j;
            if (i <= j)
                std::swap(items[i++], items[j--]);
        }
        // Recurse into the smaller half, loop on the larger one.
        if (j - lo < hi - i) {
            quickSortAddresses(items, lo, j);
            lo = i;
        } else {
            quickSortAddresses(items, i, hi);
            hi = j;
        }
    }
}

// ===========================================================================
// FreeList

// @func 0x007FB038 hkFreeList::hkFreeList
FreeList::FreeList() = default;

// @func 0x007FB990 hkFreeList::hkFreeList(elementSize, align, blockSize, allocator, headerAllocator)
FreeList::FreeList(int elementSize, int align, int blockSize, MemoryAllocator* elementAllocator,
                   MemoryAllocator* headerAllocator)
{
    init(elementSize, align, blockSize, elementAllocator, headerAllocator);
}

// Elements are at least `align` bytes and a multiple of it.
// @func 0x007FCF18 hkFreeList::init
void FreeList::init(int elementSize, int align, int blockSize, MemoryAllocator* elementAllocator,
                    MemoryAllocator* headerAllocator)
{
    freeAllMemory();
    if (!elementAllocator)
        elementAllocator = &MemoryRouter::getInstance().heap();
    m_elementAllocator = elementAllocator;
    m_headerAllocator = headerAllocator;
    m_blockSize = blockSize;
    m_align = align;
    m_elementSize = elementSize < align ? align : roundUp(elementSize, align);
    m_maxElementsPerBlock = blockSize / m_elementSize;
}

// @func 0x007FB070 hkFreeList::calcNumElements (length of a linked list)
template <class Node> int FreeList::countList(const Node* head)
{
    int n = 0;
    for (; head; head = head->next)
        ++n;
    return n;
}
template int FreeList::countList<FreeList::Element>(const Element*);
template int FreeList::countList<FreeList::Block>(const Block*);

void FreeList::useBlock(Block* block)
{
    m_top = block->elements;
    m_blockEnd = block->elements + block->numElements * m_elementSize;
    block->next = m_activeBlocks;
    m_activeBlocks = block;
}

// @func 0x007FB298 hkFreeList::addSpace
void* FreeList::addSpace()
{
    // Reuse an empty block from the cache: its elements already count as free.
    if (Block* cached = m_freeBlocks) {
        m_freeBlocks = cached->next;
        useBlock(cached);
        void* e = m_top;
        m_top += m_elementSize;
        --m_numFreeElements;
        return e;
    }

    if (m_blockSize == 0) {
        // Default: room for at least one element per 256 bytes, plus header slack.
        const int perBlock = std::max(1, 256 / m_elementSize);
        m_blockSize = perBlock * m_elementSize + (m_align > 16 ? m_align : 16);
    }

    int numBytes = m_blockSize;
    Block* block;
    void* memory;
    std::uint8_t* first;
    if (m_headerAllocator) {
        block = static_cast<Block*>(m_headerAllocator->blockAlloc(sizeof(Block)));
        if (!block)
            return nullptr;
        memory = m_elementAllocator->bufAlloc(numBytes);
        if (!memory) {
            m_headerAllocator->blockFree(block, sizeof(Block));
            return nullptr;
        }
        first = alignUp(static_cast<std::uint8_t*>(memory), m_align);
    } else {
        // The header lives at the front of the block.
        memory = m_elementAllocator->bufAlloc(numBytes);
        if (!memory)
            return nullptr;
        block = static_cast<Block*>(memory);
        first = alignUp(static_cast<std::uint8_t*>(memory) + sizeof(Block), m_align);
    }
    block->memory = memory;
    block->elements = first;
    block->numElements = int((static_cast<std::uint8_t*>(memory) + numBytes - first) / m_elementSize);
    m_numElements += block->numElements;
    m_numFreeElements += block->numElements;

    useBlock(block);
    void* e = m_top;
    m_top += m_elementSize;
    --m_numFreeElements;
    return e;
}

void FreeList::allocBatch(void** out, int numElements)
{
    for (int i = 0; i < numElements; ++i)
        out[i] = alloc();
}

void FreeList::freeBatch(void* const* elements, int numElements)
{
    for (int i = 0; i < numElements; ++i)
        if (elements[i])
            free(elements[i]);
}

void FreeList::releaseBlock(Block* block)
{
    m_numElements -= block->numElements;
    m_numFreeElements -= block->numElements;
    void* memory = block->memory;
    if (m_headerAllocator) {
        m_elementAllocator->bufFree(memory, m_blockSize);
        m_headerAllocator->blockFree(block, sizeof(Block));
    } else {
        m_elementAllocator->bufFree(memory, m_blockSize);
    }
}

// @func 0x007FC438 hkFreeList::freeAllMemory
void FreeList::freeAllMemory()
{
    for (Block* list : {m_activeBlocks, m_freeBlocks}) {
        while (list) {
            Block* next = list->next;
            releaseBlock(list);
            list = next;
        }
    }
    m_activeBlocks = nullptr;
    m_freeBlocks = nullptr;
    m_free = nullptr;
    m_numElements = 0;
    m_numFreeElements = 0;
    m_top = nullptr;
    m_blockEnd = nullptr;
}

// @func 0x007FC2E8 hkFreeList::freeAllFreeBlocks
int FreeList::freeAllFreeBlocks()
{
    int numFreed = 0;
    while (Block* block = m_freeBlocks) {
        m_freeBlocks = block->next;
        releaseBlock(block);
        ++numFreed;
    }
    return numFreed;
}

void FreeList::pushTailToFreeList()
{
    for (std::uint8_t* p = m_top; p < m_blockEnd; p += m_elementSize) {
        auto* e = reinterpret_cast<Element*>(p);
        e->next = m_free;
        m_free = e;
    }
    m_top = m_blockEnd = nullptr;
}

// @func 0x007FB0D8 hkFreeList::findGarbage
int FreeList::findGarbage()
{
    if (!m_activeBlocks)
        return 0;
    // With both lists in address order one pass finds the blocks whose every element is free.
    m_activeBlocks = sortListByAddress(m_activeBlocks);
    pushTailToFreeList();
    m_free = sortListByAddress(m_free);

    int numFound = 0;
    Element** freeLink = &m_free;
    Block** blockLink = &m_activeBlocks;
    while (Block* block = *blockLink) {
        const std::uintptr_t begin = addr(block->elements);
        const std::uintptr_t end = begin + std::uintptr_t(block->numElements) * m_elementSize;
        while (*freeLink && addr(*freeLink) < begin)
            freeLink = &(*freeLink)->next;
        Element** runStart = freeLink;
        int numFreeInBlock = 0;
        Element* e = *freeLink;
        while (e && addr(e) < end) {
            ++numFreeInBlock;
            e = e->next;
        }
        if (numFreeInBlock == block->numElements) {
            // Unlink the block's elements and cache the block.
            *runStart = e;
            *blockLink = block->next;
            block->next = m_freeBlocks;
            m_freeBlocks = block;
            ++numFound;
            freeLink = runStart;
        } else {
            blockLink = &block->next;
        }
    }
    return numFound;
}

// NOTE: the original walks at most maxBlocks blocks per call and resumes from a cursor; the
// port's lists are small enough that one pass is done per call.
// @func 0x007FC688 hkFreeList::incrementalFindGarbage
FreeList::IncrementalResult FreeList::incrementalFindGarbage(int maxBlocks)
{
    const int numBlocks = countList(m_activeBlocks);
    findGarbage();
    return {true, std::min(numBlocks, std::max(maxBlocks, 0))};
}

// @func 0x007FC040 hkFreeList::calculateStatistics
void FreeList::calculateStatistics(Stats& stats) const
{
    std::int64_t allocated = 0;
    for (const Block* list : {m_activeBlocks, m_freeBlocks}) {
        for (const Block* b = list; b; b = b->next) {
            if (m_headerAllocator)
                allocated += m_headerAllocator->getAllocatedSize(b, sizeof(Block));
            allocated += m_elementAllocator->getAllocatedSize(b->memory, m_blockSize);
        }
    }
    stats.allocated = allocated;
    stats.inUse = std::int64_t(m_numElements - m_numFreeElements) * m_elementSize;
    stats.available = std::int64_t(m_numFreeElements) * m_elementSize;
    stats.totalAvailable = stats.available;
    stats.largestBlock = m_elementSize;
}

// Consistency check: counts match the lists, and every free element is an aligned
// element slot of an active block.
// @func 0x007FB590 hkFreeList::isOk
bool FreeList::isOk() const
{
    int numFree = countList(m_free);
    if (m_elementSize)
        numFree += int((m_blockEnd - m_top) / m_elementSize);
    for (const Block* b = m_freeBlocks; b; b = b->next)
        numFree += b->numElements;
    if (numFree != m_numFreeElements)
        return false;

    int numElements = 0;
    for (const Block* list : {m_activeBlocks, m_freeBlocks})
        for (const Block* b = list; b; b = b->next)
            numElements += b->numElements;
    if (numElements != m_numElements)
        return false;

    for (const Element* e = m_free; e; e = e->next) {
        if (addr(e) & std::uintptr_t(m_align - 1))
            return false;
        bool inBlock = false;
        for (const Block* b = m_activeBlocks; b && !inBlock; b = b->next) {
            const std::uintptr_t begin = addr(b->elements);
            const std::uintptr_t end = begin + std::uintptr_t(b->numElements) * m_elementSize;
            if (addr(e) >= begin && addr(e) < end) {
                if ((addr(e) - begin) % std::uintptr_t(m_elementSize))
                    return false;
                inBlock = true;
            }
        }
        if (!inBlock)
            return false;
    }
    return true;
}

// @func 0x007FB730 hkFreeList::walkMemory
void FreeList::walkMemory(WalkCallback callback, int pool, void* param)
{
    // Empty blocks: everything free.
    for (Block* b = m_freeBlocks; b; b = b->next)
        for (int i = 0; i < b->numElements; ++i)
            callback(b->elements + i * m_elementSize, std::uint32_t(m_elementSize), false, pool, param);

    if (!m_activeBlocks)
        return;
    // Sort both lists so the free elements can be matched while stepping through each block.
    m_activeBlocks = sortListByAddress(m_activeBlocks);
    pushTailToFreeList();
    m_free = sortListByAddress(m_free);

    const Element* nextFree = m_free;
    for (Block* b = m_activeBlocks; b; b = b->next) {
        for (int i = 0; i < b->numElements; ++i) {
            std::uint8_t* e = b->elements + i * m_elementSize;
            const bool isFree = nextFree == reinterpret_cast<const Element*>(e);
            if (isFree)
                nextFree = nextFree->next;
            callback(e, std::uint32_t(m_elementSize), !isFree, pool, param);
        }
    }
}

// ===========================================================================
// FixedSizeAllocator

// @func 0x007FAED8 hkFixedSizeAllocator::~hkFixedSizeAllocator
// @func 0x007FAF48 hkFixedSizeAllocator::~hkFixedSizeAllocator (deleting)
FixedSizeAllocator::~FixedSizeAllocator() { m_freeList.freeAllMemory(); }

// @func 0x007FAEA8 hkFixedSizeAllocator::init
void FixedSizeAllocator::init(int elementSize, int align, int blockSize, MemoryAllocator* blockAllocator)
{
    m_freeList.init(elementSize, align, blockSize, blockAllocator, nullptr);
}

// @func 0x007FAC80 hkFixedSizeAllocator::blockAlloc
void* FixedSizeAllocator::blockAlloc(int) { return m_freeList.alloc(); }

void FixedSizeAllocator::blockFree(void* p, int) { m_freeList.free(p); }

// @func 0x007FAF98 hkFixedSizeAllocator::bufAlloc
void* FixedSizeAllocator::bufAlloc(int& reqNumBytesInOut)
{
    reqNumBytesInOut = m_freeList.getElementSize();
    return m_freeList.alloc();
}

void FixedSizeAllocator::bufFree(void* p, int) { m_freeList.free(p); }

void* FixedSizeAllocator::bufRealloc(void* p, int, int& reqNumBytesInOut)
{
    // Every element has the same size: the old one already fits.
    reqNumBytesInOut = m_freeList.getElementSize();
    return p;
}

// @func 0x007FAD20 hkFixedSizeAllocator::blockAllocBatch (hkFreeList::allocBatch inlined)
void FixedSizeAllocator::blockAllocBatch(void** blocksOut, int numBlocks, int)
{
    m_freeList.allocBatch(blocksOut, numBlocks);
}

// @func 0x007FABD0 hkFixedSizeAllocator::blockFreeBatch
void FixedSizeAllocator::blockFreeBatch(void** blocks, int numBlocks, int)
{
    m_freeList.freeBatch(blocks, numBlocks);
}

// @func 0x007FAC54 hkFixedSizeAllocator::getMemoryStatistics
void FixedSizeAllocator::getMemoryStatistics(MemoryStatistics& stats)
{
    FreeList::Stats s;
    m_freeList.calculateStatistics(s);
    stats.allocated = s.allocated;
    stats.inUse = s.inUse;
    stats.available = s.available;
    stats.totalAvailable = s.totalAvailable;
    stats.largestBlock = s.largestBlock;
}

int FixedSizeAllocator::getAllocatedSize(const void*, int) { return m_freeList.getElementSize(); }

// ===========================================================================
// FixedMemoryBlockServer

FixedMemoryBlockServer::FixedMemoryBlockServer(void* start, int size)
    : m_start(alignUp(static_cast<std::uint8_t*>(start), 16)),
      m_end(static_cast<std::uint8_t*>(start) + size),
      m_limit(m_end),
      m_break(m_start)
{
}

// @func 0x007F4700 hkLargeBlockAllocator::FixedMemoryBlockServer::~FixedMemoryBlockServer
// @func 0x007F4730 hkLargeBlockAllocator::FixedMemoryBlockServer::~FixedMemoryBlockServer (deleting)
FixedMemoryBlockServer::~FixedMemoryBlockServer() = default;

void* FixedMemoryBlockServer::blockAlloc(int numBytes)
{
    int n = numBytes;
    void* p = bufAlloc(n);
    return n >= numBytes ? p : nullptr;
}

void FixedMemoryBlockServer::blockFree(void* p, int numBytes) { bufFree(p, numBytes); }

// The whole range is handed out at once (the request is clamped to what is available).
// @func 0x007F4544 hkLargeBlockAllocator::FixedMemoryBlockServer::bufAlloc
void* FixedMemoryBlockServer::bufAlloc(int& reqNumBytesInOut)
{
    if (m_break != m_start)
        return nullptr;
    const int available = int(m_limit - m_start);
    if (reqNumBytesInOut > available)
        return nullptr;
    m_break = m_start + available;
    reqNumBytesInOut = available;
    return m_start;
}

// @func 0x007F4588 hkLargeBlockAllocator::FixedMemoryBlockServer::bufFree
void FixedMemoryBlockServer::bufFree(void* p, int numBytes)
{
    if (p == m_start && numBytes == int(m_break - m_start))
        m_break = m_start;
}

void* FixedMemoryBlockServer::bufRealloc(void*, int, int&) { return nullptr; }

// @func 0x007F45B8 hkLargeBlockAllocator::FixedMemoryBlockServer::getMemoryStatistics
void FixedMemoryBlockServer::getMemoryStatistics(MemoryStatistics& stats)
{
    const std::int64_t used = m_break - m_start;
    stats.allocated = used;
    stats.inUse = used;
    stats.peakInUse = used;
    stats.available = m_end - m_break;
    stats.totalAvailable = m_end - m_break;
    stats.largestBlock = m_end - m_start;
}

int FixedMemoryBlockServer::getAllocatedSize(const void*, int numBytes) { return numBytes; }

// ===========================================================================
// LargeBlockAllocator: first-fit boundary-tag heap over segments from the server.

struct LargeBlockAllocator::Segment {
    Segment* next;
    int size;           // as returned by the server
};

struct LargeBlockAllocator::Chunk {
    std::uint32_t prevSize;  // valid while the previous chunk is free
    std::uint32_t head;      // chunk size | flags
    Chunk* nextFree;         // free chunks only (overlaps the payload)
    Chunk* prevFree;

    static constexpr std::uint32_t kInUse = 1;
    static constexpr std::uint32_t kPrevInUse = 2;
    static constexpr int kOverhead = 16;
    static constexpr int kMinSize = 48;

    std::uint32_t size() const { return head & ~3u; }
    bool inUse() const { return head & kInUse; }
    bool prevInUse() const { return head & kPrevInUse; }
    Chunk* nextChunk() { return reinterpret_cast<Chunk*>(reinterpret_cast<std::uint8_t*>(this) + size()); }
    Chunk* prevChunk() { return reinterpret_cast<Chunk*>(reinterpret_cast<std::uint8_t*>(this) - prevSize); }
    void* payload() { return reinterpret_cast<std::uint8_t*>(this) + kOverhead; }
    static Chunk* fromPayload(const void* p)
    {
        return reinterpret_cast<Chunk*>(const_cast<std::uint8_t*>(static_cast<const std::uint8_t*>(p)) - kOverhead);
    }
};

namespace {
constexpr int kSegmentHeader = 16;
}

// @func 0x007F47A8 hkLargeBlockAllocator::hkLargeBlockAllocator(server)
LargeBlockAllocator::LargeBlockAllocator(MemoryAllocator* server) : m_server(server) {}

// Every segment goes back to the server.
// @func 0x007F4A88 hkLargeBlockAllocator::~hkLargeBlockAllocator
// @func 0x007F4A80 hkLargeBlockAllocator::~hkLargeBlockAllocator (ExtendedInterface thunk)
// @func 0x007F49A0 hkLargeBlockAllocator::~hkLargeBlockAllocator (deleting)
// @func 0x007F4998 hkLargeBlockAllocator::~hkLargeBlockAllocator (deleting, ExtendedInterface thunk)
LargeBlockAllocator::~LargeBlockAllocator()
{
    while (Segment* s = m_segments) {
        m_segments = s->next;
        m_server->bufFree(s, s->size);
    }
}

void LargeBlockAllocator::unlinkFree(Chunk* c)
{
    if (c->prevFree)
        c->prevFree->nextFree = c->nextFree;
    else
        m_freeChunks = c->nextFree;
    if (c->nextFree)
        c->nextFree->prevFree = c->prevFree;
}

void LargeBlockAllocator::pushFree(Chunk* c)
{
    c->prevFree = nullptr;
    c->nextFree = m_freeChunks;
    if (m_freeChunks)
        m_freeChunks->prevFree = c;
    m_freeChunks = c;
    // Boundary tag for the following chunk.
    Chunk* next = c->nextChunk();
    next->prevSize = c->size();
    next->head &= ~Chunk::kPrevInUse;
}

LargeBlockAllocator::Segment* LargeBlockAllocator::addSegment(int minPayload)
{
    int size = std::max(kMinSegmentSize, roundUp(minPayload + kSegmentHeader + Chunk::kOverhead, 4096));
    auto* raw = static_cast<std::uint8_t*>(m_server->bufAlloc(size));
    if (!raw)
        return nullptr;
    auto* seg = reinterpret_cast<Segment*>(raw);
    seg->size = size;
    seg->next = m_segments;
    m_segments = seg;

    // One free chunk spanning the segment, then an in-use end marker.
    auto* first = reinterpret_cast<Chunk*>(raw + kSegmentHeader);
    const std::uint32_t chunkSize = std::uint32_t((size - kSegmentHeader - Chunk::kOverhead) & ~15);
    first->head = chunkSize | Chunk::kPrevInUse;
    Chunk* end = first->nextChunk();
    end->head = Chunk::kInUse;
    pushFree(first);
    return seg;
}

// @func 0x007F58C8 hkLargeBlockAllocator::blockAlloc
void* LargeBlockAllocator::blockAlloc(int numBytes)
{
    const std::uint32_t need =
        std::uint32_t(std::max(Chunk::kMinSize, roundUp(numBytes + Chunk::kOverhead, 16)));
    Chunk* c = m_freeChunks;
    while (c && c->size() < need)
        c = c->nextFree;
    if (!c) {
        if (!addSegment(int(need)))
            return nullptr;
        c = m_freeChunks;
    }
    unlinkFree(c);

    // Split off the tail when it is big enough to be a chunk of its own.
    const std::uint32_t remainder = c->size() - need;
    if (remainder >= std::uint32_t(Chunk::kMinSize)) {
        c->head = need | (c->head & Chunk::kPrevInUse);
        Chunk* rest = c->nextChunk();
        rest->head = remainder | Chunk::kPrevInUse;
        pushFree(rest);
    }
    c->head |= Chunk::kInUse;
    c->nextChunk()->head |= Chunk::kPrevInUse;
    m_inUse += c->size();
    return c->payload();
}

// @func 0x007F4CD8 hkLargeBlockAllocator::blockFree
void LargeBlockAllocator::blockFree(void* p, int)
{
    if (!p)
        return;
    Chunk* c = Chunk::fromPayload(p);
    m_inUse -= c->size();
    c->head &= ~Chunk::kInUse;

    // Coalesce with free neighbours.
    Chunk* next = c->nextChunk();
    if (!next->inUse()) {
        unlinkFree(next);
        c->head += next->size();
    }
    if (!c->prevInUse()) {
        Chunk* prev = c->prevChunk();
        unlinkFree(prev);
        prev->head += c->size();
        c = prev;
    }
    pushFree(c);
}

// @func 0x007F4760 hkLargeBlockAllocator::getAllocatedSize
int LargeBlockAllocator::getAllocatedSize(const void* p, int)
{
    return int(Chunk::fromPayload(p)->size()) - Chunk::kOverhead;
}

// @func 0x007F4B70 hkLargeBlockAllocator::getMemoryStatistics
void LargeBlockAllocator::getMemoryStatistics(MemoryStatistics& stats)
{
    std::int64_t total = 0;
    for (Segment* s = m_segments; s; s = s->next)
        total += s->size;
    std::int64_t largest = 0;
    for (Chunk* c = m_freeChunks; c; c = c->nextFree)
        largest = std::max<std::int64_t>(largest, c->size());
    stats.allocated = total;
    stats.inUse = m_inUse;
    stats.available = total - m_inUse;
    stats.totalAvailable = stats.available;
    stats.largestBlock = largest;
}

// Segments that hold nothing but one free chunk go back to the server.
// @func 0x007F51C8 hkLargeBlockAllocator::garbageCollect
// @func 0x007F51C0 hkLargeBlockAllocator::garbageCollect (ExtendedInterface thunk)
void LargeBlockAllocator::garbageCollect()
{
    Segment** link = &m_segments;
    while (Segment* s = *link) {
        auto* first = reinterpret_cast<Chunk*>(reinterpret_cast<std::uint8_t*>(s) + kSegmentHeader);
        if (!first->inUse() && first->nextChunk()->size() == 0) {
            unlinkFree(first);
            *link = s->next;
            m_server->bufFree(s, s->size);
        } else {
            link = &s->next;
        }
    }
}

// @func 0x007F464C hkLargeBlockAllocator::canAllocTotal
// @func 0x007F4644 hkLargeBlockAllocator::canAllocTotal (ExtendedInterface thunk)
bool LargeBlockAllocator::canAllocTotal(int numBytes)
{
    void* p = blockAlloc(numBytes);
    if (!p)
        return false;
    blockFree(p, numBytes);
    return true;
}

// @func 0x007F4858 hkLargeBlockAllocator::walkMemory
// @func 0x007F4850 hkLargeBlockAllocator::walkMemory (ExtendedInterface thunk)
Result LargeBlockAllocator::walkMemory(MemoryWalkCallback callback, void* param)
{
    for (Segment* s = m_segments; s; s = s->next) {
        auto* c = reinterpret_cast<Chunk*>(reinterpret_cast<std::uint8_t*>(s) + kSegmentHeader);
        for (; c->size() != 0; c = c->nextChunk())
            callback(c->payload(), c->size() - Chunk::kOverhead, c->inUse(), 0, param);
    }
    return kSuccess;
}

// ===========================================================================
// FreeListAllocator

FreeListAllocator::SoftLimitListener FreeListAllocator::s_softLimitListener = nullptr;
int FreeListAllocator::s_outOfMemoryState = 0;

// NOTE: the original hands the flag to an object reached through a global (its +0x34
// byte) before storing the state; the port's listener callback takes that role.
// @func 0x007FAB18 hkSetOutOfMemoryState
void FreeListAllocator::setOutOfMemoryState(int state)
{
    if (s_softLimitListener)
        s_softLimitListener(state != 0);
    s_outOfMemoryState = state;
}

void FreeListAllocator::Cinfo::setDefault()
{
    preferredBlockSize = 1024;
    numSizeClasses = 0;
    for (int size = 16; size <= kMaxFreeListSize; size += 16) {
        const int align = size >= 512 ? 128 : size >= 64 ? 32 : 16;
        sizeClasses[numSizeClasses++] = {size, align, 8192};
    }
}

// Builds one free list per distinct element size and the size -> list lookup table; sizes
// without their own list use the next larger one.
// @func 0x007F2798 hkFreeListAllocator::hkFreeListAllocator
FreeListAllocator::FreeListAllocator(MemoryAllocator* largeAllocator, HeapExtendedInterface* largeExtended,
                                     const Cinfo* info)
    : m_large(largeAllocator), m_largeExtended(largeExtended)
{
    Cinfo defaults;
    if (!info) {
        defaults.setDefault();
        info = &defaults;
    }
    m_headerAllocator.init(sizeof(FreeList::Block), 4,
                           info->preferredBlockSize ? info->preferredBlockSize : 1024, m_large);

    for (int i = 0; i < info->numSizeClasses; ++i) {
        const SizeClass& sc = info->sizeClasses[i];
        FreeList& candidate = m_storage[m_numFreeLists];
        candidate.init(sc.elementSize, sc.alignment, sc.blockSize, m_large, &m_headerAllocator);
        FreeList* list = nullptr;
        for (int j = 0; j < m_numFreeLists && !list; ++j)
            if (m_freeLists[j]->getElementSize() == candidate.getElementSize())
                list = m_freeLists[j];
        if (!list) {
            list = &candidate;
            m_freeLists[m_numFreeLists++] = list;
        }
        m_sizeToFreeList[sc.elementSize >> 4] = list;
    }
    FreeList* larger = nullptr;
    for (int slot = kMaxFreeListSize / 16; slot >= 0; --slot) {
        if (m_sizeToFreeList[slot])
            larger = m_sizeToFreeList[slot];
        else
            m_sizeToFreeList[slot] = larger;
    }
}

// @func 0x007F1CE0 hkFreeListAllocator::~hkFreeListAllocator
// @func 0x007F1CD8 hkFreeListAllocator::~hkFreeListAllocator (ExtendedInterface thunk)
// @func 0x007F1E98 hkFreeListAllocator::~hkFreeListAllocator (deleting)
// @func 0x007F1E90 hkFreeListAllocator::~hkFreeListAllocator (deleting, ExtendedInterface thunk)
FreeListAllocator::~FreeListAllocator()
{
    for (int i = 0; i < m_numFreeLists; ++i)
        m_freeLists[i]->freeAllMemory();
}

// Peak tracking and the soft-limit notification after the heap grew.
void FreeListAllocator::updateUsage()
{
    if (!m_largeExtended)
        return;
    const std::uint32_t used = m_largeExtended->getApproxTotalAllocated() - m_totalBytesInFreeLists;
    m_peakInUse = std::max(m_peakInUse, used);
    if (used >= m_softLimit)
        setOutOfMemoryState(1);
}

void FreeListAllocator::accountFreeElementsChange(const FreeList& list, int freeBefore)
{
    m_totalBytesInFreeLists += std::uint32_t((list.getNumFreeElements() - freeBefore) * list.getElementSize());
}

// @func 0x007F1938 hkFreeListAllocator::blockAlloc
void* FreeListAllocator::blockAlloc(int numBytes) { return bufAlloc(numBytes); }

// @func 0x007F39A0 hkFreeListAllocator::bufAlloc
void* FreeListAllocator::bufAlloc(int& reqNumBytesInOut)
{
    std::lock_guard<plat::Mutex> lock(m_lock);
    void* p;
    if (reqNumBytesInOut <= kMaxFreeListSize) {
        FreeList& list = *freeListFor(reqNumBytesInOut);
        const int freeBefore = list.getNumFreeElements();
        p = list.alloc();
        accountFreeElementsChange(list, freeBefore);
        reqNumBytesInOut = list.getElementSize();
    } else {
        p = m_large->blockAlloc(reqNumBytesInOut);
    }
    updateUsage();
    return p;
}

// @func 0x007F3490 hkFreeListAllocator::blockFree
void FreeListAllocator::blockFree(void* p, int numBytes)
{
    if (!p)
        return;
    std::lock_guard<plat::Mutex> lock(m_lock);
    if (numBytes <= kMaxFreeListSize) {
        FreeList& list = *freeListFor(numBytes);
        list.free(p);
        m_totalBytesInFreeLists += std::uint32_t(list.getElementSize());
    } else {
        m_large->blockFree(p, numBytes);
    }
}

// @func 0x007F3640 hkFreeListAllocator::blockAllocBatch
void FreeListAllocator::blockAllocBatch(void** blocksOut, int numBlocks, int blockSize)
{
    std::lock_guard<plat::Mutex> lock(m_lock);
    if (blockSize <= kMaxFreeListSize) {
        FreeList& list = *freeListFor(blockSize);
        const int freeBefore = list.getNumFreeElements();
        list.allocBatch(blocksOut, numBlocks);
        accountFreeElementsChange(list, freeBefore);
    } else {
        for (int i = 0; i < numBlocks; ++i)
            blocksOut[i] = m_large->blockAlloc(blockSize);
    }
    updateUsage();
}

// @func 0x007F3258 hkFreeListAllocator::blockFreeBatch
void FreeListAllocator::blockFreeBatch(void** blocks, int numBlocks, int blockSize)
{
    std::lock_guard<plat::Mutex> lock(m_lock);
    if (blockSize <= kMaxFreeListSize) {
        FreeList& list = *freeListFor(blockSize);
        const int freeBefore = list.getNumFreeElements();
        list.freeBatch(blocks, numBlocks);
        accountFreeElementsChange(list, freeBefore);
    } else {
        for (int i = 0; i < numBlocks; ++i)
            if (blocks[i])
                m_large->blockFree(blocks[i], blockSize);
    }
}

// The large allocator's figures, with the free-list blocks it counts as "in use" replaced
// by what the free lists actually hand out.
// @func 0x007F3DA0 hkFreeListAllocator::getMemoryStatistics
void FreeListAllocator::getMemoryStatistics(MemoryStatistics& stats)
{
    std::lock_guard<plat::Mutex> lock(m_lock);
    m_large->getMemoryStatistics(stats);
    std::int64_t listAllocated = 0, listInUse = 0, listAvailable = 0;
    auto add = [&](const FreeList& list) {
        FreeList::Stats s;
        list.calculateStatistics(s);
        listAllocated += s.allocated;
        listInUse += s.inUse;
        listAvailable += s.available;
        if (list.hasFreeElements())
            stats.largestBlock = std::max<std::int64_t>(stats.largestBlock, list.getElementSize());
    };
    for (int i = 0; i < m_numFreeLists; ++i)
        add(*m_freeLists[i]);
    add(m_headerAllocator.freeList());
    stats.inUse = stats.inUse - listAllocated + listInUse;
    stats.available += listAvailable;
    stats.peakInUse = m_peakInUse;
}

// @func 0x007F1AA4 hkFreeListAllocator::getAllocatedSize
int FreeListAllocator::getAllocatedSize(const void* p, int numBytes)
{
    if (numBytes > kMaxFreeListSize)
        return m_large->getAllocatedSize(p, numBytes);
    if (numBytes == 0)
        return 0;
    const FreeList* list = freeListFor(numBytes);
    return list ? list->getElementSize() : m_large->getAllocatedSize(p, numBytes);
}

// @func 0x007F1B54 hkFreeListAllocator::resetPeakMemoryStatistics
void FreeListAllocator::resetPeakMemoryStatistics()
{
    MemoryStatistics stats;
    getMemoryStatistics(stats);
    m_peakInUse = std::uint32_t(stats.inUse);
}

// Repeats until a pass finds no more empty blocks, then lets the large heap give its empty
// segments back.
// @func 0x007F3058 hkFreeListAllocator::garbageCollect
// @func 0x007F3050 hkFreeListAllocator::garbageCollect (ExtendedInterface thunk)
void FreeListAllocator::garbageCollect()
{
    std::lock_guard<plat::Mutex> lock(m_lock);
    bool foundGarbage;
    bool hadEmptyBlocks;
    do {
        foundGarbage = false;
        hadEmptyBlocks = false;
        for (int i = 0; i < m_numFreeLists; ++i) {
            FreeList& list = *m_freeLists[i];
            const int freeBefore = list.getNumFreeElements();
            if (list.findGarbage() > 0)
                foundGarbage = true;
            if (list.hasFreeBlocks())
                hadEmptyBlocks = true;
            list.freeAllFreeBlocks();
            accountFreeElementsChange(list, freeBefore);
        }
    } while (hadEmptyBlocks && foundGarbage);
    if (m_largeExtended)
        m_largeExtended->garbageCollect();
}

// Visits the free lists round-robin, about numBlocks blocks per call.
// @func 0x007F2E10 hkFreeListAllocator::incrementalGarbageCollect
// @func 0x007F2E08 hkFreeListAllocator::incrementalGarbageCollect (ExtendedInterface thunk)
void FreeListAllocator::incrementalGarbageCollect(int numBlocks)
{
    std::lock_guard<plat::Mutex> lock(m_lock);
    if (numBlocks <= 0)
        numBlocks = 1;
    const int start = m_incrementalIndex;
    int budget = numBlocks;
    do {
        FreeList& list = *m_freeLists[m_incrementalIndex];
        const int freeBefore = list.getNumFreeElements();
        const FreeList::IncrementalResult r = list.incrementalFindGarbage(budget);
        if (r.finished && ++m_incrementalIndex >= m_numFreeLists)
            m_incrementalIndex = 0;
        list.freeAllFreeBlocks();
        accountFreeElementsChange(list, freeBefore);
        budget -= r.blocksProcessed;
    } while (budget > 0 && m_incrementalIndex != start);
    if (m_largeExtended)
        m_largeExtended->incrementalGarbageCollect(numBlocks);
}

// @func 0x007F1BCC hkFreeListAllocator::setMemorySoftLimit
// @func 0x007F1BC4 hkFreeListAllocator::setMemorySoftLimit (ExtendedInterface thunk)
Result FreeListAllocator::setMemorySoftLimit(std::uint32_t maxMemory)
{
    std::lock_guard<plat::Mutex> lock(m_lock);
    m_softLimit = maxMemory;
    return kSuccess;
}

// @func 0x007F17E8 hkFreeListAllocator::canAllocTotal
// @func 0x007F17DC hkFreeListAllocator::canAllocTotal (ExtendedInterface thunk)
bool FreeListAllocator::canAllocTotal(int numBytes)
{
    if (!m_largeExtended)
        return true;
    const std::uint32_t used = m_largeExtended->getApproxTotalAllocated() - m_totalBytesInFreeLists;
    m_peakInUse = std::max(m_peakInUse, used);
    return used < m_softLimit - std::uint32_t(numBytes);
}

// @func 0x007F18C0 hkFreeListAllocator::getApproxTotalAllocated
// @func 0x007F18B8 hkFreeListAllocator::getApproxTotalAllocated (ExtendedInterface thunk)
std::uint32_t FreeListAllocator::getApproxTotalAllocated() const
{
    return m_largeExtended ? m_largeExtended->getApproxTotalAllocated() - m_totalBytesInFreeLists : 0;
}

// @func 0x007F1984 hkFreeListAllocator::walkMemory filter callback
void FreeListBlockFilter::filter(void* start, std::uint32_t size, bool allocated, int pool, void* self)
{
    auto& ctx = *static_cast<FreeListBlockFilter*>(self);
    if (allocated && std::binary_search(ctx.sortedBlocks, ctx.sortedBlocks + ctx.numBlocks,
                                        static_cast<const void*>(start),
                                        [](const void* a, const void* b) { return addr(a) < addr(b); }))
        return;
    ctx.callback(start, size, allocated, pool, ctx.param);
}

// The large heap is walked first (minus the chunks that are free-list blocks), then every
// free list reports its elements with its own pool number.
// @func 0x007F4020 hkFreeListAllocator::walkMemory
// @func 0x007F4018 hkFreeListAllocator::walkMemory (ExtendedInterface thunk)
Result FreeListAllocator::walkMemory(MemoryWalkCallback callback, void* param)
{
    if (!m_largeExtended)
        return kFailure;
    std::lock_guard<plat::Mutex> lock(m_lock);

    std::vector<void*> blocks;
    auto collect = [&](const FreeList& list) {
        for (const FreeList::Block* b = list.activeBlocks(); b; b = b->next)
            blocks.push_back(b->memory);
        for (const FreeList::Block* b = list.emptyBlocks(); b; b = b->next)
            blocks.push_back(b->memory);
    };
    for (int i = 0; i < m_numFreeLists; ++i)
        collect(*m_freeLists[i]);
    collect(m_headerAllocator.freeList());
    if (blocks.size() > 1)
        quickSortAddresses(blocks.data(), 0, int(blocks.size()) - 1);

    FreeListBlockFilter filter{blocks.data(), int(blocks.size()), callback, param};
    const Result result = m_largeExtended->walkMemory(&FreeListBlockFilter::filter, &filter);
    if (result == kSuccess) {
        for (int i = 0; i < m_numFreeLists; ++i)
            m_freeLists[i]->walkMemory(callback, i + 1, param);
        m_headerAllocator.freeList().walkMemory(callback, m_numFreeLists + 1, param);
    }
    return result;
}

// @func 0x007F3C30 hkFreeListAllocator::isOk
bool FreeListAllocator::isOk()
{
    std::lock_guard<plat::Mutex> lock(m_lock);
    for (int i = 0; i < m_numFreeLists; ++i)
        if (!m_freeLists[i]->isOk())
            return false;
    return true;
}

} // namespace hk

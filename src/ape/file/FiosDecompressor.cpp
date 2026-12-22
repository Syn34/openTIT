// openTIT - FIOS block decompressors. See FiosDecompressor.h.
#include "ape/file/FiosDecompressor.h"

#include "ape/file/Inflate.h"
#include "crt/libc/Libc.h"

#include <cstdio>
#include <cstring>
#include <vector>

namespace ape::fios {

// @func 0x007A5EBC Decompressor::~Decompressor
// @func 0x007A5ECC Decompressor::~Decompressor (copy)
// @func 0x007A5EDC Decompressor::~Decompressor (deleting)
// @func 0x007A5F84 Decompressor::~Decompressor (deleting, copy)
Decompressor::~Decompressor() = default;

// @func 0x007A5F20 Decompressor::Allocate
void* Decompressor::Allocate(uint32_t alignLog2, size_t size)
{
    return crt::MemAlign(size_t(1) << (alignLog2 & 31), size);
}

// @func 0x007A5F54 Decompressor::Release
void Decompressor::Release(void* block)
{
    crt::Free(block);
}

// @func 0x007A5F7C Decompressor::IsAsynchronous
bool Decompressor::IsAsynchronous() const
{
    return false;
}

void TasksetDecompressor::Stop()
{
    m_running = false;
}

// @func 0x007A60A0 TasksetDecompressor::~TasksetDecompressor
// @func 0x007A6138 TasksetDecompressor::~TasksetDecompressor (deleting)
// @func 0x007A5FC8 SpursDecompressor::~SpursDecompressor (base part)
// @func 0x007A5FD8 SpursDecompressor::~SpursDecompressor (deleting)
TasksetDecompressor::~TasksetDecompressor()
{
    // The console detached its event flag and shut the taskset down here.
    Stop();
}

TasksetDecompressor::Slot* TasksetDecompressor::ClaimSlot()
{
    uint32_t used = m_usedSlots.load();
    for (;;) {
        if (used == 0xFFFF)
            return nullptr;
        int index = 0;
        while (used & (1u << index))
            ++index;
        if (m_usedSlots.compare_exchange_weak(used, used | (1u << index)))
            return &m_slots[index];
    }
}

void TasksetDecompressor::ReleaseSlot(Slot* slot)
{
    const uint32_t bit = 1u << uint32_t(slot - m_slots);
    slot->request = DecompressRequest{};
    slot->result = 0;
    m_usedSlots.fetch_and(~bit);
}

// @func 0x007A61F4 TasksetDecompressor::Begin
TasksetDecompressor::Slot* TasksetDecompressor::Begin(const DecompressRequest& request)
{
    if (!m_running)
        return nullptr;
    // The console spun until a slot was free; on PC slots are released by
    // Wait on the same thread, so running out means a caller leak.
    Slot* slot = ClaimSlot();
    if (!slot)
        return nullptr;
    slot->request = request;
    slot->pending = 1;
    if (request.partialOut && !request.dst) {
        // Inflate straight into the caller's buffer, skipping the lead-in.
        slot->result = AddElement(request.src, request.srcSize, request.partialOut, request.length,
                                  request.skip);
    } else {
        slot->result = AddElement(request.src, request.srcSize, request.dst, request.dstSize, 0);
    }
    slot->pending = 0;
    return slot;
}

// @func 0x007A6484 TasksetDecompressor::IsDone
bool TasksetDecompressor::IsDone(const Slot* slot) const
{
    return slot->pending.load() == 0;
}

// @func 0x007A6498 TasksetDecompressor::Wait
int32_t TasksetDecompressor::Wait(Slot* slot)
{
    if (!slot)
        return -1;
    while (!IsDone(slot)) {
        // Requests complete inside Begin on PC; nothing to wait for.
    }
    const DecompressRequest& r = slot->request;
    uint32_t delivered = r.partialOut ? r.length : slot->result;
    if (r.partialOut && r.dst) {
        // Whole block went to scratch: copy out the wanted range.
        const uint32_t available = slot->result > r.skip ? slot->result - r.skip : 0;
        if (delivered > available)
            delivered = available;
        std::memcpy(r.partialOut, r.dst + r.skip, delivered);
    } else if (r.partialOut && delivered > slot->result) {
        delivered = slot->result;
    }
    ReleaseSlot(slot);
    return int32_t(delivered);
}

// @func 0x007A601C TasksetDecompressor::Decompress
int32_t TasksetDecompressor::Decompress(const DecompressRequest& request)
{
    return Wait(Begin(request));
}

uint32_t TasksetDecompressor::AddElement(const uint8_t*, uint32_t, uint8_t*, uint32_t, uint32_t)
{
    return 0;
}

// @func 0x007A5350 EdgeZlibDecompressor::EdgeZlibDecompressor
EdgeZlibDecompressor::EdgeZlibDecompressor()
{
    Start();
}

// @func 0x007A6638 EdgeZlibDecompressor::~EdgeZlibDecompressor
// @func 0x007A66EC EdgeZlibDecompressor::~EdgeZlibDecompressor (deleting)
EdgeZlibDecompressor::~EdgeZlibDecompressor()
{
    Shutdown();
}

// @func 0x007A6804 EdgeZlibDecompressor::CreateTaskset
// @func 0x007A6840 EdgeZlibDecompressor::CreateQueue
bool EdgeZlibDecompressor::Start()
{
    m_running = true;
    return true;
}

void EdgeZlibDecompressor::Shutdown()
{
    Stop();
}

// @func 0x007A67DC EdgeZlibDecompressor::QueueSize
uint32_t EdgeZlibDecompressor::QueueSize(uint32_t elements)
{
    return edgezlib::InflateQueueSize(elements);
}

// @func 0x007A67B8 EdgeZlibDecompressor::TasksetContextSize
uint32_t EdgeZlibDecompressor::TasksetContextSize()
{
    return edgezlib::InflateTaskContextSaveSize();
}

// @func 0x007A6878 EdgeZlibDecompressor::AddElement
uint32_t EdgeZlibDecompressor::AddElement(const uint8_t* src, uint32_t srcSize, uint8_t* out, uint32_t outSize,
                                          uint32_t skip)
{
    if (!src || srcSize < 2 || !out)
        return 0;
    // Edge zlib takes raw deflate: step over the 2-byte zlib header.
    if (skip == 0) {
        const size_t n = file::Inflater::InflateBuffer(src + 2, srcSize - 2, out, outSize, false);
        return n == SIZE_MAX ? 0 : uint32_t(n);
    }
    std::vector<uint8_t> whole(size_t(skip) + outSize);
    const size_t n = file::Inflater::InflateBuffer(src + 2, srcSize - 2, whole.data(), whole.size(), false);
    if (n == SIZE_MAX || n <= skip)
        return 0;
    const uint32_t produced = uint32_t(n - skip);
    std::memcpy(out, whole.data() + skip, produced);
    return produced;
}

namespace edgezlib {

// @func 0x0060D9C4 edgeZlibGetInflateQueueSize
uint32_t InflateQueueSize(uint32_t maxEntries)
{
    return (128 + maxEntries * 32) & ~31u;
}

// @func 0x0060D978 edgeZlibGetInflateTaskContextSaveSize
// @func 0x0060D980 edgeZlibGetInflateTaskContextSaveSize (copy)
uint32_t InflateTaskContextSaveSize()
{
    return 1024 + 2048;
}

// @func 0x0060DC8C edgeZlibCreateInflateQueue
bool InflateQueue::Create(void* buffer, uint32_t bufferSize, uint32_t maxEntries)
{
    if (maxEntries == 0 || !buffer || bufferSize != InflateQueueSize(maxEntries))
        return false;
    std::memset(buffer, 0, bufferSize);
    m_maxEntries = maxEntries;
    return true;
}

// @func 0x0060D988 edgeZlibShutdownInflateQueue
void InflateQueue::Shutdown()
{
    m_maxEntries = 0;
}

// edgeZlibCreateInflateTask (0x0060DDF0) is not needed on the PC, see docs/not_needed_on_pc.tsv.
uint32_t InflateQueue::CreateTask()
{
    return 0;
}

// @func 0x0060DA10 edgeZlibAddInflateQueueElement
bool InflateQueue::AddElement(const uint8_t* src, uint32_t compressedSize, uint8_t* partialOut, uint16_t skipBegin,
                              uint32_t partialSize, uint16_t skipEnd, std::atomic<int32_t>* workCounter)
{
    const uint32_t expected = uint32_t(skipBegin) + partialSize + skipEnd;
    if (!src || !partialOut || (workCounter && workCounter->load() <= 0))
        return false;
    if (compressedSize > expected)
        std::printf("Warning: Compressed data at address %p is *bigger* than master data (%u > %u).  Pointless?\n",
                    static_cast<const void*>(src), compressedSize, expected);

    bool ok = true;
    if (skipBegin == 0 && skipEnd == 0) {
        ok = file::Inflater::InflateBuffer(src, compressedSize, partialOut, partialSize, false) == partialSize;
    } else {
        std::vector<uint8_t> whole(expected);
        ok = file::Inflater::InflateBuffer(src, compressedSize, whole.data(), whole.size(), false) == expected;
        if (ok)
            std::memcpy(partialOut, whole.data() + skipBegin, partialSize);
    }
    if (workCounter)
        workCounter->fetch_sub(1);
    return ok;
}

} // namespace edgezlib

namespace {
EdgeZlibDecompressor* s_archiveDecompressor = nullptr;
} // namespace

EdgeZlibDecompressor* ArchiveDecompressor()
{
    return s_archiveDecompressor;
}

void CreateArchiveDecompressor()
{
    if (!s_archiveDecompressor)
        s_archiveDecompressor = new EdgeZlibDecompressor();
}

void DestroyArchiveDecompressor()
{
    delete s_archiveDecompressor;
    s_archiveDecompressor = nullptr;
}

} // namespace ape::fios

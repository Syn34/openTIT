// openTIT - FIOS block decompressors (the console's edgeDecompressorTaskset).
//
// FIOS' archive layer hands compressed blocks to a decompressor object. The
// console version ran Edge zlib inflate jobs on an SPURS taskset: up to 16
// requests in flight, each in a slot that the SPU job marked complete. On PC
// the same interface inflates on the calling thread with ape::file::Inflater,
// so a request is complete as soon as Begin returns; the slot bookkeeping is
// kept so callers can still poll and wait the same way.
#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>

namespace ape::fios {

// One block to decompress. 'src' is a zlib stream (2-byte header first).
// With 'partialOut' set only bytes [skip, skip + length) of the inflated block
// are wanted and land in partialOut; 'dst' (dstSize bytes) is then optional
// scratch space for the whole block.
struct DecompressRequest {
    const uint8_t* src = nullptr;
    uint32_t srcSize = 0;
    uint8_t* dst = nullptr;
    uint32_t dstSize = 0;
    uint8_t* partialOut = nullptr;
    uint32_t skip = 0;
    uint32_t length = 0;
};

// Base interface (vtable 0x00B24500): memory hooks plus the request API.
class Decompressor {
public:
    virtual ~Decompressor();
    // Memory for decompressor buffers, aligned to 1 << alignLog2 bytes.
    virtual void* Allocate(uint32_t alignLog2, size_t size);
    virtual void Release(void* block);
    // Whether requests complete asynchronously (none do on PC).
    virtual bool IsAsynchronous() const;
};

// A decompressor with a fixed set of in-flight request slots
// (vtables 0x00B2451C / 0x00B24558).
class TasksetDecompressor : public Decompressor {
public:
    struct Slot {
        DecompressRequest request;
        uint32_t result = 0;            // bytes produced
        std::atomic<uint32_t> pending{0};
    };
    static constexpr int kSlotCount = 16;

    TasksetDecompressor() = default;
    ~TasksetDecompressor() override;

    // Starts a request; returns its slot, or nullptr when the decompressor is
    // not running.
    virtual Slot* Begin(const DecompressRequest& request);
    // True once the slot's request has finished.
    virtual bool IsDone(const Slot* slot) const;
    // Waits for the request, finishes partial copies and frees the slot.
    // Returns the number of bytes delivered, -1 for a null slot.
    virtual int32_t Wait(Slot* slot);
    // Begin followed by Wait.
    int32_t Decompress(const DecompressRequest& request);

protected:
    // Queues one inflate element: decompresses 'src' (raw deflate after the
    // zlib header) into 'out' (outSize bytes) after discarding 'skip' bytes.
    virtual uint32_t AddElement(const uint8_t* src, uint32_t srcSize, uint8_t* out, uint32_t outSize,
                                uint32_t skip);
    void Stop();

    bool m_running = false;

private:
    Slot* ClaimSlot();
    void ReleaseSlot(Slot* slot);

    std::atomic<uint32_t> m_usedSlots{0};
    Slot m_slots[kSlotCount];
};

// The Edge zlib decompressor (vtable 0x00B245A4).
class EdgeZlibDecompressor : public TasksetDecompressor {
public:
    // Sets the decompressor up and starts it (the console created the inflate
    // taskset on the given SPURS instance, or its own when none was given).
    EdgeZlibDecompressor();
    ~EdgeZlibDecompressor() override;
    // Brings up the inflate taskset and queue (cellSpurs on the console).
    bool Start();
    void Shutdown();

    // Bytes of queue storage needed for 'elements' queued inflates.
    static uint32_t QueueSize(uint32_t elements);
    static uint32_t TasksetContextSize();

protected:
    uint32_t AddElement(const uint8_t* src, uint32_t srcSize, uint8_t* out, uint32_t outSize,
                        uint32_t skip) override;
};

// Edge zlib's inflate queue (edgezlib_inflate_queue.cpp). On the console a
// SPURS task pulls elements off a lock-free queue and inflates them on an SPU;
// here AddElement inflates on the calling thread, so an element is finished
// when the call returns and its work counter has already been decremented.
namespace edgezlib {

// Bytes of queue storage for `maxEntries` elements (128 + 32 per entry).
uint32_t InflateQueueSize(uint32_t maxEntries);
// Context save area an inflate task needs (1 KiB + 2 KiB).
uint32_t InflateTaskContextSaveSize();

class InflateQueue {
public:
    // `buffer` must be InflateQueueSize(maxEntries) bytes (the PC queue keeps
    // no state in it).
    bool Create(void* buffer, uint32_t bufferSize, uint32_t maxEntries);
    void Shutdown();
    // Inflates `compressedSize` bytes at `src` (raw deflate); of the
    // inflated data the first `skipBegin` and last `skipEnd` bytes are
    // dropped and the `partialSize` bytes in between written to
    // `partialOut`. `workCounter`, when given, is decremented when done.
    // Returns false for invalid parameters or corrupt data.
    bool AddElement(const uint8_t* src, uint32_t compressedSize, uint8_t* partialOut, uint16_t skipBegin,
                    uint32_t partialSize, uint16_t skipEnd, std::atomic<int32_t>* workCounter);
    // Inflate tasks started for the queue (the console's
    // edgeZlibCreateInflateTask; there are none on PC).
    uint32_t CreateTask();

    bool IsCreated() const { return m_maxEntries != 0; }

private:
    uint32_t m_maxEntries = 0;
};

} // namespace edgezlib

// The decompressor the archive (PSARC) layer inflates its blocks with; created by
// the file system set-up (FileSchedulerInit), null before that.
EdgeZlibDecompressor* ArchiveDecompressor();
void CreateArchiveDecompressor();
void DestroyArchiveDecompressor();

} // namespace ape::fios

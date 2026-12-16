// hkpWorldOperationQueue: the operations (and island merges / body operations) a world
// defers while it is locked for a critical section, replayed when it unlocks.
#pragma once
#include <cstdint>

#include "middleware/havok/hkArray.h"

namespace hk {

class WorldOperationQueue {
public:
    // hkWorldOperation::BiggestOperation: the largest operation record (opaque here).
    struct PendingOperation {
        std::uint8_t bytes[0x20];
    };
    // hkpBodyOperationEntry (opaque here).
    struct BodyOperationEntry {
        std::uint8_t bytes[0x10];
    };

    // An empty queue for `world`.
    explicit WorldOperationQueue(void* world);
    // Frees the three queues' storage.
    ~WorldOperationQueue();
    WorldOperationQueue(const WorldOperationQueue&) = delete;
    WorldOperationQueue& operator=(const WorldOperationQueue&) = delete;

private:
    Array<PendingOperation> m_pending;                 // +0x00
    void* m_world;                                     // +0x0C
    Array<PendingOperation> m_islandMerges;            // +0x10
    Array<BodyOperationEntry> m_pendingBodyOperations; // +0x1C
};

} // namespace hk

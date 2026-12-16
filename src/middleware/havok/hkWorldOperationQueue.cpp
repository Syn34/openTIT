// hkpWorldOperationQueue; see hkWorldOperationQueue.h.
#include "middleware/havok/hkWorldOperationQueue.h"

namespace hk {

// @func 0x00967978 hkpWorldOperationQueue::hkpWorldOperationQueue
WorldOperationQueue::WorldOperationQueue(void* world) : m_world(world) {}

// @func 0x009680D8 hkpWorldOperationQueue::~hkpWorldOperationQueue
WorldOperationQueue::~WorldOperationQueue()
{
    m_pendingBodyOperations.clearAndDeallocate();
    m_islandMerges.clearAndDeallocate();
    m_pending.clearAndDeallocate();
}

} // namespace hk

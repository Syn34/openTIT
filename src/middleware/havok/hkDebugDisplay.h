// hkDebugDisplay: the process-wide fan-out point for debug drawing. Display handlers
// register with it; drawing calls go to every handler under its lock.
#pragma once
#include <mutex>
#include <vector>

#include "middleware/havok/hkReferencedObject.h"

namespace hk {

class DebugDisplayHandler;

class DebugDisplay : public ReferencedObject {
public:
    // The singleton factory: an empty handler list and its own lock.
    static DebugDisplay* create();

    DebugDisplay() = default;
    ~DebugDisplay() override;
    // Deleting destructor: tear down and return the object's bytes to the heap.
    static void destroyAndFree(DebugDisplay* display);

    std::vector<DebugDisplayHandler*> m_debugDisplayHandlers;   // +0x08
    std::mutex m_arrayLock;                                     // +0x14 (an hkCriticalSection)
};

} // namespace hk

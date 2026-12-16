// hkBaseSystem: start-up and shut-down of Havok's process-wide services. init installs
// the calling thread's memory router, the file system and the error reporter (the
// report function the game passes in receives every message); quit releases them in
// reverse order. Both are no-ops when the system is already in the requested state.
#pragma once
#include "middleware/havok/hkDefaultError.h"
#include "middleware/havok/hkMemorySystem.h"

namespace hk {

class NativeFileSystem;

namespace BaseSystem {

Result init(MemoryRouter* router, DefaultError::ReportFunction report, void* context);
Result quit();
bool isInitialized();

// The services init installed (null outside init / quit).
DefaultError* error();
NativeFileSystem* fileSystem();

} // namespace BaseSystem
} // namespace hk

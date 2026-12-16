// hkBaseSystem start-up / shut-down (see hkBaseSystem.h).
#include "middleware/havok/hkBaseSystem.h"

#include "middleware/havok/hkMemory.h"
#include "middleware/havok/hkNativeFileSystem.h"

namespace hk::BaseSystem {
namespace {
bool s_initialized = false;                // 0x011E2884
DefaultError* s_error = nullptr;           // hkError singleton, 0x011E289C
NativeFileSystem* s_fileSystem = nullptr;  // hkFileSystem singleton, 0x011E28B0
} // namespace

// NOTE: the console also walks the hkSingletonInitNode list here, creating every
// singleton with a factory (retrying those whose factory needs another singleton
// first), and then lets the built-in type registry finish its set-up. The port's
// registries are constant tables (hkStaticInit.h), so only the services that take
// run-time state are created.
// @func 0x007DD950 hkBaseSystem::init
Result init(MemoryRouter* router, DefaultError::ReportFunction report, void* context)
{
    if (s_initialized)
        return kSuccess;
    MemoryRouter::replaceInstance(router);

    delete s_fileSystem;
    s_fileSystem = new NativeFileSystem();

    if (s_error)
        s_error->removeReferenceLockUnchecked();
    s_error = new DefaultError(report, context);

    s_initialized = true;
    return kSuccess;
}

// Singletons go in the reverse order of their creation; the thread's memory router
// is uninstalled last.
// @func 0x007DD660 hkBaseSystem::quit
Result quit()
{
    if (!s_initialized)
        return kSuccess;
    ReferencedObject::setLockMode(ReferencedObject::LockMode::None);

    if (s_error)
        s_error->removeReferenceLockUnchecked();
    s_error = nullptr;
    delete s_fileSystem;
    s_fileSystem = nullptr;

    if (MemoryRouter::getInstancePtr())
        MemoryRouter::replaceInstance(nullptr);
    s_initialized = false;
    return kSuccess;
}

// @func 0x007DD478 hkBaseSystem::isInitialized
bool isInitialized() { return s_initialized; }

DefaultError* error() { return s_error; }
NativeFileSystem* fileSystem() { return s_fileSystem; }

} // namespace hk::BaseSystem

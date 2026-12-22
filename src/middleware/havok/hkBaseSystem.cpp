// hkBaseSystem start-up / shut-down (see hkBaseSystem.h).
#include "middleware/havok/hkBaseSystem.h"

#include "middleware/havok/hkMemory.h"
#include "middleware/havok/hkMonitorStream.h"
#include "middleware/havok/hkNativeFileSystem.h"
#include "middleware/havok/hkOstream.h"

#include <cstdlib>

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

    replaceError(new DefaultError(report, context));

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

    replaceError(nullptr);
    if (MemoryRouter::getInstancePtr())
        MonitorStream::quit();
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

void replaceError(DefaultError* reporter)
{
    if (s_error)
        s_error->removeReferenceLockUnchecked();
    s_error = reporter;
}

NativeFileSystem* fileSystem() { return s_fileSystem; }

// @func 0x007DE53C hkError::reportFatalError
void reportFatalError(const char* text)
{
    constexpr int kFatalErrorId = 0x2636FE25;
    char buffer[480];
    Ostream(buffer, int(sizeof buffer)) << text;
    if (s_error && s_error->message(DefaultError::Message::Error, kFatalErrorId, buffer, "System/Error/hkError.cpp", 40))
        std::abort();
}

} // namespace hk::BaseSystem

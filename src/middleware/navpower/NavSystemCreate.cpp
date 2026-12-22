// Creation of the NavPower system object and its SPURS hook-up.
#include <cstdio>
#include <mutex>
#include <new>

#include "middleware/navpower/NavAsync.h"
#include "middleware/navpower/NavDebugDraw.h"
#include "middleware/navpower/NavLocked.h"
#include "middleware/navpower/NavMemory.h"
#include "middleware/navpower/NavReplay.h"
#include "middleware/navpower/NavResources.h"
#include "middleware/navpower/NavSpaces.h"
#include "middleware/navpower/NavRound13.h"
#include "middleware/navpower/NavRound22.h"
#include "middleware/navpower/NavRound23.h"
#include "middleware/navpower/NavRound8.h"
#include "middleware/navpower/NavSmall.h"
#include "middleware/navpower/NavSmall2.h"
#include "middleware/navpower/NavSmall3.h"
#include "middleware/navpower/NavSpace.h"

namespace navpower {

namespace {
// Prints through the debug output (system +0x14, vtable 0x00F2C470).
struct DebugPrintSink final : small3::TextSink {
    // @func 0x00A76C04 DebugPrintSink::~DebugPrintSink
    // @func 0x00A76D00 DebugPrintSink::~DebugPrintSink  (deleting destructor)
    ~DebugPrintSink() override = default;
    // @func 0x00A76C60 DebugPrintSink::Write
    void Write(const char* text, int) override { r22::DebugPrintf("%s", text); }
};
// Prints to the console (system +0x18, vtable 0x00F2C410).
struct ConsoleSink final : small3::TextSink {
    // @func 0x00A76CF4 ConsoleSink::~ConsoleSink
    // @func 0x00A76CB8 ConsoleSink::~ConsoleSink  (deleting destructor)
    ~ConsoleSink() override = default;
    // @func 0x0067B644 ConsoleSink::Write
    void Write(const char* text, int) override { std::printf("%s", text); }
};
// @func 0x0067B4D8 NewDebugPrintSink
DebugPrintSink* NewDebugPrintSink() {
    return new (r8::Memory().Allocate(sizeof(DebugPrintSink), small2::g_defaultTag)) DebugPrintSink();
}
// @func 0x0067B490 NewConsoleSink
ConsoleSink* NewConsoleSink() {
    return new (r8::Memory().Allocate(sizeof(ConsoleSink), small2::g_defaultTag)) ConsoleSink();
}

// The system object. Subsystems other code reaches directly (component set, recorder, replay
// player, debug drawing, tracked probes, ...) are installed in their own globals.
struct SystemStorage {
    SystemStorage();
    ~SystemStorage();
    // Installs the client's unit and up axis, derives the up (and, unless z is up, forward)
    // vector and lets the components follow.
    void SetContext(const r23::AxisContext& context);

    small::NavSystem system;
    std::recursive_mutex mutex_3C;
    small2::Context context_4{2.0f, 2};
    r23::AxisVectors vectors_28{};
    r13::WarningLog* warnings_10 = nullptr;
    small3::TextSink* debugPrint_14 = nullptr;
    small3::TextSink* console_18 = nullptr;
    r22::FrameProfiler* profiler_30 = nullptr;
    r8::TaskObjectF2C4B8* tasks_44 = nullptr;
};
SystemStorage* g_systemStorage = nullptr;

// @func 0x0066B948 SystemStorage::SystemStorage
SystemStorage::SystemStorage() {
    small::g_navSystem = &system;
    small2::SetCurrentContext(&context_4);
    small3::SetSystemLock(&mutex_3C);
    api::InitSystemComponents();
    warnings_10 = r13::NewWarningLog();
    debugPrint_14 = NewDebugPrintSink();
    console_18 = NewConsoleSink();
    profiler_30 = new (r8::Memory().Allocate(sizeof(r22::FrameProfiler), r8::g_rangeCategory)) r22::FrameProfiler();
    debugdraw::g_debugDraw = debugdraw::CreateDebugDraw();
    r23::g_trackedItems.Init();
    api::System().asyncSim_40 = api::CreateAsyncSimulator();
    tasks_44 = r8::NewTaskObject();
    replay::SetRecorder(replay::NewRecorder());
    r23::g_shutdownCallbacks = r23::CreateReplayPlayer();
    spaces::System()->table_50 = spaces::CreateSystemReplayModule(r23::g_shutdownCallbacks);
    auto* resources = static_cast<ResourceManager*>(r8::Memory().Allocate(sizeof(ResourceManager), small2::g_defaultTag));
    resources->Init();
    spaces::System()->resources_54 = resources;
    r22::g_printStats = false;  // NOTE: the first of four debug flags (system +0x58)
}

// @func 0x0066B6C4 SystemStorage::~SystemStorage
SystemStorage::~SystemStorage() {
    if (ResourceManager*& resources = spaces::System()->resources_54) {
        resources->Release();
        r8::Memory().Free(resources);
        resources = nullptr;
    }
    spaces::DestroySpaceTable(spaces::System()->table_50);
    spaces::System()->table_50 = nullptr;
    r23::DestroyShutdownCallbacks(r23::g_shutdownCallbacks);
    r23::g_shutdownCallbacks = nullptr;
    replay::DestroyRecorder(replay::GetRecorder());
    replay::SetRecorder(nullptr);
    if (tasks_44) r8::DeleteTaskObject(tasks_44);
    delete api::System().asyncSim_40;
    api::System().asyncSim_40 = nullptr;
    r23::g_trackedItems.Release();
    debugdraw::DestroyDebugDraw(debugdraw::g_debugDraw);
    debugdraw::g_debugDraw = nullptr;
    delete profiler_30;
    if (SpaceRegistry*& registry = spaces::System()->state_2C) {
        registry->~SpaceRegistry();
        r8::Memory().Free(registry);
        registry = nullptr;
    }
    small3::DestroySink(console_18);
    small3::DestroySink(debugPrint_14);
    small3::DestroySink(warnings_10);
    if (api::SystemParts*& components = api::System().parts_8) {
        components->DestroyAll();
        r8::Memory().Free(components);
        components = nullptr;
        r23::g_systemComponents = nullptr;
    }
    small3::SetSystemLock(nullptr);
    small2::SetCurrentContext(nullptr);
}

// @func 0x0066B5EC SystemStorage::SetContext
void SystemStorage::SetContext(const r23::AxisContext& context) {
    context_4 = {context.value_0, context.axisIndex_4};
    vectors_28.up_0 = r13::AxisDirection(context.axisIndex_4);
    if (context.axisIndex_4 != 2) {
        const small3::Mat44 frame = r23::AxisFrame(small2::GetCurrentContextWord());
        vectors_28.forward_C = {frame.m[0][0], frame.m[0][1], frame.m[0][2]};
    }
    r22::g_systemReferenceVector = vectors_28.up_0;
    api::System().parts_8->Update();
}

}  // namespace

// @func 0x0067B670 CreateSystem
// The memory manager works on `allocator` when given, otherwise on a heap in the arena (or of
// its own memory without one). Errors go to the warning log from here on.
small::NavSystem* CreateSystem(void* arena, uint32_t arenaSize, const r23::AxisContext& context,
                               mem::UserAllocator* allocator) {
    if (allocator)
        r8::Memory().Init(nullptr, allocator, false);
    else
        r8::Memory().Init(mem::OpenHeap(arena, arenaSize), nullptr, context.flag_8 != 0);

    void* memory = r8::Memory().Allocate(sizeof(SystemStorage), small2::g_defaultTag);
    g_systemStorage = new (memory) SystemStorage();
    g_systemStorage->SetContext(context);
    async::SetErrorSink(g_systemStorage->warnings_10);
    return small::g_navSystem;
}

// @func 0x0067BCD4 DestroySystem
void DestroySystem() {
    // The warning log goes away with the system: errors of the shutdown itself (leaks) are
    // printed directly.
    async::SetErrorSink(nullptr);
    SystemStorage* system = g_systemStorage;
    system->~SystemStorage();
    r8::Memory().Free(system);
    g_systemStorage = nullptr;
    small::g_navSystem = nullptr;
    mem::Heap* heap = r8::Memory().heap_10;
    r8::Memory().Shutdown();
    r8::Memory().heap_10 = nullptr;
    if (heap) mem::CloseHeap(heap);
}

namespace api {
// @func 0x0067D190 SetSpursData
// Hands NavPower the SPURS instance to run its jobs on (null detaches it). The PC port has
// no SPU job modules (System().spu_44 stays null): the jobs run on the calling thread, so
// only the call is logged.
void SetSpursData(const replay::SpursData* data) {
    NavLock lock;
    replay::LogSetSpursData(data);
}
}  // namespace api

}  // namespace navpower

// Creation of the NavPower system object and its SPURS hook-up.
#include <new>

#include "middleware/navpower/NavLocked.h"
#include "middleware/navpower/NavMemory.h"
#include "middleware/navpower/NavReplay.h"
#include "middleware/navpower/NavRound22.h"
#include "middleware/navpower/NavRound23.h"
#include "middleware/navpower/NavRound8.h"
#include "middleware/navpower/NavSmall.h"
#include "middleware/navpower/NavSmall2.h"

namespace navpower {

namespace {
// What the port keeps of the system object: the object itself plus its unit/axis context
// and the reference vectors derived from it (separate heap blocks in the original).
struct SystemStorage {
    small::NavSystem system;
    r23::AxisContext context{};
    small2::Context currentContext{};  // the same context as the helpers read it
    r23::AxisVectors vectors{};
    r23::AxisContextOwner axes{};
};
SystemStorage* g_systemStorage = nullptr;
}  // namespace

// @func 0x0067B670 CreateSystem
// Creates the NavPower system: sets up its memory manager (on `allocator` when given,
// otherwise on the arena; the port's heap is host backed either way), creates the system
// object and its component set, and applies the unit/axis `context`.
small::NavSystem* CreateSystem(void* arena, uint32_t arenaSize, const r23::AxisContext& context,
                               mem::UserAllocator* allocator) {
    (void)arenaSize;
    if (allocator)
        r8::Memory().Init(nullptr, allocator, false);
    else
        r8::Memory().Init(arena, nullptr, context.flag_8 != 0);

    void* memory = r8::Memory().Allocate(sizeof(SystemStorage), small2::g_defaultTag);
    g_systemStorage = new (memory) SystemStorage();
    small::g_navSystem = &g_systemStorage->system;

    SystemStorage& s = *g_systemStorage;
    s.axes.context_4 = &s.context;
    s.axes.components_8 = &api::InitSystemComponents();
    s.axes.vectors_28 = &s.vectors;
    s.currentContext = {context.value_0, context.axisIndex_4};
    small2::SetCurrentContext(&s.currentContext);
    s.axes.SetContext(context);
    r22::g_systemReferenceVector = s.vectors.up_0;
    api::System().asyncSim_40 = api::CreateAsyncSimulator();  // NOTE: done by the system ctor 0x0066B948
    // NOTE: the original also fills a default for system +0xC from +0x10 here; neither
    // object is modelled in the port.
    return small::g_navSystem;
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

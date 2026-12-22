#include "middleware/navpower/NavSpaces.h"

#include "middleware/navpower/NavAsync.h"

#include <algorithm>

#include "middleware/navpower/NavLocked.h"
#include "middleware/navpower/NavMemory.h"
#include "middleware/navpower/NavRefs.h"
#include "middleware/navpower/NavReplay.h"
#include "middleware/navpower/NavRound23.h"
#include "middleware/navpower/NavRound8.h"
#include "middleware/navpower/NavSweepPrune.h"

namespace navpower::spaces {

SpaceSystem* System() {
    // Port: the space registry, space table and resource manager pointers of the system
    // object live in their own singleton instead of at fixed offsets of g_navSystem.
    static SpaceSystem system;
    return &system;
}

namespace {
int32_t IdOf(const SharedRef& ref) {
    const area::Space* space = SpaceOf(ref);
    return space ? static_cast<int32_t>(space->id_8) : 0;
}
}  // namespace

const SharedRef& DefaultSpaceFor(const char* api) {
    SpaceState* state = System()->state_2C;
    if (state->defaultDisabled_20)
        async::ReportError("%s called on the default space after the default space was disabled\n", api);
    return state->current_1C;
}

const area::Space* SpaceOf(const SharedRef& ref) {
    return ref.block ? static_cast<const area::Space*>(ref.block->object_0) : nullptr;
}

// Reference returned for unknown space ids; released at shutdown.
struct NoSpaceSlot {
    SharedRef ref{nullptr};
    ~NoSpaceSlot();
};
// @func 0x0067D790 NoSpaceSlot::~NoSpaceSlot
NoSpaceSlot::~NoSpaceSlot() { ref.Release(); }
static NoSpaceSlot g_noSpace;

// @func 0x0067D7BC FindSpaceRef
const SharedRef& FindSpaceRef(int32_t spaceId) {
    SpaceSystem* sys = System();
    if (spaceId == kDefaultSpaceId) return sys->DefaultIdRef();

    const SharedRef& current = sys->state_2C->current_1C;
    if (IdOf(current) == spaceId) return current;

    const SpaceTable* table = sys->table_50;
    for (int32_t i = 0; i < table->count_C; ++i)
        if (table->entries_8[i].id == spaceId) return table->entries_8[i].ref;

    return g_noSpace.ref;
}

AreaRef g_invalidAreaRef;

void AreaRef::Release() {
    if (!proxy) return;
    // NOTE: callers hold the system lock (or run single threaded) here.
    if (--proxy->holders == 0) {
        if (proxy->target) static_cast<Trackable*>(proxy->target)->proxy = nullptr;
        proxy->target = nullptr;
        r8::Memory().Free(proxy);
    }
    proxy = nullptr;
}

// @func 0x0062B92C AreaRef::Set
void AreaRef::Set(const area::Space* newSpace, Trackable* area) {
    if (!(proxy && proxy->target == area)) {
        Release();
        if (area) {
            if (!area->proxy) {
                auto* p = static_cast<WeakProxy*>(r8::Memory().Allocate(sizeof(WeakProxy), 0));  // NOTE: category is a NavPower global
                p->target = area;
                p->holders = 0;
                area->proxy = p;
            }
            proxy = area->proxy;
            ++proxy->holders;
        }
    }
    space = newSpace;
}

AreaRef g_plannerAreaRef;

// @func 0x0063078C DestroyPlannerAreaRef
void DestroyPlannerAreaRef() { g_plannerAreaRef.Clear(); }

// @func 0x0062D08C AreaRef::Clear
void AreaRef::Clear() {
    if (!small::g_navSystem || !proxy) return;
    api::NavLock lock;
    Release();
    space = nullptr;
}

// @func 0x0062D1B4 AreaRef::InitFrom
void AreaRef::InitFrom(const AreaRef& other) {
    api::NavLock lock;
    proxy = other.proxy;
    if (proxy) ++proxy->holders;
    space = other.space;
}

// @func 0x0062D414 AreaRef::Assign
AreaRef& AreaRef::Assign(const AreaRef& other) {
    api::NavLock lock;
    if (this != &other) {
        if (proxy != other.proxy) {
            Release();
            proxy = other.proxy;
            if (proxy) ++proxy->holders;
        }
        space = other.space;
    }
    return *this;
}

// @func 0x00679C50 DestroySpace
void DestroySpace(WeakProxy* const* spaceHandle) {
    api::NavLock lock;
    WeakProxy* proxy = *spaceHandle;
    auto* space = proxy ? static_cast<SpaceObject*>(proxy->target) : nullptr;
    if (!space) return;
    replay::LogDestroySpace(static_cast<uint32_t>(space->id_8));

    SpaceState* state = System()->state_2C;
    Space** begin = state->spaces_0.data;
    Space** end = std::remove(begin, begin + state->spaces_0.count, space);
    state->spaces_0.count = static_cast<int32_t>(end - begin);
    delete space;
}

// @func 0x006C0D24 DestroyNavigator
void DestroyNavigator(NavigatorObject* navigator) {
    api::NavLock lock;
    replay::LogDestroyNavigator(navigator->replayId_C);
    // NOTE: the navigator module of the space is used as its navigator registry.
    static_cast<sap::SpaceNavigators*>(navigator->space_8->Module(kNavigatorModule))
        ->UnregisterNavigator(static_cast<r23::NavigatorGoal*>(navigator));
    delete navigator;
}

}  // namespace navpower::spaces

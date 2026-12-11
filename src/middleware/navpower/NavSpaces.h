// NavPower space registry: the system keeps the "current" space, a default space and a
// table of (space id -> space reference) pairs. Replay playback names spaces by id and uses
// this lookup to get the live space back.
#pragma once

#include <cstdint>

#include "middleware/navpower/NavArea.h"
#include "middleware/navpower/NavSmall3.h"

namespace navpower::spaces {

using small3::SharedRef;

constexpr int32_t kDefaultSpaceId = -1;

struct SpaceEntry {
    int32_t id;
    SharedRef ref;
};
struct SpaceTable {
    uint32_t pad_0[2];
    SpaceEntry* entries_8;
    int32_t count_C;
};
// Polymorphic views of NavPower's space and navigator objects: both are destroyed through
// their virtual (deleting) destructor.
class SpaceObject {
public:
    virtual ~SpaceObject() = default;
    int32_t id = -1;  // +8 on PS3
};
struct SpaceState {
    SpaceObject** spaces_0;  // every live space
    int32_t spaceCount_4;
    uint8_t pad_8[0x1C - 0x8];
    SharedRef current_1C;  // most recently used space (NOTE: also used as "the default space" by API wrappers)
    uint8_t defaultDisabled_20;  // the default space was disabled
    uint8_t pad_21[3];
    SharedRef default_24;  // space used when id -1 is asked for
};
// NOTE: view of the NavPower system object (0x011AD9B8) as far as the space registry needs it.
struct SpaceSystem {
    uint8_t pad_0[0x2C];
    SpaceState* state_2C;
    uint8_t pad_30[0x50 - 0x30];
    SpaceTable* table_50;
};

// Space object behind a space reference (null for "no space").
const area::Space* SpaceOf(const SharedRef& ref);

// Reference to the space with the given id; a reference to "no space" if unknown.
const SharedRef& FindSpaceRef(int32_t spaceId);

// Space the "...InDefaultSpace" API wrappers use; reports an error naming `api` first when
// the default space was disabled (the call still goes ahead).
const SharedRef& DefaultSpaceFor(const char* api);

// Weak reference to a navigation object. A trackable object keeps a pointer to its
// (shared) proxy in its first word; when the object dies it clears proxy->target, so every
// holder sees it disappear. The proxy is freed when its last holder lets go.
struct WeakProxy {
    void* target;
    int32_t holders;
};
struct Trackable {
    WeakProxy* proxy;
};

// Area reference as stored in mover / navigator state: weak area reference plus its space.
struct AreaRef {
    WeakProxy* proxy = nullptr;
    const area::Space* space = nullptr;

    void Set(const area::Space* newSpace, Trackable* area);
    AreaRef& Assign(const AreaRef& other);  // under the NavPower system lock
    void Clear();  // drops the reference (locked); no-op before the system exists
    void Release();
};
extern AreaRef g_invalidAreaRef;  // 0x011AD1D4
extern AreaRef g_plannerAreaRef;  // NOTE: planner file-scope area reference (0x011AD0E0)
// Static teardown of g_plannerAreaRef (drops its reference under the system lock).
void DestroyPlannerAreaRef();

// Destroys the space a handle refers to (no-op for a dead handle) and drops it from the
// system's space list.
void DestroySpace(WeakProxy* const* spaceHandle);

struct NavigatorRegistryOwner {
    uint8_t pad_0[0xC];
    small3::RegistryB* navigators_C;
};
struct NavigatorSpace {
    uint8_t pad_0[0xBC];
    NavigatorRegistryOwner* owner_BC;
};
class NavigatorObject {
public:
    virtual ~NavigatorObject() = default;
    NavigatorSpace* space_8 = nullptr;
    uint32_t replayId_C = 0;
};
// Unregisters a navigator from its space and destroys it.
void DestroyNavigator(NavigatorObject* navigator);

}  // namespace navpower::spaces

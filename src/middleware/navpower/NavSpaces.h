// NavPower space registry: the system keeps the "current" space, a default space and a
// table of (space id -> space reference) pairs. Replay playback names spaces by id and uses
// this lookup to get the live space back.
#pragma once

#include <cstdint>

#include "middleware/navpower/NavArea.h"
#include "middleware/navpower/NavSmall3.h"

namespace navpower { struct ResourceManager; }
namespace navpower::r23 { struct ShutdownCallbacks; }

namespace navpower::spaces {

using small3::SharedRef;
using small::Vec3;

constexpr int32_t kDefaultSpaceId = -1;

struct SpaceEntry {
    int32_t id;
    SharedRef ref;
};
// A resource image added during replay playback: the copy made of the logged image, the
// address it had when logged and the space it went into.
struct ReplayResource {
    uint8_t* image_0;
    uint32_t loggedImage_4;
    SharedRef space_8;
};
struct ReplayResourceList {
    ReplayResource* data = nullptr;
    int32_t count = 0;
    int32_t capacity = 0;
    uint32_t category = 0;
    // Appends a copy of `entry` (its space reference counted once more).
    void PushBack(const ReplayResource& entry);
};
// Replay camera record (system record 8); handed to SpaceTable::camera_18 when set.
struct ReplayCamera {
    Vec3 position;
    Vec3 direction;
    float farClip;
    float fov;
    uint8_t flags;  // NOTE: last byte of the record, meaning unknown
};
// System replay tables (NavPower system +0x50, vtable 0x00F2C528): the resources and spaces
// that playback created, by their logged identity, so later records can name them.
struct SpaceTable {
    SpaceTable() = default;
    // Drops every space reference and frees both tables.
    virtual ~SpaceTable();
    static void operator delete(void* p);
    ReplayResourceList* resources_4 = nullptr;
    SpaceEntry* entries_8 = nullptr;  // spaces by logged id
    int32_t count_C = 0;
    int32_t capacity_10 = 0;
    uint32_t category_14 = 0;
    // NOTE: optional client hook for camera records; nothing in the port sets it.
    void (*camera_18)(const ReplayCamera& camera) = nullptr;

    // Appends a copy of `entry` (its space reference counted once more).
    void PushSpace(const SpaceEntry& entry);
    void ReserveSpaces(int32_t capacity);
};
void DestroySpaceTable(SpaceTable* table);  // null is ignored
// Creates the system replay tables and registers the system record decoder with `player`.
SpaceTable* CreateSystemReplayModule(r23::ShutdownCallbacks* player);
// Spaces are destroyed through their virtual (deleting) destructor.
using SpaceObject = navpower::Space;
using SpaceState = navpower::SpaceRegistry;
// The NavPower system object's (0x011AD9B8) space registry (+0x2C), space table (+0x50) and
// resource manager (+0x54).
struct SpaceSystem {
    SpaceState* state_2C = nullptr;
    SpaceTable* table_50 = nullptr;
    navpower::ResourceManager* resources_54 = nullptr;  // NavResources.h

    // The reference used for space id -1.
    // @func 0x0066B524 SpaceSystem::DefaultIdRef
    const SharedRef& DefaultIdRef() const { return state_2C->default_24; }
};
// The NavPower system object seen through SpaceSystem.
SpaceSystem* System();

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
    void InitFrom(const AreaRef& other);    // fills an empty reference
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

class NavigatorObject {
public:
    virtual ~NavigatorObject() = default;
    navpower::Space* space_8 = nullptr;
    uint32_t replayId_C = 0;
};
// Unregisters a navigator from its space and destroys it.
void DestroyNavigator(NavigatorObject* navigator);

}  // namespace navpower::spaces

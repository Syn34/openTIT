// NavPower space: one coordinate frame of the navigation world (the default space plus any
// moving platforms). A space owns eight per-space modules (planner, movers, navigators...)
// created by the system components when the space is built, and the transforms between its
// local frame and the world.
//
// This is the single model of the space object; api::Space, area::Space and
// spaces::SpaceObject are names for it in the older per-feature headers.
#pragma once

#include <cstddef>
#include <cstdint>

#include "middleware/navpower/NavRefs.h"
#include "middleware/navpower/NavSmall.h"
#include "middleware/navpower/NavSmall3.h"

namespace navpower::area {
struct Graph;
struct PlanLayerTable;
}  // namespace navpower::area

namespace navpower::r13 { struct PlaneRegion; }

namespace navpower {

struct Space;

// Per-space simulation module: every module gets PreSimulate, then every module Simulate.
struct SpaceModule {
    virtual ~SpaceModule() = default;             // slots 0/1
    virtual void PreSimulate(float simTime) = 0;  // slot 2
    virtual void Simulate(float simTime) = 0;     // slot 3
    // Slot 4: debug drawing; what lies outside `view` (when enabled) may be left out.
    virtual void DebugDraw(const r13::PlaneRegion& view) = 0;
    virtual const Space* OwnerSpace() const = 0;  // slot 5
};

// Module slots of a space (filled by the system components; any slot may stay empty).
enum SpaceModuleSlot : int32_t {
    kPlannerModule = 1,    // plan layers / navigation graphs
    kNavigatorModule = 3,  // navigator registry
    kMoverModule = 4,      // mover registry (r23::MoverRegistry)
    kSpaceModuleCount = 8,
};

// The space's handle block lives in the DetachingHolder base (+4): dropping the space
// detaches every outstanding handle.
struct Space : refs::DetachingHolder {
    // Builds an empty space with identity transforms, gives it its eight (empty) module
    // slots and lets every system component attach its module.
    explicit Space(int32_t id);
    // Destroys the modules (last slot first) and frees the slot array.
    ~Space() override;
    static void* operator new(std::size_t size);  // NavPower heap
    static void operator delete(void* p);
    Space(const Space&) = delete;
    Space& operator=(const Space&) = delete;

    int32_t id_8 = 0;
    small::Vec3 position_C{};                     // origin of the space in the world
    small3::QuatWxyz orientation_18{1, 0, 0, 0};  // orientation of the space in the world
    small3::QuatWxyz rotation_28{1, 0, 0, 0};     // rotation derived from transform_7C
    uint32_t userData_38 = 0;
    small3::Mat44 toWorld_3C{};    // space -> world
    small3::Mat44 transform_7C{};  // world -> space; rows 0-2 rotate, row 3 translates
    struct ModuleArray {           // NavPower heap array
        SpaceModule** data = nullptr;
        int32_t count = 0;
        int32_t capacity = 0;
        uint32_t category = 0;
    } modules_BC;

    SpaceModule* Module(int32_t slot) const { return slot < modules_BC.count ? modules_BC.data[slot] : nullptr; }

    small3::Mat34 Rotation() const;
    small3::Mat34 ToWorldRotation() const;
    // Rebuilds toWorld_3C from position and orientation and transform_7C as its inverse.
    void UpdateTransforms();
    // Moves the space by `delta`; rotation_28 is refreshed from the world -> space transform.
    void Translate(const small::Vec3& delta);
    // Turns the space to `orientation` (normalised); transforms and rotation_28 follow.
    void SetOrientation(const small3::QuatWxyz& orientation);
    // Graph `graphIndex` of plan layer `layer` (null when the layer is out of range or empty).
    const area::Graph* FindGraph(uint32_t layer, uint32_t graphIndex) const;
    // The planner module (slot 1): the space's plan layers.
    const area::PlanLayerTable* PlanLayers() const;
};

// Growable list of spaces kept by the system (grows to one entry, then doubles).
struct SpaceList {
    Space** data = nullptr;
    int32_t count = 0;
    int32_t capacity = 0;
    uint32_t category = 0;
    void PushBack(Space* space);
};

// Allocates a new space with `id` and appends it to `list`.
Space* CreateSpace(SpaceList& list, int32_t id);

// Space bookkeeping owned by the system object (+0x2C): every live space, the default space
// and the reference handed out for it.
struct SpaceRegistry {
    SpaceRegistry();
    // Deletes the default space and then every other space (last first), drops both space
    // references and frees the list.
    ~SpaceRegistry();
    SpaceList spaces_0;
    // Steps every module of every space by `dt` (nothing once the client steps spaces itself).
    void Simulate(float dt);
    bool steppedByClient_10 = false;  // set by the first SpaceSimulate call
    uint8_t flag_11 = 0;
    int32_t nextSpaceId_14 = 1;  // id given to the next space created through the API
    Space* defaultSpace_18 = nullptr;
    small3::SharedRef current_1C{nullptr};  // counted reference to the default space
    uint8_t defaultDisabled_20 = 0;         // the default space was disabled
    small3::SharedRef default_24{nullptr};  // space used when id -1 is asked for
};

// Public API: creates a new space with the next free id (logged for replay) and returns a
// counted reference to it.
refs::RefPtr NewSpace();

// Creates the system's space registry (with its default space).
void CreateSpaceRegistry();
// Public API: builds the space registry and starts every system component (under the
// system lock when the system has one).
void SystemStart();

}  // namespace navpower

namespace navpower::replay { struct Rotation; }
namespace navpower::api {
// Public API: sets the world orientation of `space` (ignored for a dead handle).
void SpaceHandleSetRot(const small3::SharedRef& space, const replay::Rotation& rot);
}  // namespace navpower::api

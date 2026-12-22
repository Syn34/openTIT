#include "middleware/navpower/NavSpace.h"

#include <algorithm>
#include <mutex>

#include "middleware/navpower/NavArea.h"
#include "middleware/navpower/NavRefs.h"
#include "middleware/navpower/NavRound23.h"
#include "middleware/navpower/NavRound8.h"
#include "middleware/navpower/NavSmall2.h"
#include "middleware/navpower/NavSpaces.h"
#include "middleware/navpower/NavLocked.h"
#include "middleware/navpower/NavReplay.h"
#include "middleware/navpower/NavReplaySpecs.h"

namespace navpower {

using small::Vec3;

namespace {
const small3::Mat44 kIdentity{{{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}, {0, 0, 0, 1}}};
}  // namespace

void* Space::operator new(std::size_t size) {
    return r8::Memory().Allocate(static_cast<uint32_t>(size), small2::g_defaultTag);
}

void Space::operator delete(void* p) { r8::Memory().Free(p); }

// @func 0x0067820C Space::Space
Space::Space(int32_t id) : id_8(id), toWorld_3C(kIdentity), transform_7C(kIdentity) {
    modules_BC.category = small2::g_defaultTag;
    modules_BC.data = static_cast<SpaceModule**>(
        r8::Memory().Allocate(kSpaceModuleCount * sizeof(SpaceModule*), modules_BC.category));
    for (int32_t i = 0; i < kSpaceModuleCount; ++i) modules_BC.data[i] = nullptr;
    modules_BC.count = modules_BC.capacity = kSpaceModuleCount;
    // Every system component attaches its per-space module to the new space.
    r23::g_systemComponents->Broadcast(this);
}

// @func 0x006787AC Space::~Space
// @func 0x006784C4 Space::~Space  (deleting destructor)
Space::~Space() {
    for (int32_t i = modules_BC.count - 1; i >= 0; --i) {
        delete modules_BC.data[i];
        modules_BC.data[i] = nullptr;
    }
    modules_BC.count = 0;
    if (modules_BC.data) r8::Memory().Free(modules_BC.data);
    modules_BC.data = nullptr;
    modules_BC.capacity = 0;
}

small3::Mat34 Space::ToWorldRotation() const {
    small3::Mat34 r;
    for (int row = 0; row < 3; ++row)
        for (int col = 0; col < 4; ++col) r.m[row][col] = toWorld_3C.m[row][col];
    return r;
}

small3::Mat34 Space::Rotation() const {
    small3::Mat34 r;
    for (int row = 0; row < 3; ++row)
        for (int col = 0; col < 4; ++col) r.m[row][col] = transform_7C.m[row][col];
    return r;
}

void Space::UpdateTransforms() {
    small3::BuildTransform(toWorld_3C, orientation_18, position_C);
    transform_7C = toWorld_3C;
    r23::InvertRigidTransform(transform_7C);
}

// @func 0x00677FFC Space::Translate
void Space::Translate(const Vec3& delta) {
    position_C = {position_C.x + delta.x, position_C.y + delta.y, position_C.z + delta.z};
    UpdateTransforms();
    rotation_28 = r23::QuatFromMatrix(transform_7C);
}
void Space::SetOrientation(const small3::QuatWxyz& orientation) {
    orientation_18 = orientation;
    small3::QuatNormalize(orientation_18);
    UpdateTransforms();
    rotation_28 = r23::QuatFromMatrix(transform_7C);
}

namespace api {
// @func 0x00679894 SpaceHandleSetRot
// Public API: sets the world orientation of the space (the rotation's four words are taken
// in order as (w, x, y, z), as the original does). Ignored for a dead handle.
void SpaceHandleSetRot(const small3::SharedRef& space, const replay::Rotation& rot) {
    NavLock lock;
    replay::LogSpaceHandleSetRot(reinterpret_cast<replay::SpaceHandle>(&space), &rot);
    if (const auto* target = spaces::SpaceOf(space))
        const_cast<Space*>(target)->SetOrientation({rot.x, rot.y, rot.z, rot.w});
}
}  // namespace api

const area::PlanLayerTable* Space::PlanLayers() const {
    return static_cast<const area::PlanLayerTable*>(Module(kPlannerModule));
}
const area::Graph* Space::FindGraph(uint32_t layer, uint32_t graphIndex) const {
    if (layer >= 32) return nullptr;  // NOTE: the original reads through a null layer here
    const area::PlanLayer* planLayer = PlanLayers()->layers_8[layer];
    return planLayer ? planLayer->slots_20[graphIndex] : nullptr;
}

void SpaceList::PushBack(Space* space) {
    if (count == capacity) {
        const int32_t grown = capacity == 0 ? 1 : capacity * 2;
        auto** storage = static_cast<Space**>(r8::Memory().Allocate(grown * sizeof(Space*), category));
        for (int32_t i = 0; i < count; ++i) storage[i] = data[i];
        r8::Memory().Free(data);
        data = storage;
        capacity = grown;
    }
    data[count++] = space;
}

// @func 0x00678A70 CreateSpace
Space* CreateSpace(SpaceList& list, int32_t id) {
    Space* space = new Space(id);
    list.PushBack(space);
    return space;
}

// @func 0x0067A14C SpaceRegistry::SpaceRegistry
SpaceRegistry::SpaceRegistry() {
    spaces_0.category = small2::g_defaultTag;
    defaultSpace_18 = CreateSpace(spaces_0, 0);
    // The registry keeps a counted reference to its default space.
    refs::RefPtr ref{nullptr};
    ref.InitFromObject(defaultSpace_18);
    current_1C.Assign(ref);
    ref.Release();
}

// @func 0x006791C8 SpaceRegistry::Simulate
void SpaceRegistry::Simulate(float dt) {
    if (steppedByClient_10) return;
    for (int32_t s = 0; s < spaces_0.count; ++s) {
        const Space::ModuleArray& modules = spaces_0.data[s]->modules_BC;
        for (int32_t i = 0; i < modules.count; ++i)
            if (SpaceModule* m = modules.data[i]) m->PreSimulate(dt);
        for (int32_t i = 0; i < modules.count; ++i)
            if (SpaceModule* m = modules.data[i]) m->Simulate(dt);
    }
}

// @func 0x00679F00 SpaceRegistry::~SpaceRegistry
SpaceRegistry::~SpaceRegistry() {
    auto removeAndDelete = [this](Space* space) {
        Space** begin = spaces_0.data;
        Space** end = begin + spaces_0.count;
        if (Space** at = std::find(begin, end, space); at != end) {
            std::copy(at + 1, end, at);
            --spaces_0.count;
        }
        delete space;
    };
    if (defaultSpace_18) removeAndDelete(defaultSpace_18);
    defaultSpace_18 = nullptr;
    while (spaces_0.count > 0) {
        Space* last = spaces_0.data[spaces_0.count - 1];
        if (last)
            removeAndDelete(last);
        else
            --spaces_0.count;  // NOTE: the original would spin on an empty slot
    }
    default_24.Release();
    current_1C.Release();
    if (spaces_0.data) r8::Memory().Free(spaces_0.data);
    spaces_0.data = nullptr;
    spaces_0.capacity = 0;
}

// @func 0x0066B588 CreateSpaceRegistry
void CreateSpaceRegistry() {
    void* storage = r8::Memory().Allocate(sizeof(SpaceRegistry), small2::g_defaultTag);
    spaces::System()->state_2C = new (storage) SpaceRegistry();
}

// @func 0x0067BF74 SystemStart
void SystemStart() {
    api::NavLock lock;
    CreateSpaceRegistry();
    r23::g_systemComponents->Start();
}

// @func 0x00679608 NewSpace
refs::RefPtr NewSpace() {
    api::NavLock lock;
    SpaceRegistry* registry = spaces::System()->state_2C;
    const int32_t id = registry->nextSpaceId_14++;
    replay::LogCreateSpace(id);
    Space* space = CreateSpace(registry->spaces_0, id);
    refs::RefPtr ref{nullptr};
    ref.InitFromObject(space);
    return ref;
}

}  // namespace navpower

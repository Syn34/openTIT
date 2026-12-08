// openTIT - Scene set-up passes (see ApeSceneSetup.h).
#include "ape/world/ApeSceneSetup.h"

#include "agl/AglRenderTarget.h"
#include "agl/AglResources.h"
#include "agl/AglParticleEmitter.h"
#include "ape/memory/ApeTFreeList.h"
#include "ape/sys/ApeFrameClock.h"
#include "ape/world/ApeDefTypes.h"
#include "ape/world/ApeInstances.h"
#include "ape/world/ApeLightLink.h"
#include "ape/world/ApeObj.h"
#include "ape/world/ApeShadowCasters.h"
#include "ape/world/ApeSkeleton.h"
#include "ape/world/ApeVisTable.h"
#include "ape/world/ApeWorldHooks.h"
#include "ape/world/ApeWorldMath.h"

#include <cfloat>
#include <cmath>

namespace ape::world {

ApeSceneLighting g_sceneLighting;
Aabb g_sceneObjectBounds;

namespace {
uint32_t s_lastUpdateFrame = 0xFFFFFFFF;   // 0x01194564
float s_worldFrameTime = 0.0f;              // 0x01194560
} // namespace

// @func 0x005988C8 UpdateWorld
void UpdateWorld(float dt)
{
    const uint32_t frame = GetFrameClock().frame;
    if (frame == s_lastUpdateFrame)
        return;
    s_lastUpdateFrame = frame;
    s_worldFrameTime = dt;
    AdvanceProcAnims(dt);
    ApplyProcAnims(dt);
    UpdateLightAnimations(dt);
    UpdateWorldTransforms(false);
}

float GetWorldFrameTime()
{
    return s_worldFrameTime;
}

namespace {
WorldUpdateMasks s_updateMasks;
} // namespace

// @func 0x00599024 SetUpdateMasks
void SetUpdateMasks(uint8_t mask)
{
    s_updateMasks.field_1194550 = mask;
    s_updateMasks.emitterClasses = mask;
    s_updateMasks.render = mask;
}

const WorldUpdateMasks& GetUpdateMasks()
{
    return s_updateMasks;
}

namespace {

template <class T, class Fn>
void ForEachInstance(Fn&& fn)
{
    ApeTListAllocator<T>::GetAllocator().ForEach(fn);
}

// Root objects get their world transform from their local one; children
// are updated through their root.
void UpdateRootWorld(ApeObj* obj)
{
    if (!obj->GetParent())
        obj->UpdateWorld(false, false);
}

template <class T>
void UpdateDirtyRoots()
{
    ForEachInstance<T>([](T* obj) {
        if (obj->IsDirty() && !obj->GetParent())
            obj->UpdateWorld(false, false);
    });
}

void SetEmptyBounds(Aabb& box)
{
    box.min = {FLT_MAX, FLT_MAX, FLT_MAX, 0.0f};
    box.max = {-FLT_MAX, -FLT_MAX, -FLT_MAX, 0.0f};
}

} // namespace

// @func 0x00588FFC UpdateWorldTransforms
void UpdateWorldTransforms(bool allInstances)
{
    if (allInstances) {
        UpdateDirtyRoots<ApeGeomInstance>();
        UpdateDirtyRoots<ApeLightInstance>();
        UpdateDirtyRoots<ApeEmitterInstance>();
        return;
    }
    ApeTArray<ApeObj*>& roots = GetDirtyRootList();
    while (roots.Count() != 0) {
        ApeObj* root = roots[roots.Count() - 1];
        if (!root->GetParent())
            root->UpdateWorld(false, false);
        roots.RemoveAtSwap(roots.Count() - 1);
        root->m_flags &= uint16_t(~kObjFlag_InDirtyList);
    }
}

// @func 0x0058F118 UpdateAllInstanceWorlds
void UpdateAllInstanceWorlds()
{
    ForEachInstance<ApeLightInstance>([](ApeLightInstance* obj) {
        UpdateRootWorld(obj);
        obj->UpdateRegionMask(true);
    });
    ForEachInstance<ApeGeomInstance>([](ApeGeomInstance* obj) {
        UpdateRootWorld(obj);
        obj->UpdateRegionMask(true);
        // NOTE: geometry outside draw modes 3 and 4 loses its name hash
        // here, so it can no longer be looked up by name after the load.
        const uint8_t mode = obj->GetDrawMode();
        if (mode != 3 && mode != 4)
            obj->m_nameHash = 0;
    });
    ForEachInstance<ApeEmitterInstance>([](ApeEmitterInstance* obj) {
        UpdateRootWorld(obj);
        obj->UpdateRegionMask(true);
    });
    ForEachInstance<ApePointInstance>([](ApePointInstance* obj) { UpdateRootWorld(obj); });
    ForEachInstance<ApeCameraInstance>([](ApeCameraInstance* obj) { UpdateRootWorld(obj); });
    ForEachInstance<ApeSplineInstance>([](ApeSplineInstance* obj) { UpdateRootWorld(obj); });
}

// @func 0x0058FD50 ComputeLightGrid
void ComputeLightGrid()
{
    // Box around the local lights (just the origin when there are none).
    Aabb lights;
    bool first = true;
    AabbFromPoint(lights, kWorldZero);
    ForEachInstance<ApeLightInstance>([&](ApeLightInstance* light) {
        if (light->m_lightType != 2)
            return;
        if (first) {
            AabbFromPoint(lights, light->GetWorld().translation);
            first = false;
        } else {
            AabbAddPoint(lights, light->GetWorld().translation);
        }
    });

    // The grid covers at least 128 x 128 units (in x and z) around the
    // centre of the lights.
    constexpr float kMinHalfExtent = 64.0f;
    Vec3 center;
    AabbCenter(lights, center);
    ApeLightGrid& grid = g_lightGrid;
    grid.min = {Min(center.x - kMinHalfExtent, lights.min.x), Min(center.y, lights.min.y),
                Min(center.z - kMinHalfExtent, lights.min.z), 0.0f};
    grid.max = {Max(center.x + kMinHalfExtent, lights.max.x), Max(center.y, lights.max.y),
                Max(center.z + kMinHalfExtent, lights.max.z), 0.0f};

    constexpr float kInvCells = 1.0f / ApeLightGrid::kCells;
    grid.cellSize = {(grid.max.x - grid.min.x) * kInvCells, (grid.max.y - grid.min.y) * kInvCells,
                     (grid.max.z - grid.min.z) * kInvCells, 0.0f};
    auto inverse = [](float size) { return size > 0.0f ? 1.0f / size : 0.0f; };
    grid.invCellSize = {inverse(grid.cellSize.x), inverse(grid.cellSize.y), inverse(grid.cellSize.z), 0.0f};
}

// @func 0x00590DA0 UpdateSceneLighting
void UpdateSceneLighting()
{
    ApeSceneLighting& lighting = g_sceneLighting;
    lighting = ApeSceneLighting();
    ForEachInstance<ApeLightInstance>([&](ApeLightInstance* light) {
        if (light->m_lightGroupMask == 0 || !light->IsVisible())
            return;
        const ApeLightDef* def = static_cast<const ApeLightDef*>(light->GetDef());
        // The stored intensity is the square root of the light's strength.
        const float strength = def->m_intensity * def->m_intensity;
        const Vec3 color = {def->m_color.x * strength, def->m_color.y * strength, def->m_color.z * strength, 0.0f};
        if (light->m_lightType == 0) {
            lighting.ambient = color;
        } else if (light->m_lightType == 1) {
            lighting.directionalColor = color;
            lighting.directionalDir = light->GetWorld().zAxis;
        }
    });
}

// @func 0x005900BC ResetSceneObjectBounds
void ResetSceneObjectBounds()
{
    // NOTE: the console first builds the box of all geometry instance
    // positions and then discards it; only the reset is visible.
    SetEmptyBounds(g_sceneObjectBounds);
}

// @func 0x00590FEC AddToDynamicObjects
void AddToDynamicObjects(ApeObj* obj, bool recurse)
{
    const uint32_t type = obj->GetType();
    if (type < kObjType_FirstInstance || type >= kObjType_EndRenderable)
        return;
    ApeRenderObj* renderObj = static_cast<ApeRenderObj*>(obj);
    if (renderObj->IsDynamic() && (type == kObjType_GeomInstance || type == kObjType_EmitterInstance)) {
        // NOTE: LOD field value 12 marks dynamic objects for the renderer.
        renderObj->SetLodField(12);
        GetDynamicObjectList().PushBack(obj);
        if (type == kObjType_EmitterInstance)
            static_cast<ApeEmitterDef*>(obj->GetDef())->m_isDynamic = 1;
    }
    if (recurse) {
        for (ApeObj* child = obj->GetFirstChild(); child; child = child->GetNextSibling())
            AddToDynamicObjects(child, recurse);
    }
}

// @func 0x00591178 CollectDynamicObjects
void CollectDynamicObjects()
{
    ForEachInstance<ApeEmitterInstance>([](ApeEmitterInstance* obj) { AddToDynamicObjects(obj, false); });
    ForEachInstance<ApeGeomInstance>([](ApeGeomInstance* obj) { AddToDynamicObjects(obj, false); });
}

// @func 0x0058F8C4 HideEmptyGeometry
void HideEmptyGeometry()
{
    const ApeWorldRenderHooks& hooks = g_worldRenderHooks;
    if (!hooks.getMeshPartCount)
        return;
    ForEachInstance<ApeGeomInstance>([&](ApeGeomInstance* obj) {
        const ApeGeomDef* def = static_cast<const ApeGeomDef*>(obj->GetDef());
        if (!def)
            return;
        AglMesh* mesh = def->m_lods[0].mesh;
        const uint16_t parts = hooks.getMeshPartCount(mesh);
        if (parts == 0) {
            obj->SetVisible(false, false);
            return;
        }
        // Visible single-LOD, single-part roots whose material has flag 0x20
        // cleared are hidden as well. NOTE: the meaning of the material flag
        // is not known.
        if (!obj->GetParent() && obj->IsVisible() && def->m_lodCount == 1 && parts == 1 &&
            hooks.getMeshPartMaterialFlags && !(hooks.getMeshPartMaterialFlags(mesh, 0) & 0x20))
            obj->SetVisible(false, false);
    });
}

// @func 0x0058FADC SetupObjectLighting
void SetupObjectLighting()
{
    UpdateLightLinks();
    ForEachInstance<ApeGeomInstance>([](ApeGeomInstance* obj) { UpdateObjectLightLink(obj); });
    ForEachInstance<ApeEmitterInstance>([](ApeEmitterInstance* obj) { UpdateObjectLightLink(obj); });
}

// TODO(0x005A5130 SetupCameraInstances) camera instance frustum and look-at
// set-up after a level load.
void SetupCameraInstances()
{
}

namespace {
uint32_t s_emitterUpdateFrame = 0xFFFFFFFF;   // 0x01194568
} // namespace

ApeTArray<ApeObj*>& GetVisibleDynamicObjectList()
{
    static ApeTArray<ApeObj*> s_list(64);
    return s_list;
}

// @func 0x00596A8C UpdateProcAnims
// End of frame world work. Phases 0 and 2 update the emitters (once per
// world update; the console splits lists of more than 0x200 definitions
// between two worker threads), refresh the queued draw records, skin the
// queued skeletons and collect the visible objects of the dynamic object
// list (last to first) for the renderer; phases 1 and 2 advance the engine
// frame stamp (g_lightChangeStamp).
void UpdateProcAnims(int phase)
{
    if (phase == 0 || phase == 2) {
        if (s_emitterUpdateFrame != s_lastUpdateFrame) {
            s_emitterUpdateFrame = s_lastUpdateFrame;
            UpdateEmitterDefs(s_worldFrameTime, GetEmitterDefArray(), GetEmitterDefCount());
        }
        FlushVisRecordUpdates();

        for (uint32_t i = 0; i < g_skeletonQueue.count; ++i) {
            ApeSkeleton* skeleton = g_skeletonQueue.items[i];
            if (!skeleton)
                continue;
            skeleton->ComputeSkinMatrices(skeleton->skin);
            skeleton->flags &= ~kSkelFlag_Queued;
        }
        g_skeletonQueue.count = 0;

        ApeTArray<ApeObj*>& visible = GetVisibleDynamicObjectList();
        visible.Clear();
        ApeTArray<ApeObj*>& dynamic = GetDynamicObjectList();
        for (int i = int(dynamic.Count()) - 1; i >= 0; --i) {
            if (dynamic[size_t(i)]->IsVisible())
                visible.PushBack(dynamic[size_t(i)]);
        }
    }
    // The frame stamp (EngineConfig +0x60) the light bookkeeping compares
    // against.
    if (phase == 1 || phase == 2)
        ++g_lightChangeStamp;
}

// TODO(0x0059845C ApeProceduralMatrixAnimMgr::Advance)
void AdvanceProcAnims(float /*dt*/)
{
}

// TODO(0x005981D4 ApeProceduralMatrixAnimMgr::Apply)
void ApplyProcAnims(float /*dt*/)
{
}

// TODO(0x0059541C ApeProceduralMatrixAnimMgr::Create)
void CreateProcAnimManager()
{
}

// TODO(0x00596770 ApeProceduralMatrixAnimMgr::Destroy)
void DestroyProcAnimManager()
{
}

// Scene load preparation of a loaded hierarchy (siblings and children
// included): emitters drawing world space particles get a definition of
// their own, and camera-facing children cancel their parent's rotation so
// they stay aligned with the world.
// @func 0x0058E680 PrepareSceneHierarchy
void PrepareSceneHierarchy(ApeScene* scene, ApeObj* obj)
{
    if (obj->GetType() == kObjType_EmitterInstance) {
        auto* def = static_cast<ApeEmitterDef*>(obj->GetDef());
        if (def->m_particleDef->flags2A & agl::kEmitFlag_WorldSpace) {
            ApeEmitterDef* copy = def->Clone(false);
            obj->SetDef(copy);
            copy->Release();
        }
    }
    if (ApeObj* sibling = obj->GetNextSibling())
        PrepareSceneHierarchy(scene, sibling);
    if (ApeObj* child = obj->GetFirstChild())
        PrepareSceneHierarchy(scene, child);

    const ApeObj* parent = obj->GetParent();
    if (!(obj->m_flags & kObjFlag_C0) || !parent)
        return;
    const Matrix34& p = parent->GetWorld();
    obj->m_local.xAxis = {p.xAxis.x, p.yAxis.x, p.zAxis.x, 0.0f};
    obj->m_local.yAxis = {p.xAxis.y, p.yAxis.y, p.zAxis.y, 0.0f};
    obj->m_local.zAxis = {p.xAxis.z, p.yAxis.z, p.zAxis.z, 0.0f};
    obj->MarkDirty();
}

// TODO(0x0058EA70 SetupSceneRenderNodes) render node / name map set-up of
// the geometry instances.
void SetupSceneRenderNodes(ApeScene* /*scene*/)
{
}

// TODO(0x00595968 BuildInstanceBatches) merges geometry instances sharing
// a definition into instanced batches (table 0x0116BF00, count 0x0116E100).
void BuildInstanceBatches()
{
}

// @func 0x005908A0 SetupSceneViews
void SetupSceneViews()
{
    // Scales the geometry definitions' near fade ranges and LOD distances
    // by the current view's factors (render target +0x48 and +0x44; the LOD
    // distances also stop at the far plane), except for definitions used by
    // instances of draw bucket 1 (at most 32 are remembered). Then every
    // geometry instance takes its draw distance from its definition.
    const agl::AglRenderTarget* view = agl::GetCurrentView();
    constexpr size_t kMaxExcluded = 32;
    const ApeDef* excluded[kMaxExcluded];
    size_t excludedCount = 0;
    ForEachInstance<ApeGeomInstance>([&](ApeGeomInstance* obj) {
        if (obj->m_lodField == 1 && excludedCount < kMaxExcluded)
            excluded[excludedCount++] = obj->GetDef();
    });

    const float zFar = view->zFar;
    ApeTListAllocator<ApeGeomDef>::GetAllocator().ForEach([&](ApeGeomDef* def) {
        for (size_t i = 0; i < excludedCount; ++i) {
            if (excluded[i] == def)
                return;
        }
        const float fade = def->m_nearZFadeRange * view->field_48;
        def->m_nearZFadeRange = std::fmin(fade, 100.0f) > 1e-5f ? std::fmin(fade, 100.0f) : 1e-5f;
        for (uint8_t lod = 0; lod < def->m_lodCount; ++lod)
            def->m_lods[lod].switchDist = std::fmin(def->m_lods[lod].switchDist * view->field_44, zFar);
    });

    ForEachInstance<ApeGeomInstance>([](ApeGeomInstance* obj) {
        const auto* def = static_cast<const ApeGeomDef*>(obj->GetDef());
        const float drawDist = def->m_lods[def->m_lodCount - 1].switchDist + def->GetSphere().w;
        obj->m_drawDistSq = drawDist * drawDist;
        obj->OnBoundsChanged();
    });
}

namespace {

// The object is drawn in the main opaque bucket: no bucket override, and
// every part's material picks bucket 0 (no own bucket, no blending, and
// the object fully opaque).
bool DrawsOpaque(const ApeRenderObj& obj)
{
    bool opaque = obj.m_lodField == 0;
    const ApeDef* def = obj.GetDef();
    if (!def)
        return opaque;
    const auto* mesh = reinterpret_cast<const agl::AglTopology*>(static_cast<const ApeGeomDef*>(def)->m_lods[0].mesh);
    if (!mesh)
        return opaque;
    for (uint16_t i = 0; i < mesh->meshCount; ++i) {
        const agl::AglMaterial* material = mesh->meshes[i].material;
        if (!material)
            continue;
        uint8_t bucket = material->field_2D;
        if (bucket == 0)
            bucket = material->blendEnable ? 4 : (obj.m_byteA8 != 0xFF ? 6 : 0);
        if (bucket != 0)
            opaque = false;
    }
    return opaque;
}

} // namespace

// @func 0x0058DBE8 FinishSceneBounds
void FinishSceneBounds(ApeScene* /*scene*/)
{
    // Ground plan (x/z) of the visible opaque geometry of the draw table.
    float minX = FLT_MAX, minZ = FLT_MAX;
    float maxX = -FLT_MAX, maxZ = -FLT_MAX;
    const ApeVisTable& table = GetVisTable();
    for (uint16_t i = 0; i < table.geomCount; ++i) {
        const ApeRenderObj* obj = table.records[i].owner;
        if (!obj || !DrawsOpaque(*obj) || !obj->IsVisible())
            continue;
        Aabb box;
        AabbTransform(box, obj->GetDef()->GetBounds(), obj->GetWorld());
        minX = std::fmin(minX, box.min.x);
        minZ = std::fmin(minZ, box.min.z);
        maxX = std::fmax(maxX, box.max.x);
        maxZ = std::fmax(maxZ, box.max.z);
    }
    // The height range is fixed.
    Aabb& bounds = GetWorldShadowState().worldBounds;
    bounds.min = {minX, -1.0f, minZ, 0.0f};
    bounds.max = {maxX, 10.0f, maxZ, 0.0f};
}

// Releases the instance batches built by BuildInstanceBatches (inline part
// of DestroyScene on the console; the batch table is not ported yet).
void ReleaseInstanceBatches()
{
}

} // namespace ape::world

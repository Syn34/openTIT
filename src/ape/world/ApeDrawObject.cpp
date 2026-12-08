// openTIT - Drawing single render objects (see ApeDrawObject.h).
#include "ape/world/ApeDrawObject.h"

#include "agl/AglOutline.h"
#include "agl/AglPostProc.h"
#include "agl/AglRenderQueue.h"
#include "agl/AglRenderTarget.h"
#include "agl/AglRenderThread.h"
#include "agl/AglResources.h"
#include "ape/core/ApeString.h"
#include "ape/core/ApeSystem.h"
#include "ape/math/ApeMatrixOps.h"
#include "ape/world/ApeDef.h"
#include "ape/world/ApeDefTypes.h"
#include "ape/world/ApeDrawParams.h"
#include "ape/world/ApeEmitterCull.h"
#include "ape/world/ApeInstances.h"
#include "ape/world/ApeLightLink.h"
#include "ape/world/ApeSceneSetup.h"
#include "ape/world/ApeSkeleton.h"
#include "ape/world/ApeVisTable.h"
#include "ape/world/ApeWorldHooks.h"
#include "ape/world/ApeWorldInit.h"

#include <cmath>
#include <cstdlib>
#include <cstring>

// The light volume renderer's callback list (sly/components/ProjectorComponent.h;
// 0x0119582C on the console, where it belongs to the world renderer).
namespace sly::components {
agl::AglRenderCallbackList& LightVolumeRenderCallbacks();
}

namespace ape::world {

namespace {

// Camera-facing modes (object flags 0xC0).
enum FacingMode : uint32_t {
    kFacing_None = 0,
    kFacing_Camera = 1,       // the full camera rotation
    kFacing_Yaw = 2,          // rotation about the vertical axis only
    kFacing_FollowCamera = 3, // keeps the orientation, moves with the camera
};

Matrix34 s_drawMatrix;   // 0x0116BD20

// The object's world matrix as drawn: its draw record's copy when it has
// one.
const Matrix34& BaseWorldMatrix(const ApeRenderObj& obj)
{
    if (obj.m_visSlot != 0xFFFF)
        return GetVisTable().records[obj.m_visSlot].world;
    return obj.GetWorld();
}

// The rotation rows of a 4x4 matrix (the console copies only their xyz).
Matrix34 RotationRows(const Matrix44& m)
{
    Matrix34 out;
    out.xAxis = {m.rows[0].x, m.rows[0].y, m.rows[0].z, 0.0f};
    out.yAxis = {m.rows[1].x, m.rows[1].y, m.rows[1].z, 0.0f};
    out.zAxis = {m.rows[2].x, m.rows[2].y, m.rows[2].z, 0.0f};
    out.translation = {m.rows[3].x, m.rows[3].y, m.rows[3].z, 0.0f};
    return out;
}

// Sphere against the six planes of the view frustum.
bool SphereInFrustum(const agl::AglFrustum& frustum, const Sphere& sphere, float radius)
{
    for (const Vec4& p : frustum.planes) {
        if (p.x * sphere.x + p.y * sphere.y + p.z * sphere.z + p.w + radius < 0.0f)
            return false;
    }
    return true;
}

} // namespace

// @func 0x00572AB0 GetDrawMatrix
const Matrix34& GetDrawMatrix(const ApeRenderObj& obj)
{
    const Matrix34& base = BaseWorldMatrix(obj);
    switch ((obj.m_flags & kObjFlag_C0) >> 6) {
    case kFacing_Camera:
        Matrix34MulRotation(s_drawMatrix, base, RotationRows(agl::GetViewConstants().cameraRotation));
        break;
    case kFacing_Yaw:
        Matrix34MulRotation(s_drawMatrix, base, agl::GetViewConstants().yawRotation);
        break;
    case kFacing_FollowCamera: {
        s_drawMatrix.xAxis = base.xAxis;
        s_drawMatrix.yAxis = base.yAxis;
        s_drawMatrix.zAxis = base.zAxis;
        // "_Link_NN": the object keeps up with NN percent of the camera's
        // horizontal movement.
        float follow = 1.0f;
        if (const char* link = std::strstr(obj.GetName(), "_Link_"))
            follow = float(uint8_t(std::strtol(link + 6, nullptr, 10))) / 100.0f;
        const Vec3& eye = agl::GetRenderingView()->camera.translation;
        s_drawMatrix.translation = {eye.x * follow, eye.y, eye.z * follow, 0.0f};
        return s_drawMatrix;
    }
    default:
        return base;
    }
    s_drawMatrix.translation = base.translation;
    return s_drawMatrix;
}

namespace {

// The draw request of an object: its draw matrix, lights, sort and tint
// settings and skin palette, with the given alpha and bucket.
void BuildObjectDrawParams(ApeDrawParams& params, ApeRenderObj* obj, uint8_t alpha, uint8_t bucket)
{
    params.matrix = (obj->m_flags & kObjFlag_C0) ? GetDrawMatrix(*obj) : BaseWorldMatrix(*obj);
    params.light = reinterpret_cast<const agl::AglLight*>(obj->m_lightLink);
    params.sortBias = int8_t(obj->m_sortOffset);
    params.alpha = alpha;
    params.bucket = bucket;
    params.itemFlags = uint8_t(((obj->m_flags & kObjFlag_4000) ? 0x80 : 0) |
                               ((obj->m_flags141 & 0x01) ? 0x40 : 0) |
                               ((obj->m_flags142 & 0x80) ? 0x10 : 0));
    std::memcpy(params.tint, obj->m_color, sizeof(params.tint));
    params.passMask = uint32_t(obj->field_128);
    params.bonePalette = nullptr;
    params.extraData = nullptr;
    params.boneCount = 0;
    params.extraSize = 0;
    params.lightSet = nullptr;
    if (const ApeSkeleton* skeleton = obj->GetSkeleton())
        agl::SetDrawBonePalette(params, skeleton->skin, skeleton->numBones);
}

// The object (and its hierarchy's root) remember the frame they were drawn in.
void StampDrawnFrame(ApeRenderObj* obj)
{
    const uint32_t frame = agl::GetFrame();
    obj->SetFrameStamp(frame);
    if (obj->GetParent())
        obj->GetRoot()->SetFrameStamp(frame);
}

void RunRenderCallback(ApeRenderObj* obj, const ApeDrawParams& params)
{
    if (!obj->m_renderCallback)
        return;
    ApeRenderCallbackArgs args;
    args.params = &params;
    args.context = obj->m_renderContext;
    obj->m_renderCallback(obj, &args);
}

} // namespace

// @func 0x0058303C SubmitRenderObject
void SubmitRenderObject(ApeRenderObj* obj)
{
    ApeDrawParams params;
    BuildObjectDrawParams(params, obj, obj->m_byteA8, obj->m_lodField);
    if (obj->GetDef()->VirtualSlot5(&params))
        StampDrawnFrame(obj);
    RunRenderCallback(obj, params);
}

namespace {

// The emitter's bounds lie wholly inside one of its cull boxes.
bool EmitterInsideCullBox(const ApeEmitterInstance& emitter)
{
    const ApeEmitterCullList* list = emitter.m_cameraList;
    if (!list)
        return false;
    const Sphere& bounds = emitter.m_worldBounds;
    const Vec3 center = {bounds.x, bounds.y, bounds.z, 0.0f};
    for (uint16_t i = 0; i < list->volumes.count; ++i) {
        const agl::AglParticleCullBox& box = list->volumes.boxes[i];
        Vec3 local;
        Matrix34TransformPoint(local, center, box.worldToBox);
        if (std::fabs(local.x) <= box.halfExtents[0] - bounds.w &&
            std::fabs(local.y) <= box.halfExtents[1] - bounds.w &&
            std::fabs(local.z) <= box.halfExtents[2] - bounds.w)
            return true;
    }
    return false;
}

} // namespace

// @func 0x0058C53C SubmitEmitterInstance
void SubmitEmitterInstance(ApeEmitterInstance* emitter)
{
    ApeDrawParams params;
    BuildObjectDrawParams(params, emitter, emitter->m_byteA8, emitter->m_lodField);
    if (EmitterInsideCullBox(*emitter))
        return;
    if (ApeDef* def = emitter->GetDef()) {
        def->VirtualSlot5(&params);
        StampDrawnFrame(emitter);
    }
}

// @func 0x005A48DC DrawEmitterCallback
void DrawEmitterCallback(ApeEmitterInstance* emitter)
{
    UpdateLightLinks();
    UpdateObjectLightLink(emitter);
    SubmitEmitterInstance(emitter);
}

// @func 0x0058AC70 DrawObjectLod
void DrawObjectLod(ApeRenderObj* obj, uint8_t lod, uint8_t alpha, uint8_t bucket)
{
    ApeDrawParams params;
    BuildObjectDrawParams(params, obj, alpha, bucket);
    if (auto* def = static_cast<ApeGeomDef*>(obj->GetDef())) {
        // NOTE: with EngineConfig +0x022 set, skinned objects use the next
        // LOD when there is one.
        if (g_engineConfig.field_022 && obj->GetSkeleton() && lod + 1 < def->m_lodCount)
            ++lod;
        agl::QueueMeshDraw(reinterpret_cast<agl::AglTopology*>(def->m_lods[lod].mesh), params);
        StampDrawnFrame(obj);
    }
    RunRenderCallback(obj, params);
}

// @func 0x005A0E68 DrawObjectWithMaterials
void DrawObjectWithMaterials(ApeRenderObj* obj, uint8_t lod, uint8_t alpha, uint8_t bucket,
                             agl::AglMaterial* const* materials, uint8_t mode, uint32_t flags,
                             const void* extraData, uint8_t extraSize)
{
    agl::AglOutlineSystem& outlines = agl::GetOutlineSystem();
    const bool outlinesEnabled = outlines.enabled;
    const bool keepOutlines = (flags & kDrawMaterials_KeepOutlines) != 0;
    if (!keepOutlines)
        outlines.enabled = false;

    ApeDrawParams params;
    BuildObjectDrawParams(params, obj, alpha, bucket);
    params.extraData = extraData;
    params.extraSize = extraSize;
    if (auto* def = static_cast<ApeGeomDef*>(obj->GetDef())) {
        // NOTE: as in DrawObjectLod, skinned objects use the next LOD when
        // EngineConfig +0x022 is set and there is one.
        if (g_engineConfig.field_022 && obj->GetSkeleton() && lod + 1 < def->m_lodCount)
            ++lod;
        auto* mesh = reinterpret_cast<agl::AglTopology*>(def->m_lods[lod].mesh);
        if (mode != kDrawMaterials_Single)
            agl::QueueMeshDrawWithMaterials(mesh, params, materials);
        else if (agl::AglMaterial* material = materials ? materials[0] : nullptr)
            agl::QueueMeshDrawWithMaterial(mesh, params, material);
        else
            agl::QueueMeshDraw(mesh, params);
        StampDrawnFrame(obj);
    }
    RunRenderCallback(obj, params);

    if (!keepOutlines)
        outlines.enabled = outlinesEnabled;
}

// @func 0x005A1584 DrawRequestCallback
void DrawRequestCallback(void* data)
{
    const auto* request = static_cast<const ApeDrawRequest*>(data);
    ApeRenderObj* obj = request->obj;
    UpdateLightLinks();
    UpdateObjectLightLink(obj);
    const auto bucket = uint8_t(request->bucket);
    if (request->materialMode == kDrawMaterials_Own)
        DrawObjectLod(obj, request->lod, request->alpha, bucket);
    else
        DrawObjectWithMaterials(obj, request->lod, request->alpha, bucket, request->materials,
                                request->materialMode, request->flags, request->extraData, request->extraSize);
}

// @func 0x005A13A0 DrawMotionTrailMask
void DrawMotionTrailMask(ApeRenderObj* obj)
{
    // The motion trail effect of the view centres on the object.
    agl::AglPostProcChain* chain = agl::GetRenderingView()->postProc;
    auto* trail = static_cast<agl::AglMotionTrailEffect*>(chain->effects[agl::AglPostProcChain::kMotionTrail]);
    const Vec3& position = BaseWorldMatrix(*obj).translation;
    trail->targetPosition[0] = position.x;
    trail->targetPosition[1] = position.y;
    trail->targetPosition[2] = position.z;

    // The mask is drawn without ink outlines.
    agl::AglOutlineSystem& outlines = agl::GetOutlineSystem();
    const bool outlinesEnabled = outlines.enabled;
    outlines.enabled = false;
    DrawObjectLod(obj, 0, 0xFF, kMotionTrailMaskBucket);
    outlines.enabled = outlinesEnabled;
}

// @func 0x00583864 DrawRenderObject
void DrawRenderObject(ApeRenderObj* obj, uint32_t flags)
{
    if (!obj->IsVisible() && !(flags & kDrawObject_Force))
        return;

    const agl::AglFrustum& frustum = agl::GetRenderingView()->frustum;
    const Sphere& sphere = obj->m_worldBounds;
    bool inView = SphereInFrustum(frustum, sphere, sphere.w);
    if (!inView && (obj->m_flags142 & 0x40)) {
        // Skinned meshes may reach out of their bounds: retry with the
        // mesh's LOD scale added to the radius.
        const auto* def = static_cast<const ApeGeomDef*>(obj->GetDef());
        const auto* mesh = reinterpret_cast<const agl::AglTopology*>(def->m_lods[0].mesh);
        inView = SphereInFrustum(frustum, sphere, sphere.w + mesh->GetLodScale());
    }
    if (!inView)
        return;

    // Within the draw distance from the LOD camera.
    const Vec3& pos = BaseWorldMatrix(*obj).translation;
    const float dx = pos.x - g_lodCameraPosition.x;
    const float dy = pos.y - g_lodCameraPosition.y;
    const float dz = pos.z - g_lodCameraPosition.z;
    if (!(dx * dx + dy * dy + dz * dz < obj->m_drawDistSq) || !obj->GetDef())
        return;

    UpdateLightLinks();
    UpdateObjectLightLink(obj);
    SubmitRenderObject(obj);
}

// @func 0x005A1524 DrawObjectCallback
// @func 0x005A48B8 DrawObjectCallback (emitter copy)
void DrawObjectCallback(ApeRenderObj* obj)
{
    DrawRenderObject(obj, 0);
}

std::vector<ApeVisibleDraw>& GetVisibleDrawList()
{
    static std::vector<ApeVisibleDraw> s_list;   // 0x0116E110
    return s_list;
}

// @func 0x0058AF94 DrawVisibleObjects
void DrawVisibleObjects()
{
    for (const ApeVisibleDraw& draw : GetVisibleDrawList()) {
        if (draw.obj)
            DrawObjectLod(draw.obj, draw.lod, draw.alpha, draw.obj->m_lodField);
    }
}

// @func 0x0058B05C UpdateVisibleObjectLights
void UpdateVisibleObjectLights()
{
    for (const ApeVisibleDraw& draw : GetVisibleDrawList()) {
        if (!draw.obj)
            continue;
        switch (draw.lightMode & 3) {
        case kVisibleLights_LocalOnly:
            FillLocalLightData(*draw.obj);
            break;
        case kVisibleLights_None:
            break;
        default:
            UpdateObjectLightLink(draw.obj);
            break;
        }
    }
}

// @func 0x00599044 BeginDynamicObjectView
void BeginDynamicObjectView(agl::AglRenderTarget* target)
{
    if (GetVisibleDynamicObjectList().Count() != 0)
        agl::StartView(target);
}

// @func 0x00599108 EndDynamicObjectView
void EndDynamicObjectView(agl::AglRenderTarget* target)
{
    if (GetVisibleDynamicObjectList().Count() != 0)
        agl::FinishView(target, nullptr);
}

// @func 0x00599080 DrawVisibleDynamicObjects
void DrawVisibleDynamicObjects()
{
    ApeTArray<ApeObj*>& visible = GetVisibleDynamicObjectList();
    for (int i = int(visible.Count()) - 1; i >= 0; --i)
        DrawRenderObject(static_cast<ApeRenderObj*>(visible[size_t(i)]), kDrawObject_Force);
}

namespace {
agl::AglRenderCallbackList g_worldDebugCallbacks;   // 0x011957E8

// TODO(0x005754E0): NOTE: not debug shapes: builds, per queued light, an
// orthographic or perspective projection looking along the light
// (0x0056A0D0 look-at, 0x0056A358 / 0x0056A2D8) and draws the receivers
// through 0x00574370 (4.4 KB, projected light textures); flag 0x01195988.
void DrawWorldDebugShapesA() {}
// TODO(0x0057328C): NOTE: not debug shapes: projected decals. Waits for the
// SPU job flag 0x01195880, then for each record of 0x230 bytes at
// 0x00F88970 (count 0x01195870) that holds geometry it binds the record's
// texture and eight vertex constant blocks (0x00572728, user clip planes
// set up by 0x00572908) and calls the record's pre-built command block
// (0x00537D5C); afterwards clip planes off, depth func LEqual.
void DrawWorldDebugShapesB() {}
} // namespace

// TODO(0x00575D18 DrawProjectedLights): 3.7 KB render thread pass over the
// projected light records at 0x01170050.. (texture filter, eight vertex
// constant blocks, an indexed draw per record, then a pre-built command
// block); not ported.
static void DrawProjectedLights()
{
}

// @func 0x00576BB4 DrawViewProjectedLights
void DrawViewProjectedLights()
{
    DrawProjectedLights();
}

agl::AglRenderCallbackList& WorldDebugRenderCallbacks()
{
    return g_worldDebugCallbacks;
}

// @func 0x00575C34 DrawWorldAfterInstances
// NOTE: on the console the light volume list (0x0119582C) is only run with
// debug drawing enabled (engine configuration +0x052), as here; no writer of
// that flag has been found, so its name may be wrong.
void DrawWorldAfterInstances()
{
    if (!WorldDebugDrawReady())
        return;
    const agl::AglRenderTarget* view = agl::GetRenderingView();
    if (!view || !(view->field_100 & 2) || !view->mainView)
        return;
    g_worldDebugCallbacks.Run();
    if (!g_engineConfig.debugDrawEnabled)
        return;
    if (WorldDebugShapeCount(1) > 0)
        DrawWorldDebugShapesA();
    if (WorldDebugShapeCount(2) > 0)
        DrawWorldDebugShapesB();
    sly::components::LightVolumeRenderCallbacks().Run();
}

} // namespace ape::world

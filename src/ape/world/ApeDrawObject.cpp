// openTIT - Drawing single render objects (see ApeDrawObject.h).
#include "ape/world/ApeDrawObject.h"

#include "agl/AglRenderQueue.h"
#include "agl/AglRenderTarget.h"
#include "agl/AglRenderThread.h"
#include "agl/AglResources.h"
#include "ape/core/ApeString.h"
#include "ape/math/ApeMatrixOps.h"
#include "ape/world/ApeDef.h"
#include "ape/world/ApeDefTypes.h"
#include "ape/world/ApeDrawParams.h"
#include "ape/world/ApeInstances.h"
#include "ape/world/ApeLightLink.h"
#include "ape/world/ApeSceneSetup.h"
#include "ape/world/ApeSkeleton.h"
#include "ape/world/ApeVisTable.h"
#include "ape/world/ApeWorldHooks.h"

#include <cstdlib>
#include <cstring>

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

// @func 0x0058303C SubmitRenderObject
void SubmitRenderObject(ApeRenderObj* obj)
{
    ApeDrawParams params;
    params.matrix = (obj->m_flags & kObjFlag_C0) ? GetDrawMatrix(*obj) : BaseWorldMatrix(*obj);
    params.light = reinterpret_cast<const agl::AglLight*>(obj->m_lightLink);
    params.sortBias = int8_t(obj->m_sortOffset);
    params.alpha = obj->m_byteA8;
    params.bucket = obj->m_lodField;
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

    if (obj->GetDef()->VirtualSlot5(&params)) {
        // Drawn: the object (and its hierarchy's root) remember the frame.
        const uint32_t frame = agl::GetFrame();
        obj->SetFrameStamp(frame);
        if (obj->GetParent())
            obj->GetRoot()->SetFrameStamp(frame);
    }
    if (obj->m_renderCallback) {
        ApeRenderCallbackArgs args;
        args.params = &params;
        args.context = obj->m_renderContext;
        obj->m_renderCallback(obj, &args);
    }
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

// @func 0x00599080 DrawVisibleDynamicObjects
void DrawVisibleDynamicObjects()
{
    ApeTArray<ApeObj*>& visible = GetVisibleDynamicObjectList();
    for (int i = int(visible.Count()) - 1; i >= 0; --i)
        DrawRenderObject(static_cast<ApeRenderObj*>(visible[size_t(i)]), kDrawObject_Force);
}

} // namespace ape::world

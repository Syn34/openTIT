// openTIT - Instance render passes and the camera instance list.
#include "ape/world/ApeRenderPasses.h"
#include "ape/world/ApeVisibility.h"

#include "agl/AglDisplay.h"
#include "ape/world/ApeTags.h"
#include "agl/AglSceneDraw.h"
#include "agl/AglInit.h"
#include "agl/AglDrawBucket.h"
#include "agl/AglRenderQueue.h"
#include "agl/AglRenderTarget.h"
#include "agl/AglResources.h"
#include "agl/AglShaderClass.h"
#include "agl/AglState.h"
#include "agl/AglTexture.h"
#include "ape/math/ApeMatrixOps.h"
#include "ape/sys/ApeGeometry.h"
#include "ape/world/ApeDef.h"
#include "ape/world/ApeInstances.h"
#include "ape/world/ApeObj.h"
#include "ape/world/ApeWorldInit.h"

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstring>
#include <cstdio>

namespace ape {
namespace world {

ApeRenderPassTable& GetRenderPassTable()
{
    static ApeRenderPassTable table;
    return table;
}

std::vector<ApeCameraInstance*>& CameraInstanceList()
{
    static std::vector<ApeCameraInstance*> list;
    return list;
}

namespace {

// Reflection tag names (hashes) and their defaults.
constexpr uint32_t kTagFarDistance = 0xBCDD903Eu;   // default 30
constexpr uint32_t kTagRange       = 0x3D63A767u;   // default 50
constexpr uint32_t kTagFogEnable[2] = { 0x2781B8AFu, 0x2781B8B0u };   // default off
constexpr uint32_t kTagFogStart[2]  = { 0xCE12C35Cu, 0xCE12C35Du };   // default 10
constexpr uint32_t kTagFogEnd[2]    = { 0x37BFDA6Fu, 0x37BFDA70u };   // default 100
constexpr uint32_t kTagFogColor[2]  = { 0xBBDF536Bu, 0xBBDF536Cu };   // default colour

// The value bytes of tag 'key' (keys are sorted ascending), or null.
const uint8_t* FindTagValue(const ApeTagData* tags, uint32_t key)
{
    if (!tags)
        return nullptr;
    for (uint16_t i = 0; i < tags->count; ++i) {
        if (tags->keys[i] == key)
            return tags->values + tags->valueOffsets[i];
        if (tags->keys[i] > key)
            break;
    }
    return nullptr;
}

float TagFloat(const ApeTagData* tags, uint32_t key, float fallback)
{
    const uint8_t* value = FindTagValue(tags, key);
    if (!value)
        return fallback;
    float result;
    std::memcpy(&result, value, sizeof(result));
    return result;
}

} // namespace

// @func 0x005A9DB0 CreateReflectionPass
// NOTE: the console takes the pass slot without checking the table size.
ApeInstanceRenderPass* CreateReflectionPass(ApeRenderPassSource* source, ApeRenderObj* obj,
                                            agl::AglMaterial* material, const ApeTagData* tags)
{
    ApeRenderPassTable& table = GetRenderPassTable();
    if (table.passCount >= ApeRenderPassTable::kMaxPasses)
        return nullptr;
    ApeInstanceRenderPass& pass = table.passes[table.passCount++];

    // Texture size: the display size cut down to the aspect of the face
    // (the definition box seen along z).
    const Aabb& bounds = obj->GetDef()->GetBounds();
    const float width = bounds.max.x - bounds.min.x;
    const float height = bounds.max.y - bounds.min.y;
    const float aspect = height / width;
    const agl::AglDisplaySettings& display = agl::GetDisplaySettings();
    uint32_t texWidth = display.width;
    uint32_t texHeight = display.height;
    if (width < height) {
        texWidth = std::min<uint32_t>(uint32_t(float(texHeight) * (1.0f / aspect)), display.width);
        texHeight = uint32_t(float(texWidth) * aspect);
    } else {
        texHeight = std::min<uint32_t>(uint32_t(float(texWidth) * aspect), display.height);
        texWidth = uint32_t(float(texHeight) * (1.0f / aspect));
    }

    // Three textures, each half the size of the previous one. They are
    // views of the display image, drawn with a view of the back buffer's
    // depth.
    agl::AglRenderSurface* backBuffer = agl::GetBackBuffer();
    const agl::AglTextureImage* displayImage = agl::GetDisplayImage();
    for (int i = 0; i < ApeInstanceRenderPass::kMaxTextures; ++i) {
        agl::AglSurface* depth = backBuffer ? agl::SurfaceCreateView(backBuffer->depth, uint16_t(texWidth),
                                                                      uint16_t(texHeight), 0)
                                            : nullptr;
        agl::AglSurface* color = displayImage ? agl::SurfaceCreateView(displayImage->surface, uint16_t(texWidth),
                                                                       uint16_t(texHeight), 0)
                                              : nullptr;
        agl::TextureFromSurface(&pass.images[i], color);
        pass.textures[i] = agl::TextureCreateFromImage(pass.images[i], depth);
        texWidth = std::max<uint32_t>(texWidth / 2, 1);
        texHeight = std::max<uint32_t>(texHeight / 2, 1);
    }

    float farDistance = TagFloat(tags, kTagFarDistance, 30.0f);
    float range = TagFloat(tags, kTagRange, 50.0f);

    agl::AglRenderTarget* target = agl::AglRenderTarget::CreateForTexture(pass.textures[0]);
    std::snprintf(target->name, sizeof(target->name), "%s", "Reflection");
    target->field_100 = 0;
    target->drawScene = agl::DrawScene;
    target->SetProjectionType(agl::kAglProjection_Oblique);
    const uint8_t* defaultColor = display.defaultWarpColor;
    for (int layer = 0; layer < 2; ++layer) {
        agl::AglFog& fog = target->fog[layer];
        const uint8_t* enable = FindTagValue(tags, kTagFogEnable[layer]);
        fog.enable = enable ? *enable != 0 : false;
        fog.start = TagFloat(tags, kTagFogStart[layer], 10.0f);
        fog.end = TagFloat(tags, kTagFogEnd[layer], 100.0f);
        const uint8_t* color = FindTagValue(tags, kTagFogColor[layer]);
        if (!color)
            color = defaultColor;
        for (int c = 0; c < 4; ++c) {
            fog.color[c] = color[c];
            fog.field_10[c] = float(color[c]) * (1.0f / 255.0f);
        }
    }

    pass.target = target;
    pass.source = source;
    pass.object = obj;
    pass.material = material;
    pass.kind = 0;
    pass.farDistance = farDistance;
    pass.range = range;
    pass.textureCount = ApeInstanceRenderPass::kMaxTextures;
    obj->SetVisible(false, true);
    return &pass;
}

// @func 0x005AC7AC CreateInstancePass
void CreateInstancePass(uint32_t kind, ApeRenderPassSource* source, ApeRenderObj* obj,
                        agl::AglMaterial* material, const ApeTagData* tags)
{
    if (kind == 0)
        CreateReflectionPass(source, obj, material, tags);
}

// @func 0x005AC64C ClearRenderPasses
void ClearRenderPasses()
{
    ApeRenderPassTable& table = GetRenderPassTable();
    for (uint32_t i = 0; i < table.passCount; ++i) {
        ApeInstanceRenderPass& pass = table.passes[i];
        pass.material->SetTexture(nullptr, 1);
        for (uint32_t t = 0; t < pass.textureCount; ++t) {
            if (pass.textures[t]) {
                pass.textures[t]->Release();
                pass.textures[t] = nullptr;
            }
        }
        if (pass.target) {
            pass.target->Release();
            pass.target = nullptr;
        }
    }
    table.passCount = 0;
    table.viewCounts[0] = 0;
    table.viewCounts[1] = 0;
}

// @func 0x005AC470 ForEachPassView
void ForEachPassView(uint32_t passKey, void (*fn)(void* object, bool arg), bool arg)
{
    ApeRenderPassTable& table = GetRenderPassTable();
    const uint32_t finished = table.bank ^ 1u;
    // NOTE: the console steps through the records at 0x70-byte strides from
    // the bank's first record; with the single record per bank the game
    // uses, that is the bank's own record.
    for (uint32_t i = 0; i < table.viewCounts[finished]; ++i) {
        const ApeRenderPassView& view = table.views[finished];
        if (view.passKey == passKey)
            fn(view.object, arg);
    }
}

namespace {

// 0x01196982: set once a view of another pass than the main one was seen.
// NOTE: no reader of it has been found.
bool g_otherPassViewSeen = false;

// Draws a box slightly larger than the bounds (by 0.01 on each axis),
// placed with 'transform', with the shadow volume material: with the
// stencil set up by RenderPassView it marks the pixels the instance covers.
// @func 0x005ABB58 DrawPassBoundsBox
void DrawPassBoundsBox(const Vec3& boundsMin, const Vec3& boundsMax, const Matrix34& transform)
{
    constexpr float kMargin = 0.01f;
    Vec3 size{};
    size.x = (boundsMax.x - boundsMin.x) + kMargin;
    size.y = (boundsMax.y - boundsMin.y) + kMargin;
    size.z = (boundsMax.z - boundsMin.z) + kMargin;
    Matrix34 box;
    Matrix34FromScale(box, size);
    box.translation.x = (boundsMin.x + boundsMax.x) * 0.5f;
    box.translation.y = (boundsMin.y + boundsMax.y) * 0.5f;
    box.translation.z = (boundsMin.z + boundsMax.z) * 0.5f;
    Matrix34PostMultiply(box, transform);

    agl::AglMaterial* material = WorldShadowVolumeMaterial();
    agl::AglSubMesh* mesh = WorldShadowVolumeBox();
    if (!material || !mesh)
        return;
    auto* item = static_cast<agl::AglRenderItem*>(agl::AllocRenderStack(sizeof(agl::AglRenderItem)));
    *item = agl::AglRenderItem{};
    const ape::Vec3* rows[4] = {&box.xAxis, &box.yAxis, &box.zAxis, &box.translation};
    float* out[4] = {item->axisX, item->axisY, item->axisZ, item->position};
    for (int r = 0; r < 4; ++r) {
        out[r][0] = rows[r]->x;
        out[r][1] = rows[r]->y;
        out[r][2] = rows[r]->z;
    }
    item->geometry = mesh;
    item->material = material;
    std::memcpy(item->field_48, agl::GetDisplaySettings().defaultWarpColor, sizeof(item->field_48));

    agl::AglTechnique* technique = material->shaderClass->GetTechnique(0);
    agl::ApplyMaterial(material, technique);
    technique->Draw(item);
}

// The stencil test is switched off again and the depth buffer cleared for
// the next pass view (FinishView's done callback).
// @func 0x005AC1A8 EndPassView
void EndPassView(agl::AglRenderTarget* target)
{
    (void)target;
    agl::gpu::CommandList& cmd = agl::Cmd();
    agl::AglStencilState& stencil = agl::GetRenderState().stencilFront;
    cmd.SetStencilTestEnable(false);
    stencil.mask = 0;
    cmd.SetStencilFunc(stencil.func, stencil.ref, stencil.mask);
    stencil.writeMask = 0;
    cmd.SetStencilMask(stencil.writeMask);
    agl::ClearTargets(1.0f, agl::gpu::kClear_Depth, 0, 0, 0xFF);
}

// Redraws the part of the view covered by the instance's bounds: the box is
// drawn into the stencil buffer only (colour writes off, stencil
// incremented where it passes the depth test), then the pass source draws
// with the stencil test letting through the marked pixels.
// @func 0x005ABE5C RenderPassView
void RenderPassView(const ApeRenderPassView& view)
{
    agl::AglRenderTarget* target = view.target->renderCopy;
    agl::StartView(target);

    agl::gpu::CommandList& cmd = agl::Cmd();
    agl::AglStencilState& stencil = agl::GetRenderState().stencilFront;

    // Mark the box.
    cmd.SetColorMask(0);
    cmd.SetStencilTestEnable(true);
    stencil.mask = 0;
    cmd.SetStencilFunc(stencil.func, stencil.ref, stencil.mask);
    stencil.writeMask = 0xFF;
    cmd.SetStencilMask(stencil.writeMask);
    stencil.fail = agl::gpu::StencilOp::Keep;
    stencil.depthPass = agl::gpu::StencilOp::Incr;
    cmd.SetStencilOp(stencil.fail, stencil.depthFail, stencil.depthPass);
    stencil.func = agl::gpu::CompareFunc::Always;
    cmd.SetStencilFunc(stencil.func, stencil.ref, stencil.mask);
    stencil.ref = 0;
    cmd.SetStencilFunc(stencil.func, stencil.ref, stencil.mask);
    stencil.depthFail = agl::gpu::StencilOp::Keep;
    cmd.SetStencilOp(stencil.fail, stencil.depthFail, stencil.depthPass);
    DrawPassBoundsBox(view.boundsMin, view.boundsMax, view.transform);

    // Draw the pass where the box was marked.
    cmd.SetColorMask(0x01010101);
    stencil.mask = 0xFF;
    cmd.SetStencilFunc(stencil.func, stencil.ref, stencil.mask);
    stencil.writeMask = 0;
    cmd.SetStencilMask(stencil.writeMask);
    stencil.fail = agl::gpu::StencilOp::Keep;
    stencil.depthPass = agl::gpu::StencilOp::Keep;
    cmd.SetStencilOp(stencil.fail, stencil.depthFail, stencil.depthPass);
    stencil.func = agl::gpu::CompareFunc::NotEqual;
    cmd.SetStencilFunc(stencil.func, stencil.ref, stencil.mask);
    stencil.ref = 0;
    cmd.SetStencilFunc(stencil.func, stencil.ref, stencil.mask);
    if (view.source)
        view.source->DrawPass();

    agl::FinishView(target, &EndPassView);
}

} // namespace

// @func 0x005AC54C RenderInstancePassViews
void RenderInstancePassViews()
{
    ApeRenderPassTable& table = GetRenderPassTable();
    const uint32_t finished = table.bank ^ 1u;
    // NOTE: the console steps through the records at 0x70-byte strides
    // (see ForEachPassView).
    for (uint32_t i = 0; i < table.viewCounts[finished]; ++i) {
        const ApeRenderPassView& view = table.views[finished];
        if (view.passKey == 0)
            RenderPassView(view);
        else
            g_otherPassViewSeen = true;
    }
}

// @func 0x005A9B48 ClipPolygonToPlane
// One Sutherland-Hodgman step: points on the plane's positive side are
// kept, and where an edge crosses the plane its crossing point is added
// (unless the edge runs almost parallel to it).
uint32_t ClipPolygonToPlane(const Vec4& plane, const Vec3* in, uint32_t count, Vec3* out)
{
    constexpr uint32_t kMaxPoints = 12;
    float distance[kMaxPoints];
    count = std::min(count, kMaxPoints);
    for (uint32_t i = 0; i < count; ++i)
        distance[i] = plane.x * in[i].x + plane.y * in[i].y + plane.z * in[i].z + plane.w;

    uint32_t written = 0;
    for (uint32_t i = 0; i < count; ++i) {
        const uint32_t next = (i + 1) % count;
        const bool inside = distance[i] >= 0.0f;
        if (inside)
            out[written++] = in[i];
        if (inside == (distance[next] >= 0.0f))
            continue;
        const Vec3 edge = { in[i].x - in[next].x, in[i].y - in[next].y, in[i].z - in[next].z, 0.0f };
        const float along = plane.x * edge.x + plane.y * edge.y + plane.z * edge.z;
        if (std::fabs(along) < 1e-5f)
            continue;
        const float t = distance[i] / along;
        out[written++] = { in[i].x - t * edge.x, in[i].y - t * edge.y, in[i].z - t * edge.z, 0.0f };
    }
    return written;
}

namespace {

Vec3 ReflectPoint(const Vec3& p, const Vec4& plane)
{
    const float d = (plane.x * p.x + plane.y * p.y + plane.z * p.z + plane.w) * 2.0f;
    return { p.x - plane.x * d, p.y - plane.y * d, p.z - plane.z * d, 0.0f };
}

Vec3 ReflectVector(const Vec3& v, const Vec4& plane)
{
    const float d = (plane.x * v.x + plane.y * v.y + plane.z * v.z) * -2.0f;
    return { v.x + plane.x * d, v.y + plane.y * d, v.z + plane.z * d, 0.0f };
}

float Distance(const Vec3& a, const Vec3& b)
{
    const float dx = a.x - b.x, dy = a.y - b.y, dz = a.z - b.z;
    return std::sqrt(dx * dx + dy * dy + dz * dz);
}

Matrix44 ToMatrix44(const Matrix34& m)
{
    Matrix44 out;
    out.rows[0] = { m.xAxis.x, m.xAxis.y, m.xAxis.z, 0.0f };
    out.rows[1] = { m.yAxis.x, m.yAxis.y, m.yAxis.z, 0.0f };
    out.rows[2] = { m.zAxis.x, m.zAxis.y, m.zAxis.z, 0.0f };
    out.rows[3] = { m.translation.x, m.translation.y, m.translation.z, 1.0f };
    return out;
}

Vec4 TransformPoint44(const Vec3& p, const Matrix44& m)
{
    const Vec4* r = m.rows;
    return { p.x * r[0].x + p.y * r[1].x + p.z * r[2].x + r[3].x,
             p.x * r[0].y + p.y * r[1].y + p.z * r[2].y + r[3].y,
             p.x * r[0].z + p.y * r[1].z + p.z * r[2].z + r[3].z, 1.0f };
}

// Angle in degrees between the directions (a, 0, depth) and (b, 0, depth).
float SpanDegrees(float a, float b, float depth)
{
    const float la = std::sqrt(a * a + depth * depth);
    const float lb = std::sqrt(b * b + depth * depth);
    const float cosine = std::clamp((a * b + depth * depth) / (la * lb), -1.0f, 1.0f);
    return std::acos(cosine) * 57.2957764f;
}

} // namespace

// @func 0x005AA998 RecordReflectionPassView
// NOTE: the face is clipped at local z = 0, while the camera is fitted to
// the rectangle at the box's top (local z = maximum), as on the console.
void RecordReflectionPassView(const agl::AglRenderTarget& view, agl::AglRenderTarget& target, const Vec4& plane,
                              ApeRenderObj& obj, ApeRenderPassSource* source, float farMargin)
{
    const ApeDef* def = obj.GetDef();
    if (!def)
        return;
    const Aabb& box = def->GetBounds();
    const Matrix34& world = obj.m_world;

    // The reflecting face in world space, clipped to the view.
    constexpr uint32_t kMaxPoints = 10;
    Vec3 polygon[2][kMaxPoints];
    const Vec3 face[4] = {
        { box.min.x, box.min.y, 0.0f, 0.0f },
        { box.max.x, box.min.y, 0.0f, 0.0f },
        { box.max.x, box.max.y, 0.0f, 0.0f },
        { box.min.x, box.max.y, 0.0f, 0.0f },
    };
    for (int i = 0; i < 4; ++i)
        Matrix34TransformPoint(polygon[0][i], face[i], world);
    uint32_t count = 4;
    int current = 0;
    for (const Vec4& frustumPlane : view.frustum.planes) {
        count = ClipPolygonToPlane(frustumPlane, polygon[current], count, polygon[current ^ 1]);
        current ^= 1;
        if (count == 0)
            return;
    }

    // Its extent on the face.
    float minX = FLT_MAX, minY = FLT_MAX, maxX = -FLT_MAX, maxY = -FLT_MAX;
    for (uint32_t i = 0; i < count; ++i) {
        Vec3 local = polygon[current][i];
        Matrix34InvTransformPointInPlace(local, world);
        minX = std::min(minX, local.x);
        minY = std::min(minY, local.y);
        maxX = std::max(maxX, local.x);
        maxY = std::max(maxY, local.y);
    }
    const float faceZ = box.max.z;
    Vec3 corners[4];
    const Vec3 localCorners[4] = {
        { minX, minY, faceZ, 0.0f },
        { maxX, minY, faceZ, 0.0f },
        { maxX, maxY, faceZ, 0.0f },
        { minX, maxY, faceZ, 0.0f },
    };
    for (int i = 0; i < 4; ++i)
        Matrix34TransformPoint(corners[i], localCorners[i], world);
    Vec3 center;
    const Vec3 localCenter = { (minX + maxX) * 0.5f, (minY + maxY) * 0.5f, faceZ, 0.0f };
    Matrix34TransformPoint(center, localCenter, world);

    // The camera mirrored in the plane looks along the mean direction of the
    // visible part's corners.
    const Vec3 eye = ReflectPoint(view.camera.translation, plane);
    Vec3 direction = { 0.0f, 0.0f, 0.0f, 0.0f };
    for (const Vec3& corner : corners) {
        const float length = Distance(corner, eye);
        direction.x += (corner.x - eye.x) / length;
        direction.y += (corner.y - eye.y) / length;
        direction.z += (corner.z - eye.z) / length;
    }
    const Vec3 lookTarget = { eye.x + direction.x * 0.25f, eye.y + direction.y * 0.25f,
                              eye.z + direction.z * 0.25f, 0.0f };
    const Vec3 up = ReflectVector(view.camera.yAxis, plane);
    Matrix44 lookAt = {};
    MatrixLookAt(lookAt, eye, lookTarget, up);

    // Field of view and aspect from the visible part seen from there.
    Matrix44 faceToCamera;
    Matrix44Mul(faceToCamera, ToMatrix44(world), lookAt);
    const float depth = TransformPoint44(lookTarget, lookAt).z;
    float left = FLT_MAX, right = -FLT_MAX, bottom = FLT_MAX, top = -FLT_MAX;
    for (int i = 0; i < 4; ++i) {
        const Vec3 local = { (i & 2) ? maxX : minX, (i & 1) ? maxY : minY, faceZ, 0.0f };
        const Vec4 p = TransformPoint44(local, faceToCamera);
        const float x = p.x * (depth / p.z);
        const float y = p.y * (depth / p.z);
        left = std::min(left, x);
        right = std::max(right, x);
        bottom = std::min(bottom, y);
        top = std::max(top, y);
    }
    const float horizontal = SpanDegrees(left, right, depth);
    const float vertical = SpanDegrees(bottom, top, depth);

    Matrix34 viewMatrix;
    viewMatrix.xAxis = { lookAt.rows[0].x, lookAt.rows[0].y, lookAt.rows[0].z, 0.0f };
    viewMatrix.yAxis = { lookAt.rows[1].x, lookAt.rows[1].y, lookAt.rows[1].z, 0.0f };
    viewMatrix.zAxis = { lookAt.rows[2].x, lookAt.rows[2].y, lookAt.rows[2].z, 0.0f };
    viewMatrix.translation = { lookAt.rows[3].x, lookAt.rows[3].y, lookAt.rows[3].z, 0.0f };
    target.SetViewMatrix(viewMatrix);
    target.SetNear(view.zNear);
    target.SetFar(farMargin + Distance(eye, center));
    target.SetAspect(horizontal / vertical);
    target.SetFov(std::clamp(vertical, 1.001f, 169.999f));
    target.clipPlane = plane;

    // The pass view: the main pass, drawing 'source' over the instance's box.
    // NOTE: the console writes view number n of bank b at record b + n of
    // the shared array; with the single view a frame has, that is the
    // bank's own record.
    ApeRenderPassTable& table = GetRenderPassTable();
    const uint32_t slot = table.bank + table.viewCounts[table.bank]++;
    if (slot >= 2)
        return;
    ApeRenderPassView& record = table.views[slot];
    record.passKey = 0;
    record.object = &obj;
    record.source = source;
    record.target = &target;
    record.boundsMin = box.min;
    record.boundsMax = box.max;
    record.transform = world;
}

namespace {

// 0x00F88958: the reflection passes are updated (on at start).
bool g_reflectionPassesEnabled = true;
// 0x01196981: set once a texture warp pass was in view. NOTE: no reader of
// it has been found.
bool g_warpPassSeen = false;

// @func 0x005AB5F0 SelectReflectionTexture
// The size the instance's face covers on the view's surface (the width of
// its projected rectangle times the surface width) picks the smallest
// texture of the pass that is still at least that wide (they are listed
// largest first).
agl::AglTexture* SelectReflectionTexture(agl::AglTexture* const* textures, uint32_t count, const ApeRenderObj& obj,
                                         const agl::AglRenderTarget& view)
{
    const Aabb& box = obj.GetDef()->GetBounds();
    Matrix44 faceToClip;
    Matrix44Mul(faceToClip, ToMatrix44(obj.m_world), view.viewProj);
    float minX = FLT_MAX, maxX = -FLT_MAX;
    for (int i = 0; i < 4; ++i) {
        const Vec3 corner = { (i & 2) ? box.max.x : box.min.x, (i & 1) ? box.max.y : box.min.y, 0.0f, 0.0f };
        Vec4 p{};
        Matrix44TransformPoint(p, corner, faceToClip);
        const float x = p.x / p.w;
        minX = std::min(minX, x);
        maxX = std::max(maxX, x);
    }
    const auto surfaceWidth = float(int32_t(view.surface->width));
    const auto covered = uint64_t(int64_t((maxX - minX) * surfaceWidth));
    const uint32_t wanted = covered > 1 ? uint32_t(covered) : 1u;

    uint32_t index = 0;
    while (index < count && textures[index]->width >= wanted)
        ++index;
    if (index > 0)
        --index;
    if (count > 0 && index > count - 1)
        index = count - 1;
    return textures[index];
}

// @func 0x005AA718 SetReflectionMaterial
// The material shows the reflection texture in slot 1 and gets the view
// projection it was rendered with in constants 3..18.
void SetReflectionMaterial(agl::AglMaterial* material, agl::AglTexture* texture, const Matrix44& viewProj)
{
    material->SetTexture(texture, 1);
    const float* m = &viewProj.rows[0].x;
    for (uint32_t i = 0; i < 16; ++i)
        *material->GetConstant(3 + i) = m[i];
}

} // namespace

void SetReflectionPassesEnabled(bool enabled)
{
    g_reflectionPassesEnabled = enabled;
}

bool AreReflectionPassesEnabled()
{
    return g_reflectionPassesEnabled;
}

// @func 0x005AB908 UpdateReflectionPass
// The mirror plane runs through the instance's bounds centre along its
// local z axis, facing the camera. A single sided material seen from
// behind shows default texture 5 instead. The far plane margin shrinks to
// a fifth between 40% and 100% of the pass's range.
void UpdateReflectionPass(agl::AglRenderTarget& view, ApeInstanceRenderPass& pass)
{
    ApeRenderObj* obj = pass.object;
    if (!obj || !obj->GetDef())
        return;
    const Vec3& eye = view.camera.translation;
    const Sphere& bounds = obj->m_worldBounds;
    const Vec3 toEye = { eye.x - bounds.x, eye.y - bounds.y, eye.z - bounds.z, 0.0f };
    const Vec3& axis = obj->m_world.zAxis;
    const float side = (axis.x * toEye.x + axis.y * toEye.y + axis.z * toEye.z) > 0.0f ? 1.0f : -1.0f;
    Vec4 plane = { axis.x * side, axis.y * side, axis.z * side, 0.0f };
    plane.w = -(plane.x * bounds.x + plane.y * bounds.y + plane.z * bounds.z);

    agl::AglMaterial* material = pass.material;
    // NOTE: the console also falls back when |side| < 0.01, which never
    // happens with a side of +-1.
    if (material->cullFrontFace != 0 && side < 0.0f) {
        material->SetTexture(agl::GetDefaultTexture(5), 1);
        return;
    }

    auto* target = static_cast<agl::AglRenderTarget*>(pass.target);
    target->SetTexture(SelectReflectionTexture(pass.textures, pass.textureCount, *obj, view));

    const float distance = std::sqrt(toEye.x * toEye.x + toEye.y * toEye.y + toEye.z * toEye.z);
    const float fade = std::clamp((distance - pass.range * 0.4f) / (pass.range - pass.range * 0.4f), 0.0f, 1.0f);
    const float farMargin = (1.0f - fade * 0.8f) * pass.farDistance;
    RecordReflectionPassView(view, *target, plane, *obj, pass.source, farMargin);
    SetReflectionMaterial(material, target->texture, target->viewProj);
}

// @func 0x005AC280 PrepareReflectionPasses
// Texture warp passes in view only raise a flag.
void PrepareReflectionPasses(agl::AglRenderTarget& view)
{
    ApeRenderPassTable& table = GetRenderPassTable();
    table.viewCounts[table.bank] = 0;
    if (!g_reflectionPassesEnabled)
        return;
    view.UpdateMatrices(false);
    const Vec3& eye = view.camera.translation;
    for (uint32_t i = 0; i < table.passCount; ++i) {
        ApeInstanceRenderPass& pass = table.passes[i];
        ApeRenderObj* obj = pass.object;
        if (!obj || !obj->GetDef())
            continue;
        const Sphere& bounds = obj->m_worldBounds;
        const float dx = eye.x - bounds.x, dy = eye.y - bounds.y, dz = eye.z - bounds.z;
        if (dx * dx + dy * dy + dz * dz > pass.range * pass.range)
            continue;
        const Aabb& box = obj->GetDef()->GetBounds();
        const float halfExtents[3] = { (box.max.x - box.min.x) * 0.5f, (box.max.y - box.min.y) * 0.5f,
                                       (box.max.z - box.min.z) * 0.5f };
        const Vec3 center = { bounds.x, bounds.y, bounds.z, 0.0f };
        if (!agl::FrustumIntersectsBox(view.frustum, center, halfExtents, obj->m_world))
            continue;
        if (pass.kind != 0) {
            g_warpPassSeen = true;
            continue;
        }
        UpdateReflectionPass(view, pass);
    }
}

// @func 0x005A5864 ClearCameraInstanceList
// NOTE: the list this frees (0x01193088) is the level's particle cull
// boxes (ApeVisibility.h, GetLevelCullBoxes); the camera instance vector
// is the older reading of it and is cleared as well.
void ClearCameraInstanceList()
{
    std::vector<ApeCameraInstance*>().swap(CameraInstanceList());
    ApeLevelCullBoxes& cullBoxes = GetLevelCullBoxes();
    std::vector<ApeWorldCullBox>().swap(cullBoxes.boxes);
}

} // namespace world
} // namespace ape

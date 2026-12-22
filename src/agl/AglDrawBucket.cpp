// openTIT - Draw buckets and the per-item draw loop (0x00512940-0x00513984).
#include "agl/AglDrawBucket.h"
#include "agl/AglInit.h"
#include "agl/AglDisplay.h"

#include "agl/AglResources.h"
#include "agl/AglShaderClass.h"
#include "agl/AglState.h"
#include "agl/AglTexture.h"
#include "ape/math/ApeMatrixOps.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace agl {

namespace {

AglItemDrawState g_itemDraw;
uint32_t g_bucketDrawCounter = 0;   // 0x010C5A6C

// Last fixed-function state applied from a material or from the draw list
// (0x010DD598: blend word, 0x010DD5A0: depth word with the cull face at
// 0x010DD5A4). A material whose state matches is not applied again.
struct MaterialStateCache {
    bool blendValid = false;
    bool blendEnable = false;
    gpu::BlendFactor blendSrc = gpu::BlendFactor::One;
    gpu::BlendFactor blendDst = gpu::BlendFactor::Zero;
    gpu::BlendEquation blendEquation = gpu::BlendEquation::Add;

    bool depthValid = false;
    bool depthWrite = false;
    gpu::CompareFunc depthFunc = gpu::CompareFunc::LEqual;
    uint16_t cullFrontFace = 0;
};
MaterialStateCache g_materialCache;

void EmitBlendState(bool enable, gpu::BlendFactor src, gpu::BlendFactor dst, gpu::BlendEquation equation)
{
    gpu::CommandList& cmd = Cmd();
    cmd.SetBlendEnable(enable);
    if (enable) {
        cmd.SetBlendFunc(src, dst, src, dst);
        cmd.SetBlendEquation(equation, equation);
    }
}

void EmitDepthState(gpu::CompareFunc func, bool write)
{
    gpu::CommandList& cmd = Cmd();
    const bool depthEnabled = GetRenderState().depthEnabled;
    cmd.SetDepthTestEnable(depthEnabled);
    cmd.SetDepthFunc(func);
    cmd.SetDepthMask(write && depthEnabled);
}

void EmitCullState(uint16_t cullFrontFace)
{
    gpu::CommandList& cmd = Cmd();
    if (cullFrontFace == 0) {
        cmd.SetCullFaceEnable(false);
        return;
    }
    cmd.SetCullFaceEnable(true);
    // The value names the face that is culled; the front face is the other one.
    const bool cullCw = cullFrontFace == static_cast<uint16_t>(gpu::FrontFace::CW);
    cmd.SetFrontFace(cullCw ? gpu::FrontFace::CCW : gpu::FrontFace::CW);
}

void EndCurrentTechnique()
{
    if (g_itemDraw.technique)
        g_itemDraw.technique->End(nullptr);
}

} // namespace

AglItemDrawState& GetItemDrawState()
{
    return g_itemDraw;
}

void InvalidateMaterialStateCache()
{
    g_materialCache.blendValid = false;
    g_materialCache.depthValid = false;
}

void SetBlendStateCached(bool enable, gpu::BlendFactor src, gpu::BlendFactor dst, gpu::BlendEquation equation)
{
    EmitBlendState(enable, src, dst, equation);
    MaterialStateCache& c = g_materialCache;
    c.blendValid = true;
    c.blendEnable = enable;
    c.blendSrc = src;
    c.blendDst = dst;
    c.blendEquation = equation;
}

void SetDepthStateCached(gpu::CompareFunc func, bool write)
{
    EmitDepthState(func, write);
    MaterialStateCache& c = g_materialCache;
    c.depthValid = true;
    c.depthFunc = func;
    c.depthWrite = write;
}

void SetCullStateCached(uint16_t cullFrontFace)
{
    EmitCullState(cullFrontFace);
    g_materialCache.cullFrontFace = cullFrontFace;
}

// NOTE: equivalent of the program binding in the material apply function
// 0x0079CD0C (outside this range): the technique's vertex program block is
// called when it changes and its fragment program is committed with the
// next draw.
void BindTechniquePrograms(const AglShader* technique)
{
    AglRenderState& st = GetRenderState();
    AglVertexProgram* vp = technique->vertexProgram;
    if (st.vertexProgram != vp) {
        st.boundVertexBuffer = nullptr;
        st.vertexProgram = vp;
        if (vp && st.vertexProgramBlock != &vp->commands) {
            st.vertexProgramBlock = &vp->commands;
            Cmd().Call(vp->commands);
        }
    }
    if (st.fragmentProgram != technique->fragmentProgram) {
        st.fragmentProgramDirty = true;
        st.fragmentProgram = technique->fragmentProgram;
    }
}

// Fixed-function state of a material, the technique's programs, then the
// technique's own set-up.
// The material's textures go to units 0.. with their own sampling; then the
// technique's programs are bound and it sets up the material.
// @func 0x0079CD0C ApplyMaterial
void ApplyMaterial(AglMaterial* material, AglTechnique* technique)
{
    if (material->anim)
        material->anim->Update();
    MaterialStateCache& c = g_materialCache;
    if (!c.blendValid || c.blendEnable != material->blendEnable || c.blendSrc != material->blendSrc ||
        c.blendDst != material->blendDst || c.blendEquation != material->blendEquation)
        SetBlendStateCached(material->blendEnable, material->blendSrc, material->blendDst, material->blendEquation);
    if (!c.depthValid || c.depthFunc != material->depthFunc || c.depthWrite != material->depthTest ||
        c.cullFrontFace != material->cullFrontFace) {
        SetDepthStateCached(material->depthFunc, material->depthTest);
        SetCullStateCached(material->cullFrontFace);
    }
    for (int unit = material->textureCount - 1; unit >= 0; --unit) {
        if (const AglTexture* texture = material->textures[unit])
            BindTextureSampling(*texture, uint32_t(unit));
    }
    if (!technique && material->shaderClass && material->shaderClass->GetTechniqueCount() != 0)
        technique = material->shaderClass->GetTechnique(0);
    if (!technique)
        return;
    BindTechniquePrograms(technique);
    technique->BeginMaterial(material);
}

uint32_t BucketDrawCounter()
{
    return g_bucketDrawCounter;
}

// @func 0x00512940 FrameCopyImage
const AglTextureImage* FrameCopyImage()
{
    static uint32_t s_copiedAt = 0;                       // 0x00F670DC
    static const AglTextureImage* s_copy = nullptr;       // 0x00F670E0
    if (s_copiedAt != g_bucketDrawCounter) {
        s_copiedAt = g_bucketDrawCounter;
        s_copy = CopyFrameToDisplayImage();
    }
    return s_copy;
}

// @func 0x005131E8 AglRenderCallbackList::Insert
void AglRenderCallbackList::Insert(void (*fn)(void*), void* arg, uint32_t pass, int8_t priority)
{
    int slot = count;
    while (slot > 0 && entries[slot - 1].priority > priority) {
        if (slot < kMax)
            entries[slot] = entries[slot - 1];
        --slot;
    }
    if (slot >= kMax)
        return;   // NOTE: the console does not check the capacity
    entries[slot].fn = fn;
    entries[slot].arg = arg;
    entries[slot].pass = pass;
    entries[slot].priority = priority;
    ++count;
}

// @func 0x005132D8 AglRenderCallbackList::Run
void AglRenderCallbackList::Run() const
{
    const AglRenderTarget* view = GetRenderingView();
    for (uint8_t i = 0; i < count; ++i) {
        const AglRenderCallback& cb = entries[i];
        if (!cb.fn || !view || view->pass != cb.pass)
            continue;
        cb.fn(cb.arg);
        InvalidateMaterialStateCache();
    }
}

// @func 0x00512C30 DrawRenderItem
void DrawRenderItem(AglRenderItem* item)
{
    AglMaterial* material = item->material;
    if (!material->shaderClass)
        return;   // its shader class never loaded (no shader package)
    AglTechnique* technique = material->shaderClass->SelectTechnique(material, item);
    if (const AglRenderTarget* view = GetRenderingView()) {
        if (view->techniqueOverride)
            technique = view->techniqueOverride;
    }
    if (g_itemDraw.technique != technique) {
        EndCurrentTechnique();
        g_itemDraw.material = nullptr;
        g_itemDraw.field_8 = 0;
        g_itemDraw.technique = technique;
    }
    if (g_itemDraw.material != material) {
        if (g_itemDraw.material)
            EndCurrentTechnique();
        g_itemDraw.material = material;
        ApplyMaterial(material, technique);
    }
    technique->Draw(item);
}

// @func 0x00512EF4 BeginBucketDraw
void BeginBucketDraw(uint8_t writeMask)
{
    gpu::CommandList& cmd = Cmd();
    AglRenderState& st = GetRenderState();
    cmd.SetStencilTestEnable(true);
    AglStencilState& front = st.stencilFront;
    front.fail = gpu::StencilOp::Keep;
    front.depthFail = gpu::StencilOp::Keep;
    front.depthPass = gpu::StencilOp::Replace;
    front.func = gpu::CompareFunc::Always;
    front.ref = 0;
    front.mask = 0;
    front.writeMask = writeMask;
    cmd.SetStencilOp(front.fail, front.depthFail, front.depthPass);
    cmd.SetStencilMask(front.writeMask);
    cmd.SetStencilFunc(front.func, front.ref, front.mask);
    AglItemStencil& stencil = GetItemStencil();
    stencil.ref = 0;
    stencil.writeMask = writeMask;
}

// @func 0x00512DA0 EndBucketDraw
void EndBucketDraw()
{
    EndCurrentTechnique();
    g_itemDraw = AglItemDrawState();

    gpu::CommandList& cmd = Cmd();
    AglRenderState& st = GetRenderState();
    cmd.SetStencilTestEnable(false);
    AglStencilState& front = st.stencilFront;
    front.fail = front.depthFail = front.depthPass = gpu::StencilOp::Keep;
    front.func = gpu::CompareFunc::Always;
    front.ref = 0;
    front.mask = 0;
    front.writeMask = 0;
    cmd.SetStencilOp(front.fail, front.depthFail, front.depthPass);
    cmd.SetStencilMask(front.writeMask);
    cmd.SetStencilFunc(front.func, front.ref, front.mask);
    AglItemStencil& stencil = GetItemStencil();
    stencil.ref = 0;
    stencil.writeMask = 0;
}

AglDrawBucket::AglDrawBucket(uint32_t capacity, const char* name) : m_name(name), m_capacity(capacity)
{
    m_items.reserve(capacity);
}

void AglDrawBucket::SetCapacity(uint32_t capacity)
{
    m_capacity = capacity;
    m_items.reserve(capacity + 1);   // room for the terminator
}

// @func 0x0079ECC4 AglDrawBucket::~AglDrawBucket
// @func 0x007A108C AglDrawBucket::~AglDrawBucket (deleting)
// The bucket subclasses of the console (vtables 0x00B23410, 0x00B23434,
// 0x00B23458, 0x00B23480, 0x00B23CA8) add nothing to the destructor; their
// copies only release the item storage like the base class.
// @func 0x0079C260 AglDrawBucket::~AglDrawBucket (subclass 0x00B23410)
// @func 0x0079C2B4 AglDrawBucket::~AglDrawBucket (subclass 0x00B23434)
// @func 0x0079C308 AglDrawBucket::~AglDrawBucket (subclass 0x00B23458)
// @func 0x0079C3B0 AglDrawBucket::~AglDrawBucket (subclass 0x00B23480)
// @func 0x0079C35C AglDrawBucket::~AglDrawBucket (subclass 0x00B23CA8)
// @func 0x007A1210 AglDrawBucket::~AglDrawBucket (deleting, subclass 0x00B23410)
// @func 0x007A1380 AglDrawBucket::~AglDrawBucket (deleting, subclass 0x00B23434)
// @func 0x007A14F0 AglDrawBucket::~AglDrawBucket (deleting, subclass 0x00B23458)
// @func 0x007A155C AglDrawBucket::~AglDrawBucket (deleting, subclass 0x00B23480)
// @func 0x007A15C8 AglDrawBucket::~AglDrawBucket (deleting, subclass 0x00B23CA8)
AglDrawBucket::~AglDrawBucket() = default;

// @func 0x007A1080 AglDrawBucket::Clear
void AglDrawBucket::Clear()
{
    m_items.clear();
}

// @func 0x0051384C AglDrawBucket::Add
void AglDrawBucket::Add(AglRenderItem* item, uint32_t key)
{
    m_items.push_back({ key, item });
}

// @func 0x00513868 AglDrawBucket::AddItem
void AglDrawBucket::AddItem(AglRenderItem* item, uint32_t /*requestKey*/)
{
    m_items.push_back({ 0, item });
}

// Key of an opaque item (most significant first): 6 bits of distance from
// the camera in half units, capped by the view's light limit, 12 bits of the
// material's sort key, 8 bits of its texture's serial and 6 bits of the
// mesh serial.
// NOTE: the console takes the square root with the bit trick (half the
// exponent of the double); std::sqrt picks the same steps up to rounding at
// their edges.
// @func 0x007A1120 AglOpaqueBucket::AddItem
void AglOpaqueBucket::AddItem(AglRenderItem* item, uint32_t /*requestKey*/)
{
    const ape::Vec3& eye = GetViewConstants().viewRotationT.translation;
    const float dx = item->position[0] - eye.x;
    const float dy = item->position[1] - eye.y;
    const float dz = item->position[2] - eye.z;
    const float distanceSq = dx * dx + dy * dy + dz * dz;
    const float distance = distanceSq >= 1e-5f ? std::sqrt(distanceSq) : 0.0f;
    const float step = std::min(distance * 2.0f, GetViewLightLimit());

    const uint32_t key = (uint32_t(int32_t(step)) << 26) |
                         ((uint32_t(item->material->sortKey) << 14) & 0x03FFC000u) |
                         ((uint32_t(item->material->textureSortKey) << 6) & 0x00003FC0u) |
                         (item->geometry->serial & 0x3Fu);
    m_items.push_back({ key, item });
}

// Key of a blended item: its view space depth (negative in front of the
// camera) moved by half a unit per step of the request's sort bias, in
// thousandths, so that farther items get smaller keys and draw first.
// The console has two identical copies (the second for the ZTranslucent
// bucket; the first is also used by the UI bucket's class).
// @func 0x007A1290 AglTranslucentBucket::AddItem
// @func 0x007A1400 AglZTranslucentBucket::AddItem
void AglTranslucentBucket::AddItem(AglRenderItem* item, uint32_t requestKey)
{
    const ape::Matrix34& view = GetViewConstants().view;
    const float* p = item->position;
    const float depth = view.xAxis.z * p[0] + view.yAxis.z * p[1] + view.zAxis.z * p[2] + view.translation.z;
    const int8_t sortBias = int8_t((requestKey >> 8) & 0xFF);
    const int32_t units = int32_t((float(sortBias) * 0.5f + depth - 50.0f) * -1000.0f);
    m_items.push_back({ 0x00FFFFFFu - uint32_t(units), item });
}

// @func 0x0051300C AglDrawBucket::Terminate
void AglDrawBucket::Terminate()
{
    m_items.push_back({ 0xFFFFFFFFu, nullptr });
}

// @func 0x00513894 AglDrawBucket::Sort
void AglDrawBucket::Sort()
{
    const uint32_t count = Count();
    m_peakCount = std::max(m_peakCount, count);
    if (count > m_capacity) {
        Clear();
        return;
    }
    if (count == 0)
        return;
    if (count <= 0x200) {
        // NOTE: the console sorts small buckets with its pair sort
        // (0x0056A81C, 32-bit values); any sort by key gives the same draws.
        std::sort(m_items.begin(), m_items.end(),
                  [](const AglBucketEntry& a, const AglBucketEntry& b) { return a.key < b.key; });
    } else {
        RadixSort();
    }
}

// @func 0x00513394 AglDrawBucket::RadixSort
void AglDrawBucket::RadixSort()
{
    const size_t count = m_items.size();
    std::vector<AglBucketEntry> scratch(count);
    std::vector<AglBucketEntry>* from = &m_items;
    std::vector<AglBucketEntry>* to = &scratch;
    // Four counting-sort passes, least significant key byte first.
    for (int pass = 0; pass < 4; ++pass) {
        const int shift = pass * 8;
        uint32_t histogram[256] = {};
        for (const AglBucketEntry& e : *from)
            ++histogram[(e.key >> shift) & 0xFF];
        uint32_t offset[256];
        uint32_t running = 0;
        for (int b = 0; b < 256; ++b) {
            offset[b] = running;
            running += histogram[b];
        }
        for (const AglBucketEntry& e : *from)
            (*to)[offset[(e.key >> shift) & 0xFF]++] = e;
        std::swap(from, to);
    }
    // After an even number of passes the result is back in m_items.
}

// @func 0x00513984 AglDrawBucket::Draw
void AglDrawBucket::Draw()
{
    if (m_flags & 0x80)
        return;
    m_before.Run();
    if (!m_items.empty() && m_items.front().item) {
        ++g_bucketDrawCounter;
        BeginBucketDraw(m_stencilWriteMask);
        for (const AglBucketEntry& entry : m_items) {
            if (!entry.item)
                break;   // terminator
            DrawRenderItem(entry.item);
        }
        EndBucketDraw();
    }
    m_after.Run();
}

// @func 0x00514074 AglZTranslucentBucket::Draw
void AglZTranslucentBucket::Draw()
{
    if (m_flags & 0x80)
        return;
    RunBeforeCallbacks();
    if (HasItems())
        DrawWithDepthPrepass();
    RunAfterCallbacks();
}

namespace {

// Ends the technique of the last item drawn and forgets the material and
// technique, so the next item applies its own again.
void ResetItemDrawState()
{
    EndCurrentTechnique();
    g_itemDraw = AglItemDrawState();
}

// Item loop of the depth-only passes: the technique 'material' picks for each
// item (programs bound when they change), the item's clip matrix in vertex
// constants 0-3, then the mesh.
template <class DrawMesh>
void DrawItemsWithMaterial(const AglBucketEntry* first, const AglBucketEntry* last, AglMaterial* material,
                           DrawMesh drawMesh)
{
    for (const AglBucketEntry* entry = first; entry != last; ++entry) {
        AglRenderItem* item = entry->item;
        if (!material->shaderClass)
            return;
        AglTechnique* technique = material->shaderClass->SelectTechnique(material, item);
        BindTechniquePrograms(technique);
        UploadWorldViewProj(item, 0);
        drawMesh(item);
    }
}

} // namespace

// @func 0x00513B78 AglZTranslucentBucket::DrawWithDepthPrepass
// The items are taken in runs of equal keys. Each run is first drawn with
// colour writes, blending and alpha test off and depth writes on (when a
// depth target is bound), back faces culled, through the third built-in
// material; then its items are drawn normally, so that only their nearest
// surfaces blend into the frame.
void AglZTranslucentBucket::DrawWithDepthPrepass()
{
    AglMaterial* depthMaterial = GetBuiltinMaterial(2);
    const AglBucketEntry* run = m_items.data();
    while (run->item) {
        const AglBucketEntry* runEnd = run + 1;
        while (runEnd->item && runEnd->key == run->key)
            ++runEnd;

        gpu::CommandList& cmd = Cmd();
        const bool depthEnabled = GetRenderState().depthEnabled;
        cmd.SetColorMask(0);
        cmd.SetDepthTestEnable(depthEnabled);
        cmd.SetDepthFunc(gpu::CompareFunc::LEqual);
        cmd.SetDepthMask(depthEnabled);
        cmd.SetCullFaceEnable(true);
        cmd.SetFrontFace(gpu::FrontFace::CCW);
        cmd.SetAlphaTestEnable(false);
        cmd.SetBlendEnable(false);
        DrawItemsWithMaterial(run, runEnd, depthMaterial,
                              [](AglRenderItem* item) { item->geometry->DrawDepthPrepass(item); });
        cmd.SetColorMask(gpu::kColorMask_All);
        InvalidateRenderState();

        for (const AglBucketEntry* entry = run; entry != runEnd; ++entry)
            DrawRenderItem(entry->item);
        ResetItemDrawState();
        run = runEnd;
    }
}

// @func 0x00514B0C AglScreenEffectBucket::Draw
void AglScreenEffectBucket::Draw()
{
    const AglRenderTarget* view = GetRenderingView();
    if (!view || !(view->field_100 & 8) || (m_flags & 0x80))
        return;
    RunBeforeCallbacks();
    if (HasItems()) {
        DrawMask();
        DrawItems();
    }
    RunAfterCallbacks();
}

// @func 0x00514200 AglScreenEffectBucket::DrawMask
// Destination alpha is cleared, then every item writes 'maskColor' into it
// (alpha writes only, no blending, no depth writes) through the first
// built-in material.
void AglScreenEffectBucket::DrawMask()
{
    ClearTargets(1.0f, gpu::kClear_A, 0, 0, 0xFF);
    gpu::CommandList& cmd = Cmd();
    cmd.SetColorMask(gpu::kColorMask_A);
    cmd.SetBlendEnable(false);
    cmd.SetDepthMask(false);
    cmd.SetVertexProgramConstants(4, 4, &maskColor.x);

    std::vector<AglBucketEntry>::const_iterator end = m_items.begin();
    while (end != m_items.end() && end->item)
        ++end;
    DrawItemsWithMaterial(m_items.data(), m_items.data() + (end - m_items.begin()), GetBuiltinMaterial(0),
                          [](AglRenderItem* item) { item->geometry->Draw(item); });

    cmd.SetColorMask(gpu::kColorMask_All);
    InvalidateRenderState();
}

namespace {

// A screen rectangle in pixels.
struct ScreenRect {
    int32_t x0, y0, x1, y1;
};
constexpr uint32_t kMaxCopyRects = 96;

} // namespace

// @func 0x005145C0 ItemScreenRect
// Screen rectangle (in pixels) of the bounding sphere of an item's mesh;
// all zero when the sphere has no size.
void ItemScreenRect(const AglRenderItem* item, float* x0, float* y0, float* x1, float* y1)
{
    const ape::Matrix34 world = ItemMatrix(item);
    const AglSubMesh* mesh = item->geometry;
    const ape::Vec3 localCentre = { mesh->boundCenter[0], mesh->boundCenter[1], mesh->boundCenter[2], 0.0f };
    ape::Vec3 centre;
    ape::Matrix34TransformPoint(centre, localCentre, world);
    ape::Vec3 scale;
    ape::Matrix34GetScale(world, scale);
    const float radius = std::max(std::max(scale.x, scale.y), scale.z) * mesh->boundRadius;
    if (radius == 0.0f) {
        *x0 = *y0 = *x1 = *y1 = 0.0f;
        return;
    }
    const ape::Vec4 sphere = { centre.x, centre.y, centre.z, radius };
    ape::SphereScreenRect(sphere, GetViewConstants().view, GetRenderingView()->projection, x0, y0, x1, y1);
    const float width = float(GetDisplaySettings().width);
    const float height = float(GetDisplaySettings().height);
    *x0 *= width;
    *y0 *= height;
    *x1 *= width;
    *y1 *= height;
}

// @func 0x00514838 AglScreenEffectBucket::DrawItems
// The frame behind the items is copied into the frame copy texture: only the
// screen rectangles of the items when they cover at most 90% of the screen
// (and there are at most 96 of them), the whole frame otherwise. Then the
// items are drawn reading it.
void AglScreenEffectBucket::DrawItems()
{
    ++g_bucketDrawCounter;
    ScreenRect rects[kMaxCopyRects] = {};
    uint32_t rectCount = 0;
    float coveredArea = 0.0f;
    bool copyAll = false;
    for (const AglBucketEntry& entry : m_items) {
        if (!entry.item)
            break;
        float x0, y0, x1, y1;
        ItemScreenRect(entry.item, &x0, &y0, &x1, &y1);
        if (!(x1 > x0 && y1 > y0))
            continue;
        if (rectCount == kMaxCopyRects) {
            copyAll = true;
            break;
        }
        rects[rectCount++] = { int32_t(x0), int32_t(y0), int32_t(x1), int32_t(y1) };
        coveredArea += (x1 - x0) * (y1 - y0);
    }
    const AglDisplaySettings& display = GetDisplaySettings();
    const double screenArea = double(uint32_t(display.width) * uint32_t(display.height));
    if (copyAll || coveredArea > screenArea * 0.9) {
        FrameCopyImage();
    } else {
        const AglTextureImage* image = GetDisplayImage();
        const AglSurface* source = GetFrameColorSurface();
        for (uint32_t i = 0; i < rectCount; ++i) {
            const ScreenRect& r = rects[i];
            CopySurfaceRect(image, source, r.x0, r.y0, uint32_t(r.x1 - r.x0), uint32_t(r.y1 - r.y0));
        }
    }

    for (const AglBucketEntry& entry : m_items) {
        if (!entry.item)
            break;
        DrawRenderItem(entry.item);
    }
    EndBucketDraw();
}

} // namespace agl

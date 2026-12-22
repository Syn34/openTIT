// openTIT - Building render items for the scene's draw buckets.
#include "agl/AglRenderQueue.h"

#include "agl/AglDrawBucket.h"
#include "agl/AglInit.h"
#include "agl/AglOutline.h"
#include "agl/AglResources.h"
#include "agl/AglShaderClass.h"
#include "ape/core/ApeString.h"

#include "crt/libc/Libc.h"

#include <algorithm>
#include <cmath>

#include <cstring>
#include <memory>
#include <new>
#include <vector>

namespace agl {

namespace {

// Bump allocator over a list of blocks; Reset keeps the blocks for reuse.
class ScratchArena {
public:
    void* Alloc(size_t size)
    {
        size = (size + 15) & ~size_t(15);
        if (m_block >= m_blocks.size() || m_used + size > m_blocks[m_block].size) {
            NextBlock(size);
        }
        Block& block = m_blocks[m_block];
        void* p = block.data.get() + m_used;
        m_used += size;
        return p;
    }

    // Bytes handed out since the last Reset (blocks skipped at the end of a
    // block count as used).
    size_t BytesUsed() const
    {
        size_t used = m_used;
        for (size_t i = 0; i < m_block && i < m_blocks.size(); ++i)
            used += m_blocks[i].size;
        return used;
    }

    bool Contains(const void* p) const
    {
        const auto* bytes = static_cast<const uint8_t*>(p);
        for (size_t i = 0; i <= m_block && i < m_blocks.size(); ++i) {
            const Block& block = m_blocks[i];
            if (bytes >= block.data.get() && bytes < block.data.get() + block.size)
                return true;
        }
        return false;
    }

    void Reset()
    {
        m_block = 0;
        m_used = 0;
    }

    // Returns every block.
    void Free()
    {
        m_blocks.clear();
        Reset();
    }

private:
    struct Block {
        std::unique_ptr<uint8_t[]> data;
        size_t size = 0;
    };
    static constexpr size_t kBlockSize = 256 * 1024;

    void NextBlock(size_t need)
    {
        if (m_block < m_blocks.size())
            ++m_block;
        // Reuse the next block when it is big enough, otherwise put a new one there.
        while (m_block < m_blocks.size() && m_blocks[m_block].size < need)
            ++m_block;
        if (m_block >= m_blocks.size()) {
            Block block;
            block.size = need > kBlockSize ? need : kBlockSize;
            static_assert(__STDCPP_DEFAULT_NEW_ALIGNMENT__ >= 16, "vectors are kept in these blocks");
            block.data.reset(new uint8_t[block.size]);
            m_blocks.push_back(std::move(block));
            m_block = m_blocks.size() - 1;
        }
        m_used = 0;
    }

    std::vector<Block> m_blocks;
    size_t m_block = 0;
    size_t m_used = 0;
};

ScratchArena g_frameScratch[2];
int g_frameScratchIndex = 0;

AglDrawBucket* g_sceneBuckets[kMaxSceneBuckets] = {};   // 0x010DDA90
int g_sceneBucketCount = 0;                               // 0x010DDA8C

} // namespace

void* FrameScratchAlloc(size_t size)
{
    return g_frameScratch[g_frameScratchIndex].Alloc(size);
}

bool FrameScratchContains(const void* p)
{
    return g_frameScratch[g_frameScratchIndex].Contains(p);
}

void FlipFrameScratch()
{
    g_frameScratchIndex ^= 1;
    g_frameScratch[g_frameScratchIndex].Reset();
}

// @func 0x0050CC10 ReportRenderBufferUse
// End of render frame statistics of the frame scratch: the peak use, with
// a message each time it grows by another 32 KB.
// NOTE: the console also checks its second, IO mapped scratch ("Vertex
// Buffer") and flips the scratch halves here; the PC has no second scratch
// and flips in BeginRenderFrame.
void ReportRenderBufferUse()
{
    static uint32_t peak = 0;   // 0x010DD71C
    const uint32_t used = uint32_t(g_frameScratch[g_frameScratchIndex].BytesUsed());
    if ((used >> 15) > (peak >> 15)) {
        const int32_t freeBytes = int32_t(FrameScratchCapacity()) - int32_t(used) - 0x8000;
        crt::Printf("AglRenderBuffer: DataBuffer: Peak: %5dk Free:%5d\n", int(used >> 10), int(freeBytes >> 10));
    }
    peak = std::max(peak, used);
}

void ReleaseFrameScratch()
{
    for (ScratchArena& arena : g_frameScratch)
        arena.Free();
    g_frameScratchIndex = 0;
}

// @func 0x004FD1E0 AllocRenderStack
// NOTE: the console takes these blocks from the render thread's stack
// allocator (0x010DD718), which is reset at every BeginRender; frame
// scratch memory lives longer, which is harmless.
void* AllocRenderStack(size_t size)
{
    return FrameScratchAlloc(size);
}

const void* KeepForFrame(const void* data, size_t size)
{
    if (FrameScratchContains(data))
        return data;
    void* copy = FrameScratchAlloc(size);
    std::memcpy(copy, data, size);
    return copy;
}

// @func 0x0050CD58 SetDrawBonePalette
void SetDrawBonePalette(AglDrawParams& params, const ape::Matrix34* bones, uint32_t count)
{
    // The draw is placed at the first bone (the skeleton root moves the
    // instance) and the palette is expressed relative to it.
    const ape::Vec3 root = bones[0].translation;
    ape::Matrix34& m = params.matrix;
    m.translation.x += root.x * m.xAxis.x + root.y * m.yAxis.x + root.z * m.zAxis.x;
    m.translation.y += root.x * m.xAxis.y + root.y * m.yAxis.y + root.z * m.zAxis.y;
    m.translation.z += root.x * m.xAxis.z + root.y * m.yAxis.z + root.z * m.zAxis.z;

    // One transposed 3x4 matrix per bone (rows: x, y, z with the bone's
    // translation from the root in the fourth column).
    auto* palette = static_cast<float*>(FrameScratchAlloc(size_t(count) * 12 * sizeof(float)));
    params.bonePalette = palette;
    params.boneCount = uint8_t(count);
    for (uint32_t i = 0; i < count; ++i) {
        const ape::Matrix34& bone = bones[i];
        float* out = palette + size_t(i) * 12;
        out[0] = bone.xAxis.x;
        out[1] = bone.yAxis.x;
        out[2] = bone.zAxis.x;
        out[3] = bone.translation.x - root.x;
        out[4] = bone.xAxis.y;
        out[5] = bone.yAxis.y;
        out[6] = bone.zAxis.y;
        out[7] = bone.translation.y - root.y;
        out[8] = bone.xAxis.z;
        out[9] = bone.yAxis.z;
        out[10] = bone.zAxis.z;
        out[11] = bone.translation.z - root.z;
    }
}

// @func 0x0079D6F8 BuildRenderItem
AglRenderItem* BuildRenderItem(AglSubMesh* mesh, AglMaterial* material, const AglDrawParams& params)
{
    auto* item = new (FrameScratchAlloc(sizeof(AglRenderItem))) AglRenderItem();
    const ape::Matrix34& m = params.matrix;
    const ape::Vec3* rows[4] = {&m.xAxis, &m.yAxis, &m.zAxis, &m.translation};
    float* out[4] = {item->axisX, item->axisY, item->axisZ, item->position};
    for (int i = 0; i < 4; ++i) {
        out[i][0] = rows[i]->x;
        out[i][1] = rows[i]->y;
        out[i][2] = rows[i]->z;
    }
    item->geometry = mesh;
    item->material = material;
    item->lights = params.lightSet;
    item->bonePalette = params.bonePalette;
    std::memcpy(item->field_48, params.tint, sizeof(item->field_48));
    item->lightMask = 0;
    item->flags = uint8_t(params.itemFlags & 0xE0);
    item->field_47 = int8_t(params.alpha);
    item->field_46 = params.boneCount;
    item->field_40 = nullptr;
    if (params.extraData) {
        item->field_40 = KeepForFrame(params.extraData, params.extraSize);
        item->flags |= ItemExtraSizeBits(params.extraSize);
    }
    return item;
}

namespace {

// Rows of the inverse rotation (the transpose, for an orthonormal matrix).
struct InverseRotation {
    ape::Vec3 rows[3];
    explicit InverseRotation(const ape::Matrix34& m)
        : rows{ { m.xAxis.x, m.yAxis.x, m.zAxis.x, 0.0f },
                { m.xAxis.y, m.yAxis.y, m.zAxis.y, 0.0f },
                { m.xAxis.z, m.yAxis.z, m.zAxis.z, 0.0f } }
    {
    }
    // World direction into object space.
    ape::Vec3 Apply(const float v[3]) const
    {
        return { v[0] * rows[0].x + v[1] * rows[1].x + v[2] * rows[2].x,
                 v[0] * rows[0].y + v[1] * rows[1].y + v[2] * rows[2].y,
                 v[0] * rows[0].z + v[1] * rows[1].z + v[2] * rows[2].z, 0.0f };
    }
};

void SetVec4(float out[4], float x, float y, float z, float w)
{
    out[0] = x;
    out[1] = y;
    out[2] = z;
    out[3] = w;
}

// Direction towards a directional light, normalised, from the direction it
// shines in (world space) moved into object space.
void TowardsLight(const InverseRotation& toObject, const float direction[4], float out[4], float w)
{
    const ape::Vec3 d = toObject.Apply(direction);
    const float inv = 1.0f / std::sqrt(d.x * d.x + d.y * d.y + d.z * d.z);
    SetVec4(out, -d.x * inv, -d.y * inv, -d.z * inv, w);
}

constexpr uint8_t kLightType_Directional = 1;
constexpr uint8_t kLightType_Point = 2;

} // namespace

// @func 0x0079D920 BuildDrawLightSet
void BuildDrawLightSet(AglDrawParams& params)
{
    const AglLight* light = params.light;
    if (!light)
        return;
    auto* set = new (FrameScratchAlloc(sizeof(AglLightSet))) AglLightSet();
    params.lightSet = set;

    const InverseRotation toObject(params.matrix);
    const ape::Vec3& t = params.matrix.translation;
    const float negT[3] = { -t.x, -t.y, -t.z };
    const ape::Vec3 offset = toObject.Apply(negT);

    // Slot 0 of the selection is the main directional light.
    SetVec4(set->ambient, light->ambient[0], light->ambient[1], light->ambient[2], 1.0f);
    set->variant = 0;
    SetVec4(set->directionalColor, light->color[0][0], light->color[0][1], light->color[0][2], 1.0f);
    TowardsLight(toObject, light->position[0], set->direction, light->attenuation[0][3]);

    // The other slots become the local lights.
    for (int i = 1; i < AglLight::kMaxLights; ++i) {
        const uint8_t type = light->type[i];
        if (type != kLightType_Directional && type != kLightType_Point)
            continue;
        AglLocalLight& local = set->locals[set->variant];
        if (type == kLightType_Point) {
            const ape::Vec3 p = toObject.Apply(light->position[i]);
            SetVec4(local.position, p.x + offset.x, p.y + offset.y, p.z + offset.z, 1.0f);
            std::memcpy(local.attenuation, light->attenuation[i], sizeof(local.attenuation));
        } else {
            // A directional light without fall-off.
            TowardsLight(toObject, light->position[i], local.position, 1.0f);
            SetVec4(local.attenuation, 1.0f, 0.0f, 0.0f, light->attenuation[i][3]);
        }
        SetVec4(local.color, light->color[i][0], light->color[i][1], light->color[i][2], 1.0f);
        ++set->variant;
    }
}

namespace {

// Queues one mesh part, in the request's bucket, else the material's, else
// by transparency: blended materials (4), faded instances (6), opaque (0).
// The bucket gets the request key (sort bias << 8 | bucket index) and
// computes its own sort key from it.
void QueuePart(AglSubMesh* mesh, AglMaterial* material, const AglDrawParams& params)
{
    AglRenderItem* item = BuildRenderItem(mesh, material, params);
    uint8_t bucket = params.bucket;
    if (bucket == 0) {
        bucket = material->field_2D;
        if (bucket == 0)
            bucket = material->blendEnable ? 4 : (params.alpha != 0xFF ? 6 : 0);
    }
    if (AglDrawBucket* target = GetSceneBucket(bucket))
        target->AddItem(item, (uint32_t(int32_t(params.sortBias)) << 8) | bucket);
}

// Only materials with flag 0x20 are drawn by the scene.
bool DrawnInScene(const AglMaterial* material)
{
    return (material->flags & AglMaterial::kFlag_20) != 0;
}

// Set-up shared by the mesh queues: the light set of the request and the
// ink outline of the mesh (when it has one and outlines are on).
bool BeginMeshDraw(const AglTopology* mesh, AglDrawParams& params)
{
    if (mesh->meshCount == 0)
        return false;
    BuildDrawLightSet(params);
    AglOutlineSystem& outlines = GetOutlineSystem();
    if (mesh->outline && outlines.enabled)
        outlines.Queue(mesh->outline, params);
    return true;
}

} // namespace

// @func 0x005099B8 QueueMeshDraw
void QueueMeshDraw(AglTopology* mesh, AglDrawParams& params)
{
    if (!BeginMeshDraw(mesh, params))
        return;
    for (int i = int(mesh->meshCount) - 1; i >= 0; --i) {
        const AglTopology::MeshEntry& part = mesh->meshes[i];
        if (params.passMask != 0xFFFFFFFFu && !(params.passMask & (1u << part.mesh->field_6C)))
            continue;
        if (DrawnInScene(part.material))
            QueuePart(part.mesh, part.material, params);
    }
}

// @func 0x00509CEC QueueMeshDrawWithMaterial
void QueueMeshDrawWithMaterial(AglTopology* mesh, AglDrawParams& params, AglMaterial* material)
{
    if (!BeginMeshDraw(mesh, params) || !DrawnInScene(material))
        return;
    for (int i = int(mesh->meshCount) - 1; i >= 0; --i)
        QueuePart(mesh->meshes[i].mesh, material, params);
}

// @func 0x00509F08 QueueMeshDrawWithMaterials
void QueueMeshDrawWithMaterials(AglTopology* mesh, AglDrawParams& params, AglMaterial* const* materials)
{
    if (!BeginMeshDraw(mesh, params))
        return;
    for (int i = int(mesh->meshCount) - 1; i >= 0; --i) {
        AglMaterial* material = materials[i];
        if (material && DrawnInScene(material))
            QueuePart(mesh->meshes[i].mesh, material, params);
    }
}

void RegisterSceneBucket(AglDrawBucket* bucket)
{
    if (g_sceneBucketCount < kMaxSceneBuckets)
        g_sceneBuckets[g_sceneBucketCount++] = bucket;
}

AglDrawBucket* GetSceneBucket(int index)
{
    return index >= 0 && index < g_sceneBucketCount ? g_sceneBuckets[index] : nullptr;
}

int GetSceneBucketCount()
{
    return g_sceneBucketCount;
}

// @func 0x0051A79C AddSceneBucketCallback
void AddSceneBucketCallback(const char* name, void (*fn)(void*), void* arg, uint32_t pass, int8_t priority)
{
    for (int i = 0; i < GetSceneBucketCount(); ++i) {
        AglDrawBucket* bucket = GetSceneBucket(i);
        if (bucket && bucket->Name() && ape::StrCaseCompare(bucket->Name(), name) == 0) {
            bucket->m_before.Insert(fn, arg, pass, priority);
            return;
        }
    }
}

} // namespace agl

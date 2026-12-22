// openTIT - Pooled, reference counted Agl resource objects (meshes, materials, targets).
#include "agl/AglResources.h"
#include "agl/AglOutline.h"

#include "agl/AglTexture.h"
#include "agl/AglPrimitives.h"
#include "agl/AglShader.h"
#include "agl/AglShaderClass.h"
#include "agl/AglState.h"
#include "agl/AglStencilShadow.h"

#include "ape/core/ApeSystem.h"
#include "ape/memory/ApeMem.h"
#include "ape/memory/ApeTFreeList.h"

#include <algorithm>
#include <map>
#include <mutex>

namespace agl {

// @func 0x004FCD78 AglSubMesh::LimitBoneInfluences
void AglSubMesh::LimitBoneInfluences(int maxInfluences)
{
    if (maxInfluences == 4 || !skinWeights)
        return;
    for (uint32_t v = 0; v < vertexCount; ++v) {
        uint8_t* bones = skinWeights + v * 8;
        uint8_t* weights = bones + 4;
        // Influences past the limit lose both their bone and their weight.
        for (int i = maxInfluences < 1 ? 1 : maxInfluences; i < 4; ++i) {
            bones[i] = 0;
            weights[i] = 0;
        }
        // Tiny secondary weights are dropped; the first weight always stays.
        uint32_t w[4] = { weights[0], weights[1], weights[2], weights[3] };
        for (int i = 1; i < 4; ++i)
            if (w[i] < 4)
                w[i] = 0;
        const uint32_t total = w[0] + w[1] + w[2] + w[3];
        uint8_t sum = 0;
        for (int i = 1; i < 4; ++i) {
            weights[i] = static_cast<uint8_t>(total ? (w[i] * 255) / total : 0);
            sum = static_cast<uint8_t>(sum + weights[i]);
        }
        // The first weight takes whatever is left so that the four add to 255.
        weights[0] = static_cast<uint8_t>(255 - sum);
    }
}

namespace {

std::mutex g_resourceLock;   // 0x010DDAF4 (shared with textures)
std::mutex g_topologyLock;   // 0x010DDC80

template <class T>
T* PoolNew()
{
    return ape::ApeTListAllocator<T>::GetAllocator().New();
}

template <class T>
void PoolDelete(void* object, std::mutex& lock)
{
    std::lock_guard<std::mutex> guard(lock);
    ape::ApeTListAllocator<T>::GetAllocator().Delete(static_cast<T*>(object));
}

} // namespace

// --- AglSubMesh ---

namespace {
uint32_t g_nextSubMeshId = 0;       // shared resource id counter on the console (0x01164CD0)
uint32_t g_nextSubMeshSerial = 0;   // 0x010DD580
}

// @func 0x005386DC AglSubMesh::AglSubMesh (platform class; platformData starts empty)
// @func 0x004FCE88 AglSubMesh::AglSubMesh
// @func 0x004FCFE8 AglSubMesh::AglSubMesh (base object copy)
AglSubMesh::AglSubMesh()
{
    refCount = 1;
    resourceFlags = 0x0800;
    id = ++g_nextSubMeshId;
    serial = g_nextSubMeshSerial++;
}

// @func 0x004FD008 AglSubMesh::~AglSubMesh
// @func 0x004FD198 AglSubMesh::~AglSubMesh (base object copy)
// @func 0x004FD150 AglSubMesh::~AglSubMesh (deleting)
// @func 0x00538724 AglSubMesh::~AglSubMesh (platform class: frees the MEDG segments)
// @func 0x00538908 AglSubMesh::~AglSubMesh (platform class, deleting)
AglSubMesh::~AglSubMesh()
{
    MemBlockFree(&vertices);
    vertices = AglMemBlock();
    MemBlockFree(&indices);
    if (skinWeights) {
        ape::MemFree(skinWeights);
        skinWeights = nullptr;
    }
    if (skinMatrices) {
        ape::MemFree(skinMatrices);
        skinMatrices = nullptr;
    }
    delete static_cast<AglMeshEdgeSet*>(platformData);
    platformData = nullptr;
    if (owner)
        owner->Release();
}

namespace {

// First vertex constant register of the bone matrices.
constexpr uint32_t kBoneRegister = 0x40;
// Bones a mesh can use (the console's stack buffer holds 64).
constexpr uint32_t kMaxMeshBones = 64;

// Meshes with "MEDG" segments go through the SPU culling jobs (0x00F674FC, on by default on the
// console, where it saves the GPU work). Off here: the plain path draws the same triangles with
// all their attributes.
constexpr bool g_usePlatformMeshPath = false;

// @func 0x005382C0 AglSubMesh::DrawPlatform
// Meshes whose parts carry "MEDG" segment data (platformData). The console
// hands each segment to an SPU job that decompresses, skins and culls its
// triangles into a ring buffer and draws the result, binding the segment's
// GPU side block as attributes 3 and 8 for the colour pass ('flags' without
// kPlatformDraw_DepthOnly). The PC keeps every part's plain vertex and index
// buffers, so the job's output is exactly the part's own geometry: the
// stale stream bindings are dropped and the part is drawn directly.
constexpr uint32_t kPlatformDraw_DepthOnly = 0x40000000;
void DrawPlatformMesh(const AglSubMesh& mesh, const AglRenderItem* /*item*/, uint32_t /*flags*/)
{
    gpu::CommandList& cmd = Cmd();
    CommitFragmentProgram();
    // The job's vertices feed attribute 0 only; everything else is reset.
    for (uint8_t attribute = 1; attribute < gpu::kMaxVertexAttributes; ++attribute)
        cmd.DisableVertexAttribute(attribute);
    GetRenderState().vertexLayoutDirty = true;

    const auto* segments = static_cast<const AglMeshEdgeSet*>(mesh.platformData);
    if (!segments || segments->records.empty())
        return;

    BindVertexArrays(mesh.vertexDecl, mesh.vertices.Ptr());
    const auto prim = static_cast<gpu::PrimitiveType>(mesh.primitive);
    if (mesh.indexCount == 0)
        cmd.DrawArrays(prim, 0, mesh.vertexCount);
    else
        cmd.DrawIndexArray(prim, mesh.indexCount, static_cast<gpu::IndexType>(mesh.field_3C), mesh.indices.Ptr());
}

} // namespace

// Shared body of Draw and DrawDepthPrepass (two copies on the console).
void AglSubMesh::DrawWithPlatformFlags(const AglRenderItem* item, uint32_t platformFlags)
{
    gpu::CommandList& cmd = Cmd();

    // Skinned meshes reference bones of the item's palette through their
    // bone table (a count followed by the palette index of every bone).
    if (const auto* boneTable = static_cast<const uint8_t*>(skinMatrices)) {
        const uint32_t count = boneTable[0] < kMaxMeshBones ? boneTable[0] : kMaxMeshBones;
        float bones[kMaxMeshBones * 12];
        for (uint32_t i = 0; i < count; ++i) {
            const float* bone = item->bonePalette + size_t(boneTable[i + 1]) * 12;
            for (int k = 0; k < 12; ++k)
                bones[i * 12 + k] = bone[k];
        }
        cmd.SetVertexProgramConstants(kBoneRegister, count * 12, bones);
    }

    if (platformData && g_usePlatformMeshPath) {
        DrawPlatformMesh(*this, item, platformFlags);
        return;
    }

    BindVertexArrays(vertexDecl, vertices.Ptr());

    CommitFragmentProgram();
    const auto prim = static_cast<gpu::PrimitiveType>(primitive);
    if (indexCount == 0)
        cmd.DrawArrays(prim, 0, vertexCount);
    else
        cmd.DrawIndexArray(prim, indexCount, static_cast<gpu::IndexType>(field_3C), indices.Ptr());
}

// @func 0x00538B44 AglSubMesh::Draw
void AglSubMesh::Draw(const AglRenderItem* item)
{
    DrawWithPlatformFlags(item, 0);
}

// @func 0x00538FA0 AglSubMesh::DrawDepthPrepass
void AglSubMesh::DrawDepthPrepass(const AglRenderItem* item)
{
    DrawWithPlatformFlags(item, kPlatformDraw_DepthOnly);
}

AglSubMesh* AglSubMesh::Create()
{
    return PoolNew<AglSubMesh>();
}

// @func 0x00525CD8 AglSubMesh::Destroy
void AglSubMesh::Destroy(void* object)
{
    PoolDelete<AglSubMesh>(object, g_resourceLock);
}

// @func 0x00508484 AglSubMesh::Release
void AglSubMesh::Release()
{
    if (DropRef())
        ScheduleDestroy(this, &AglSubMesh::Destroy);
}

// @func 0x00539874 AglSubMesh::GetMemoryUnits
uint32_t AglSubMesh::GetMemoryUnits() const
{
    // NOTE: the console sums one block per vertex stream; this model keeps
    // a single vertex block.
    const uint32_t vertexUnits = vertexStreamCount ? vertices.size >> 4 : 0u;
    return vertexUnits + (indices.size >> 4);
}

// --- AglTopology ---

// @func 0x0050A14C AglTopology::SetName
void AglTopology::SetName(const char* topologyName)
{
    name = topologyName;
    for (uint16_t i = 0; i < meshCount; ++i)
        meshes[i].mesh->name = name;
}

// @func 0x0050A19C AglTopology::QueryMemoryUnits
void AglTopology::QueryMemoryUnits() const
{
    for (uint16_t i = 0; i < meshCount; ++i)
        (void)meshes[i].mesh->GetMemoryUnits();
}

// @func 0x0050A214 AglTopology::SetFlags
void AglTopology::SetFlags(bool flag80, bool flag40, bool flag20)
{
    flags = static_cast<uint8_t>((flags & 0x1F) | (flag80 ? 0x80 : 0) | (flag40 ? 0x40 : 0) | (flag20 ? 0x20 : 0));
}

// @func 0x00508690 AglTopology::AglTopology
AglTopology::AglTopology()
{
    meshes = inlineMeshes;
    meshCount = 0;
    flags = static_cast<uint8_t>(((flags | 0x10) & 0x3F) | 0x20);
    boundRadius = 1.0f;
    hash = 0;
    lodOwner = this;
    shadowGroup = nullptr;
    outline = nullptr;
    name = "NOT SET";
}

namespace {

// Moves a reference counted pointer into a slot (the slot takes a
// reference, the previous occupant loses one).
template <class T>
void AssignRef(T*& slot, T* value)
{
    if (slot == value)
        return;
    T* previous = slot;
    slot = value;
    if (value)
        value->AddRef();
    if (previous)
        previous->Release();
}

std::map<uint32_t, AglTopology*>& TopologyNames()
{
    static std::map<uint32_t, AglTopology*> names;
    return names;
}

} // namespace

// @func 0x005087EC AglTopology::~AglTopology
// @func 0x00508B00 AglTopology::~AglTopology (deleting)
// Releases the parts from the last to the first.
AglTopology::~AglTopology()
{
    if (outline) {
        DestroyOutline(outline);
        outline = nullptr;
    }
    while (meshCount != 0) {
        --meshCount;
        MeshEntry& entry = meshes[meshCount];
        if (AglSubMesh* mesh = entry.mesh) {
            entry.mesh = nullptr;
            mesh->Release();
        }
        if (AglMaterial* material = entry.material) {
            entry.material = nullptr;
            material->Release();
        }
    }
    meshes = inlineMeshes;
    if (shadowGroup)
        ReleaseStencilShadowGroup(shadowGroup);
    shadowGroup = nullptr;
}

// @func 0x00508B94 AglTopology::AddMesh
void AglTopology::AddMesh(AglSubMesh* mesh, AglMaterial* material)
{
    if (meshCount == kInlineMeshes) {
        // The inline entries move to a larger block.
        meshBlock.assign(kMeshBlock, MeshEntry{ nullptr, nullptr });
        for (int i = 0; i < kInlineMeshes; ++i) {
            meshBlock[size_t(i)] = inlineMeshes[i];
            inlineMeshes[i] = MeshEntry{ nullptr, nullptr };
        }
        meshes = meshBlock.data();
    } else if (meshCount > kInlineMeshes && meshCount >= meshBlock.size()) {
        // NOTE: the console block holds 40 entries and is not checked; the
        // port grows it instead of writing past its end.
        meshBlock.resize(meshBlock.size() * 2, MeshEntry{ nullptr, nullptr });
        meshes = meshBlock.data();
    }
    MeshEntry& entry = meshes[meshCount];
    AssignRef(entry.mesh, mesh);
    AssignRef(entry.material, material);
    ++meshCount;
    mesh->name = name;
}

// @func 0x00526494 CreateLight
AglLight* CreateLight()
{
    static uint8_t nextPhase = 0;   // 0x011DE4BC
    AglLight* light = ape::ApeTListAllocator<AglLight>::GetAllocator().New();
    if (!light)
        return nullptr;
    light->flags &= 0x7F;
    const uint32_t phases = std::max<uint32_t>(1, ape::g_engineConfig.field_099);
    light->updatePhase = static_cast<uint8_t>(nextPhase++ % phases);
    light->lightCount = 0;
    light->globalCount = 0;
    light->linkStamp = 0xFFFFFFFFu;
    return light;
}

// @func 0x0050CAE8 FreeLight
void FreeLight(AglLight* light)
{
    ape::ApeTListAllocator<AglLight>::GetAllocator().Delete(light);
}

// @func 0x00526300 GetDefaultMesh
// Stand-in for meshes a level is missing: a small sphere drawn with the
// default shader class. Created on first use.
AglTopology* GetDefaultMesh()
{
    static AglTopology* mesh = nullptr;   // 0x00F671B8
    if (!mesh) {
        mesh = AglTopology::Create();
        AglMaterial* material = AglMaterial::Create();
        material->shaderClass = FindShaderClass(0x03DE9E33u);
        AglSubMesh* sphere = CreateIndexedSphereMesh(material, 4, 4);
        mesh->AddMesh(sphere, static_cast<AglMaterial*>(sphere->owner));
    }
    return mesh;
}

void RegisterTopology(AglTopology* topology)
{
    std::lock_guard<std::mutex> guard(g_topologyLock);
    TopologyNames()[topology->hash] = topology;
}

// @func 0x004FED94 FindTopology
AglTopology* FindTopology(uint32_t nameHash)
{
    std::lock_guard<std::mutex> guard(g_topologyLock);
    auto it = TopologyNames().find(nameHash);
    return it != TopologyNames().end() ? it->second : nullptr;
}

// @func 0x0050A268 AglTopology::GetShadowExtrusion
float AglTopology::GetShadowExtrusion() const
{
    return shadowGroup ? shadowGroup->extrusion : 0.0f;
}

AglTopology* AglTopology::Create()
{
    return PoolNew<AglTopology>();
}

// @func 0x005261A0 AglTopology::Destroy
void AglTopology::Destroy(void* object)
{
    {
        std::lock_guard<std::mutex> guard(g_topologyLock);
        const auto it = TopologyNames().find(static_cast<AglTopology*>(object)->hash);
        if (it != TopologyNames().end() && it->second == object)
            TopologyNames().erase(it);
    }
    PoolDelete<AglTopology>(object, g_topologyLock);
}

// @func 0x00508B54 AglTopology::Release
void AglTopology::Release()
{
    if (DropRef())
        ScheduleDestroy(this, &AglTopology::Destroy);
}

// --- AglMaterial ---

// @func 0x0051D058 AglMaterial::Destroy
void AglMaterial::Destroy(void* object)
{
    PoolDelete<AglMaterial>(object, g_resourceLock);
}

// @func 0x0050CAA8 AglMaterial::Release
void AglMaterial::Release()
{
    if (DropRef())
        ScheduleDestroy(this, &AglMaterial::Destroy);
}

// --- AglRenderSurface ---

namespace {
uint32_t g_nextResourceId = 0;   // shared with textures on the console (0x01164CD0)
}

// @func 0x0051AB74 AglRenderSurface::AglRenderSurface
AglRenderSurface::AglRenderSurface()
{
    refCount = 1;
    resourceFlags = 0x1800;
    id = ++g_nextResourceId;
}

// @func 0x0051AD90 AglRenderSurface::~AglRenderSurface
// @func 0x0051AC50 AglRenderSurface::~AglRenderSurface (copy 2)
// @func 0x0051ACE4 AglRenderSurface::~AglRenderSurface (deleting)
// @func 0x0053C870 AglRenderSurface::~AglRenderSurface (platform class)
// @func 0x0053C8A0 AglRenderSurface::~AglRenderSurface (platform class, deleting)
AglRenderSurface::~AglRenderSurface()
{
    // NOTE: the console releases the surfaces of texture wrappers too. Here
    // those surfaces belong to the texture (or to the caller, for shared
    // depth buffers), so only render surfaces that own their surfaces free them.
    if (flags & kFlag_Texture)
        return;
    if (color)
        SurfaceRelease(&color);
    if (color2)
        SurfaceRelease(&color2);
    if (depth)
        SurfaceRelease(&depth);
}

// @func 0x0051AE24 AglRenderSurface::GetDefaultRects
void AglRenderSurface::GetDefaultRects(const uint16_t** viewport, const uint16_t** scissor) const
{
    static uint16_t fullViewport[4];   // 0x010F0CA8
    static uint16_t fullScissor[4];    // 0x010F0CB8
    const uint16_t* vp = *viewport;
    if (!vp) {
        fullViewport[0] = 0;
        fullViewport[1] = 0;
        fullViewport[2] = static_cast<uint16_t>(width);
        fullViewport[3] = static_cast<uint16_t>(height);
        vp = fullViewport;
        *viewport = vp;
    }
    if (!*scissor) {
        for (int i = 0; i < 4; ++i)
            fullScissor[i] = vp[i];
        *scissor = fullScissor;
    }
}

// @func 0x0051AF28 AglRenderSurface::Create
AglRenderSurface* AglRenderSurface::Create()
{
    return PoolNew<AglRenderSurface>();
}

// @func 0x0051B4C4 AglRenderSurface::CreateForTexture
AglRenderSurface* AglRenderSurface::CreateForTexture(AglSurface* color, AglSurface* depth, AglTexture* texture)
{
    AglRenderSurface* rs = Create();
    rs->texture = texture;
    rs->flags = (rs->flags & 0x01FFFFFF) | kFlag_Texture | (color ? kFlag_HasColor : 0u) | (depth ? kFlag_HasDepth : 0u);
    rs->width = texture->width;
    rs->height = texture->height;
    if (depth)
        rs->depth = depth;
    if (color)
        rs->color = color;
    // Clear color only, or color, depth and stencil.
    rs->clearMask = depth ? 0xF3 : 0xF0;
    return rs;
}

// @func 0x0051B0E8 AglRenderSurface::Destroy
void AglRenderSurface::Destroy(void* object)
{
    PoolDelete<AglRenderSurface>(object, g_resourceLock);
}

// @func 0x0051AEE8 AglRenderSurface::Release
void AglRenderSurface::Release()
{
    if (DropRef())
        ScheduleDestroy(this, &AglRenderSurface::Destroy);
}

} // namespace agl

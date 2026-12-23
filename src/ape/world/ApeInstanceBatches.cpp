// openTIT - Instance batches (see ApeInstanceBatches.h).
#include "ape/world/ApeInstanceBatches.h"
#include "ape/core/ApeString.h"

#include "agl/AglDrawBucket.h"
#include "agl/AglRenderTarget.h"
#include "agl/AglResources.h"
#include "agl/AglShader.h"
#include "agl/AglShaderClass.h"
#include "agl/AglState.h"
#include "agl/AglTexture.h"
#include "ape/math/ApeMatrixOps.h"
#include "ape/memory/ApeTFreeList.h"
#include "ape/world/ApeDefTypes.h"
#include "ape/world/ApeInstances.h"
#include "ape/world/ApeScene.h"
#include "ape/world/ApeSceneSetup.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace ape::world {

namespace {

std::vector<ApeInstanceBatch> s_batches;   // 0x0116BF00 (count 0x0116E100)

// The only shader class batches are drawn with.
constexpr uint32_t kBatchShaderClass = ape::NameHash("SlyShrub");

// The geometry instance kind that may be batched (ApeRenderObj draw mode).
constexpr uint8_t kBatchDrawMode = 1;

const agl::AglTopology* LodTopology(const ApeGeomDef& def, int lod)
{
    return reinterpret_cast<const agl::AglTopology*>(def.m_lods[lod].mesh);
}

// A new batch for a definition: the definition's fades, bounds and name,
// the render state of its mesh's material and its LOD meshes.
void InitBatch(ApeInstanceBatch& batch, const ApeGeomDef& def, uint8_t fogLayer)
{
    batch = ApeInstanceBatch{};
    batch.invFadeRange = 1.0f / def.m_nearZFadeRange;
    batch.nearFadeDistance = def.m_nearZFadeDist;
    batch.bounds = def.GetSphere();
    std::strncpy(batch.name, def.GetName(), sizeof(batch.name) - 1);
    batch.instances.resize(1);

    const agl::AglTopology* topology = LodTopology(def, 0);
    const agl::AglMaterial* material = topology->meshes[0].material;
    batch.depthFunc = material->depthFunc;
    batch.depthWrite = material->depthTest;
    batch.cullFrontFace = material->cullFrontFace;
    batch.blendEnable = material->blendEnable;
    batch.blendSrc = material->blendSrc;
    batch.blendDst = material->blendDst;
    batch.blendEquation = material->blendEquation;
    batch.texture = material->textures[0];
    batch.technique = material->shaderClass->GetTechnique(0);
    // The material's float constants: the first (as raw bits) is the alpha
    // reference, the next six the texture coordinate parameters.
    const float* constants = material->constants;
    if (constants)
        std::memcpy(&batch.alphaRef, &constants[0], sizeof(batch.alphaRef));
    for (int row = 0; row < 3; ++row) {
        batch.uvParams[row][0] = constants ? constants[1 + row * 2] : 0.0f;
        batch.uvParams[row][1] = 1.0f;
        batch.uvParams[row][2] = constants ? constants[2 + row * 2] : 0.0f;
        batch.uvParams[row][3] = 0.0f;
    }
    batch.fogLayer = fogLayer;
    batch.fogVariant = (material->flags & agl::AglMaterial::kFlag_20) ? 1 : 0;

    // A single LOD fades out at its own switch distance; with two, the
    // second one's distance is the end.
    const int lods = def.m_lodCount == 1 ? 1 : ApeInstanceBatch::kMaxLods;
    const float fadeEnd = def.m_lods[lods - 1].switchDist;
    batch.fadeDistance = fadeEnd;
    batch.maxDistanceSq = fadeEnd * fadeEnd;
    batch.lodDistanceSq[0] = def.m_lods[0].switchDist * def.m_lods[0].switchDist;
    batch.lodDistanceSq[1] = def.m_lods[lods - 1].switchDist * def.m_lods[lods - 1].switchDist;
    for (int lod = 0; lod < lods; ++lod)
        batch.lodMeshes[batch.lodCount++] = LodTopology(def, lod)->meshes[0].mesh;
}

} // namespace

std::vector<ApeInstanceBatch>& GetInstanceBatches()
{
    return s_batches;
}

// @func 0x0059578C IsInstanceBatchCandidate
// A visible instance of the batchable kind with a definition, outside any
// hierarchy, whose definition has at most two LODs and a single unskinned
// mesh piece drawn with the batch shader class.
bool IsInstanceBatchCandidate(ApeGeomInstance& instance)
{
    const auto* def = static_cast<const ApeGeomDef*>(instance.GetDef());
    if (instance.GetDrawMode() != kBatchDrawMode || !def || !instance.IsVisible())
        return false;
    if (instance.GetParent() || instance.GetFirstChild())
        return false;
    const agl::AglTopology* topology = LodTopology(*def, 0);
    const agl::AglSubMesh* mesh = topology->meshes[0].mesh;
    if (mesh->skinWeights || mesh->skinMatrices)
        return false;
    if (def->m_lodCount > ApeInstanceBatch::kMaxLods || topology->meshCount > 1)
        return false;
    const agl::AglMaterial* material = topology->meshes[0].material;
    return material->shaderClass == agl::FindShaderClass(kBatchShaderClass);
}

// @func 0x00595968 BuildInstanceBatches
// Every candidate instance joins the batch of its definition (a new one
// while fewer than 32 exist); afterwards each batch takes its instances'
// world transforms (scaled) and world spheres, and the instances are
// released - the batches draw them from then on.
// NOTE: the console keeps the batch index in the instance's user data
// (ApeObj 0x114 / 0x118) between the two passes; the PC keeps a list.
void BuildInstanceBatches()
{
    const bool wasReleasing = IsSceneReleasingObjects();
    SetSceneReleasingObjects(true);
    s_batches.clear();

    struct Member {
        ApeGeomInstance* instance;
        size_t batch;
    };
    std::vector<Member> members;
    std::vector<const ApeDef*> batchDefs;
    ApeTListAllocator<ApeGeomInstance>::GetAllocator().ForEach([&](ApeGeomInstance* instance) {
        if (!IsInstanceBatchCandidate(*instance))
            return;
        const auto* def = static_cast<const ApeGeomDef*>(instance->GetDef());
        const auto found = std::find(batchDefs.rbegin(), batchDefs.rend(), def);
        if (found != batchDefs.rend()) {
            const size_t index = size_t(batchDefs.rend() - found) - 1;
            s_batches[index].instances.emplace_back();
            members.push_back({ instance, index });
            return;
        }
        if (s_batches.size() >= size_t(kMaxInstanceBatches))
            return;
        batchDefs.push_back(def);
        s_batches.emplace_back();
        InitBatch(s_batches.back(), *def, instance->m_flags141 & 1);
        members.push_back({ instance, s_batches.size() - 1 });
    });

    // Newest member first, as the console fills the batches.
    std::vector<size_t> filled(s_batches.size(), 0);
    for (auto it = members.rbegin(); it != members.rend(); ++it) {
        ApeInstanceBatch& batch = s_batches[it->batch];
        ApeBatchInstance& entry = batch.instances[filled[it->batch]++];
        ApeGeomInstance* instance = it->instance;
        entry.world = instance->GetWorld();
        Matrix34ScaleAxes(entry.world, instance->GetScale());
        entry.bounds = batch.bounds;
        SphereTransform(entry.bounds, entry.world, true);
        instance->Release();
    }
    SetSceneReleasingObjects(wasReleasing);
}

// Releases the instance batches built by BuildInstanceBatches (inline part
// of DestroyScene on the console).
void ReleaseInstanceBatches()
{
    s_batches.clear();
}

// @func 0x00575D18 DrawInstanceBatches
// Per batch: its material's blend (or plain alpha blending, used only for
// instances that are fading, when the material does not blend), alpha
// test, depth and cull state, texture and programs, the fog constants of
// its fog group. Per instance within draw distance whose sphere touches the
// view frustum: the distance fade (far end, or the near fade when closer
// than the near fade distance; nearly transparent instances are skipped),
// the LOD (the last beyond the first switch distance), then vertex
// constants 0..3 (object to clip, transposed), 4 (white with the fade as
// alpha), 5 (position), 6..8 (texture coordinate parameters, the
// animation time in the first row) and the LOD mesh's draw.
void DrawInstanceBatches()
{
    if (s_batches.empty())
        return;
    const agl::AglRenderTarget* view = agl::GetRenderingView();
    if (!view)
        return;
    agl::gpu::CommandList& cmd = agl::Cmd();
    agl::AglRenderState& state = agl::GetRenderState();
    const agl::AglViewConstants& constants = agl::GetViewConstants();
    const Vec3& eye = view->camera.translation;
    using agl::gpu::BlendFactor;
    using agl::gpu::BlendEquation;

    for (ApeInstanceBatch& batch : s_batches) {
        // Blending.
        const bool fadeBlendOnly = !batch.blendEnable;
        cmd.SetBlendEnable(true);
        if (fadeBlendOnly) {
            cmd.SetBlendFunc(BlendFactor::SrcAlpha, BlendFactor::OneMinusSrcAlpha, BlendFactor::SrcAlpha,
                             BlendFactor::OneMinusSrcAlpha);
            cmd.SetBlendEquation(BlendEquation::Add, BlendEquation::Add);
        } else {
            cmd.SetBlendFunc(batch.blendSrc, batch.blendDst, batch.blendSrc, batch.blendDst);
            cmd.SetBlendEquation(batch.blendEquation, batch.blendEquation);
        }
        if (batch.alphaRef != 0)
            cmd.SetAlphaFunc(agl::gpu::CompareFunc::GEqual, batch.alphaRef);
        cmd.SetAlphaTestEnable(batch.alphaRef != 0);

        // Depth and culling.
        cmd.SetDepthTestEnable(state.depthEnabled);
        cmd.SetDepthFunc(batch.depthFunc);
        cmd.SetDepthMask(batch.depthWrite && state.depthEnabled);
        if (batch.cullFrontFace == 0) {
            cmd.SetCullFaceEnable(false);
        } else {
            cmd.SetCullFaceEnable(true);
            cmd.SetFrontFace(batch.cullFrontFace == static_cast<uint16_t>(agl::gpu::FrontFace::CW)
                                 ? agl::gpu::FrontFace::CCW
                                 : agl::gpu::FrontFace::CW);
        }

        // Texture, programs and fog.
        if (batch.texture)
            agl::BindTextureSampling(*batch.texture, 0);
        if (batch.technique)
            agl::BindTechniquePrograms(batch.technique);
        const int fog = batch.fogLayer & 1;
        cmd.SetVertexProgramConstants(0x20, 4, &constants.fogParams[fog][batch.fogVariant & 1].x);
        agl::SetShaderConstant(0x20, &constants.fogColor[fog].x);
        batch.uvParams[0][3] = agl::GetAnimationClock().time;

        for (const ApeBatchInstance& instance : batch.instances) {
            const Vec4& s = instance.bounds;
            const float dx = eye.x - s.x, dy = eye.y - s.y, dz = eye.z - s.z;
            const float distanceSq = dx * dx + dy * dy + dz * dz;
            if (!(distanceSq < batch.maxDistanceSq))
                continue;
            bool inView = true;
            for (int p = 0; p < 6 && inView; ++p) {
                const Vec4& plane = view->frustum.planes[p];
                inView = plane.x * s.x + plane.y * s.y + plane.z * s.z + plane.w + s.w >= 0.0f;
            }
            if (!inView)
                continue;

            const float distance = std::sqrt(distanceSq);
            float alpha = std::min((batch.fadeDistance - distance) * batch.invFadeRange, 1.0f);
            if (batch.nearFadeDistance > 0.0f && distance < batch.nearFadeDistance) {
                const float nearAlpha = 1.0f - (batch.nearFadeDistance - distance) * batch.invFadeRange;
                alpha = nearAlpha > 0.0f ? std::min(nearAlpha, 1.0f) : 0.0f;
                if (alpha <= 1.0f / 255.0f)
                    continue;
            }
            const int lod = distanceSq > batch.lodDistanceSq[0] ? batch.lodCount - 1 : 0;
            if (fadeBlendOnly)
                cmd.SetBlendEnable(alpha < 1.0f);

            Matrix44 toClip;
            const Matrix34& w = instance.world;
            const Matrix44 world44 = { {
                { w.xAxis.x, w.xAxis.y, w.xAxis.z, 0.0f },
                { w.yAxis.x, w.yAxis.y, w.yAxis.z, 0.0f },
                { w.zAxis.x, w.zAxis.y, w.zAxis.z, 0.0f },
                { w.translation.x, w.translation.y, w.translation.z, 1.0f },
            } };
            Matrix44Mul(toClip, world44, view->viewProj);
            float transposed[16];
            for (int r = 0; r < 4; ++r)
                for (int c = 0; c < 4; ++c)
                    transposed[c * 4 + r] = (&toClip.rows[r].x)[c];
            cmd.SetVertexProgramConstants(0, 16, transposed);
            const float fade[4] = { 1.0f, 1.0f, 1.0f, alpha };
            cmd.SetVertexProgramConstants(4, 4, fade);
            const float position[4] = { w.translation.x, w.translation.y, w.translation.z, 1.0f };
            cmd.SetVertexProgramConstants(5, 4, position);
            cmd.SetVertexProgramConstants(6, 12, &batch.uvParams[0][0]);

            const agl::AglSubMesh* mesh = batch.lodMeshes[lod];
            if (!mesh)
                continue;
            agl::BindVertexArrays(mesh->vertexDecl, mesh->vertices.Ptr());
            agl::CommitFragmentProgram();
            cmd.DrawIndexArray(static_cast<agl::gpu::PrimitiveType>(mesh->primitive), mesh->indexCount,
                               static_cast<agl::gpu::IndexType>(mesh->field_3C), mesh->indices.Ptr());
        }
    }
    cmd.SetAlphaTestEnable(false);
    agl::InvalidateRenderState();
}

} // namespace ape::world

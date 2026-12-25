// openTIT - Drawing particle emitters (0x00501820-0x00507E64, the emitter
// list draws 0x00517488 / 0x00517754).
//
// A draw evaluates every live particle from its age (colour, size, texture
// frame, rotation, position, velocity) into per-particle scratch arrays,
// drops the faded, culled and hidden ones, then either writes one quad per
// particle into the shared particle quad buffers (sprites, six alignments)
// or draws the particle meshes one by one (mesh particles).
//
// In the level's scene the building is done ahead by jobs (StartEmitterJobs);
// emitters that follow a path are always built by their own draw.
#include "agl/AglParticleEmitter.h"

#include "agl/AglDrawBucket.h"
#include "agl/AglInit.h"
#include "agl/AglPrimitives.h"
#include "agl/AglRenderQueue.h"
#include "agl/AglRenderTarget.h"
#include "agl/AglResources.h"
#include "agl/AglShaderClass.h"
#include "agl/AglState.h"
#include "agl/gpu/CommandList.h"

#include "ape/math/ApeMatrixOps.h"
#include "platform/Platform.h"
#include "ape/spline/ApeSpline.h"
#include "ape/sys/ApeGeometry.h"
#include "ape/sys/ApeJobs.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>
#include <new>

namespace agl {

namespace {

AglParticleDrawScratch g_scratch;

constexpr float kTwoPi = 6.2831855f;
// Last texture coordinate of a frame, pulled in to stay off the next frame.
constexpr float kFrameEdge = 1e-5f;
// Above this |cosine| the motion is too close to the reference axis to
// build a frame from it.
constexpr float kParallelCos = 0.95f;

const ape::Matrix34 kIdentity = { { 1.0f, 0.0f, 0.0f, 0.0f },
                                  { 0.0f, 1.0f, 0.0f, 0.0f },
                                  { 0.0f, 0.0f, 1.0f, 0.0f },
                                  { 0.0f, 0.0f, 0.0f, 1.0f } };   // 0x01164BD0
const ape::Vec3 kAxisX = { 1.0f, 0.0f, 0.0f, 0.0f };   // 0x01164B50
const ape::Vec3 kAxisY = { 0.0f, 1.0f, 0.0f, 0.0f };   // 0x01164B60
const ape::Vec3 kAxisZ = { 0.0f, 0.0f, 1.0f, 0.0f };   // 0x01164B70

// One vertex of the particle quad buffers (24 bytes).
struct ParticleVertex {
    float position[3];
    uint8_t color[4];
    float uv[2];
};
static_assert(sizeof(ParticleVertex) == 24, "particle vertices are 24 bytes");

float Dot(const ape::Vec3& a, const ape::Vec3& b)
{
    return a.x * b.x + a.y * b.y + a.z * b.z;
}

ape::Vec3 Cross(const ape::Vec3& a, const ape::Vec3& b)
{
    return { a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x, 0.0f };
}

ape::Vec3 Normalized(const ape::Vec3& v)
{
    const float inv = 1.0f / std::sqrt(Dot(v, v));
    return { v.x * inv, v.y * inv, v.z * inv, 0.0f };
}

ape::Vec3 Add(const ape::Vec3& a, const ape::Vec3& b)
{
    return { a.x + b.x, a.y + b.y, a.z + b.z, 0.0f };
}

ape::Vec3 Scaled(const ape::Vec3& v, float s)
{
    return { v.x * s, v.y * s, v.z * s, 0.0f };
}

ape::Vec3 XYZ(const ape::Vec4& v)
{
    return { v.x, v.y, v.z, 0.0f };
}

const ape::Vec3& Row(const ape::Matrix34& m, int i)
{
    switch (i) {
    case 0: return m.xAxis;
    case 1: return m.yAxis;
    case 2: return m.zAxis;
    default: return m.translation;
    }
}

// p * m for a point (all four lanes of p's row are carried: w is 1).
ape::Vec4 TransformPoint4(const ape::Matrix34& m, const ape::Vec4& p)
{
    return { p.x * m.xAxis.x + p.y * m.yAxis.x + p.z * m.zAxis.x + m.translation.x,
             p.x * m.xAxis.y + p.y * m.yAxis.y + p.z * m.zAxis.y + m.translation.y,
             p.x * m.xAxis.z + p.y * m.yAxis.z + p.z * m.zAxis.z + m.translation.z,
             p.x * m.xAxis.pad + p.y * m.yAxis.pad + p.z * m.zAxis.pad + m.translation.pad };
}

// a * b for affine matrices (a applied first).
ape::Matrix34 Concat(const ape::Matrix34& a, const ape::Matrix34& b)
{
    ape::Matrix34 out = a;
    ape::Matrix34PostMultiply(out, b);
    return out;
}

// Value of a key table at 'position' (key index plus fraction).
float LerpKeys(const float* keys, float position)
{
    const int key = static_cast<int>(position);
    const float frac = position - std::trunc(position);
    return keys[key] + (keys[key + 1] - keys[key]) * frac;
}

// Vertex constants 0-3: world * viewProj, by columns.
void WorldViewProjectionColumns(const ape::Matrix34& world, const ape::Matrix44& viewProj, float columns[16])
{
    const ape::Vec4* p = viewProj.rows;
    for (int i = 0; i < 4; ++i) {
        const ape::Vec3& r = Row(world, i);
        const float w = i == 3 ? 1.0f : 0.0f;
        columns[i] = r.x * p[0].x + r.y * p[1].x + r.z * p[2].x + w * p[3].x;
        columns[4 + i] = r.x * p[0].y + r.y * p[1].y + r.z * p[2].y + w * p[3].y;
        columns[8 + i] = r.x * p[0].z + r.y * p[1].z + r.z * p[2].z + w * p[3].z;
        columns[12 + i] = r.x * p[0].w + r.y * p[1].w + r.z * p[2].w + w * p[3].w;
    }
}

// Draws a range of the quad indices.
void DrawParticleQuads(const AglParticleGeometry& geometry, uint32_t first, uint32_t count)
{
    if (count == 0)
        return;
    BindVertexArrays(&geometry.decl, geometry.vertices[geometry.frame].Ptr());
    CommitFragmentProgram();
    Cmd().DrawIndexArray(gpu::PrimitiveType::Triangles, count, gpu::IndexType::U16,
                         geometry.indices[geometry.frame].Ptr(first * sizeof(uint16_t)));
}

// The quad corners of a particle relative to its centre, in the order the
// vertices are written: (x1, y1), (x0, y1), (x1, y0), (x0, y0).
struct QuadCorners {
    float x[4];
    float y[4];
};

QuadCorners ParticleCorners(const AglParticleDrawPacket& packet, float size)
{
    // The quad is the particle size scaled by the texture proportions; the
    // material's first two constants shift it off its centre.
    const float w = packet.aspect[0] * size;
    const float h = packet.aspect[1] * size;
    const float x0 = packet.materialParams[0] * w - w;
    const float x1 = packet.materialParams[0] * w + w;
    const float y0 = packet.materialParams[1] * h - h;
    const float y1 = packet.materialParams[1] * h + h;
    return { { x1, x0, x1, x0 }, { y1, y1, y0, y0 } };
}

// Writes one quad per drawn particle (last particle first) through
// 'placeCorner(particle, cornerX, cornerY)', which returns the vertex
// position. The quads become the geometry's current batch.
template <class PlaceCorner>
void BuildQuads(const AglParticleDrawPacket& packet, PlaceCorner placeCorner)
{
    AglParticleGeometry* geometry = GetParticleGeometry();
    if (!geometry)
        return;
    geometry->drawCount = 0;
    if (!geometry->vertexCursor)
        return;
    const uint32_t stride = geometry->stride;
    uint32_t base = uint32_t(geometry->vertexCursor - geometry->vertexBase) / stride;
    uint16_t* const firstIndex = geometry->indexCursor;

    for (uint32_t n = packet.drawnCount; n-- > 0;) {
        // NOTE: the console does not check the buffer space.
        if (geometry->vertexCursor + 4 * stride > geometry->vertexEnd || geometry->indexCursor + 6 > geometry->indexEnd)
            break;
        const QuadCorners corners = ParticleCorners(packet, g_scratch.size[n]);
        const float* uv = g_scratch.uv[n];
        const float u[4] = { uv[1], uv[0], uv[1], uv[0] };
        const float v[4] = { uv[2], uv[2], uv[3], uv[3] };
        for (int k = 0; k < 4; ++k) {
            auto* vertex = reinterpret_cast<ParticleVertex*>(geometry->vertexCursor);
            const ape::Vec3 p = placeCorner(n, corners.x[k], corners.y[k]);
            vertex->position[0] = p.x;
            vertex->position[1] = p.y;
            vertex->position[2] = p.z;
            std::memcpy(vertex->color, g_scratch.color[n], 4);
            vertex->uv[0] = u[k];
            vertex->uv[1] = v[k];
            geometry->vertexCursor += stride;
        }
        // Two triangles: 0 1 2 and 1 2 3.
        const uint16_t quad[6] = { uint16_t(base), uint16_t(base + 1), uint16_t(base + 2),
                                   uint16_t(base + 1), uint16_t(base + 2), uint16_t(base + 3) };
        std::memcpy(geometry->indexCursor, quad, sizeof(quad));
        geometry->indexCursor += 6;
        base += 4;
    }

    geometry->drawFirst = uint32_t(firstIndex - geometry->indexBase);
    geometry->drawCount = uint32_t(geometry->indexCursor - firstIndex);
}

// Quads in a plane: the corner offsets run along rows 'xRow' and 'yRow' of
// the particle's rotation (or of the identity without a rotation property),
// around its position in 'positions'.
void BuildPlaneQuads(const AglParticleDrawPacket& packet, const ape::Vec4* positions, int xRow, int yRow)
{
    const bool rotated = packet.rotation != nullptr;
    BuildQuads(packet, [&](uint32_t n, float x, float y) {
        const ape::Matrix34& frame = rotated ? g_scratch.rotation[n] : kIdentity;
        const ape::Vec3 centre = rotated ? Add(XYZ(positions[n]), frame.translation) : XYZ(positions[n]);
        return Add(centre, Add(Scaled(Row(frame, xRow), x), Scaled(Row(frame, yRow), y)));
    });
}

// The texture frame of a particle as {u0, u1, v0, v1}.
void EvaluateTexFrame(const AglTexAnimProperty* anim, const AglParticle& particle, float age, float lifeT, float uv[4])
{
    uv[0] = 0.0f;
    uv[1] = 1.0f;
    uv[2] = 0.0f;
    uv[3] = 1.0f;
    if (!anim)
        return;
    float frame;
    switch (anim->mode) {
    case 1:   // once through the strip over the lifetime
        frame = std::trunc(lifeT * anim->frameCount);
        break;
    case 2: { // looping at 'speed'
        const float cycle = age * anim->field_1C;
        frame = std::trunc((cycle - std::trunc(cycle)) * anim->frameCount);
        break;
    }
    case 3: { // there and back
        const float cycle = age * anim->field_1C;
        const float step = std::trunc((cycle - std::trunc(cycle)) * anim->span);
        frame = step - std::max(0.0f, 2.0f * (step - anim->frameCount + 1.0f));
        break;
    }
    case 4:   // a random fixed frame
        frame = std::floor(float(particle.seed & 0xFF) * (1.0f / 255.0f) * anim->frameCount);
        break;
    default:
        return;
    }
    uv[0] = frame * anim->frameStep;
    uv[1] = uv[0] + anim->frameWidth - kFrameEdge;
}

// Colour of a particle: the colour keys over its life with the fades and
// the shade variance, times the draw tint.
void EvaluateColor(const AglColorProperty* color, const AglParticle& particle, float life, const uint8_t tint[4],
                   uint8_t rgba[4])
{
    if (color) {
        const int position = static_cast<int>(life * float((color->count << 8) - 256));
        const uint8_t* a = color->keys[position >> 8];
        const uint8_t* b = color->keys[(position >> 8) + 1];
        const int frac = position & 0xFF;
        for (int c = 0; c < 4; ++c)
            rgba[c] = uint8_t(a[c] + (((int(b[c]) - int(a[c])) * frac) >> 8));
        const float fadeIn = std::min(life * color->fadeInRate, 1.0f);
        const float fadeOut = std::min((1.0f - life) * color->fadeOutRate, 1.0f);
        rgba[3] = uint8_t((rgba[3] * static_cast<int>(fadeIn * fadeOut * 256.0f)) >> 8);
        if (color->shadeVariance > 0) {
            // Each particle is darkened by its own share of the variance.
            const uint32_t shade = (uint32_t(color->shadeVariance) * (particle.seed & 0xFF)) >> 8;
            for (int c = 0; c < 4; ++c)
                rgba[c] = uint8_t(rgba[c] - ((rgba[c] * shade) >> 8));
        }
    } else {
        std::memset(rgba, 0xFF, 4);
    }
    for (int c = 0; c < 4; ++c)
        rgba[c] = uint8_t((rgba[c] * tint[c]) >> 8);
}

void EvaluateRotation(const AglRotationProperty* rotation, const AglParticle& particle, float lifeT,
                      ape::Matrix34& out)
{
    out = kIdentity;
    if (!rotation)
        return;
    const float spin = float(particle.spinScale) * (1.0f / 127.0f);
    const float start = (float(int8_t(particle.startAngle)) * (1.0f / 127.0f) - rotation->initialAngleRange * 0.5f) * kTwoPi;
    const float angle = LerpKeys(rotation->angles, lifeT * float(rotation->keyCount - 1)) * spin + start;
    switch (rotation->axisType) {
    case AglRotationProperty::kAxis_X: ape::Matrix34RotationX(angle, out); break;
    case AglRotationProperty::kAxis_Y: ape::Matrix34RotationY(angle, out); break;
    case AglRotationProperty::kAxis_Z: ape::Matrix34RotationZ(angle, out); break;
    case AglRotationProperty::kAxis_Any: ape::MatrixAxisAngle(angle, out, rotation->axis); break;
    default:
        // NOTE: the console leaves the previous particle's matrix here.
        break;
    }
}

// True when 'position' lies inside any of the boxes.
bool InsideCullVolume(const AglParticleCullVolumes* cull, const ape::Vec4& position)
{
    if (!cull)
        return false;
    for (uint16_t i = 0; i < cull->count; ++i) {
        const AglParticleCullBox& box = cull->boxes[i];
        const ape::Vec4 local = TransformPoint4(box.worldToBox, position);
        if (std::fabs(local.x) <= box.halfExtents[0] && std::fabs(local.y) <= box.halfExtents[1] &&
            std::fabs(local.z) <= box.halfExtents[2])
            return true;
    }
    return false;
}

// Rows: the axis across the motion, the motion, and their normal (from a
// reference axis, or the fallback when the motion runs nearly along it).
void VelocityFrame(const ape::Vec4& velocity, const ape::Vec3& reference, const ape::Vec3& fallback,
                   ape::Vec3& across, ape::Vec3& along, ape::Vec3& normal)
{
    along = Normalized(XYZ(velocity));
    const ape::Vec3& ref = std::fabs(Dot(along, reference)) > kParallelCos ? fallback : reference;
    normal = Normalized(Cross(along, ref));
    across = Cross(normal, along);
}

void ParticleColor(uint32_t index, float color[4])
{
    for (int c = 0; c < 4; ++c)
        color[c] = float(g_scratch.color[index][c]) * (1.0f / 255.0f);
}

} // namespace

AglParticleDrawScratch& GetParticleDrawScratch()
{
    return g_scratch;
}

// @func 0x00506598 AglParticleEmitter::EvaluateParticles
void AglParticleEmitter::EvaluateParticles(AglParticleDrawPacket& packet, const ape::Matrix34& view,
                                           const AglParticleCullVolumes* cull)
{
    const AglEmitProperties& props = *m_props.Get();
    // Particles emitted in world space are already there; the others live in
    // the space of the object matrix.
    ape::Matrix34 toView = view;
    if (!m_transform)
        toView = Concat(packet.matrix, view);

    uint32_t count = 0;
    AglParticle* next = m_ring->Oldest();
    while (next && count < AglParticleDrawScratch::kMaxParticles) {
        const AglParticle& particle = *next;
        next = m_ring->Next(next);
        if (next == m_ring->head)
            next = nullptr;

        const float age = m_time - particle.birthTime;
        // PC: with a lifetime of 0 the inverse is infinite. The console's SPU knows no infinity and gets 0 for a
        // particle just born; here 0 times infinity would be no number, and the colour key a wild one.
        const float lifeT = age == 0.0f ? 0.0f : packet.invTtl * age;             // of the nominal lifetime
        const float life = lifeT * (float(particle.lifeRate) * (1.0f / 127.0f));  // of this particle's lifetime
        if (life >= 1.0f)
            continue;

        uint8_t* rgba = g_scratch.color[count];
        EvaluateColor(packet.color, particle, life, packet.tint, rgba);
        if (rgba[3] == 0)
            continue;

        float position[3];
        EvaluatePosition(particle, age, packet.invTtl, position);
        ape::Vec4& world = g_scratch.world[count];
        world = { position[0], position[1], position[2], 1.0f };
        ape::Vec4& viewPos = g_scratch.view[count];
        viewPos = TransformPoint4(toView, world);
        // Camera space z is negative in front of the camera.
        if (viewPos.z > packet.particleNearCull || viewPos.z < packet.particleFarCull)
            continue;
        if (InsideCullVolume(cull, world))
            continue;

        float size = 1.0f;
        if (const AglSizeProperty* sizes = packet.size)
            size = float(particle.sizeScale) * (1.0f / 255.0f) * LerpKeys(sizes->keys, lifeT * float(sizes->count - 1));
        g_scratch.size[count] = size;

        EvaluateTexFrame(packet.texAnim, particle, age, lifeT, g_scratch.uv[count]);
        EvaluateRotation(packet.rotation, particle, lifeT, g_scratch.rotation[count]);
        if (packet.emitsMeshes)
            g_scratch.meshPick[count] = uint8_t(particle.seed);

        ape::Vec4& velocity = g_scratch.velocity[count];
        if (props.path) {
            ape::Vec3 tangent = {};
            props.path->spline.EvaluateTangent(lifeT, tangent);
            velocity = { tangent.x, tangent.y, tangent.z, 0.0f };
        } else {
            // NOTE: the console reads the force unconditionally.
            const AglForceProperty* force = packet.force;
            const float t = std::max(age - (force ? force->delay : 0.0f), 0.0f);
            for (int i = 0; i < 3; ++i)
                (&velocity.x)[i] = particle.velocity[i] + (force ? force->force[i] * t : 0.0f);
            velocity.w = 0.0f;
        }
        ++count;
    }
    packet.drawnCount = count;
}

// @func 0x00501820 AglParticleEmitter::BeginSpriteDraw
void AglParticleEmitter::BeginSpriteDraw(const ape::Matrix34& matrix)
{
    AglMaterial* material = m_props->material;
    ApplyMaterial(material, material->shaderClass->GetTechnique(0));
    switch (m_props->alignment) {
    case 1:
    case 2:
    case 3:
    case 5:
        UploadObjectViewProjection(matrix);
        break;
    case 4: {
        // Turned about Y to face the camera, at the object's position.
        ape::Matrix34 facing;
        ape::Matrix34MulRotation(facing, kIdentity, GetRenderingView()->yawRotation);
        facing.translation = m_transform ? kIdentity.translation : matrix.translation;
        UploadObjectViewProjection(facing);
        break;
    }
    default:
        // Alignment 0 quads are built in camera space.
        UploadViewSpaceMatrix(kIdentity);
        break;
    }
    ApplyParticleStencilMask(m_props->field_45);
}

// @func 0x005019B8 AglParticleEmitter::BuildViewSprites
void AglParticleEmitter::BuildViewSprites(const AglParticleDrawPacket& packet)
{
    BuildPlaneQuads(packet, g_scratch.view, 0, 1);
}

// @func 0x00502240 AglParticleEmitter::BuildXYSprites
void AglParticleEmitter::BuildXYSprites(const AglParticleDrawPacket& packet)
{
    BuildPlaneQuads(packet, g_scratch.world, 0, 1);
}

// @func 0x00502AC0 AglParticleEmitter::BuildXZSprites
void AglParticleEmitter::BuildXZSprites(const AglParticleDrawPacket& packet)
{
    BuildPlaneQuads(packet, g_scratch.world, 0, 2);
}

// @func 0x00503340 AglParticleEmitter::BuildYZSprites
void AglParticleEmitter::BuildYZSprites(const AglParticleDrawPacket& packet)
{
    BuildPlaneQuads(packet, g_scratch.world, 2, 1);
}

// @func 0x00503BC0 AglParticleEmitter::BuildYawSprites
// The particle rotation is not applied in this alignment.
void AglParticleEmitter::BuildYawSprites(const AglParticleDrawPacket& packet)
{
    BuildQuads(packet, [](uint32_t n, float x, float y) {
        const ape::Vec4& p = g_scratch.world[n];
        return ape::Vec3{ p.x + x, p.y + y, p.z, 0.0f };
    });
}

// @func 0x005043B0 AglParticleEmitter::BuildVelocitySprites
// The quads lie across the direction of motion (rings, shock waves).
void AglParticleEmitter::BuildVelocitySprites(const AglParticleDrawPacket& packet)
{
    BuildQuads(packet, [](uint32_t n, float x, float y) {
        ape::Vec3 across, along, normal;
        VelocityFrame(g_scratch.velocity[n], kAxisX, kAxisZ, across, along, normal);
        return Add(XYZ(g_scratch.world[n]), Add(Scaled(across, x), Scaled(normal, y)));
    });
}

// @func 0x00504D40 AglParticleEmitter::BindParticleMesh
void AglParticleEmitter::BindParticleMesh(uint32_t slot) const
{
    if (slot >= m_props->meshCount)
        return;
    const AglSubMesh* mesh = m_props->meshes[slot];
    BindVertexArrays(mesh->vertexDecl, mesh->vertices.Ptr());
}

// @func 0x00504F68 AglParticleEmitter::DrawParticleMesh
// PC: the console set the matrix and the colour and drew, particle by particle. Rain alone is thousands
// of them a frame, which is slow here: they are collected and drawn at once.
void AglParticleEmitter::AddPlacedMesh(std::vector<float>& instances, const ape::Matrix34& world,
                                       const float color[4], const ape::Matrix44& viewProj)
{
    float columns[16];
    WorldViewProjectionColumns(world, viewProj, columns);
    instances.insert(instances.end(), columns, columns + 16);
    instances.insert(instances.end(), color, color + 4);
}

// Draws the mesh for every collected particle and empties the collection.
void AglParticleEmitter::DrawPlacedMeshes(uint32_t slot, std::vector<float>& instances) const
{
    constexpr size_t kFloats = gpu::cmd::kInstanceConstants * 4;
    if (!instances.empty() && slot < m_props->meshCount) {
        const AglSubMesh* mesh = m_props->meshes[slot];
        CommitFragmentProgram();
        const bool indexed = mesh->indexCount != 0;
        Cmd().DrawInstances(static_cast<gpu::PrimitiveType>(mesh->primitive), indexed ? mesh->indexCount : mesh->vertexCount,
                            static_cast<gpu::IndexType>(mesh->field_3C), indexed ? mesh->indices.Ptr() : gpu::GpuPtr{},
                            uint32_t(instances.size() / kFloats), instances.data());
    }
    instances.clear();
}

uint32_t AglParticleEmitter::PickParticleMesh(uint32_t index) const
{
    return (uint32_t(m_props->meshCount) * g_scratch.meshPick[index]) >> 8;
}

// @func 0x005052FC AglParticleEmitter::DrawMeshParticles
void AglParticleEmitter::DrawMeshParticles(const AglParticleDrawPacket& packet, const ape::Matrix44& viewProj)
{
    // Every particle picks one of the meshes with its seed; they are drawn mesh by mesh.
    constexpr uint32_t kMeshes = 5;
    std::vector<float> instances[kMeshes];
    const uint32_t meshCount = std::min<uint32_t>(m_props->meshCount, kMeshes);
    for (uint32_t n = packet.drawnCount; n-- > 0;) {
        const uint32_t pick = PickParticleMesh(n);
        if (pick >= meshCount)
            continue;
        float color[4];
        ParticleColor(n, color);
        AddPlacedMesh(instances[pick], g_scratch.rotation[n], color, viewProj);
    }
    for (uint32_t mesh = 0; mesh < meshCount; ++mesh) {
        if (instances[mesh].empty())
            continue;
        BindParticleMesh(mesh);
        DrawPlacedMeshes(mesh, instances[mesh]);
    }
}

void AglParticleEmitter::PlaceMeshParticles(const AglParticleDrawPacket& packet, bool alongVelocity)
{
    for (uint32_t n = packet.drawnCount; n-- > 0;) {
        ape::Matrix34& world = g_scratch.rotation[n];
        const float size = g_scratch.size[n];
        ape::Matrix34ScaleColumns(world, { size, size, size, 0.0f });
        world.translation = XYZ(g_scratch.world[n]);
        if (alongVelocity) {
            // The mesh's Y axis follows the motion.
            ape::Matrix34 frame = {};
            VelocityFrame(g_scratch.velocity[n], kAxisX, kAxisY, frame.xAxis, frame.yAxis, frame.zAxis);
            const ape::Matrix34 spun = world;
            ape::Matrix34MulRotationKeepTranslation(world, frame, spun);
        }
        if (!m_transform)
            ape::Matrix34PostMultiply(world, packet.matrix);
    }
}

// @func 0x00505518 AglParticleEmitter::BuildMeshParticles
void AglParticleEmitter::BuildMeshParticles(const AglParticleDrawPacket& packet, const ape::Matrix44& viewProj)
{
    PlaceMeshParticles(packet, false);
    DrawMeshParticles(packet, viewProj);
}

// @func 0x00505740 AglParticleEmitter::BuildVelocityMeshParticles
void AglParticleEmitter::BuildVelocityMeshParticles(const AglParticleDrawPacket& packet,
                                                    const ape::Matrix44& viewProj)
{
    PlaceMeshParticles(packet, true);
    DrawMeshParticles(packet, viewProj);
}

void AglParticleEmitter::BuildSprites(const AglParticleDrawPacket& packet)
{
    switch (packet.alignment) {
    case 1: BuildXYSprites(packet); break;
    case 2: BuildXZSprites(packet); break;
    case 3: BuildYZSprites(packet); break;
    case 4: BuildYawSprites(packet); break;
    case 5: BuildVelocitySprites(packet); break;
    default: BuildViewSprites(packet); break;
    }
}

// @func 0x00507B18 AglParticleEmitter::Draw
bool AglParticleEmitter::Draw(const ape::Matrix34* matrix, const AglLight* light, uint32_t arg,
                              const AglParticleJobOutput* built)
{
    const AglEmitProperties& props = *m_props.Get();
    if (built && !props.path) {
        if (props.emitsMeshes)
            DrawJobMeshes(*built);
        else
            DrawJobSprites(*matrix, *built);
        return true;
    }

    AglParticleDrawPacket packet = {};
    if (!BuildDrawPacket(packet, *matrix, light, arg))
        return false;
    EvaluateParticles(packet, GetRenderingView()->view, m_cullVolumes);
    if (packet.drawnCount == 0)
        return true;

    if (props.emitsMeshes) {
        auto* material = static_cast<AglMaterial*>(props.meshes[0]->owner);
        ApplyMaterial(material, material->shaderClass->GetTechnique(0));
        ApplyParticleStencilMask(props.field_45);
        const ape::Matrix44& viewProj = GetViewConstants().viewProj;
        if (packet.alignment == 5)
            BuildVelocityMeshParticles(packet, viewProj);
        else
            BuildMeshParticles(packet, viewProj);
        return true;
    }

    BeginSpriteDraw(*matrix);
    if (CanBuildParticles(int(packet.drawnCount))) {
        BuildSprites(packet);
        if (const AglParticleGeometry* geometry = GetParticleGeometry())
            DrawParticleQuads(*geometry, geometry->drawFirst, geometry->drawCount);
    }
    if (props.field_45)
        Cmd().SetStencilTestEnable(false);
    return true;
}

// --- particle jobs -------------------------------------------------------------------------

// @func 0x0050809C AglParticleEmitter::BuildDrawJob
bool AglParticleEmitter::BuildDrawJob(AglParticleDrawPacket& packet, const ape::Matrix34& matrix,
                                      const AglLight* light, uint32_t arg, AglParticleJobOutput* output)
{
    if (!output)
        return false;
    *output = AglParticleJobOutput();
    // Emitters on a path build their particles when they are drawn. NOTE: the console
    // prepares them as well and ignores what the job built.
    if (m_props->path || !BuildDrawPacket(packet, matrix, light, arg))
        return false;
    auto* job = new (FrameScratchAlloc(sizeof(AglParticleJob))) AglParticleJob();
    job->emitter = this;
    job->output = output;
    job->cull = m_cullVolumes;
    packet.job = job;
    return true;
}

void AglParticleEmitter::RunDrawJob(AglParticleDrawPacket& packet)
{
    const AglParticleJob& job = *packet.job;
    AglParticleJobOutput& output = *job.output;
    EvaluateParticles(packet, GetRenderingView()->view, job.cull);
    if (packet.drawnCount == 0)
        return;

    if (!packet.emitsMeshes) {
        const AglParticleGeometry* geometry = GetParticleGeometry();
        if (!geometry || !CanBuildParticles(int(packet.drawnCount)))
            return;
        BuildSprites(packet);
        output.firstIndex = geometry->drawFirst;
        output.indexCount = geometry->drawCount;
        return;
    }

    PlaceMeshParticles(packet, packet.alignment == 5);
    const uint32_t meshCount = std::min<uint32_t>(m_props->meshCount, AglParticleJobOutput::kMaxMeshes);
    for (uint32_t n = 0; n < packet.drawnCount; ++n) {
        const uint32_t pick = PickParticleMesh(n);
        if (pick < meshCount)
            ++output.particleCount[pick];
    }
    for (uint32_t mesh = 0; mesh < meshCount; ++mesh) {
        if (output.particleCount[mesh] != 0)
            output.particles[mesh] = static_cast<AglMeshParticle*>(
                FrameScratchAlloc(output.particleCount[mesh] * sizeof(AglMeshParticle)));
        output.particleCount[mesh] = 0;
    }
    for (uint32_t n = packet.drawnCount; n-- > 0;) {
        const uint32_t pick = PickParticleMesh(n);
        if (pick >= meshCount)
            continue;
        AglMeshParticle& particle = output.particles[pick][output.particleCount[pick]++];
        particle.world = g_scratch.rotation[n];
        ParticleColor(n, particle.color);
    }
}

// @func 0x005077B4 AglParticleEmitter::DrawJobSprites
void AglParticleEmitter::DrawJobSprites(const ape::Matrix34& matrix, const AglParticleJobOutput& built)
{
    const AglParticleGeometry* geometry = GetParticleGeometry();
    if (built.indexCount == 0 || !geometry)
        return;
    BeginSpriteDraw(matrix);
    DrawParticleQuads(*geometry, built.firstIndex, built.indexCount);
    if (m_props->field_45)
        Cmd().SetStencilTestEnable(false);
}

// @func 0x005073F8 AglParticleEmitter::DrawJobMeshes
void AglParticleEmitter::DrawJobMeshes(const AglParticleJobOutput& built)
{
    const uint32_t* counts = built.particleCount;
    if (std::all_of(counts, counts + AglParticleJobOutput::kMaxMeshes, [](uint32_t count) { return count == 0; }))
        return;
    auto* material = static_cast<AglMaterial*>(m_props->meshes[0]->owner);
    ApplyMaterial(material, material->shaderClass->GetTechnique(0));
    ApplyParticleStencilMask(m_props->field_45);
    const ape::Matrix44& viewProj = GetViewConstants().viewProj;
    std::vector<float> instances;
    for (uint32_t mesh = 0; mesh < AglParticleJobOutput::kMaxMeshes; ++mesh) {
        if (counts[mesh] == 0)
            continue;
        BindParticleMesh(mesh);
        for (uint32_t i = 0; i < counts[mesh]; ++i)
            AddPlacedMesh(instances, built.particles[mesh][i].world, built.particles[mesh][i].color, viewProj);
        DrawPlacedMeshes(mesh, instances);
    }
}

namespace {

std::atomic<uint32_t> g_particleJobsRunning{0};   // 0x010DDC00

// The particle job: builds each packet of the element array.
void ParticleJobKernel(const ape::JobDescriptor& descriptor)
{
    const ape::ArrayJobArgs args = ape::GetArrayJobArgs(descriptor);
    auto* packets = static_cast<AglParticleDrawPacket*>(const_cast<void*>(args.elements));
    for (uint32_t i = 0; i < *args.count; ++i)
        packets[i].job->emitter->RunDrawJob(packets[i]);
}

} // namespace

// The packets of the emitters that have particles to show are handed out in
// jobs of at most 16. (The console's job context block holds the view and
// the free ranges of the quad buffers; here the jobs use both directly.)
// @func 0x00528130 StartEmitterJobs
void StartEmitterJobs()
{
    AglEmitterDrawQueue& queue = GetEmitterDrawQueue();
    if (queue.entryCount == 0)
        return;
    static const bool registered = (ape::RegisterJobKernel(ape::JobProgram::Particles, ParticleJobKernel), true);
    (void)registered;

    auto* outputs = static_cast<AglParticleJobOutput*>(FrameScratchAlloc(queue.entryCount * sizeof(AglParticleJobOutput)));
    auto* packets = static_cast<AglParticleDrawPacket*>(FrameScratchAlloc(queue.entryCount * sizeof(AglParticleDrawPacket)));
    uint32_t prepared = 0;
    for (uint32_t i = 0; i < queue.entryCount; ++i) {
        const AglEmitterDrawEntry& entry = queue.entries[i];
        new (&outputs[i]) AglParticleJobOutput();
        auto* packet = new (&packets[prepared]) AglParticleDrawPacket();
        if (entry.emitter->BuildDrawJob(*packet, entry.matrix, entry.light, entry.field_48, &outputs[i]))
            ++prepared;
    }
    queue.jobOutputs = outputs;

    static const uint32_t kPacketStride = sizeof(AglParticleDrawPacket);
    constexpr uint32_t kPacketsPerJob = 16;
    for (uint32_t first = 0; first < prepared; first += kPacketsPerJob) {
        const uint32_t count = std::min(prepared - first, kPacketsPerJob);
        ape::StartParticleJob(ape::ArrayJobArgs{ packets + first, &count, &kPacketStride, nullptr }, &g_particleJobsRunning);
    }
}

// --- emitter lists -------------------------------------------------------------------------

namespace {

// Draws the entries of one queued list far to near and empties it, once the
// particle jobs are done.
bool DrawEmitterList(AglEmitterDrawListId id)
{
    AglEmitterDrawQueue& queue = GetEmitterDrawQueue();
    uint32_t& count = queue.listCount[id];
    if (count == 0)
        return false;
    AglEmitterDrawRef* refs = queue.lists[id];
    std::stable_sort(refs, refs + count,
                     [](const AglEmitterDrawRef& a, const AglEmitterDrawRef& b) { return a.sortKey < b.sortKey; });
    plat::WaitForZero(g_particleJobsRunning);
    for (uint32_t i = 0; i < count; ++i) {
        AglEmitterDrawEntry& entry = *refs[i].entry;
        entry.emitter->Draw(&entry.matrix, entry.light, entry.field_48,
                            queue.jobOutputs ? &queue.jobOutputs[entry.index] : nullptr);
    }
    count = 0;
    return true;
}

} // namespace

// @func 0x00517488 DrawSpriteEmitters
bool DrawSpriteEmitters(uint32_t listMask)
{
    bool drawn = false;
    if (listMask & 1)
        drawn |= DrawEmitterList(kEmitterList_Blended);
    if (listMask & 2)
        drawn |= DrawEmitterList(kEmitterList_Additive);
    return drawn;
}

// @func 0x00517754 DrawMeshEmitters
void DrawMeshEmitters()
{
    DrawEmitterList(kEmitterList_Meshes);
}

} // namespace agl

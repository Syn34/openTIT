// Forwarding and table-reading virtuals (see hkForwarders.h).
#include "middleware/havok/hkForwarders.h"
#include "middleware/havok/hkStaticState.h"
#include "middleware/havok/hkMeshShapes.h"
#include "middleware/havok/hkVertexFormat.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "middleware/havok/hkMemory.h"

namespace hk {

// ---- wrapper shapes -----------------------------------------------------------------

// @func 0x008B4178 hkpBvShape::getAabb
void BvShape::getAabb(const Transform& localToWorld, float tolerance, Aabb& out) const
{
    m_boundingVolumeShape->getAabb(localToWorld, tolerance, out);
}

// @func 0x008B42A0 hkpBvShape::castRay
bool BvShape::castRay(const ShapeRayCastInput& input, ShapeRayCastOutput& output) const
{
    output.changeLevel(+1);
    const bool hit = m_childShape->castRay(input, output);
    output.changeLevel(-1);
    if (hit)
        output.setKey(0);
    return hit;
}

// @func 0x008B41C8 hkpBvShape::castRayWithCollector
void BvShape::castRayWithCollector(const ShapeRayCastInput& input, const CdBody& cdBody,
                                   RayHitCollector& collector) const
{
    const CdBody childBody{m_childShape, 0, cdBody.m_motion, &cdBody};
    m_childShape->castRayWithCollector(input, childBody, collector);
}

// @func 0x008B4A08 hkpTransformShape::getAabb
void TransformShape::getAabb(const Transform& localToWorld, float tolerance, Aabb& out) const
{
    Transform childToWorld;
    childToWorld.setMul(localToWorld, m_transform);
    m_childShape->getAabb(childToWorld, tolerance, out);
}

Aabb transformedLocalBox(const Transform& localToWorld, const Vector4& centre, const Vector4& halfExtents,
                         float tolerance)
{
    const Rotation& r = localToWorld.rotation;
    const Vector4 worldCentre = rotatedDir(r, centre) + localToWorld.translation;
    Vector4 worldHalf;
    float* half = &worldHalf.x;
    for (int axis = 0; axis < 3; ++axis) {
        half[axis] = std::fabs((&r.col[0].x)[axis]) * halfExtents.x + std::fabs((&r.col[1].x)[axis]) * halfExtents.y +
                     std::fabs((&r.col[2].x)[axis]) * halfExtents.z + tolerance;
    }
    worldHalf.w = 0.0f;
    return Aabb{worldCentre - worldHalf, worldCentre + worldHalf};
}

// @func 0x0088F6DC hkpExtendedMeshShape::getAabb
void ExtendedMeshShapeBounds::getAabb(const Transform& localToWorld, float tolerance, Aabb& out) const
{
    out = transformedLocalBox(localToWorld, m_aabbCenter, m_aabbHalfExtents, tolerance);
}

// @func 0x008A8288 hkpPlaneShape::getAabb
void PlaneShape::getAabb(const Transform& localToWorld, float tolerance, Aabb& out) const
{
    out = transformedLocalBox(localToWorld, m_aabbCenter, m_aabbHalfExtents, tolerance);
}

// @func 0x008A8338 hkpPlaneShape::castRayWithCollector
void PlaneShape::castRayWithCollector(const ShapeRayCastInput& input, const CdBody& cdBody,
                                      RayHitCollector& collector) const
{
    castRayWithCollectorViaCastRay(*this, input, cdBody, collector);
}

// @func 0x008A861C hkpPlaneShape::castRay
bool PlaneShape::castRay(const ShapeRayCastInput& input, ShapeRayCastOutput& output) const
{
    const float* from = input.m_from.v;
    const float* to = input.m_to.v;
    const float distFrom = m_plane.x * from[0] + m_plane.y * from[1] + m_plane.z * from[2] + m_plane.w;
    const float distTo = m_plane.x * to[0] + m_plane.y * to[1] + m_plane.z * to[2] + m_plane.w;
    if (!(distFrom >= 0.0f && distTo < 0.0f))
        return false;
    const float t = distFrom / (distFrom - distTo);
    const float hit[3] = {from[0] + (to[0] - from[0]) * t, from[1] + (to[1] - from[1]) * t,
                          from[2] + (to[2] - from[2]) * t};
    const float centre[3] = {m_aabbCenter.x, m_aabbCenter.y, m_aabbCenter.z};
    const float half[3] = {m_aabbHalfExtents.x, m_aabbHalfExtents.y, m_aabbHalfExtents.z};
    for (int i = 0; i < 3; ++i)
        if (std::fabs(hit[i] - centre[i]) > half[i])
            return false;
    output.hitFraction = t;
    output.normal = m_plane;
    output.setKey(kInvalidShapeKey);
    return true;
}

// @func 0x008A8454 hkpPlaneShape::castSphere
void PlaneShape::castSphere(const SphereCastInput& input, const CdBody& cdBody, RayHitCollector& collector) const
{
    const float* from = input.m_from.v;
    const float* to = input.m_to.v;
    const float distFrom = m_plane.x * from[0] + m_plane.y * from[1] + m_plane.z * from[2] + m_plane.w - input.m_radius;
    const float distTo = m_plane.x * to[0] + m_plane.y * to[1] + m_plane.z * to[2] + m_plane.w - input.m_radius;
    if (distTo >= 0.0f)
        return;   // still clear of the plane at the end
    const float travel = distFrom - distTo;
    if (input.m_maxExtraPenetration > travel)
        return;
    const float t = distFrom <= 0.0f ? 0.0f : distFrom / travel;
    const float centre[3] = {m_aabbCenter.x, m_aabbCenter.y, m_aabbCenter.z};
    const float half[3] = {m_aabbHalfExtents.x, m_aabbHalfExtents.y, m_aabbHalfExtents.z};
    for (int i = 0; i < 3; ++i) {
        const float hit = from[i] + (to[i] - from[i]) * t;
        if (std::fabs(hit - centre[i]) > half[i])
            return;
    }
    ShapeRayCastCollectorOutput hit;
    hit.normal = m_plane;
    hit.hitFraction = t;
    hit.extraInfo = -1;
    collector.addRayHit(cdBody, hit);
}

// @func 0x008A6010 hkpMultiSphereShape::castRayWithCollector
void MultiSphereShape::castRayWithCollector(const ShapeRayCastInput& input, const CdBody& cdBody,
                                            RayHitCollector& collector) const
{
    const Vector4 from{input.m_from.v[0], input.m_from.v[1], input.m_from.v[2], 0.0f};
    const Vector4 dir = Vector4{input.m_to.v[0], input.m_to.v[1], input.m_to.v[2], 0.0f} - from;
    const float dirLenSq = dir.lengthSquared3();

    struct Entry {
        float fraction;
        int sphere;
    };
    Entry entries[kMaxSpheres];
    int numEntries = 0;
    for (int i = 0; i < m_numSpheres; ++i) {
        const Vector4 rel = from - m_spheres[i];
        const float b = 2.0f * rel.dot3(dir);
        if (b >= 0.0f)
            continue;   // moving away from the centre
        const float disc = b * b - 4.0f * dirLenSq * (rel.lengthSquared3() - m_spheres[i].w * m_spheres[i].w);
        if (disc <= 0.0f)
            continue;
        const float scaled = (-b - std::sqrt(disc)) * 0.5f;   // fraction * dirLenSq
        if (scaled >= dirLenSq || scaled < 0.0f)
            continue;   // beyond the end, or the start is inside
        entries[numEntries++] = Entry{scaled / dirLenSq, i};
    }
    std::stable_sort(entries, entries + numEntries,
                     [](const Entry& a, const Entry& b) { return a.fraction < b.fraction; });

    const Transform& bodyToWorld = *static_cast<const Transform*>(cdBody.m_motion);
    for (int i = 0; i < numEntries; ++i) {
        const Vector4& s = m_spheres[entries[i].sphere];
        ShapeRayCastCollectorOutput hit;
        hit.hitFraction = entries[i].fraction;
        hit.extraInfo = entries[i].sphere;
        hit.normal = rotatedDir(bodyToWorld.rotation, (from + dir * hit.hitFraction - s) * (1.0f / s.w));
        hit.normal.w = 0.0f;
        collector.addRayHit(cdBody, hit);
    }
}

// @func 0x008A5C28 hkpMultiSphereShape::castRay
bool MultiSphereShape::castRay(const ShapeRayCastInput& input, ShapeRayCastOutput& output) const
{
    const float* from = input.m_from.v;
    const float dir[3] = {input.m_to.v[0] - from[0], input.m_to.v[1] - from[1], input.m_to.v[2] - from[2]};
    const float dirLenSq = dir[0] * dir[0] + dir[1] * dir[1] + dir[2] * dir[2];
    int best = -1;
    float bestFraction = output.hitFraction;
    for (int i = 0; i < m_numSpheres; ++i) {
        const Vector4& s = m_spheres[i];
        const float rel[3] = {from[0] - s.x, from[1] - s.y, from[2] - s.z};
        const float b = 2.0f * (rel[0] * dir[0] + rel[1] * dir[1] + rel[2] * dir[2]);
        if (b >= 0.0f)
            continue;   // moving away from the centre
        const float c = rel[0] * rel[0] + rel[1] * rel[1] + rel[2] * rel[2] - s.w * s.w;
        const float disc = b * b - 4.0f * dirLenSq * c;
        if (disc <= 0.0f)
            continue;
        const float scaled = (-b - std::sqrt(disc)) * 0.5f;   // fraction * dirLenSq
        if (dirLenSq <= scaled || scaled < 0.0f)
            continue;   // beyond the end, or the start is inside
        const float fraction = scaled / dirLenSq;
        if (fraction < bestFraction) {
            bestFraction = fraction;
            best = i;
        }
    }
    if (best < 0)
        return false;
    const Vector4& s = m_spheres[best];
    const float n[3] = {from[0] + dir[0] * bestFraction - s.x, from[1] + dir[1] * bestFraction - s.y,
                        from[2] + dir[2] * bestFraction - s.z};
    const float len = std::sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
    output.setKey(kInvalidShapeKey);
    output.hitFraction = bestFraction;
    output.normal = {n[0] / len, n[1] / len, n[2] / len, 0.0f};
    return true;
}

// @func 0x008A8800 hkpPlaneShape::collideSpheres
void PlaneShape::collideSpheres(const CollideSpheresInput& input, Vector4* outputArray) const
{
    for (int i = 0; i < input.numSpheres; ++i) {
        const Vector4& sphere = input.spheres[i];
        Vector4& out = outputArray[i];
        out = m_plane;
        out.w = m_plane.dot3(sphere) + m_plane.w - sphere.w;
    }
}

// @func 0x008A3E10 hkpConvexPieceShape::getAabb
void ConvexPieceShapeVertices::getAabb(const Transform& localToWorld, float tolerance, Aabb& out) const
{
    constexpr float kMax = 3.40282e38f;
    out.min = {kMax, kMax, kMax, 0.0f};
    out.max = {-kMax, -kMax, -kMax, 0.0f};
    for (int i = 0; i < m_numVertices; ++i) {
        const Vector4 p = rotatedDir(localToWorld.rotation, m_vertices[i]) + localToWorld.translation;
        out.min = {std::min(out.min.x, p.x), std::min(out.min.y, p.y), std::min(out.min.z, p.z), out.min.w};
        out.max = {std::max(out.max.x, p.x), std::max(out.max.y, p.y), std::max(out.max.z, p.z), out.max.w};
    }
    const float grow = tolerance + m_radius;
    const Vector4 g{grow, grow, grow, 0.0f};
    out.min = out.min - g;
    out.max = out.max + g;
}

// @func 0x008A3700 hkpConvexPieceShape::getCollisionSpheres
const Vector4* ConvexPieceShapeVertices::getCollisionSpheres(Vector4* buffer) const
{
    for (int i = 0; i < m_numVertices; ++i) {
        buffer[i] = m_vertices[i];
        buffer[i].w = m_radius;
    }
    return buffer;
}

// @func 0x0088D380 hkpCompressedMeshShape::setWeldingInfo
void CompressedMeshWelding::setWeldingInfo(ShapeKey key, std::uint16_t weldingInfo)
{
    const std::uint32_t chunkNumber = key >> m_bitsForSubpart;
    if (chunkNumber == 0) {
        m_bigTriangles[key & m_triangleIndexMask].weldingInfo = weldingInfo;
        return;
    }
    Chunk* chunk = &m_chunks[chunkNumber - 1];
    if (chunk->reference != kNoReference)
        chunk = &m_chunks[chunk->reference];
    chunk->weldingInfo[key & m_chunkTriangleMask] = weldingInfo;
}

// @func 0x0088D420 hkpCompressedMeshShape::setWeldingType
void CompressedMeshWelding::setWeldingType(std::uint8_t weldingType)
{
    m_weldingType = weldingType;
    if (weldingType == kWeldingTypeNone)
        return;
    for (Chunk& chunk : m_chunks)
        chunk.weldingInfo.resize(std::size_t(chunk.numTriangles));
}

// @func 0x008A4EE8 hkpMeshShape::initWeldingInfo
void MeshWeldingInit::initWeldingInfo(std::uint8_t weldingType)
{
    m_weldingType = weldingType;
    if (weldingType == kWeldingTypeNone) {
        m_weldingInfo.clear();
        m_weldingInfo.shrink_to_fit();
        return;
    }
    int total = 0;
    for (Subpart& part : m_subparts) {
        part.triangleOffset = total;
        total += part.numTriangles;
    }
    m_weldingInfo.resize(std::size_t(total));
}

// @func 0x009BEFF8 hkpStaticCompoundShape::calcSizeForSpu
int StaticCompoundSpuSize::calcSizeForSpu(const CalcSizeForSpuInput& input, int spuBufferSizeLeft) const
{
    (void)spuBufferSizeLeft;
    constexpr int kOwnSize = 0x70;
    constexpr int kChildBufferSize = 0x100;
    constexpr std::uint32_t kSizeMask = 0xFFFFFF80u;  // child size / 16 from bit 7 up
    constexpr std::uint32_t kFloatTag = 0x3F000000u;
    constexpr std::uint32_t kKeptBits = 0xC0FFF87Fu;
    if (!input.isFixedOrKeyframed)
        return -1;
    for (Instance& instance : m_instances) {
        const int childSize = instance.shape->calcSizeForSpu(input, kChildBufferSize);
        if (childSize == -1)
            return -1;
        instance.translationW = (instance.translationW & kKeptBits) | kFloatTag | ((std::uint32_t(childSize) << 3) & kSizeMask);
    }
    return kOwnSize;
}

void castRayWithCollectorViaCastRay(const Shape& shape, const ShapeRayCastInput& input, const CdBody& cdBody,
                                    RayHitCollector& collector)
{
    ShapeRayCastOutput output;
    output.hitFraction = collector.m_earlyOutHitFraction;
    if (!shape.castRay(input, output))
        return;
    const Transform& bodyToWorld = *static_cast<const Transform*>(cdBody.m_motion);
    output.normal = rotatedDir(bodyToWorld.rotation, output.normal);
    collector.addRayHit(cdBody, output);
}

// @func 0x008A92F0 hkpSampledHeightFieldShape::getHeightAtImpl
float SampledHeightFieldDefaults::getHeightAt(int x, int z) const
{
    (void)x;
    (void)z;
    // The console reports the same (copy-pasted) message from both defaults.
    std::fputs("You must implement collideSpheres!\n", stderr);
    return 0.0f;
}

// @func 0x008A9218 hkpSampledHeightFieldShape::getTriangleFlipImpl
bool SampledHeightFieldDefaults::getTriangleFlip() const
{
    std::fputs("You must implement collideSpheres!\n", stderr);
    return false;
}

// @func 0x008A93B4 hkpSampledHeightFieldShape::collideSpheres
void SampledHeightFieldDefaults::collideSpheres(const PlaneShape::CollideSpheresInput& input, Vector4* outputArray) const
{
    (void)input;
    (void)outputArray;
    std::fputs("You must implement collideSpheres!\n", stderr);
}

// @func 0x008A8974 hkHeightFieldRayForwardingCollector::addRayHit
void HeightFieldRayForwardingCollector::addRayHit(const CdBody& cdBody, const ShapeRayCastCollectorOutput& hitInfo)
{
    ShapeRayCastCollectorOutput worldHit = hitInfo;
    const Transform& bodyToWorld = *static_cast<const Transform*>(cdBody.m_motion);
    worldHit.normal = rotatedDir(bodyToWorld.rotation, hitInfo.normal);
    m_collector->addRayHit(cdBody, worldHit);
    m_earlyOutHitFraction = m_collector->m_earlyOutHitFraction;
}

// @func 0x008A8B14 hkpSampledHeightFieldShape::getCoarseMinMax
void SampledHeightFieldCoarseTree::getCoarseMinMax(int level, int x, int z, Vector4& minOut, Vector4& maxOut) const
{
    const Level& grid = m_levels[level - m_coarseness];
    if (x >= grid.xRes || z >= grid.zRes)
        return;
    const Vector4* cell = grid.minMax + 2 * (x * grid.zRes + z);
    minOut = cell[0];
    maxOut = cell[1];
}

// @func 0x0088D518 hkpCompressedMeshShape::getAabb
void CompressedMeshShapeBounds::getAabb(const Transform& localToWorld, float tolerance, Aabb& out) const
{
    const Vector4 centre = (m_bounds.min + m_bounds.max) * 0.5f;
    const Vector4 halfExtents = (m_bounds.max - m_bounds.min) * 0.5f;
    out = transformedLocalBox(localToWorld, centre, halfExtents, tolerance);
}

// @func 0x008B380C hkpTriSampledHeightFieldCollection::getAabb
void TriSampledHeightFieldCollection::getAabb(const Transform& localToWorld, float tolerance, Aabb& out) const
{
    m_heightfield->getAabb(localToWorld, tolerance + m_radius, out);
    const Vector4& e = m_triangleExtrusion;
    out.min = {std::min(out.min.x, out.min.x + e.x), std::min(out.min.y, out.min.y + e.y),
               std::min(out.min.z, out.min.z + e.z), out.min.w};
    out.max = {std::max(out.max.x, out.max.x + e.x), std::max(out.max.y, out.max.y + e.y),
               std::max(out.max.z, out.max.z + e.z), out.max.w};
}

// The default: the support of the shape's own (untransformed, untolerated) box.
// @func 0x0088C240 hkpShape::getMaximumProjection
float Shape::getMaximumProjection(const Vector4& direction) const
{
    Transform identity;
    static_cast<Matrix3&>(identity.rotation) = Matrix3::identity();
    Aabb box;
    getAabb(identity, 0.0f, box);
    const auto pick = [](float d, float lo, float hi) { return d >= 0.0f ? hi : lo; };
    return direction.x * pick(direction.x, box.min.x, box.max.x) + direction.y * pick(direction.y, box.min.y, box.max.y) +
           direction.z * pick(direction.z, box.min.z, box.max.z);
}

int wrapperSizeForSpu(const void* wrapper, int ownSize, const Shape& child, const CalcSizeForSpuInput& input,
                      int spuBufferSizeLeft, int& childSizeOut)
{
    const int bufferLeft = spuBufferSizeLeft - ownSize;
    const int childSize = child.calcSizeForSpu(input, bufferLeft);
    if (childSize < 0 || childSize > bufferLeft)
        return -1;
    const bool childFollows = static_cast<const void*>(&child) == static_cast<const std::uint8_t*>(wrapper) + ownSize;
    childSizeOut = childFollows ? 0 : childSize;
    return childFollows ? ownSize + childSize : ownSize;
}

// @func 0x008B4AA0 hkpTransformShape::calcSizeForSpu
int TransformShape::calcSizeForSpu(const CalcSizeForSpuInput& input, int spuBufferSizeLeft) const
{
    constexpr int kOwnSize = 0x70;
    return wrapperSizeForSpu(this, kOwnSize, *m_childShape, input, spuBufferSizeLeft, m_childShapeSizeForSpu);
}

// The child sees the direction in its own frame; the translation adds its share.
// @func 0x008B4C20 hkpTransformShape::getMaximumProjection
float TransformShape::getMaximumProjection(const Vector4& direction) const
{
    const Vector4 local = rotatedInverseDir(m_transform.rotation, direction);
    return m_childShape->getMaximumProjection(local) + direction.dot3(m_transform.translation);
}

namespace {
ShapeRayCastInput rayInFrame(const ShapeRayCastInput& input, const Transform& frame)
{
    const Vector4 from = transformedInversePos(frame, {input.m_from.v[0], input.m_from.v[1], input.m_from.v[2], 0.0f});
    const Vector4 to = transformedInversePos(frame, {input.m_to.v[0], input.m_to.v[1], input.m_to.v[2], 0.0f});
    ShapeRayCastInput out = input;
    out.m_from = {{from.x, from.y, from.z, input.m_from.v[3]}};
    out.m_to = {{to.x, to.y, to.z, input.m_to.v[3]}};
    return out;
}
} // namespace

// @func 0x008B5014 hkpTransformShape::castRay
bool TransformShape::castRay(const ShapeRayCastInput& input, ShapeRayCastOutput& output) const
{
    const ShapeRayCastInput local = rayInFrame(input, m_transform);
    output.changeLevel(+1);
    const bool hit = m_childShape->castRay(local, output);
    output.changeLevel(-1);
    if (hit) {
        output.normal = rotatedDir(m_transform.rotation, output.normal);
        output.setKey(0);
    }
    return hit;
}

// The child body is placed by the body's transform times this shape's own.
// @func 0x008B4D28 hkpTransformShape::castRayWithCollector
void TransformShape::castRayWithCollector(const ShapeRayCastInput& input, const CdBody& cdBody,
                                          RayHitCollector& collector) const
{
    Transform childToWorld;
    childToWorld.setMul(*static_cast<const Transform*>(cdBody.m_motion), m_transform);
    const CdBody childBody{m_childShape, 0, &childToWorld, &cdBody};
    m_childShape->castRayWithCollector(rayInFrame(input, m_transform), childBody, collector);
}

// @func 0x008B3708 hkpTriSampledHeightFieldCollection::calcSizeForSpu
int TriSampledHeightFieldCollection::calcSizeForSpu(const CalcSizeForSpuInput& input, int spuBufferSizeLeft) const
{
    constexpr int kOwnSize = 0x40;
    return wrapperSizeForSpu(this, kOwnSize, *m_heightfield, input, spuBufferSizeLeft, m_heightfieldSizeForSpu);
}

namespace {
constexpr int kSpuChildBufferSize = 0x100;
} // namespace

// @func 0x00898370 hkpMoppBvTreeShape::calcSizeForSpu
int MoppBvTreeShape::calcSizeForSpu(const CalcSizeForSpuInput& input, int spuBufferSizeLeft) const
{
    (void)spuBufferSizeLeft;
    constexpr int kOwnSize = 0x40;
    if (m_code->buildType != MoppCode::BuiltWithChunkSubdivision)
        return -1;
    const int childSize = m_child->calcSizeForSpu(input, kSpuChildBufferSize);
    if (childSize < 0 || childSize > kSpuChildBufferSize)
        return -1;
    m_childSizeForSpu = childSize;
    return kOwnSize;
}

// @func 0x008B2340 hkpTriSampledHeightFieldBvTreeShape::calcSizeForSpu
int TriSampledHeightFieldBvTreeShape::calcSizeForSpu(const CalcSizeForSpuInput& input, int spuBufferSizeLeft) const
{
    (void)spuBufferSizeLeft;
    constexpr int kOwnSize = 0x30;
    const int childSize = m_child->calcSizeForSpu(input, kSpuChildBufferSize);
    if (childSize < 0 || childSize > kSpuChildBufferSize)
        return -1;
    m_childSizeForSpu = childSize;
    return kOwnSize;
}

const Shape& TriSampledHeightFieldBvTreeShape::heightField() const
{
    return *static_cast<const TriSampledHeightFieldCollection*>(m_child)->getHeightFieldShape();
}

// @func 0x008B24FC hkpTriSampledHeightFieldBvTreeShape::castRay
bool TriSampledHeightFieldBvTreeShape::castRay(const ShapeRayCastInput& input, ShapeRayCastOutput& output) const
{
    return heightField().castRay(input, output);
}

// @func 0x008B247C hkpTriSampledHeightFieldBvTreeShape::castRayWithCollector
void TriSampledHeightFieldBvTreeShape::castRayWithCollector(const ShapeRayCastInput& input, const CdBody& cdBody,
                                                            RayHitCollector& collector) const
{
    heightField().castRayWithCollector(input, cdBody, collector);
}

// @func 0x008B23AC hkpTriSampledHeightFieldBvTreeShape::queryObb
void TriSampledHeightFieldBvTreeShape::queryObb(const Transform& obbToTree, const Vector4& halfExtents,
                                                float tolerance, std::vector<ShapeKey>& hits) const
{
    queryAabb(transformedLocalBox(obbToTree, Vector4{0.0f, 0.0f, 0.0f, 0.0f}, halfExtents, tolerance), hits);
}

bool TriSampledHeightFieldBvTreeShape::cellsUnder(const Aabb& aabb, CellRange& cellsOut) const
{
    const auto& field = static_cast<const SampledHeightFieldShape&>(heightField());
    const float radius = static_cast<const TriSampledHeightFieldCollection*>(m_child)->m_radius;

    // The part of the (grown) box over the field; heights are not clipped.
    Aabb bounds;
    Transform identity;
    static_cast<Matrix3&>(identity.rotation) = Matrix3::identity();
    field.getAabb(identity, 0.0f, bounds);
    const Vector4 grow{radius, radius, radius, 0.0f};
    Vector4 lo = aabb.min - grow;
    Vector4 hi = aabb.max + grow;
    lo.x = std::max(lo.x, bounds.min.x);
    lo.z = std::max(lo.z, bounds.min.z);
    hi.x = std::min(hi.x, bounds.max.x);
    hi.z = std::min(hi.z, bounds.max.z);
    if (lo.x >= hi.x || lo.y >= hi.y || lo.z >= hi.z)
        return false;

    // Positions go to the nearest 128th of a cell first, so one just short of a cell counts as in it.
    auto cell = [](float position, float offset, float scale, int resolution) {
        const float inGrid = std::max(0.0f, std::min((position + offset) * scale, float(resolution - 2)));
        return int(std::nearbyint(inGrid * 128.0f)) >> 7;
    };
    const Vector4& offset = field.m_floatToIntOffsetFloorCorrected;
    const Vector4& scale = field.m_floatToIntScale;
    // A mirrored axis swaps the two ends.
    const int xa = cell(lo.x, offset.x, scale.x, field.m_xRes), xb = cell(hi.x, offset.x, scale.x, field.m_xRes);
    const int za = cell(lo.z, offset.z, scale.z, field.m_zRes), zb = cell(hi.z, offset.z, scale.z, field.m_zRes);
    const int x0 = std::min(xa, xb), x1 = std::max(xa, xb);
    const int z0 = std::min(za, zb), z1 = std::max(za, zb);

    cellsOut = {x0, x1, z0, z1};
    if (!m_wantAabbRejectionTest)
        return true;

    // The cells' samples reach one past the last cell in both directions.
    bool allBelow = true;
    bool allAbove = true;
    for (int x = x0; x <= x1 + 1 && (allBelow || allAbove); ++x) {
        for (int z = z0; z <= z1 + 1; ++z) {
            const float height = field.getHeightAt(x, z) * field.m_intToFloatScale.y;
            allBelow = allBelow && height <= lo.y;
            allAbove = allAbove && height >= hi.y;
        }
    }
    return !allBelow && !allAbove;
}

// @func 0x008B2770 hkpTriSampledHeightFieldBvTreeShape::queryAabb
void TriSampledHeightFieldBvTreeShape::queryAabb(const Aabb& aabb, std::vector<ShapeKey>& hits) const
{
    CellRange cells;
    if (!cellsUnder(aabb, cells))
        return;
    for (int x = cells.x0; x <= cells.x1; ++x) {
        for (int z = cells.z0; z <= cells.z1; ++z) {
            const ShapeKey key = (ShapeKey(z) << 16) | (ShapeKey(x) << 1);
            hits.push_back(key);
            hits.push_back(key | 1);
        }
    }
}

// @func 0x008B2FC0 hkpTriSampledHeightFieldBvTreeShape::queryAabb (fixed-size output)
int TriSampledHeightFieldBvTreeShape::queryAabb(const Aabb& aabb, ShapeKey* hits, int maxNumKeys) const
{
    // A triangle reaches the box when the box, moved back along the extrusion, reaches the triangle.
    const Vector4& extrusion = static_cast<const TriSampledHeightFieldCollection*>(m_child)->m_triangleExtrusion;
    const Vector4 lo = aabb.min - extrusion, hi = aabb.max - extrusion;
    Aabb swept;
    swept.min = {std::min(aabb.min.x, lo.x), std::min(aabb.min.y, lo.y), std::min(aabb.min.z, lo.z), 0.0f};
    swept.max = {std::max(aabb.max.x, hi.x), std::max(aabb.max.y, hi.y), std::max(aabb.max.z, hi.z), 0.0f};
    CellRange cells;
    if (!cellsUnder(swept, cells))
        return 0;
    int numKeys = 0;
    for (int x = cells.x0; x <= cells.x1; ++x)
        for (int z = cells.z0; z <= cells.z1; ++z)
            for (ShapeKey triangle = 0; triangle < 2 && numKeys < maxNumKeys; ++triangle)
                hits[numKeys++] = (ShapeKey(z) << 16) | (ShapeKey(x) << 1) | triangle;
    return numKeys;
}


// @func 0x00897F80 hkpMoppBvTreeShape::getAabb
// @func 0x008B2588 hkpTriSampledHeightFieldBvTreeShape::getAabb
void SingleChildBvTreeShape::getAabb(const Transform& localToWorld, float tolerance, Aabb& out) const
{
    m_child->getAabb(localToWorld, tolerance, out);
}

// @func 0x00897EF8 hkpMoppBvTreeShape::getContainer
// @func 0x008B22F8 hkpTriSampledHeightFieldBvTreeShape::getContainer
const ShapeContainer* SingleChildBvTreeShape::getContainer() const
{
    return m_child->getContainer();
}

// @func 0x008A5A08 hkpMultiSphereShape::getAabb
void MultiSphereShape::getAabb(const Transform& localToWorld, float tolerance, Aabb& out) const
{
    constexpr float kBig = 3.40282e38f;
    Vector4 lo{kBig, kBig, kBig, 0.0f};
    Vector4 hi{-kBig, -kBig, -kBig, 0.0f};
    for (int i = 0; i < m_numSpheres; ++i) {
        const Vector4 c = transformedPos(localToWorld, m_spheres[i]);
        const float r = m_spheres[i].w;
        lo = {std::min(lo.x, c.x - r), std::min(lo.y, c.y - r), std::min(lo.z, c.z - r), 0.0f};
        hi = {std::max(hi.x, c.x + r), std::max(hi.y, c.y + r), std::max(hi.z, c.z + r), 0.0f};
    }
    const Vector4 grow{tolerance, tolerance, tolerance, 0.0f};
    out.min = lo - grow;
    out.max = hi + grow;
}

// @func 0x008A59C0 hkpMultiSphereShape::getCollisionSpheres
const Vector4* MultiSphereShape::getCollisionSpheres(Vector4* buffer) const
{
    std::copy_n(m_spheres, m_numSpheres, buffer);
    return buffer;
}

// ---- height fields --------------------------------------------------------------------

// @func 0x008A799C hkpCompressedSampledHeightFieldShape::calcSizeForSpu
int CompressedSampledHeightFieldShape::calcSizeForSpu(int spuBufferSizeLeft) const
{
    constexpr int kSizeOnSpu = 0xA0;
    return spuBufferSizeLeft >= kSizeOnSpu ? kSizeOnSpu : -1;
}

// @func 0x008A79BC hkpCompressedSampledHeightFieldShape::getHeightAtImpl
float CompressedSampledHeightFieldShape::getHeightAt(int x, int z) const
{
    return float(m_storage[z * m_xRes + x]) * m_scale + m_offset;
}

// @func 0x008B1AC4 hkpStorageSampledHeightFieldShape::calcSizeForSpu
int StorageSampledHeightFieldShape::calcSizeForSpu(int spuBufferSizeLeft) const
{
    constexpr int kSizeOnSpu = 0x90;
    return spuBufferSizeLeft >= kSizeOnSpu ? kSizeOnSpu : -1;
}

// @func 0x008B1AE4 hkpStorageSampledHeightFieldShape::getHeightAtImpl
float StorageSampledHeightFieldShape::getHeightAt(int x, int z) const
{
    return m_storage[z * m_xRes + x];
}

// @func 0x008B37CC hkpTriSampledHeightFieldCollection::setWeldingInfo
void TriSampledHeightFieldCollection::setWeldingInfo(ShapeKey key, std::int16_t weldingInfo)
{
    const int z = int(key >> 16);
    const int x = int((key >> 1) & 0x7FFF);
    const int triangle = int(key & 1);
    const int quadsPerRow = m_xRes - 1;
    m_weldingInfo[(x + z * quadsPerRow) * 2 + triangle] = weldingInfo;
}

// @func 0x008B3E20 hkpTriSampledHeightFieldCollection::initWeldingInfo
void TriSampledHeightFieldCollection::initWeldingInfo(std::uint8_t weldingType)
{
    if (weldingType == 6) {
        m_ownedWeldingInfo.clear();
        m_ownedWeldingInfo.shrink_to_fit();
        m_weldingInfo = nullptr;
        return;
    }
    m_ownedWeldingInfo.assign(std::size_t((2 * m_xRes - 2) * (m_zRes - 1)), 0);
    m_weldingInfo = m_ownedWeldingInfo.data();
}

// @func 0x008A47A0 hkpMeshShape::setWeldingInfo
void MeshShapeWelding::setWeldingInfo(ShapeKey key, std::int16_t weldingInfo)
{
    const int subpart = int(key >> (32 - m_numBitsForSubpartIndex));
    const ShapeKey triangle = key & (0xFFFFFFFFu >> m_numBitsForSubpartIndex);
    m_weldingInfo[m_subparts[subpart].triangleOffset + int(triangle)] = weldingInfo;
}

// ---- collectors and agents -----------------------------------------------------------

// @func 0x008ED788 hkpSimpleClosestContactCollector::addCdPoint
void SimpleClosestContactCollector::addCdPoint(const CdPoint& point)
{
    const float distance = point.contact.separatingNormal.w;
    if (m_hasHit && distance >= m_hitPoint.separatingNormal.w)
        return;
    m_hasHit = true;
    m_hitPoint = point.contact;
    m_earlyOutDistance = distance;
}

// @func 0x008ED648 hkpClosestCdPointCollector::addCdPoint
void ClosestCdPointCollector::addCdPoint(const CdPoint& point)
{
    const float distance = point.contact.separatingNormal.w;
    if (m_hitPoint.rootCollidableA && distance >= m_hitPoint.contact.separatingNormal.w)
        return;
    m_hitPoint.contact = point.contact;
    m_hitPoint.rootCollidableA = &rootCollidable(*point.cdBodyA);
    m_hitPoint.shapeKeyA = point.cdBodyA->m_shapeKey;
    m_hitPoint.rootCollidableB = &rootCollidable(*point.cdBodyB);
    m_hitPoint.shapeKeyB = point.cdBodyB->m_shapeKey;
    m_earlyOutDistance = distance;
    m_unweldedNormal = point.unweldedNormal;
}

// @func 0x00A86EB8 hkpClosestRayHitCollector::addRayHit
void ClosestRayHitCollector::addRayHit(const CdBody& cdBody, const ShapeRayCastCollectorOutput& hitInfo)
{
    if (hitInfo.hitFraction >= m_rayHit.hitFraction)
        return;
    static_cast<ShapeRayCastCollectorOutput&>(m_rayHit) = hitInfo;
    shapeKeysFromCdBody(m_rayHit.shapeKeys, WorldRayCastOutput::kMaxHierarchyDepth, cdBody);
    m_rayHit.rootCollidable = &rootCollidable(cdBody);
    m_earlyOutHitFraction = hitInfo.hitFraction;
}

namespace {
// The flipped point: `position` on the other body, reversed normal (w kept), bodies swapped.
CdPoint flippedPoint(const CdPoint& point, const Vector4& position)
{
    const Vector4& n = point.contact.separatingNormal;
    CdPoint flipped;
    flipped.contact.position = position;
    flipped.contact.separatingNormal = {-n.x, -n.y, -n.z, n.w};
    flipped.unweldedNormal = flipped.contact.separatingNormal;
    flipped.cdBodyA = point.cdBodyB;
    flipped.cdBodyB = point.cdBodyA;
    return flipped;
}
} // namespace

// @func 0x00867064 hkpLinkedCollidable collision entry sort predicate (partner broad-phase id less)
bool LinkedCollidable::entryLess(const CollisionEntry& a, const CollisionEntry& b)
{
    return a.partner->m_broadPhaseId < b.partner->m_broadPhaseId;
}

// The ids are unique, so any sort gives the console's order.
// @func 0x00867090 hkAlgorithm::quickSortRecursive<hkpLinkedCollidable::CollisionEntry>
// @func 0x008679F8 hkpLinkedCollidable::sortEntries
void LinkedCollidable::sortEntries() { std::sort(m_collisionEntries.begin(), m_collisionEntries.end(), entryLess); }

// @func 0x00867718 hkpLinkedCollidable::getCollisionEntriesSorted
void LinkedCollidable::getCollisionEntriesSorted(bool ownerIsFixed, std::vector<CollisionEntry>& entriesOut) const
{
    entriesOut = m_collisionEntries;
    if (ownerIsFixed)
        std::sort(entriesOut.begin(), entriesOut.end(), entryLess);
}

// @func 0x00866E4C hkpSymmetricAgentFlipCollector::addCdPoint
void SymmetricAgentFlipCollector::addCdPoint(const CdPoint& point)
{
    const Vector4& n = point.contact.separatingNormal;
    const Vector4 position = point.contact.position + n * n.w;
    m_collector->addCdPoint(flippedPoint(point, Vector4{position.x, position.y, position.z, point.contact.position.w}));
    m_earlyOutDistance = m_collector->m_earlyOutDistance;
}

// @func 0x00866D90 hkpSymmetricAgentFlipCastCollector::addCdPoint
void SymmetricAgentFlipCastCollector::addCdPoint(const CdPoint& point)
{
    const float fraction = point.contact.separatingNormal.w;
    const Vector4 position = point.contact.position + m_path * fraction;
    m_collector->addCdPoint(flippedPoint(point, position));
    m_earlyOutDistance = m_collector->m_earlyOutDistance;
}

FixedBufferCdPointCollector::AddCdPointFunc FixedBufferCdPointCollector::s_addCdPointImplementation = nullptr;

// @func 0x00888848 hkpFixedBufferCdPointCollector::addCdPoint
void FixedBufferCdPointCollector::addCdPoint(const CdPoint& point)
{
    if (s_addCdPointImplementation)
        s_addCdPointImplementation(point, *this);
}

void FixedBufferCdPointCollector::storePoint(const CdPoint& point, FixedBufferCdPointCollector& collector)
{
    RootCdPoint* slot;
    if (collector.m_numPoints < collector.m_capacity) {
        slot = &collector.m_results[collector.m_numPoints++];
    } else {
        const auto distance = [](const RootCdPoint& p) { return p.contact.separatingNormal.w; };
        slot = std::max_element(collector.m_results, collector.m_results + collector.m_numPoints,
                                [&](const RootCdPoint& a, const RootCdPoint& b) { return distance(a) < distance(b); });
        if (collector.m_numPoints == 0 || point.contact.separatingNormal.w >= distance(*slot))
            return;
    }
    slot->contact = point.contact;
    slot->rootCollidableA = &rootCollidable(*point.cdBodyA);
    slot->shapeKeyA = point.cdBodyA->m_shapeKey;
    slot->rootCollidableB = &rootCollidable(*point.cdBodyB);
    slot->shapeKeyB = point.cdBodyB->m_shapeKey;
}

FixedBufferRayHitCollector::AddRayHitFunc FixedBufferRayHitCollector::s_addRayHitImplementation = nullptr;

// @func 0x0088A188 hkpFixedBufferRayHitCollector::addRayHit
void FixedBufferRayHitCollector::addRayHit(const CdBody& cdBody, const ShapeRayCastCollectorOutput& hitInfo)
{
    if (s_addRayHitImplementation)
        s_addRayHitImplementation(cdBody, hitInfo, *this);
}

// @func 0x008ED868 hkpFixedBufferRayHitCollector addRayHit implementation
void FixedBufferRayHitCollector::storeHit(const CdBody& cdBody, const ShapeRayCastCollectorOutput& hitInfo,
                                          FixedBufferRayHitCollector& collector)
{
    WorldRayCastOutput* slot;
    if (collector.m_numOutputs < collector.m_capacity) {
        slot = collector.m_next++;
        ++collector.m_numOutputs;
    } else {
        slot = std::max_element(collector.m_results, collector.m_results + collector.m_numOutputs,
                                [](const WorldRayCastOutput& a, const WorldRayCastOutput& b) {
                                    return a.hitFraction < b.hitFraction;
                                });
        if (collector.m_numOutputs == 0 || hitInfo.hitFraction >= slot->hitFraction)
            return;
    }
    slot->normal = hitInfo.normal;
    slot->hitFraction = hitInfo.hitFraction;
    slot->extraInfo = hitInfo.extraInfo;
    slot->rootCollidable = collector.m_rootCollidable ? collector.m_rootCollidable : &rootCollidable(cdBody);
    shapeKeysFromCdBody(slot->shapeKeys, WorldRayCastOutput::kMaxHierarchyDepth, cdBody);
}

// @func 0x008F11FC hkpGskBaseAgent::warpTime
void GskBaseAgentTim::warpTime(float oldTime, float newTime)
{
    if (m_timeOfSeparatingNormal == oldTime) {
        m_timeOfSeparatingNormal = newTime;
        return;
    }
    m_timeOfSeparatingNormal = -1.0f;
    m_separatingNormal = Vector4{};
}

GskManifold::CachePoint* GskBaseAgentPoints::findPoint(ContactPointId id)
{
    for (int i = 0; i < m_cache.m_numContactPoints; ++i) {
        if (m_cache.m_points[i].id == id)
            return &m_cache.m_points[i];
    }
    return nullptr;
}

// @func 0x008F2490 hkpGskBaseAgent::removePoint
void GskBaseAgentPoints::removePoint(ContactPointId id)
{
    if (GskManifold::CachePoint* point = findPoint(id))
        m_cache.removePoint(int(point - m_cache.m_points));
}

// @func 0x009AAE90 hkpGskManifold_removePoint
void GskManifold::removePoint(int index)
{
    --m_numContactPoints;
    m_points[index] = m_points[m_numContactPoints];

    // Which vertices do the remaining points still use?
    bool used[kMaxVertices] = {};
    for (int p = 0; p < m_numContactPoints; ++p) {
        const CachePoint& point = m_points[p];
        const int numVertices = point.dimA + point.dimB;
        for (int v = 0; v < numVertices && v < 4; ++v)
            used[point.vertices[v]] = true;
    }

    // Compact the vertex list, remembering each old vertex's new index. A vertex that
    // is dropped maps to the index of the next kept one (only its count matters).
    const int numVertices = m_numVertsA + m_numVertsB;
    std::uint8_t remap[kMaxVertices + 1] = {};
    int kept = 0;
    for (int v = 0; v < numVertices; ++v) {
        remap[v] = std::uint8_t(kept);
        if (used[v])
            m_vertices[kept++] = m_vertices[v];
    }
    remap[numVertices] = std::uint8_t(kept);

    const int keptA = remap[m_numVertsA];
    m_numVertsA = std::uint8_t(keptA);
    m_numVertsB = std::uint8_t(kept - keptA);

    for (int p = 0; p < m_numContactPoints; ++p) {
        for (std::uint8_t& vertex : m_points[p].vertices)
            vertex = remap[vertex & (kMaxVertices - 1)];
    }
}

// @func 0x008F22EC hkpGskBaseAgent::commitPotential
void GskBaseAgentPoints::commitPotential(ContactPointId newId)
{
    if (GskManifold::CachePoint* point = findPoint(kPotentialId))
        point->id = newId;
}

// @func 0x008F2368 hkpGskBaseAgent::createZombie
void GskBaseAgentPoints::createZombie(ContactPointId id)
{
    if (GskManifold::CachePoint* point = findPoint(id)) {
        point->dimA = 0;
        point->dimB = 0;
    }
}

// @func 0x008CDD38 hkpConvexListAgent::commitPotential
void ConvexListAgentPoints::commitPotential(ContactPointId newId)
{
    if (m_inGskMode)
        GskBaseAgentPoints::commitPotential(newId);
}

// @func 0x008CDE9C hkpConvexListAgent::createZombie
void ConvexListAgentPoints::createZombie(ContactPointId id)
{
    if (m_inGskMode)
        GskBaseAgentPoints::createZombie(id);
}

// @func 0x008CDE64 hkpConvexListAgent::removePoint
void ConvexListAgentPoints::removePoint(ContactPointId id)
{
    if (m_inGskMode)
        GskBaseAgentPoints::removePoint(id);
}

// ---- constraints ----------------------------------------------------------------------

// @func 0x00916118 hkpPulleyConstraintData::isValid
bool PulleyConstraintData::isValid() const
{
    return m_ropeLength > 0.0f && m_leverageOnBodyB > 0.0f;
}

// @func 0x0090EBA4 hkpPointToPathConstraintData::isValid
bool PointToPathConstraintData::isValid() const
{
    return m_path != nullptr && m_angularConstrainedDOF != 0;
}

// @func 0x0090F40C hkpPointToPlaneConstraintData::isValid
// @func 0x009101B4 hkpRotationalConstraintData::isValid
// @func 0x00911EC0 hkpHingeLimitsData::isValid
bool TwoBasisConstraintData::isValid() const
{
    constexpr float kOrthonormalEpsilon = 1e-5f;
    return m_basisA.isOrthonormal(kOrthonormalEpsilon) && m_basisB.isOrthonormal(kOrthonormalEpsilon);
}

namespace {
constexpr float kRadiusEpsilon = 1.1920929e-7f;   // HK_REAL_EPSILON
constexpr float kConeUnused = -100.0f;
constexpr float kPi = 3.14159265f;

bool nonZero(float value) { return std::fabs(value) >= kRadiusEpsilon; }

// The ragdoll checks: the cone's minimum is the unused marker, the cone's maximum is
// in [0, pi] (strictly below pi when `openAtPi` is false) and both ranges are ordered.
bool ragdollLimitsValid(const RagdollLimits& l, bool openAtPi)
{
    if (l.m_coneMinAngle != kConeUnused)
        return false;
    if (!(l.m_coneMaxAngle >= 0.0f))
        return false;
    if (openAtPi ? !(l.m_coneMaxAngle <= kPi) : !(l.m_coneMaxAngle < kPi))
        return false;
    return l.m_twistMinAngle <= l.m_twistMaxAngle && l.m_planesMinAngle <= l.m_planesMaxAngle;
}
} // namespace

// @func 0x0090C25C hkpBallAndSocketConstraintData::isValid
bool BallAndSocketConstraintData::isValid() const
{
    return m_stabilizationSet != 0 || m_pivotsSet != 0;
}

// @func 0x0090C6C8 hkpHingeConstraintData::isValid
bool HingeConstraintData::isValid() const
{
    if (m_stabilizationSet == 0 && m_transformsSet == 0)
        return false;
    return TwoBasisConstraintData::isValid();
}

// @func 0x0090CA94 hkpLimitedHingeConstraintData::isValid
bool LimitedHingeConstraintData::isValid() const
{
    if (m_stabilizationSet == 0 && m_transformsSet == 0)
        return false;
    if (!TwoBasisConstraintData::isValid())
        return false;
    return m_angularLimitsEnabled != 0 && m_frictionEnabled != 0;
}

// @func 0x0090C46C hkpCogWheelConstraintData::isValid
bool CogWheelConstraintData::isValid() const
{
    return TwoBasisConstraintData::isValid() && nonZero(m_cogWheelRadiusA) && nonZero(m_cogWheelRadiusB);
}

// @func 0x0090FA1C hkpRackAndPinionConstraintData::isValid
bool RackAndPinionConstraintData::isValid() const
{
    return TwoBasisConstraintData::isValid() && nonZero(m_pinionRadiusOrScrewPitch);
}

// @func 0x0090F644 hkpPrismaticConstraintData::isValid
bool PrismaticConstraintData::isValid() const
{
    return TwoBasisConstraintData::isValid() && m_minLinearLimit <= m_maxLinearLimit;
}

// @func 0x0090FC14 hkpRagdollConstraintData::isValid
bool RagdollConstraintData::isValid() const
{
    if (m_stabilizationSet == 0 && m_transformsSet == 0)
        return false;
    return TwoBasisConstraintData::isValid() && ragdollLimitsValid(m_limits, true);
}

// @func 0x00913330 hkpRagdollLimitsData::isValid
bool RagdollLimitsData::isValid() const
{
    return TwoBasisConstraintData::isValid() && ragdollLimitsValid(m_limits, false);
}

// @func 0x009104D8 hkpWheelConstraintData::isValid
bool WheelConstraintData::isValid() const
{
    constexpr float kOrthonormalEpsilon = 1e-5f;
    return TwoBasisConstraintData::isValid() && m_steeringBasis.isOrthonormal(kOrthonormalEpsilon) &&
           m_suspensionBasis.isOrthonormal(kOrthonormalEpsilon) && m_suspensionMin <= m_suspensionMax;
}

// @func 0x0091088C hkpBreakableConstraintData::isValid
// @func 0x0091576C hkpMalleableConstraintData::isValid
bool WrappingConstraintData::isValid() const
{
    return m_constraintData->isValid();
}

// @func 0x00915728 hkpMalleableConstraintData::getRuntimeInfo
void WrappingConstraintData::getRuntimeInfo(bool wantRuntime, RuntimeInfo& infoOut) const
{
    m_constraintData->getRuntimeInfo(wantRuntime, infoOut);
}

// ---- animation ------------------------------------------------------------------------

// @func 0x00A59A04 hkaAnimation::getExtractedMotionReferenceFrame
void AnimationExtractedMotion::getExtractedMotionReferenceFrame(float time, QsTransform& motionOut) const
{
    m_extractedMotion->getReferenceFrame(time, motionOut);
}

// @func 0x00A59A80 hkaAnimation::getExtractedMotionDeltaReferenceFrame
void AnimationExtractedMotion::getExtractedMotionDeltaReferenceFrame(float time, float nextTime, int loops,
                                                                     QsTransform& deltaMotionOut, float cropStartAmount,
                                                                     float cropEndAmount) const
{
    m_extractedMotion->getDeltaReferenceFrame(time, nextTime, loops, deltaMotionOut, cropStartAmount, cropEndAmount);
}

// ---- scene / mesh data ----------------------------------------------------------------

// @func 0x00A084C8 hkMemoryMeshMaterial::getColors
void MemoryMeshMaterial::getColors(Vector4& diffuse, Vector4& ambient, Vector4& specular, Vector4& emissive) const
{
    diffuse = m_diffuseColor;
    ambient = m_ambientColor;
    specular = m_specularColor;
    emissive = m_emissiveColor;
}

// @func 0x00A08468 hkMemoryMeshMaterial::createCompatibleVertexFormat
int MemoryMeshMaterial::createCompatibleVertexFormat(const VertexFormat& format, VertexFormat& formatOut) const
{
    formatOut = format;
    return 0;
}

// @func 0x00A08404 hkMemoryMeshMaterial::createCompatibleVertexBuffer
ReferencedObject* MemoryMeshMaterial::createCompatibleVertexBuffer(ReferencedObject* buffer) const
{
    buffer->addReference();
    return buffer;
}

// @func 0x00A08494 hkMemoryMeshMaterial::setColors
void MemoryMeshMaterial::setColors(const Vector4& diffuse, const Vector4& ambient, const Vector4& specular,
                                   const Vector4& emissive)
{
    m_diffuseColor = diffuse;
    m_ambientColor = ambient;
    m_specularColor = specular;
    m_emissiveColor = emissive;
}

// @func 0x0086824C hkp3AxisSweep::getExtents
void AxisSweep3::getExtents(Vector4& worldMin, Vector4& worldMax) const
{
    worldMin = m_aabbMin;
    worldMax = m_aabbMax;
}

// Destroying the lock is all these destructors do.
// @func 0x007D4878 hkReferencedObjectLock::~hkReferencedObjectLock
ReferencedObjectLock::~ReferencedObjectLock() = default;

// @func 0x007D4778 hkReferencedObjectLock::~hkReferencedObjectLock (deleting)
void ReferencedObjectLock::destroyAndFree(ReferencedObjectLock* lock)
{
    const int size = lock->m_memSizeAndFlags;
    lock->~ReferencedObjectLock();
    MemoryRouter::getInstance().heap().blockFree(lock, size);
}

// @func 0x00A7E1C8 hkRegisterCheckUtil::create
RegisterCheckUtil* RegisterCheckUtil::create() { return new RegisterCheckUtil(); }

RegisterCheckUtil& RegisterCheckUtil::getInstance()
{
    static RegisterCheckUtil* instance = create();
    return *instance;
}

// hkOptionalComponent::_register: each component's registration function links its
// record in before installing its hooks.
// @func 0x00A7E2C0 hkOptionalComponent::_register
void RegisterCheckUtil::registerComponent(OptionalComponent& component)
{
    if (component.isRegistered)
        return;
    std::lock_guard<std::mutex> lock(m_lock);
    component.isRegistered = true;
    component.next = m_head;
    m_head = &component;
}

// @func 0x00A7E0E8 hkRegisterCheckUtil::~hkRegisterCheckUtil
RegisterCheckUtil::~RegisterCheckUtil() = default;

// @func 0x00A7E134 hkRegisterCheckUtil::~hkRegisterCheckUtil (deleting)
void RegisterCheckUtil::destroyAndFree(RegisterCheckUtil* util)
{
    const int size = util->m_memSizeAndFlags;
    util->~RegisterCheckUtil();
    MemoryRouter::getInstance().heap().blockFree(util, size);
}

// @func 0x008E8138 hkAgentNnMachine_FindAgent
void* findAgent(const LinkedCollidable& a, const LinkedCollidable& b)
{
    const bool searchA = a.m_collisionEntries.size() <= b.m_collisionEntries.size();
    const LinkedCollidable& owner = searchA ? a : b;
    const LinkedCollidable& partner = searchA ? b : a;
    for (const LinkedCollidable::CollisionEntry& entry : owner.m_collisionEntries) {
        if (entry.partner == &partner)
            return entry.agentEntry;
    }
    return nullptr;
}

// @func 0x00A0D254 hkStorageSkinnedMeshShape::getBoneSection
void StorageSkinnedMeshShape::getBoneSection(int index, BoneSection& sectionOut) const
{
    const BoneSection& section = m_boneSections[std::size_t(index)];
    if (section.meshShape)
        section.meshShape->addReference();
    if (sectionOut.meshShape)
        sectionOut.meshShape->removeReference();
    sectionOut = section;
}

// @func 0x00A0D50C hkStorageSkinnedMeshShape::addBoneSection
void StorageSkinnedMeshShape::addBoneSection(ReferencedObject* meshShape, std::uint16_t startBone,
                                             std::uint16_t numBones)
{
    if (meshShape)
        meshShape->addReference();
    m_boneSections.push_back(BoneSection{meshShape, startBone, numBones});
}

// The console bubble-sorts in place; a stable sort gives the same order.
// @func 0x00A0D2F0 hkStorageSkinnedMeshShape::sortParts
void StorageSkinnedMeshShape::sortParts()
{
    std::stable_sort(m_parts.begin(), m_parts.end(),
                     [](const Part& a, const Part& b) { return a.boneIndex < b.boneIndex; });
}

// @func 0x00A0D1A8 hkStorageSkinnedMeshShape::addPart
void StorageSkinnedMeshShape::addPart(const Part& part)
{
    m_parts.push_back(part);
}

} // namespace hk

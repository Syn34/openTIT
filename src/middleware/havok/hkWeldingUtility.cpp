// See hkWeldingUtility.h.
#include "middleware/havok/hkWeldingUtility.h"

#include <algorithm>
#include <cmath>

#include "middleware/havok/hkMeshShapes.h"

namespace hk {

namespace {
constexpr float kPi = 3.14159265f;

WeldingUtility::SinCosTableEntry g_sinCosTable[WeldingUtility::kNumAngles];
bool g_tableInitialized = false;
} // namespace

// @func 0x00A87868 hkpWeldingUtility::initWeldingTable
void WeldingUtility::initWeldingTable(float edgeNormalSnapDeltaAngle, float triangleNormalSnapDeltaAngle)
{
    for (int code = 0; code < kNumAngles; ++code) {
        const float angle = float(code) * (kPi / 15.0f) - kPi;
        SinCosTableEntry& row = g_sinCosTable[code];
        row.cosAccept0 = std::cos(angle);
        row.sinAccept0 = std::sin(angle);

        const float snap0 = std::min(angle + edgeNormalSnapDeltaAngle, kPi);
        const float snap1 = std::max(kPi - triangleNormalSnapDeltaAngle, snap0);
        row.cosSnap0 = std::cos(snap0);
        row.cosSnap1 = std::cos(snap1);
        row.cosAccept1 = -1.0f;
        row.sinAccept1 = 0.0f;
    }
    g_tableInitialized = true;
}

const WeldingUtility::SinCosTableEntry& WeldingUtility::entry(int code)
{
    if (!g_tableInitialized)
        initWeldingTable(kDefaultEdgeSnapAngle, kDefaultTriangleSnapAngle);
    return g_sinCosTable[code];
}

// --- hkpTriangleShape::weldContactPoint -------------------------------------------------

namespace {
Vector4 normalized3(const Vector4& v)
{
    const float lengthSquared = v.lengthSquared3();
    if (lengthSquared <= 0.0f)
        return {0.0f, 0.0f, 0.0f, 0.0f};
    const float inverse = 1.0f / std::sqrt(lengthSquared);
    return {v.x * inverse, v.y * inverse, v.z * inverse, 0.0f};
}
} // namespace

int WeldingUtility::codeOf(float angle)
{
    const int code = int(std::lround((angle + kPi) * (15.0f / kPi)));
    return std::clamp(code, 0, kNumAngles - 1);
}

// Two-sided triangles are seen from the side the normal comes from; from the back a ridge is a valley. The normal
// may lean over an edge as far as the surface of the neighbour there, not at all towards a flat or rising one. A
// corner has two edges to look at. When it leans further the neighbour has the contact and this one goes; only a
// shape whose core is inside the triangle, where the normal says little, has it turned back to that limit.
// NOTE: the console does this with a classification into sectors, four at a time.
TriangleShape::WeldResult TriangleShape::weldTwoSided(const std::uint16_t* featureIds, int numFeatures,
                                                      const Vector4& contactPointWs, const Transform& triangleToWorld,
                                                      const ConvexShape* collidingShape,
                                                      const Transform* collidingToWorld,
                                                      Vector4& separatingNormal) const
{
    if (numFeatures >= 3)
        return WeldResult::AcceptUnmodified;
    const Vector4 face = normalized3((m_vertices[1] - m_vertices[0]).cross(m_vertices[2] - m_vertices[0]));
    const Vector4 local = rotatedInverseDir(triangleToWorld.rotation, separatingNormal);
    const float side = local.dot3(face) < 0.0f ? -1.0f : 1.0f;
    const Vector4 upwards = face * side;

    const int corner = featureIds[0] % 3;
    int edges[2] = {corner, (corner + 2) % 3};   // the ones that start and end in the corner
    int numEdges = 2;
    if (numFeatures == 2) {
        const int other = featureIds[1] % 3;
        if (corner == other)
            return WeldResult::AcceptUnmodified;
        edges[0] = (corner + 1) % 3 == other ? corner : other;
        numEdges = 1;
    }

    constexpr float kTolerance = 0.1f;       // about half the step between two codes
    constexpr float kFlatTolerance = 0.02f;
    float worst = 0.0f, limit = 0.0f;
    bool isValley = false;
    Vector4 outward;
    for (int i = 0; i < numEdges; ++i) {
        const int code = (m_weldingInfo >> (5 * edges[i])) & 0x1F;
        if (code == WeldingUtility::kNoWeldingCode)
            continue;
        const Vector4 direction = normalized3(m_vertices[(edges[i] + 1) % 3] - m_vertices[edges[i]]);
        const Vector4 out = direction.cross(face);
        const float neighbour = side * (float(code) * (kPi / 15.0f) - kPi);
        const float lean = std::atan2(local.dot3(out), local.dot3(upwards));
        const float excess = lean - std::max(neighbour, 0.0f)
                           - (std::fabs(neighbour) < kFlatTolerance ? kFlatTolerance : kTolerance);
        if (excess > worst) {
            worst = excess;
            limit = std::max(neighbour, 0.0f);
            isValley = neighbour < -kTolerance;
            outward = out;
        }
    }
    if (worst <= 0.0f)
        return WeldResult::AcceptUnmodified;
    if (isValley || !collidingShape || !collidingToWorld || separatingNormal.w > -collidingShape->m_radius)
        return WeldResult::Reject;

    const Vector4 snapped =
        rotatedDir(triangleToWorld.rotation, normalized3(upwards * std::cos(limit) + outward * std::sin(limit)));
    Vector4 support;
    collidingShape->getSupportingVertex(rotatedInverseDir(collidingToWorld->rotation, snapped * -1.0f), support);
    const float distance =
        snapped.dot3(transformedPos(*collidingToWorld, support) - contactPointWs) - collidingShape->m_radius;
    if (distance > std::max(separatingNormal.w, 0.0f))
        return WeldResult::Reject;
    separatingNormal = snapped;
    separatingNormal.w = distance;
    return WeldResult::AcceptModified;
}

// The contact lies on a corner or an edge (feature ids are vertex ids; 3 ids = the face,
// left alone). The edge is (corner, next corner); its welding code says at which angle
// the neighbouring triangle continues. A normal leaning further out over the edge than
// the neighbour's surface allows is replaced by the snap normal of that code (in the
// triangle's frame: face normal * cos + outward edge direction * sin), with the distance
// along the new normal.
// @func 0x008A10A8 hkpTriangleShape::weldContactPoint
TriangleShape::WeldResult TriangleShape::weldContactPoint(std::uint16_t* featureIds, std::uint8_t& numFeatures,
                                                          const Vector4& contactPointWs,
                                                          const Transform& triangleToWorld,
                                                          const ConvexShape* collidingShape,
                                                          const Transform* collidingToWorld,
                                                          Vector4& separatingNormal) const
{
    if (m_weldingType == WeldingUtility::WeldingTypeNone || numFeatures == 0)
        return WeldResult::AcceptUnmodified;
    if (m_weldingType == WeldingUtility::WeldingTypeTwoSided)
        return weldTwoSided(featureIds, numFeatures, contactPointWs, triangleToWorld, collidingShape, collidingToWorld,
                            separatingNormal);

    auto cornerOf = [](int vertexId) { return vertexId % 3; };
    int corner = cornerOf(featureIds[0]);
    if (numFeatures >= 3)
        return WeldResult::AcceptUnmodified;   // the face itself
    if (numFeatures == 2) {
        const int other = cornerOf(featureIds[1]);
        if (corner == other)
            return WeldResult::AcceptUnmodified;
        // Order the pair along the triangle's winding.
        if ((corner + 1) % 3 != other) {
            featureIds[0] = std::uint16_t(other);
            featureIds[1] = std::uint16_t(corner);
            corner = other;
        }
        numFeatures = 2;
    }

    const int code = (m_weldingInfo >> (5 * corner)) & 0x1F;
    if (code == WeldingUtility::kNoWeldingCode)
        return WeldResult::AcceptUnmodified;
    const WeldingUtility::SinCosTableEntry& row = WeldingUtility::entry(code);

    // The triangle's frame: face normal and the edge's outward direction in its plane.
    const Vector4& a = m_vertices[corner];
    const Vector4& b = m_vertices[(corner + 1) % 3];
    const Vector4& c = m_vertices[(corner + 2) % 3];
    Vector4 faceNormal = normalized3((b - a).cross(c - a));
    const Vector4 edgeDirection = normalized3(b - a);
    Vector4 outward = edgeDirection.cross(faceNormal);

    const Vector4 localNormal = rotatedInverseDir(triangleToWorld.rotation, separatingNormal);
    float cosAngle = localNormal.dot3(faceNormal);
    const std::uint8_t type = m_weldingType;
    float snapCos, snapSin;
    bool needsSnap;
    if (type == WeldingUtility::WeldingTypeAnticlockwise) {
        needsSnap = cosAngle < row.cosAccept0;
        snapCos = row.cosAccept0;
        snapSin = row.sinAccept0;
    } else {
        needsSnap = cosAngle > row.cosAccept1;
        snapCos = row.cosAccept1;
        snapSin = row.sinAccept1;
    }
    if (!needsSnap)
        return WeldResult::AcceptUnmodified;

    const Vector4 snapLocal = normalized3(faceNormal * snapCos + outward * snapSin);
    const Vector4 snapWorld = rotatedDir(triangleToWorld.rotation, snapLocal);
    float distance = std::fabs(cosAngle) * separatingNormal.w;

    if (m_isExtruded) {
        // The distance along the snapped normal may not exceed the contact's own height
        // above the edge.
        const Vector4 contactLocal = transformedInversePos(triangleToWorld, contactPointWs);
        distance = std::min(distance, snapLocal.dot3(contactLocal - a));
    } else if (collidingShape && collidingToWorld) {
        // Keep the contact only if the other shape actually reaches past the contact
        // point along the new normal.
        const Vector4 directionLocal = rotatedInverseDir(collidingToWorld->rotation, snapWorld * -1.0f);
        Vector4 support;
        collidingShape->getSupportingVertex(directionLocal, support);
        support.w = 1.0f;
        const Vector4 supportWorld = transformedPos(*collidingToWorld, support);
        if (!(snapWorld.dot3(contactPointWs - supportWorld) < 0.0f))
            return WeldResult::Reject;
    }

    separatingNormal = snapWorld;
    separatingNormal.w = distance;
    return WeldResult::AcceptModified;
}

} // namespace hk

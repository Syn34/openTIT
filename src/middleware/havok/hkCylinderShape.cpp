// hkpCylinderShape; see hkCylinderShape.h. The @func tags of these queries are on the
// PC-world adapter of the same name in sly/physics/HavokShapeAdapters.cpp.
#include "middleware/havok/hkCylinderShape.h"

#include <algorithm>
#include <cmath>

#include "middleware/havok/hkCollidable.h"

namespace hk {

namespace {

constexpr float kSegmentStep = 0.37210527f;   // sine step between two rim segments
constexpr std::uint16_t kSegmentMask = 0x0F;
constexpr std::uint16_t kFirstAxisMajorBit = 0x10;
constexpr std::uint16_t kFirstAxisPositiveBit = 0x20;
constexpr std::uint16_t kSecondAxisPositiveBit = 0x40;

Vector4 normalized(const Vector4& v)
{
    const float lengthSquared = v.lengthSquared3();
    return lengthSquared > 0.0f ? v * (1.0f / std::sqrt(lengthSquared)) : Vector4{};
}

} // namespace

// NOTE: the console only ever loads cylinders from packfiles, which carry the disc axes;
// how the tools chose them is not known. Any perpendicular pair describes the same shape.
CylinderShape::CylinderShape(const Vector4& a, const Vector4& b, float cylinderRadius, float convexRadius)
    : m_cylRadius(cylinderRadius), m_vertexA{a.x, a.y, a.z, cylinderRadius + convexRadius},
      m_vertexB{b.x, b.y, b.z, cylinderRadius + convexRadius}
{
    m_type = kShapeType;
    m_radius = convexRadius;
    const Vector4 axis = normalized(b - a);
    const bool alongX = std::fabs(axis.x) > 0.9f;
    m_perpendicular1 = normalized(axis.cross(alongX ? Vector4{0, 1, 0, 0} : Vector4{1, 0, 0, 0}));
    m_perpendicular2 = axis.cross(m_perpendicular1);   // so that 1 x 2 points from A to B
    m_perpendicular1.w = m_perpendicular2.w = 0.0f;
}

// The box around the two end discs, grown by the radius and the tolerance.
void CylinderShape::getAabb(const Transform& localToWorld, float tolerance, Aabb& out) const
{
    const Vector4 a = transformedPos(localToWorld, m_vertexA);
    const Vector4 b = transformedPos(localToWorld, m_vertexB);
    const Vector4 axis = normalized(b - a);
    const auto discExtent = [this](float along) {
        return m_cylRadius * std::sqrt(std::max(0.0f, 1.0f - along * along));
    };
    const float grow = m_radius + tolerance;
    const Vector4 extent{discExtent(axis.x) + grow, discExtent(axis.y) + grow, discExtent(axis.z) + grow, 0.0f};
    out.min = Vector4{std::min(a.x, b.x), std::min(a.y, b.y), std::min(a.z, b.z), 0.0f} - extent;
    out.max = Vector4{std::max(a.x, b.x), std::max(a.y, b.y), std::max(a.z, b.z), 0.0f} + extent;
}

void CylinderShape::getSupportingVertex(const Vector4& direction, Vector4& supportingVertexOut) const
{
    float first = m_perpendicular1.dot3(direction);
    float second = m_perpendicular2.dot3(direction);
    const float lengthSquared = first * first + second * second;
    if (lengthSquared > 1.42109e-14f) {
        const float scale = 1.0f / std::sqrt(lengthSquared);
        first *= scale;
        second *= scale;
    } else {   // straight along the axis: any rim point will do
        first = 1.0f;
        second = 0.0f;
    }
    const bool firstIsMajor = std::fabs(second) <= std::fabs(first);
    const float minor = std::min(std::fabs(first), std::fabs(second));

    // The segments' own points are at half steps, so rounding down finds the nearest one.
    constexpr float kRoundUp = 0.06f;
    auto id = std::uint16_t(int(minor / kSegmentStep + kRoundUp));
    if (firstIsMajor)
        id |= kFirstAxisMajorBit;
    if (first >= 0.0f)
        id |= kFirstAxisPositiveBit;
    if (second >= 0.0f)
        id |= kSecondAxisPositiveBit;
    if (direction.dot3(m_vertexB - m_vertexA) <= 0.0f)
        id |= kEndABit;
    convertVertexIdsToVertices(&id, 1, &supportingVertexOut);
}

void CylinderShape::convertVertexIdsToVertices(const std::uint16_t* ids, int numIds, Vector4* verticesOut) const
{
    for (int i = 0; i < numIds; ++i) {
        const std::uint16_t id = ids[i];
        const float minor = (float(id & kSegmentMask) + 0.5f) * kSegmentStep;
        const float major = std::sqrt(1.0f - minor * minor);
        float first = (id & kFirstAxisMajorBit) ? major : minor;
        float second = (id & kFirstAxisMajorBit) ? minor : major;
        if (!(id & kFirstAxisPositiveBit))
            first = -first;
        if (!(id & kSecondAxisPositiveBit))
            second = -second;
        const Vector4& end = (id & kEndABit) ? m_vertexA : m_vertexB;
        verticesOut[i] = end + (m_perpendicular1 * first + m_perpendicular2 * second) * m_cylRadius;
        setVertexId(verticesOut[i], id);
    }
}

void CylinderShape::getCentre(Vector4& centreOut) const { centreOut = (m_vertexA + m_vertexB) * 0.5f; }

const Vector4* CylinderShape::getCollisionSpheres(Vector4* buffer) const
{
    const Vector4 path = m_vertexB - m_vertexA;
    float rim = m_cylRadius;
    float endInset = 0.0f;
    // As long as it is wide: the two end spheres become one large sphere in the middle.
    if (path.lengthSquared3() == 4.0f * m_cylRadius * m_cylRadius) {
        rim *= m_cylBaseRadiusFactorForHeightFieldCollisions;
        endInset = m_cylRadius;
    }
    constexpr float kDiagonal = 0.70710677f;
    constexpr float kRimDirections[8][2] = {{1, 0},  {kDiagonal, kDiagonal},   {0, 1},  {-kDiagonal, kDiagonal},
                                            {-1, 0}, {-kDiagonal, -kDiagonal}, {0, -1}, {kDiagonal, -kDiagonal}};
    int count = 0;
    for (const Vector4* end : {&m_vertexA, &m_vertexB}) {
        for (const auto& d : kRimDirections) {
            Vector4& sphere = buffer[count++];
            sphere = *end + (m_perpendicular1 * d[0] + m_perpendicular2 * d[1]) * rim;
            sphere.w = m_radius;
        }
    }
    const Vector4 axis = m_perpendicular1.cross(m_perpendicular2);
    buffer[count] = m_vertexA + axis * endInset;
    buffer[count++].w = m_radius + endInset;
    buffer[count] = m_vertexB - axis * endInset;
    buffer[count++].w = m_radius + endInset;
    return buffer;
}

bool CylinderShape::castRay(const ShapeRayCastInput& input, ShapeRayCastOutput& output) const
{
    const Vector4 from{input.m_from.v[0], input.m_from.v[1], input.m_from.v[2], 0.0f};
    const Vector4 to{input.m_to.v[0], input.m_to.v[1], input.m_to.v[2], 0.0f};
    const Vector4 path = to - from;
    const Vector4 axis = normalized(m_vertexB - m_vertexA);
    const float height = axis.dot3(m_vertexB - m_vertexA) + 2.0f * m_radius;
    const float radius = m_cylRadius + m_radius;
    const Vector4 start = from - (m_vertexA - axis * m_radius);   // from the grown bottom's centre

    float enter = -1.0f, leave = 1.0f;
    Vector4 normal;
    const auto clip = [&](float in, float out, const Vector4& inNormal) {
        if (in > enter) {
            enter = in;
            normal = inNormal;
        }
        leave = std::min(leave, out);
    };

    // The slab between the end planes.
    const float startAlong = start.dot3(axis), pathAlong = path.dot3(axis);
    if (pathAlong != 0.0f) {
        const float bottom = -startAlong / pathAlong, top = (height - startAlong) / pathAlong;
        if (pathAlong > 0.0f)
            clip(bottom, top, axis * -1.0f);
        else
            clip(top, bottom, axis);
    } else if (startAlong < 0.0f || startAlong > height) {
        return false;
    }

    // The infinite tube.
    const Vector4 startAcross = start - axis * startAlong;
    const Vector4 pathAcross = path - axis * pathAlong;
    const float a = pathAcross.lengthSquared3();
    const float b = startAcross.dot3(pathAcross);
    const float c = startAcross.lengthSquared3() - radius * radius;
    if (a > 0.0f) {
        const float discriminant = b * b - a * c;
        if (discriminant < 0.0f)
            return false;
        const float root = std::sqrt(discriminant);
        const float in = (-b - root) / a;
        clip(in, (-b + root) / a, (startAcross + pathAcross * in) * (1.0f / radius));
    } else if (c > 0.0f) {
        return false;
    }

    // Rays that start inside do not hit.
    if (enter > leave || enter < 0.0f || enter >= output.hitFraction)
        return false;
    output.normal = normal;
    output.normal.w = 0.0f;
    output.hitFraction = enter;
    output.setKey(kInvalidShapeKey);
    return true;
}

} // namespace hk

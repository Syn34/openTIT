// hkpCylinderShape: the segment A-B swept by a disc and rounded by the convex radius.
#pragma once
#include "middleware/havok/hkConvexShape.h"

namespace hk {

// GSK sees the two rims as a handful of points: two segments per eighth of a turn. A
// vertex id holds the segment (bits 0-3), which of the two disc axes is the larger
// component (bit 4), the signs along the axes (bits 5 and 6) and the end (bit 7: A).
class CylinderShape : public ConvexShape {
public:
    static constexpr std::uint8_t kShapeType = 0x01;   // hkcdShapeType::CYLINDER
    static constexpr int kNumCollisionSpheres = 18;
    static constexpr std::uint16_t kEndABit = 0x80;

    CylinderShape(const Vector4& a, const Vector4& b, float cylinderRadius, float convexRadius);

    void getAabb(const Transform& localToWorld, float tolerance, Aabb& out) const override;
    int calcSizeForSpu(const CalcSizeForSpuInput&, int) const override { return 0x60; }
    void getSupportingVertex(const Vector4& direction, Vector4& supportingVertexOut) const override;
    void convertVertexIdsToVertices(const std::uint16_t* ids, int numIds, Vector4* verticesOut) const override;
    void getCentre(Vector4& centreOut) const override;
    int getNumCollisionSpheres() const override { return kNumCollisionSpheres; }
    // Eight spheres around each rim and one at each end's centre.
    const Vector4* getCollisionSpheres(Vector4* buffer) const override;
    void getFirstVertex(Vector4& vertexOut) const override { vertexOut = m_vertexB; }
    // Against the cylinder grown by the convex radius (sharp edged).
    bool castRay(const ShapeRayCastInput& input, ShapeRayCastOutput& output) const override;

    float m_cylRadius = 0.0f;                               // +0x14
    // How far in the rim spheres sit for height-field collisions of a cylinder that is at
    // least as long as it is wide.
    float m_cylBaseRadiusFactorForHeightFieldCollisions = 0.8f;   // +0x18
    Vector4 m_vertexA;          // +0x20
    Vector4 m_vertexB;          // +0x30
    Vector4 m_perpendicular1;   // +0x40 unit axes of the end discs
    Vector4 m_perpendicular2;   // +0x50
};

} // namespace hk

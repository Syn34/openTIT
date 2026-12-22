// hkpSphereShape as the agents build it on the stack: a point at the origin rounded by
// the convex radius (vertex id 0).
#pragma once
#include "middleware/havok/hkConvexShape.h"

namespace hk {

class SphereShape : public ConvexShape {
public:
    static constexpr std::uint8_t kShapeType = 0x00;   // hkcdShapeType::SPHERE

    explicit SphereShape(float radius)
    {
        m_type = kShapeType;
        m_radius = radius;
    }
    void getAabb(const Transform& localToWorld, float tolerance, Aabb& out) const override
    {
        const float r = m_radius + tolerance;
        const Vector4& c = localToWorld.translation;
        out.min = {c.x - r, c.y - r, c.z - r, 0.0f};
        out.max = {c.x + r, c.y + r, c.z + r, 0.0f};
    }
    int calcSizeForSpu(const CalcSizeForSpuInput&, int) const override { return 0x20; }
    void getSupportingVertex(const Vector4&, Vector4& supportingVertexOut) const override
    {
        supportingVertexOut = Vector4{0.0f, 0.0f, 0.0f, 0.0f};
        setVertexId(supportingVertexOut, 0);
    }
    void convertVertexIdsToVertices(const std::uint16_t*, int numIds, Vector4* verticesOut) const override
    {
        for (int i = 0; i < numIds; ++i) {
            verticesOut[i] = Vector4{0.0f, 0.0f, 0.0f, 0.0f};
            setVertexId(verticesOut[i], 0);
        }
    }
    // The ray's entry point; rays that start inside do not hit.
    bool castRay(const ShapeRayCastInput& input, ShapeRayCastOutput& output) const override;
    int castRayBundle(const ShapeRayBundleCastInput& input, ShapeRayBundleCastOutput& output,
                      int activeMask) const override;
    int getNumCollisionSpheres() const override { return 1; }
    const Vector4* getCollisionSpheres(Vector4* buffer) const override
    {
        buffer[0] = Vector4{0.0f, 0.0f, 0.0f, m_radius};
        return buffer;
    }
    void getFirstVertex(Vector4& vertexOut) const override { vertexOut = Vector4{0.0f, 0.0f, 0.0f, 0.0f}; }
};

} // namespace hk

// openTIT - Havok collision shape adapters (hkpBoxShape, hkpSphereShape, hkpCapsuleShape,
// hkpCylinderShape, hkpConvexVerticesShape, hkpTriangleShape and the shape containers).
//
// The console game calls a few small hkpConvexShape virtuals (first vertex, centre,
// collision spheres, supporting vertex) and hkpShape::getContainer. On the PC the shape
// geometry lives in sly::physics::Shape, so these are thin views onto it.
#pragma once

#include "sly/physics/PhysicsWorld.h"
#include "ape/math/ApeBounds.h"

#include <cstdint>

namespace sly {
namespace physics {
namespace havok {

// A vertex returned by getSupportingVertex: position plus the vertex id in w.
struct SupportVertex {
    ape::Vec4 position;
};

// hkpShapeContainer: the interface shapes with children expose through getContainer.
class ShapeContainer {
public:
    virtual ~ShapeContainer() = default;
};

// Common base of the adapters: one sly::physics::Shape.
class ConvexShapeAdapter {
public:
    explicit ConvexShapeAdapter(const Shape& shape) : m_shape(shape) {}
    const Shape& shape() const { return m_shape; }
    // Ray from `from` to `to` in the shape's own frame. `fractionInOut` holds the best
    // hit so far and is only replaced (with the surface normal) by a closer hit.
    bool castRay(const ape::Vec3& from, const ape::Vec3& to, float& fractionInOut, ape::Vec3& normalOut) const;

protected:
    Shape m_shape;
};

class BoxShape : public ConvexShapeAdapter {
public:
    using ConvexShapeAdapter::ConvexShapeAdapter;
    void getFirstVertex(ape::Vec4& out) const;
    void getCentre(ape::Vec4& out) const;
    // Vertex ids 0..7 select a corner by the signs of their bits (x = bit 0, ...).
    void convertVertexIdsToVertices(const std::uint16_t* ids, int numIds, ape::Vec4* verticesOut) const;
};

class SphereShape : public ConvexShapeAdapter {
public:
    using ConvexShapeAdapter::ConvexShapeAdapter;
    void getFirstVertex(ape::Vec4& out) const;
    void getCentre(ape::Vec4& out) const;
    void getSupportingVertex(const ape::Vec4& direction, SupportVertex& out) const;
    ape::Vec4* getCollisionSpheres(ape::Vec4* spheresOut) const;
    void convertVertexIdsToVertices(const std::uint16_t* ids, int numIds, ape::Vec4* verticesOut) const;
    void getAabb(const ape::Matrix34& localToWorld, float tolerance, ape::Aabb& out) const;
};

class CapsuleShape : public ConvexShapeAdapter {
public:
    using ConvexShapeAdapter::ConvexShapeAdapter;
    void getFirstVertex(ape::Vec4& out) const;
    void getCentre(ape::Vec4& out) const;
    // Vertex id 0 is the segment's first end point, id 16 (its byte offset) the second.
    void convertVertexIdsToVertices(const std::uint16_t* ids, int numIds, ape::Vec4* verticesOut) const;
};

class CylinderShape : public ConvexShapeAdapter {
public:
    using ConvexShapeAdapter::ConvexShapeAdapter;
    void getFirstVertex(ape::Vec4& out) const;
    void getCentre(ape::Vec4& out) const;
    // A rim vertex id holds the end (bit 7 = bottom), the rim segment (bits 0-3, of
    // the virtual tessellation) and the quadrant (bits 4-6).
    void convertVertexIdsToVertices(const std::uint16_t* ids, int numIds, ape::Vec4* verticesOut) const;
    void getAabb(const ape::Matrix34& localToWorld, float tolerance, ape::Aabb& out) const;
    // The rim vertex (id in w) furthest along `direction`.
    void getSupportingVertex(const ape::Vec4& direction, SupportVertex& out) const;
    // 18 spheres: eight around each end disc plus one at each end centre. Returns the
    // end of the written range.
    ape::Vec4* getCollisionSpheres(ape::Vec4* spheresOut) const;
};

class ConvexVerticesShape : public ConvexShapeAdapter {
public:
    using ConvexShapeAdapter::ConvexShapeAdapter;
    void getCentre(ape::Vec4& out) const;
    int getNumCollisionSpheres() const;
};

// A single (optionally extruded) triangle; the PC world has no triangle shape kind,
// so it keeps its own corners.
class TriangleShape {
public:
    ape::Vec4 vertices[3]{};
    bool extruded = false;
    void getFirstVertex(ape::Vec4& out) const;
    int getNumCollisionSpheres() const;
    // Ray against the triangle from either side, normal facing the ray's start; same
    // contract as ConvexShapeAdapter::castRay. NOTE: the extrusion is not cast against.
    bool castRay(const ape::Vec3& from, const ape::Vec3& to, float& fractionInOut, ape::Vec3& normalOut) const;
};

// Shapes that are also shape containers (list, mesh, transform, bv-tree, compound...)
// return their container interface.
class ContainerShape : public ShapeContainer {
public:
    const ShapeContainer* getContainer() const;
};

} // namespace havok
} // namespace physics
} // namespace sly

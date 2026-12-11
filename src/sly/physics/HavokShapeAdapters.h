// openTIT - Havok collision shape adapters (hkpBoxShape, hkpSphereShape, hkpCapsuleShape,
// hkpCylinderShape, hkpConvexVerticesShape, hkpTriangleShape and the shape containers).
//
// The console game calls a few small hkpConvexShape virtuals (first vertex, centre,
// collision spheres, supporting vertex) and hkpShape::getContainer. On the PC the shape
// geometry lives in sly::physics::Shape, so these are thin views onto it.
#pragma once

#include "sly/physics/PhysicsWorld.h"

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

protected:
    Shape m_shape;
};

class BoxShape : public ConvexShapeAdapter {
public:
    using ConvexShapeAdapter::ConvexShapeAdapter;
    void getFirstVertex(ape::Vec4& out) const;
    void getCentre(ape::Vec4& out) const;
};

class SphereShape : public ConvexShapeAdapter {
public:
    using ConvexShapeAdapter::ConvexShapeAdapter;
    void getFirstVertex(ape::Vec4& out) const;
    void getCentre(ape::Vec4& out) const;
    void getSupportingVertex(const ape::Vec4& direction, SupportVertex& out) const;
    ape::Vec4* getCollisionSpheres(ape::Vec4* spheresOut) const;
};

class CapsuleShape : public ConvexShapeAdapter {
public:
    using ConvexShapeAdapter::ConvexShapeAdapter;
    void getFirstVertex(ape::Vec4& out) const;
};

class CylinderShape : public ConvexShapeAdapter {
public:
    using ConvexShapeAdapter::ConvexShapeAdapter;
    void getFirstVertex(ape::Vec4& out) const;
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

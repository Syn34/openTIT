#include "sly/physics/HavokShapeAdapters.h"

#include "ape/math/ApeBounds.h"

namespace sly {
namespace physics {
namespace havok {

namespace {
ape::Vec4 point(float x, float y, float z, float w = 0.0f) { return ape::Vec4{ x, y, z, w }; }
ape::Vec4 toVec4(const ape::Vec3& v) { return point(v.x, v.y, v.z); }
} // namespace

// The box's first vertex is its +x+y+z corner, i.e. the half extents.
// @func 0x008990D0 hkpBoxShape::getFirstVertex
void BoxShape::getFirstVertex(ape::Vec4& out) const { out = toVec4(m_shape.halfExtents); }

// Boxes and spheres are centred on their origin.
// @func 0x008990E0 hkpBoxShape::getCentre
void BoxShape::getCentre(ape::Vec4& out) const { out = point(0, 0, 0); }

// @func 0x0089FECC hkpSphereShape::getFirstVertex
void SphereShape::getFirstVertex(ape::Vec4& out) const { out = point(0, 0, 0); }

// @func 0x0089FF34 hkpSphereShape::getCentre
void SphereShape::getCentre(ape::Vec4& out) const { out = point(0, 0, 0); }

// A sphere is a point with a convex radius: its only vertex is the origin (id 0)
// whatever the direction.
// @func 0x0089FF10 hkpSphereShape::getSupportingVertex
void SphereShape::getSupportingVertex(const ape::Vec4&, SupportVertex& out) const
{
    out.position = point(0, 0, 0);
}

// One collision sphere: the origin with the shape radius in w.
// @func 0x0089FF1C hkpSphereShape::getCollisionSpheres
ape::Vec4* SphereShape::getCollisionSpheres(ape::Vec4* spheresOut) const
{
    spheresOut[0] = point(0, 0, 0, m_shape.radius);
    return spheresOut;
}

// The capsule/cylinder segment runs along y; the first vertex is its second end point
// (vertex B on the console). NOTE: the console stores both end points freely; the PC
// shape is always axis-aligned in its local space.
// @func 0x008998C4 hkpCapsuleShape::getFirstVertex
void CapsuleShape::getFirstVertex(ape::Vec4& out) const { out = point(0, m_shape.halfExtents.y, 0); }

// @func 0x0089ECE0 hkpCylinderShape::getFirstVertex
void CylinderShape::getFirstVertex(ape::Vec4& out) const { out = point(0, m_shape.halfExtents.y, 0); }

// The centre of a convex hull is the centre of its bounds.
// @func 0x0089D4D4 hkpConvexVerticesShape::getCentre
void ConvexVerticesShape::getCentre(ape::Vec4& out) const
{
    if (!m_shape.hull) {
        out = point(0, 0, 0);
        return;
    }
    ape::Vec3 centre;
    ape::AabbCenter(m_shape.hull->bounds, centre);
    out = toVec4(centre);
}

// One collision sphere per hull vertex.
// @func 0x0089D4C8 hkpConvexVerticesShape::getNumCollisionSpheres
int ConvexVerticesShape::getNumCollisionSpheres() const
{
    return m_shape.hull ? static_cast<int>(m_shape.hull->vertices.size()) : 0;
}

// @func 0x008A0958 hkpTriangleShape::getFirstVertex
void TriangleShape::getFirstVertex(ape::Vec4& out) const { out = vertices[0]; }

// Three corners, plus three more for the far face of an extruded triangle.
// @func 0x008A08B0 hkpTriangleShape::getNumCollisionSpheres
int TriangleShape::getNumCollisionSpheres() const { return extruded ? 6 : 3; }

// @func 0x008B49FC hkpTransformShape::getContainer
// @func 0x008ED9E8 hkpListShape::getContainer
// @func 0x0089A408 hkpConvexTransformShape::getContainer
// @func 0x0089BB2C hkpConvexTranslateShape::getContainer
// @func 0x008A3758 hkpConvexPieceShape::getContainer
// @func 0x008B41BC hkpBvShape::getContainer
// @func 0x0099E130 hkpBvCompressedMeshShape::getContainer
// @func 0x009BEEA8 hkpStaticCompoundShape::getContainer
// @func 0x008A20FC hkpConvexListShape::getContainer
const ShapeContainer* ContainerShape::getContainer() const { return this; }

} // namespace havok
} // namespace physics
} // namespace sly

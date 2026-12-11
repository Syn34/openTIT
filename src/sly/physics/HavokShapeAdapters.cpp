#include "sly/physics/HavokShapeAdapters.h"

#include "ape/math/ApeBounds.h"

#include <cstring>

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


namespace {
// The console keeps a vertex id in the w word of each returned vertex: the id in the
// mantissa of a float with exponent bits 0x3F000000.
float vertexIdAsW(std::uint16_t id)
{
    std::uint32_t bits = 0x3F000000u | id;
    float w;
    std::memcpy(&w, &bits, sizeof(w));
    return w;
}
} // namespace

// @func 0x008995D8 hkpBoxShape::convertVertexIdsToVertices
void BoxShape::convertVertexIdsToVertices(const std::uint16_t* ids, int numIds, ape::Vec4* verticesOut) const
{
    const ape::Vec3& h = m_shape.halfExtents;
    for (int i = 0; i < numIds; ++i) {
        const std::uint16_t id = ids[i];
        verticesOut[i] = point((id & 1) ? -h.x : h.x, (id & 2) ? -h.y : h.y, (id & 4) ? -h.z : h.z,
                               vertexIdAsW(id));
    }
}

// A sphere's only vertex is its centre.
// @func 0x0089FED8 hkpSphereShape::convertVertexIdsToVertices
void SphereShape::convertVertexIdsToVertices(const std::uint16_t*, int numIds, ape::Vec4* verticesOut) const
{
    for (int i = 0; i < numIds; ++i)
        verticesOut[i] = point(0, 0, 0);
}

// @func 0x0089FF40 hkpSphereShape::getAabb
void SphereShape::getAabb(const ape::Matrix34& localToWorld, float tolerance, ape::Aabb& out) const
{
    const float r = m_shape.radius + tolerance;
    const ape::Vec3& c = localToWorld.translation;
    out.min = ape::Vec3{c.x - r, c.y - r, c.z - r, c.pad - r};
    out.max = ape::Vec3{c.x + r, c.y + r, c.z + r, c.pad + r};
}

// The midpoint of the segment (the PC segment is centred on the origin).
// @func 0x00899894 hkpCapsuleShape::getCentre
void CapsuleShape::getCentre(ape::Vec4& out) const { out = point(0, 0, 0); }

// @func 0x008998D8 hkpCapsuleShape::convertVertexIdsToVertices
void CapsuleShape::convertVertexIdsToVertices(const std::uint16_t* ids, int numIds, ape::Vec4* verticesOut) const
{
    for (int i = 0; i < numIds; ++i) {
        const float y = ids[i] ? m_shape.halfExtents.y : -m_shape.halfExtents.y;
        verticesOut[i] = point(0, y, 0, vertexIdAsW(ids[i]));
    }
}

// @func 0x0089ECB0 hkpCylinderShape::getCentre
void CylinderShape::getCentre(ape::Vec4& out) const { out = point(0, 0, 0); }

} // namespace havok
} // namespace physics
} // namespace sly

// hkpInertiaTensorComputer; see hkShapeInertiaComputer.h.
#include "middleware/havok/hkShapeInertiaComputer.h"

#include <algorithm>
#include <cmath>
#include <vector>

#include "middleware/havok/hkArray.h"
#include "middleware/havok/hkBaseSystem.h"
#include "middleware/havok/hkConvexShape.h"
#include "middleware/havok/hkCylinderShape.h"
#include "middleware/havok/hkForwarders.h"
#include "middleware/havok/hkMeshShapes.h"
#include "middleware/havok/hkShapeContainer.h"

namespace hk::InertiaTensorComputer {

namespace {

// hkcdShapeType
enum ShapeType : std::uint8_t {
    kSphere = 0x00,
    kCylinder = 0x01,
    kTriangle = 0x02,
    kBox = 0x03,
    kCapsule = 0x04,
    kConvexVertices = 0x05,
    kConvexTranslate = 0x0A,
    kConvexTransform = 0x0B,
    kSampledHeightField = 0x0C,
    kTransform = 0x0E,
    kCompressedMesh = 0x0F,
    kBvCompressedMesh = 0x11,
    kBv = 0x1E,
};

// Adds `element`, a solid of unit mass, to `total`, which counts a unit of volume as a unit of
// mass.
void addSolid(MassProperties element, const Transform& transform, MassProperties& total)
{
    if (element.volume == 0.0f)
        return;
    element.mass *= element.volume;
    for (Vector4& column : element.inertiaTensor)
        column = column * element.volume;
    combineMassProperties({{total, MassElement::unmoved()}, {element, transform}}, total);
}

void addHull(std::vector<Vector4>& vertices, float radius, const Transform& transform, MassProperties& total)
{
    MassProperties hull;
    if (computeVertexHullMassProperties(vertices.data(), int(vertices.size()), radius, hull))
        addSolid(hull, transform, total);
}

std::vector<Vector4> verticesOf(const ConvexVerticesShape& shape)
{
    Array<Vector4> vertices;
    shape.getOriginalVertices(vertices);
    return {vertices.begin(), vertices.end()};
}

void addScaled(const ConvexTransformShape& shape, const Transform& transform, float minThickness, MassProperties& total);

// Adds `shape`, placed by `transform`, to `total`. Triangles are at least `minThickness` thick.
// @func 0x009E4F78 hkpInertiaTensorComputer::computeShapeVolumeMassPropertiesRecursive
void addShape(const Shape& shape, const Transform& transform, float minThickness, MassProperties& total)
{
    MassProperties solid;
    switch (shape.m_type) {
    case kSphere:
        if (computeSphereVolumeMassProperties(static_cast<const ConvexShape&>(shape).m_radius, 1.0f, solid))
            addSolid(solid, transform, total);
        return;
    case kCylinder: {
        const auto& cylinder = static_cast<const CylinderShape&>(shape);
        Vector4 axis = cylinder.m_vertexB - cylinder.m_vertexA;
        axis.w = 0.0f;
        const float length = std::sqrt(axis.lengthSquared3());
        const Vector4 skin = length > 0.0f ? axis * (cylinder.m_radius / length) : Vector4{};
        if (computeCylinderVolumeMassProperties(cylinder.m_vertexA - skin, cylinder.m_vertexB + skin,
                                                cylinder.m_cylRadius + cylinder.m_radius, 1.0f, solid))
            addSolid(solid, transform, total);
        return;
    }
    case kTriangle: {
        const auto& triangle = static_cast<const TriangleShape&>(shape);
        const float thickness = std::max(triangle.m_radius, minThickness);
        if (computeTriangleSurfaceMassProperties(triangle.m_vertices[0], triangle.m_vertices[1], triangle.m_vertices[2],
                                                 1.0f, thickness, solid))
            addSolid(solid, transform, total);
        return;
    }
    case kBox: {
        const auto& box = static_cast<const BoxShape&>(shape);
        const Vector4 skin{box.m_radius, box.m_radius, box.m_radius, 0.0f};
        if (computeBoxVolumeMassProperties(box.m_halfExtents + skin, 1.0f, solid))
            addSolid(solid, transform, total);
        return;
    }
    case kCapsule: {
        const auto& capsule = static_cast<const CapsuleShape&>(shape);
        if (computeCapsuleVolumeMassProperties(capsule.m_vertexA, capsule.m_vertexB, capsule.m_radius, 1.0f, solid))
            addSolid(solid, transform, total);
        return;
    }
    case kConvexVertices: {
        const auto& hull = static_cast<const ConvexVerticesShape&>(shape);
        std::vector<Vector4> vertices = verticesOf(hull);
        addHull(vertices, hull.m_radius, transform, total);
        return;
    }
    case kConvexTranslate: {
        const auto& wrapper = static_cast<const ConvexTranslateShape&>(shape);
        Transform local = MassElement::unmoved();
        local.translation = {wrapper.m_translation.x, wrapper.m_translation.y, wrapper.m_translation.z, 0.0f};
        Transform placed;
        placed.setMul(transform, local);
        addShape(*wrapper.m_childShape, placed, minThickness, total);
        return;
    }
    case kConvexTransform:
        addScaled(static_cast<const ConvexTransformShape&>(shape), transform, minThickness, total);
        return;
    case kTransform: {
        const auto& wrapper = static_cast<const TransformShape&>(shape);
        Transform placed;
        placed.setMul(transform, wrapper.m_transform);
        addShape(*wrapper.m_childShape, placed, minThickness, total);
        return;
    }
    case kBv:   // the child, not the volume that guards it
        addShape(*static_cast<const BvShape&>(shape).m_childShape, transform, 0.0f, total);
        return;
    case kSampledHeightField:
    case kCompressedMesh:   // surfaces only
    case kBvCompressedMesh:
        return;
    default:
        break;
    }

    // NOTE: the console also knows multi spheres here; the port's are not shapes of this family.
    const ShapeContainer* container = shape.getContainer();
    if (!container)
        return;
    ShapeBuffer buffer;
    for (ShapeKey key = container->getFirstKey(); key != kInvalidShapeKey; key = container->getNextKey(key)) {
        if (const Shape* child = container->getChildShape(key, buffer))
            addShape(*child, transform, minThickness, total);
    }
}

// A scale is put into the vertices of a hull; other shapes cannot have one.
void addScaled(const ConvexTransformShape& shape, const Transform& transform, float minThickness, MassProperties& total)
{
    constexpr float kScaleTolerance = 1.0e-3f;
    const Vector4 off = shape.m_transform.scale - Vector4{1.0f, 1.0f, 1.0f, 0.0f};
    if (std::fabs(off.x) < kScaleTolerance && std::fabs(off.y) < kScaleTolerance && std::fabs(off.z) < kScaleTolerance) {
        Transform local, placed;
        shape.m_transform.copyToTransformNoScale(local);
        placed.setMul(transform, local);
        addShape(*shape.m_childShape, placed, minThickness, total);
        return;
    }
    if (shape.m_childShape->m_type != kConvexVertices) {
        BaseSystem::reportFatalError("Inertia tensor computation with scaled transform is not supported for this shape.");
        return;
    }
    const auto& hull = static_cast<const ConvexVerticesShape&>(*shape.m_childShape);
    std::vector<Vector4> vertices = verticesOf(hull);
    Transform local;
    shape.m_transform.copyToTransformNoScale(local);
    const Vector4& scale = shape.m_transform.scale;
    for (Vector4& vertex : vertices)
        vertex = transformedPos(local, {vertex.x * scale.x, vertex.y * scale.y, vertex.z * scale.z, 0.0f});
    addHull(vertices, hull.m_radius, transform, total);
}

} // namespace

// @func 0x009E60D0 hkpInertiaTensorComputer::computeShapeVolumeMassProperties
bool computeShapeVolumeMassProperties(const Shape& shape, float mass, MassProperties& out)
{
    constexpr float kThinnest = 0.01f;
    MassProperties total;
    addShape(shape, MassElement::unmoved(), 0.0f, total);
    if (total.volume == 0.0f)
        addShape(shape, MassElement::unmoved(), kThinnest, total);
    if (total.volume == 0.0f)
        return false;

    const float density = mass / total.volume;
    total.mass *= density;
    for (Vector4& column : total.inertiaTensor)
        column = column * density;
    out = total;
    return true;
}

} // namespace hk::InertiaTensorComputer

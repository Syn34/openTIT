// hkpConvexTranslateShape's convex queries: the child's answers moved by the
// translation. Also the one hkpConvexTransformShape query that needs no transform.
#include "middleware/havok/hkMeshShapes.h"

#include <algorithm>

namespace hk {

// The child's box is computed in the same frame and then moved by the translation
// rotated into world space.
// @func 0x0089BFE0 hkpConvexTranslateShape::getAabb
void ConvexTranslateShape::getAabb(const Transform& localToWorld, float tolerance, Aabb& out) const
{
    child().getAabb(localToWorld, tolerance, out);
    const Vector4 offset = rotatedDir(localToWorld.rotation, m_translation);
    out.min = out.min + offset;
    out.max = out.max + offset;
}

// @func 0x0089C10C hkpConvexTranslateShape::calcSizeForSpu
int ConvexTranslateShape::calcSizeForSpu(const CalcSizeForSpuInput& input, int spuBufferSizeLeft) const
{
    constexpr int kOwnSize = 0x30;   // sizeof(hkpConvexTranslateShape) on the console
    const int bufferLeft = spuBufferSizeLeft - kOwnSize;
    const int childSize = child().calcSizeForSpu(input, bufferLeft);
    if (childSize < 0 || childSize > bufferLeft)
        return -1;
    const bool childFollows = m_childShape == reinterpret_cast<const Shape*>(this + 1);
    if (childFollows) {
        m_childShapeSizeForSpu = 0;
        return kOwnSize + childSize;
    }
    m_childShapeSizeForSpu = childSize;
    return kOwnSize;
}

// @func 0x0089C1C4 hkpConvexTranslateShape::getSupportingVertex
void ConvexTranslateShape::getSupportingVertex(const Vector4& direction, Vector4& supportingVertexOut) const
{
    child().getSupportingVertex(direction, supportingVertexOut);
    supportingVertexOut = translated(supportingVertexOut);
}

// @func 0x0089BD70 hkpConvexTranslateShape::convertVertexIdsToVertices
void ConvexTranslateShape::convertVertexIdsToVertices(const std::uint16_t* ids, int numIds,
                                                      Vector4* verticesOut) const
{
    child().convertVertexIdsToVertices(ids, numIds, verticesOut);
    for (int i = 0; i < numIds; ++i)
        verticesOut[i] = translated(verticesOut[i]);
}

// @func 0x0089BD00 hkpConvexTranslateShape::getCentre
void ConvexTranslateShape::getCentre(Vector4& centreOut) const
{
    child().getCentre(centreOut);
    centreOut = centreOut + m_translation;
}

// @func 0x0089BBCC hkpConvexTranslateShape::getNumCollisionSpheres
int ConvexTranslateShape::getNumCollisionSpheres() const
{
    return child().getNumCollisionSpheres();
}

// @func 0x0089BC18 hkpConvexTranslateShape::getCollisionSpheres
const Vector4* ConvexTranslateShape::getCollisionSpheres(Vector4* buffer) const
{
    const int numSpheres = child().getNumCollisionSpheres();
    const Vector4* spheres = child().getCollisionSpheres(buffer);
    for (int i = 0; i < numSpheres; ++i)
        buffer[i] = spheres[i] + m_translation;
    return buffer;
}

// @func 0x0089BB38 hkpConvexTranslateShape::getMaximumProjection
float ConvexTranslateShape::getMaximumProjection(const Vector4& direction) const
{
    return child().getMaximumProjection(direction) + direction.dot3(m_translation);
}

// @func 0x0089BF70 hkpConvexTranslateShape::getFirstVertex
void ConvexTranslateShape::getFirstVertex(Vector4& vertexOut) const
{
    child().getFirstVertex(vertexOut);
    vertexOut = vertexOut + m_translation;
}

// @func 0x0089A414 hkpConvexTransformShape::getNumCollisionSpheres
int ConvexTransformShape::getNumCollisionSpheres() const
{
    return static_cast<const ConvexShape*>(m_childShape)->getNumCollisionSpheres();
}

} // namespace hk

// --- hkpTriangleShape ------------------------------------------------------------------

namespace hk {

namespace {
// Corner and extrusion factor of each triangle vertex id: ids 3-5 are the extruded
// copies of corners 0-2.
int kCornerOfVertexId[6];
constexpr float kExtrusionOfVertexId[6] = {0.0f, 0.0f, 0.0f, 1.0f, 1.0f, 1.0f};

// hkpTriangleShape's static initialiser builds the corner table once at start-up
// (the console's static-init entry passes (1, 0xFFFF) to the builder).
// @func 0x008A0908 hkpTriangleShape static vertex-id table builder
void buildTriangleVertexIdTable()
{
    for (int id = 0; id < 6; ++id)
        kCornerOfVertexId[id] = id % 3;
}

// @func 0x008A0948 _GLOBAL__I_ hkpTriangleShape static vertex-id table
struct TriangleVertexIdTableInit {
    TriangleVertexIdTableInit() { buildTriangleVertexIdTable(); }
} g_triangleVertexIdTableInit;

Vector4 componentMin(const Vector4& a, const Vector4& b)
{
    return {std::min(a.x, b.x), std::min(a.y, b.y), std::min(a.z, b.z), std::min(a.w, b.w)};
}
Vector4 componentMax(const Vector4& a, const Vector4& b)
{
    return {std::max(a.x, b.x), std::max(a.y, b.y), std::max(a.z, b.z), std::max(a.w, b.w)};
}
} // namespace

// The extrusion is applied to the world box as stored (it is zero for flat triangles).
// @func 0x008A0F48 hkpTriangleShape::getAabb
void TriangleShape::getAabb(const Transform& localToWorld, float tolerance, Aabb& out) const
{
    const Vector4 a = transformedPos(localToWorld, m_vertices[0]);
    const Vector4 b = transformedPos(localToWorld, m_vertices[1]);
    const Vector4 c = transformedPos(localToWorld, m_vertices[2]);
    out.min = componentMin(componentMin(a, b), c);
    out.max = componentMax(componentMax(a, b), c);
    out.min = componentMin(out.min, out.min + m_extrusion);
    out.max = componentMax(out.max, out.max + m_extrusion);
    const float grow = m_radius + tolerance;
    const Vector4 growVector{grow, grow, grow, grow};
    out.min = out.min - growVector;
    out.max = out.max + growVector;
}

// The furthest corner; when the extrusion points along the direction, its extruded copy.
// @func 0x008A0968 hkpTriangleShape::getSupportingVertex
void TriangleShape::getSupportingVertex(const Vector4& direction, Vector4& supportingVertexOut) const
{
    int best = 0;
    float bestDistance = m_vertices[0].dot3(direction);
    for (int i = 1; i < 3; ++i) {
        const float distance = m_vertices[i].dot3(direction);
        if (distance > bestDistance) {
            bestDistance = distance;
            best = i;
        }
    }
    supportingVertexOut = m_vertices[best];
    if (m_extrusion.dot3(direction) > 0.0f) {
        supportingVertexOut = supportingVertexOut + m_extrusion;
        best += 3;
    }
    setVertexId(supportingVertexOut, best);
}

// @func 0x008A0EC8 hkpTriangleShape::convertVertexIdsToVertices
void TriangleShape::convertVertexIdsToVertices(const std::uint16_t* ids, int numIds, Vector4* verticesOut) const
{
    for (int i = 0; i < numIds; ++i) {
        const int id = ids[i];
        verticesOut[i] = m_vertices[kCornerOfVertexId[id]] + m_extrusion * kExtrusionOfVertexId[id];
        setVertexId(verticesOut[i], id);
    }
}

// @func 0x008A08C8 hkpTriangleShape::getCentre
void TriangleShape::getCentre(Vector4& centreOut) const
{
    centreOut = (m_vertices[0] + m_vertices[1] + m_vertices[2]) * (1.0f / 3.0f);
}

// @func 0x008A0A68 hkpTriangleShape::getCollisionSpheres
const Vector4* TriangleShape::getCollisionSpheres(Vector4* buffer) const
{
    for (int i = 0; i < 3; ++i) {
        buffer[i] = m_vertices[i];
        buffer[i].w = m_radius;
    }
    if (m_isExtruded) {
        for (int i = 0; i < 3; ++i) {
            buffer[3 + i] = m_vertices[i] + m_extrusion;
            buffer[3 + i].w = m_radius;
        }
    }
    return buffer;
}

} // namespace hk

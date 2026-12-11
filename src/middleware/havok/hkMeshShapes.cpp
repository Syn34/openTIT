// Mesh shape container queries (see hkMeshShapes.h).
#include "middleware/havok/hkMeshShapes.h"

#include <algorithm>
#include <cstring>
#include <new>

namespace hk {

// NOTE: the original first rejects triangles whose doubled area is below the tolerance,
// then runs an edge-based sliver test; the sliver test here compares the squared area
// against the squared longest edge.
bool isDegenerateTriangle(const Vector4& a, const Vector4& b, const Vector4& c, float tolerance)
{
    const Vector4 ab = b - a;
    const Vector4 ac = c - a;
    const Vector4 bc = c - b;
    const float area2 = ab.cross(ac).lengthSquared3();
    if (area2 < tolerance)
        return true;
    const float longest = std::max({ab.lengthSquared3(), ac.lengthSquared3(), bc.lengthSquared3()});
    return area2 < tolerance * longest;
}

namespace {
TriangleShape* newTriangle(ShapeBuffer& buffer)
{
    static_assert(sizeof(TriangleShape) <= sizeof(ShapeBuffer), "triangle must fit the shape buffer");
    auto* triangle = new (buffer.data) TriangleShape();
    triangle->m_type = kShapeTypeTriangle;
    return triangle;
}
} // namespace

// --- hkpSimpleMeshShape ------------------------------------------------------------------

ShapeKey SimpleMeshShape::firstValidFrom(int index) const
{
    for (int i = index; i < m_numTriangles; ++i) {
        const Triangle& t = m_triangles[i];
        if (!isDegenerateTriangle(m_vertices[t.a], m_vertices[t.b], m_vertices[t.c]))
            return ShapeKey(i);
    }
    return kInvalidShapeKey;
}

// @func 0x00894C58 hkpSimpleMeshShape::getFirstKey
// @func 0x00894C50 hkpSimpleMeshShape::getFirstKey (thunk via hkpShapeContainer)
ShapeKey SimpleMeshShape::getFirstKey() const { return firstValidFrom(0); }

// @func 0x00895030 hkpSimpleMeshShape::getNextKey
// @func 0x00895028 hkpSimpleMeshShape::getNextKey (thunk via hkpShapeContainer)
ShapeKey SimpleMeshShape::getNextKey(ShapeKey key) const { return firstValidFrom(int(key) + 1); }

// @func 0x00894B08 hkpSimpleMeshShape::getChildShape
// @func 0x00894B00 hkpSimpleMeshShape::getChildShape (thunk via hkpShapeContainer)
const Shape* SimpleMeshShape::getChildShape(ShapeKey key, ShapeBuffer& buffer) const
{
    const Triangle& t = m_triangles[key];
    TriangleShape* triangle = newTriangle(buffer);
    triangle->m_radius = m_radius;
    triangle->m_weldingInfo = t.weldingInfo;
    triangle->m_weldingType = m_weldingType;
    triangle->m_vertices[0] = m_vertices[t.a];
    triangle->m_vertices[1] = m_vertices[t.b];
    triangle->m_vertices[2] = m_vertices[t.c];
    return triangle;
}

// --- hkpMeshShape ---------------------------------------------------------------------

void MeshShape::triangleIndices(const Subpart& part, int triangle, int out[3]) const
{
    // Alternate triangles of a strip swap their last two corners.
    const int flip = (std::uint32_t(triangle) & part.flipAlternateTriangles) ? 1 : 0;
    const std::uint8_t* entry = part.indexBase + triangle * part.indexStriding;
    auto index = [&](int i) -> int {
        if (part.stridingType == Indices16) {
            std::uint16_t v;
            std::memcpy(&v, entry + 2 * i, sizeof v);
            return v;
        }
        std::uint32_t v;
        std::memcpy(&v, entry + 4 * i, sizeof v);
        return int(v);
    };
    out[0] = index(0);
    out[1] = index(1 + flip);
    out[2] = index(2 - flip);
}

TriangleShape* MeshShape::buildTriangle(ShapeKey key, ShapeBuffer& buffer, const int indices[3]) const
{
    const Subpart& part = m_subparts[subpartIndex(key)];
    const int t = triangleIndex(key);
    TriangleShape* triangle = newTriangle(buffer);
    triangle->m_radius = m_radius;
    triangle->m_weldingType = m_weldingType;
    if (m_numWeldingInfo != 0)
        triangle->m_weldingInfo = m_weldingInfo[t + part.triangleOffset];
    for (int i = 0; i < 3; ++i) {
        float v[3];
        std::memcpy(v, part.vertexBase + indices[i] * part.vertexStriding, sizeof v);
        triangle->m_vertices[i] = {v[0] * m_scaling.x, v[1] * m_scaling.y, v[2] * m_scaling.z, 0.0f};
    }
    return triangle;
}

// @func 0x008A4BF4 hkpMeshShape::getChildShape
// @func 0x008A4BEC hkpMeshShape::getChildShape (thunk via hkpShapeContainer)
const Shape* MeshShape::getChildShape(ShapeKey key, ShapeBuffer& buffer) const
{
    int indices[3];
    triangleIndices(m_subparts[subpartIndex(key)], triangleIndex(key), indices);
    return buildTriangle(key, buffer, indices);
}

// @func 0x008A4238 hkpFastMeshShape::getChildShape
// @func 0x008A4230 hkpFastMeshShape::getChildShape (thunk via hkpShapeContainer)
const Shape* FastMeshShape::getChildShape(ShapeKey key, ShapeBuffer& buffer) const
{
    // Same triangle, without the 32-bit index case.
    const Subpart& part = m_subparts[subpartIndex(key)];
    const int t = triangleIndex(key);
    const int flip = (std::uint32_t(t) & part.flipAlternateTriangles) ? 1 : 0;
    const std::uint8_t* entry = part.indexBase + t * part.indexStriding;
    std::uint16_t raw[3];
    std::memcpy(raw, entry, sizeof raw);
    const int indices[3] = {raw[0], raw[1 + flip], raw[2 - flip]};
    return buildTriangle(key, buffer, indices);
}

bool MeshShape::isValidTriangle(ShapeKey key) const
{
    ShapeBuffer buffer;
    const auto* triangle = static_cast<const TriangleShape*>(getChildShape(key, buffer));
    return !isDegenerateTriangle(triangle->m_vertices[0], triangle->m_vertices[1], triangle->m_vertices[2]);
}

// @func 0x008A48B8 hkpMeshShape::getFirstKey
// @func 0x008A48B0 hkpMeshShape::getFirstKey (thunk via hkpShapeContainer)
ShapeKey MeshShape::getFirstKey() const
{
    if (m_numSubparts == 0)
        return kInvalidShapeKey;
    const ShapeKey first = makeKey(0, 0);
    return isValidTriangle(first) ? first : getNextKey(first);
}

// Steps through the subparts' triangles, skipping degenerate ones.
// @func 0x008A5098 hkpMeshShape::getNextKey
// @func 0x008A5090 hkpMeshShape::getNextKey (thunk via hkpShapeContainer)
ShapeKey MeshShape::getNextKey(ShapeKey key) const
{
    int subpart = subpartIndex(key);
    int triangle = triangleIndex(key);
    for (;;) {
        ++triangle;
        if (triangle >= m_subparts[subpart].numTriangles) {
            ++subpart;
            triangle = 0;
            if (subpart >= m_numSubparts)
                return kInvalidShapeKey;
        }
        const ShapeKey next = makeKey(subpart, triangle);
        if (isValidTriangle(next))
            return next;
    }
}

// The triangle's material (8- or 16-bit material index) gives the filter info.
// NOTE: the original compares the zero-extended index with -1, so its "no material" test
// never fires; the port treats 0xFF / 0xFFFF as "no material" (filter info 0). Was: the
// filter info.
// @func 0x008A46F8 hkpMeshShape::getCollisionFilterInfo
// @func 0x008A46F0 hkpMeshShape::getCollisionFilterInfo (thunk via hkpShapeContainer)
std::uint32_t MeshShape::getCollisionFilterInfo(ShapeKey key) const
{
    const Subpart& part = m_subparts[subpartIndex(key)];
    if (!part.materialIndexBase)
        return 0;
    const std::uint8_t* entry = part.materialIndexBase + triangleIndex(key) * part.materialIndexStriding;
    int materialIndex;
    if (part.materialIndexStridingType == MaterialIndices8) {
        if (*entry == 0xFF)
            return 0;
        materialIndex = *entry;
    } else {
        std::uint16_t v;
        std::memcpy(&v, entry, sizeof v);
        if (v == 0xFFFF)
            return 0;
        materialIndex = v;
    }
    const auto* material = reinterpret_cast<const Material*>(part.materialBase + materialIndex * part.materialStriding);
    return material ? material->filterInfo : 0;
}

// --- hkpExtendedMeshShape ------------------------------------------------------------

bool ExtendedMeshShape::isValidChild(ShapeKey key) const
{
    ShapeBuffer buffer;
    const Shape* child = getChildShape(key, buffer);
    if (child->m_type != kShapeTypeTriangle)
        return true;
    const auto* triangle = static_cast<const TriangleShape*>(child);
    return !isDegenerateTriangle(triangle->m_vertices[0], triangle->m_vertices[1], triangle->m_vertices[2]);
}

// @func 0x00890380 hkpExtendedMeshShape::getChildShape
// @func 0x00890378 hkpExtendedMeshShape::getChildShape (thunk via hkpShapeContainer)
const Shape* ExtendedMeshShape::getChildShape(ShapeKey key, ShapeBuffer& buffer) const
{
    const ShapeKey local = key & ~kShapesSubpartBit;
    const int subpart = int(local >> (32 - m_numBitsForSubpartIndex));
    const int index = int(key & (0xFFFFFFFFu >> m_numBitsForSubpartIndex));

    if (key & kShapesSubpartBit) {
        const ShapesSubpart& part = m_shapesSubparts[subpart];
        const Shape* child = part.childShapes[index];
        if (part.transformType == TransformNone)
            return child;
        if (part.transformType == TransformTranslate) {
            static_assert(sizeof(ConvexTranslateShape) <= sizeof(ShapeBuffer), "must fit the shape buffer");
            auto* shape = new (buffer.data) ConvexTranslateShape();
            shape->m_type = kShapeTypeConvexTranslate;
            shape->m_childShape = child;
            shape->m_translation = {part.translation[0], part.translation[1], part.translation[2], 0.0f};
            return shape;
        }
        static_assert(sizeof(ConvexTransformShape) <= sizeof(ShapeBuffer), "must fit the shape buffer");
        auto* shape = new (buffer.data) ConvexTransformShape();
        shape->m_type = kShapeTypeConvexTransform;
        shape->m_childShape = child;
        Quaternion q;
        q.vec = {part.rotation[0], part.rotation[1], part.rotation[2], part.rotation[3]};
        shape->m_transform.rotation.set(q);
        shape->m_transform.translation = {part.translation[0], part.translation[1], part.translation[2], 0.0f};
        return shape;
    }

    const TrianglesSubpart& part = m_trianglesSubparts[subpart];
    const std::uint8_t* entry = part.indexBase + index * part.indexStriding;
    const int flip = index & part.flipAlternateTriangles ? 1 : 0;
    int indices[3];
    for (int i = 0; i < 3; ++i) {
        // Flipped triangles swap their second and third corner.
        const int slot = i == 0 ? 0 : (i == 1 ? 1 + flip : 2 - flip);
        switch (part.stridingType) {
        case Indices8: indices[i] = entry[slot]; break;
        case Indices32: { std::uint32_t v; std::memcpy(&v, entry + 4 * slot, 4); indices[i] = int(v); break; }
        default: { std::uint16_t v; std::memcpy(&v, entry + 2 * slot, 2); indices[i] = v; break; }
        }
    }

    TriangleShape* triangle = newTriangle(buffer);
    triangle->m_radius = m_triangleRadius;
    triangle->m_weldingType = m_weldingType;
    const Vector4 extrusion{part.extrusion[0], part.extrusion[1], part.extrusion[2], 0.0f};
    triangle->m_isExtruded = extrusion.x * extrusion.x + extrusion.y * extrusion.y + extrusion.z * extrusion.z > 0.0f;
    triangle->m_extrusion = extrusion;
    if (m_numWeldingInfo != 0)
        triangle->m_weldingInfo = m_weldingInfo[part.triangleOffset + index];

    Quaternion q;
    q.vec = {part.rotation[0], part.rotation[1], part.rotation[2], part.rotation[3]};
    const Vector4 translation{part.translation[0], part.translation[1], part.translation[2], 0.0f};
    for (int i = 0; i < 3; ++i) {
        float v[3];
        std::memcpy(v, part.vertexBase + indices[i] * part.vertexStriding, sizeof v);
        const Vector4 scaled{v[0] * part.scaling[0], v[1] * part.scaling[1], v[2] * part.scaling[2], 0.0f};
        triangle->m_vertices[i] = rotatedDir(q, scaled) + translation;
    }
    return triangle;
}

// Triangle subparts come first; with none, the first key is in the shape subparts.
// @func 0x0088F9A0 hkpExtendedMeshShape::getFirstKey
// @func 0x0088F998 hkpExtendedMeshShape::getFirstKey (thunk via hkpShapeContainer)
ShapeKey ExtendedMeshShape::getFirstKey() const
{
    if (m_numTrianglesSubparts + m_numShapesSubparts == 0)
        return kInvalidShapeKey;
    const ShapeKey first = m_numTrianglesSubparts == 0 ? kShapesSubpartBit : 0;
    return isValidChild(first) ? first : getNextKey(first);
}

// @func 0x00890170 hkpExtendedMeshShape::getNextKey
// @func 0x00890168 hkpExtendedMeshShape::getNextKey (thunk via hkpShapeContainer)
ShapeKey ExtendedMeshShape::getNextKey(ShapeKey key) const
{
    const int shift = 32 - m_numBitsForSubpartIndex;
    ShapeKey shapesBit = key & kShapesSubpartBit;
    int subpart = int((key & ~kShapesSubpartBit) >> shift);
    int child = int(key & (0xFFFFFFFFu >> m_numBitsForSubpartIndex));
    for (;;) {
        ++child;
        if (!shapesBit) {
            if (child >= m_trianglesSubparts[subpart].numTriangleShapes) {
                child = 0;
                if (++subpart >= m_numTrianglesSubparts) {
                    // Continue with the shape subparts.
                    if (m_numShapesSubparts == 0)
                        return kInvalidShapeKey;
                    shapesBit = kShapesSubpartBit;
                    subpart = 0;
                    child = -1;
                    continue;
                }
            }
        } else if (child >= m_shapesSubparts[subpart].numChildShapes) {
            child = 0;
            if (++subpart >= m_numShapesSubparts)
                return kInvalidShapeKey;
        }
        const ShapeKey next = shapesBit | (ShapeKey(subpart) << shift) | ShapeKey(child);
        if (isValidChild(next))
            return next;
    }
}

// The child's material gives the filter info; without materials the shape's default.
// @func 0x008909E8 hkpExtendedMeshShape::getCollisionFilterInfo
// @func 0x008909E0 hkpExtendedMeshShape::getCollisionFilterInfo (thunk via hkpShapeContainer)
std::uint32_t ExtendedMeshShape::getCollisionFilterInfo(ShapeKey key) const
{
    const int subpartIndex = int((key & ~kShapesSubpartBit) >> (32 - m_numBitsForSubpartIndex));
    const Subpart& part = (key & kShapesSubpartBit)
                              ? static_cast<const Subpart&>(m_shapesSubparts[subpartIndex])
                              : static_cast<const Subpart&>(m_trianglesSubparts[subpartIndex]);
    if (!part.materialIndexBase || part.materialStriding <= 0)
        return m_defaultCollisionFilterInfo;
    const int child = int(key & (0xFFFFFFFFu >> m_numBitsForSubpartIndex));
    const std::uint8_t* entry = part.materialIndexBase + child * part.materialIndexStriding;
    int materialIndex;
    if (part.materialIndexStridingType == MaterialIndices8) {
        materialIndex = *entry;
    } else {
        std::uint16_t v;
        std::memcpy(&v, entry, sizeof v);
        materialIndex = v;
    }
    const std::uint8_t* material = part.materialBase + materialIndex * part.materialStriding;
    if (!material)
        return m_defaultCollisionFilterInfo;
    std::uint32_t info;
    std::memcpy(&info, material, sizeof info);
    return info;
}

// --- hkpCompressedMeshShape ----------------------------------------------------------

// @func 0x0088D0E0 hkpCompressedMeshShape::getFirstKey
// @func 0x0088D0D8 hkpCompressedMeshShape::getFirstKey (thunk via hkpShapeContainer)
ShapeKey CompressedMeshShape::getFirstKey() const
{
    return getNextKey(kInvalidShapeKey);
}

// Without a material table every child has the default filter info; so do the
// convex pieces. Big triangles carry their material index; chunk triangles take
// it from their chunk, per chunk or per triangle depending on the material type.
// @func 0x0088D688 hkpCompressedMeshShape::getCollisionFilterInfo
// @func 0x0088D680 hkpCompressedMeshShape::getCollisionFilterInfo (thunk via hkpShapeContainer)
std::uint32_t CompressedMeshShape::getCollisionFilterInfo(ShapeKey key) const
{
    if (!m_meshMaterials)
        return m_defaultCollisionFilterInfo;
    const std::uint32_t chunkId = key >> m_bitsPerIndex;
    const std::uint32_t index = key & m_wIndexMask;

    std::uint32_t materialIndex;
    if (chunkId == 0) {
        materialIndex = m_bigTriangles[index].material;
    } else {
        const std::uint32_t convexPiecesId = (1u << (32 - m_bitsPerIndex)) - 1;
        if (chunkId == convexPiecesId)
            return m_defaultCollisionFilterInfo;
        const Chunk* chunk = &m_chunks[chunkId - 1];
        if (chunk->reference != 0xFFFF)
            chunk = &m_chunks[chunk->reference];
        const std::uint32_t info = chunk->materialInfo;
        switch (m_materialType) {
        case MaterialSingleValuePerChunk: materialIndex = info; break;
        case MaterialOneByte: materialIndex = m_materials8[info + index]; break;
        case MaterialTwoBytes: materialIndex = m_materials16[info + index]; break;
        case MaterialFourBytes: materialIndex = m_materials[info + index]; break;
        default: return m_defaultCollisionFilterInfo;
        }
    }
    const std::uint8_t* material = m_meshMaterials + materialIndex * m_materialStriding;
    std::uint32_t filterInfo;
    std::memcpy(&filterInfo, material, sizeof filterInfo);
    return filterInfo;
}

} // namespace hk

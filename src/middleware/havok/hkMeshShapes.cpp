// Mesh shape container queries (see hkMeshShapes.h).
#include "middleware/havok/hkMeshShapes.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <new>
#include <utility>

#include "middleware/havok/hkForwarders.h"
#include "middleware/havok/hkInterfaceDtors.h"

namespace hk {

// Two area tests: the squared cross product taken at vertex a and again at vertex b (they
// differ only by rounding) must both reach the tolerance; then the Lagrange identity
// |e1|^2 |e2|^2 - (e1.e2)^2 of the edges at b must not vanish exactly.
// @func 0x008FE4B4 hkpTriangleUtil::isDegenerate
bool isDegenerateTriangle(const Vector4& a, const Vector4& b, const Vector4& c, float tolerance)
{
    const Vector4 ba = a - b;
    const Vector4 ca = a - c;
    const Vector4 ab = b - a;
    const Vector4 cb = b - c;
    if (ba.cross(ca).lengthSquared3() < tolerance || ab.cross(cb).lengthSquared3() < tolerance)
        return true;
    const Vector4 e1 = a - b;
    const Vector4 e2 = c - b;
    const float d = e1.x * e2.x + e1.y * e2.y + e1.z * e2.z;
    return e1.lengthSquared3() * e2.lengthSquared3() - d * d == 0.0f;
}

namespace {
Aabb emptyAabb()
{
    const float big = 3.40282e38f;
    Aabb box;
    box.min = {big, big, big, big};
    box.max = {-big, -big, -big, -big};
    return box;
}

void includePoint(Aabb& box, const Vector4& p)
{
    box.min = {std::min(box.min.x, p.x), std::min(box.min.y, p.y), std::min(box.min.z, p.z), std::min(box.min.w, p.w)};
    box.max = {std::max(box.max.x, p.x), std::max(box.max.y, p.y), std::max(box.max.z, p.z), std::max(box.max.w, p.w)};
}

TriangleShape* newTriangle(ShapeBuffer& buffer)
{
    static_assert(sizeof(TriangleShape) <= sizeof(ShapeBuffer), "triangle must fit the shape buffer");
    auto* triangle = new (buffer.data) TriangleShape();
    triangle->m_type = kShapeTypeTriangle;
    return triangle;
}
} // namespace

// --- hkpSimpleMeshShape ------------------------------------------------------------------

// @func 0x00894DE4 hkpSimpleMeshShape::hkpSimpleMeshShape
SimpleMeshShape::SimpleMeshShape(float radius)
    : ShapeCollection(0x1B /* hkcdShapeType::TRIANGLE_COLLECTION */, CollectionType::SimpleMesh), m_radius(radius)
{
}

ShapeKey SimpleMeshShape::firstValidFrom(int index) const
{
    for (int i = index; i < m_numTriangles; ++i) {
        const Triangle& t = m_triangles[i];
        if (!isDegenerateTriangle(m_vertices[t.a], m_vertices[t.b], m_vertices[t.c]))
            return ShapeKey(i);
    }
    return kInvalidShapeKey;
}

// @func 0x00894E88 hkpSimpleMeshShape::getAabb
void SimpleMeshShape::getAabb(const Transform& localToWorld, float tolerance, Aabb& out) const
{
    out = emptyAabb();
    for (int i = 0; i < m_numVertices; ++i)
        includePoint(out, transformedPos(localToWorld, m_vertices[i]));
    const float margin = m_radius + tolerance;
    const Vector4 grow{margin, margin, margin, margin};
    out.min = out.min - grow;
    out.max = out.max + grow;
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

// @func 0x008A4A78 hkpMeshShape::addSubpart
void MeshShape::addSubpart(const Subpart& part)
{
    static const Material s_defaultMaterial{0};
    if (m_ownedSubparts.empty() && m_subparts)
        m_ownedSubparts.assign(m_subparts, m_subparts + m_numSubparts);
    Subpart copy = part;
    if (!copy.materialIndexBase) {
        const auto* material = reinterpret_cast<const std::uint8_t*>(&s_defaultMaterial);
        copy.numMaterials = 1;
        copy.materialIndexBase = material;
        copy.materialBase = material;
    }
    m_ownedSubparts.push_back(copy);
    m_subparts = m_ownedSubparts.data();
    m_numSubparts = int(m_ownedSubparts.size());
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

namespace {
// The three vertex indices of a triangle as stored (winding not yet flipped).
void subpartTriangleIndices(const ExtendedMeshShape::TrianglesSubpart& part, int triangle, int out[3])
{
    const std::uint8_t* entry = part.indexBase + triangle * part.indexStriding;
    for (int i = 0; i < 3; ++i) {
        switch (part.stridingType) {
        case ExtendedMeshShape::Indices8: out[i] = entry[i]; break;
        case ExtendedMeshShape::Indices32: { std::uint32_t v; std::memcpy(&v, entry + 4 * i, 4); out[i] = int(v); break; }
        default: { std::uint16_t v; std::memcpy(&v, entry + 2 * i, 2); out[i] = v; break; }
        }
    }
}

// A vertex placed by the subpart: scaled, rotated, translated.
Vector4 subpartVertex(const ExtendedMeshShape::TrianglesSubpart& part, int index)
{
    float v[3];
    std::memcpy(v, part.vertexBase + index * part.vertexStriding, sizeof v);
    Quaternion q;
    q.vec = {part.rotation[0], part.rotation[1], part.rotation[2], part.rotation[3]};
    const Vector4 scaled{v[0] * part.scaling[0], v[1] * part.scaling[1], v[2] * part.scaling[2], 0.0f};
    return rotatedDir(q, scaled) + Vector4{part.translation[0], part.translation[1], part.translation[2], 0.0f};
}
} // namespace

// @func 0x00890DB8 hkpExtendedMeshShape::calcAabbExtents (triangles subpart)
void ExtendedMeshShape::calcTrianglesSubpartAabb(const TrianglesSubpart& part, Aabb& out)
{
    out = emptyAabb();
    for (int t = 0; t < part.numTriangleShapes; ++t) {
        int indices[3];
        subpartTriangleIndices(part, t, indices);
        for (int index : indices)
            includePoint(out, subpartVertex(part, index));
    }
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
        shape->m_transform.rotation = q;
        shape->m_transform.translation = {part.translation[0], part.translation[1], part.translation[2], 0.0f};
        return shape;
    }

    const TrianglesSubpart& part = m_trianglesSubparts[subpart];
    int indices[3];
    subpartTriangleIndices(part, index, indices);
    if (index & part.flipAlternateTriangles)
        std::swap(indices[1], indices[2]);

    TriangleShape* triangle = newTriangle(buffer);
    triangle->m_radius = m_triangleRadius;
    triangle->m_weldingType = m_weldingType;
    const Vector4 extrusion{part.extrusion[0], part.extrusion[1], part.extrusion[2], 0.0f};
    triangle->m_isExtruded = extrusion.x * extrusion.x + extrusion.y * extrusion.y + extrusion.z * extrusion.z > 0.0f;
    triangle->m_extrusion = extrusion;
    if (m_numWeldingInfo != 0)
        triangle->m_weldingInfo = m_weldingInfo[part.triangleOffset + index];

    for (int i = 0; i < 3; ++i)
        triangle->m_vertices[i] = subpartVertex(part, indices[i]);
    return triangle;
}

// @func 0x0088FAC4 hkpExtendedMeshShape::calcSizeForSpu
int ExtendedMeshShape::calcSizeForSpu(const CalcSizeForSpuInput& input, int spuBufferSizeLeft) const
{
    (void)spuBufferSizeLeft;
    // Meshes only go to the SPU for the midphase agent on moving bodies, or when no
    // midphase agent is in use at all.
    const bool usable = !input.midphaseAgent3Registered || (input.isFixedOrKeyframed && !input.hasDynamicMotionSaved);
    if (!usable)
        return -1;
    constexpr int kChildBufferSize = 0x100;
    for (int p = 0; p < m_numShapesSubparts; ++p) {
        const ShapesSubpart& part = m_shapesSubparts[p];
        // A wrapper built around the child eats into the child buffer.
        const int room = part.transformType == TransformNone      ? kChildBufferSize
                         : part.transformType == TransformTranslate ? 0xD0
                                                                    : 0xA0;
        for (int i = 0; i < part.numChildShapes; ++i) {
            const int size = part.childShapes[i]->calcSizeForSpu(input, kChildBufferSize);
            if (size < 0 || size > room)
                return -1;
        }
    }
    return 0xF0;
}

// @func 0x0088F5D0 hkpExtendedMeshShape::getNumChildShapesInSubpart (shapes subpart)
int ExtendedMeshShape::getNumChildShapesInSubpart(const ShapesSubpart& part) const
{
    return part.numChildShapes;
}

// @func 0x0088FC68 hkpExtendedMeshShape::calcAabbExtents (shapes subpart)
void ExtendedMeshShape::calcShapesSubpartAabb(const ShapesSubpart& part, Aabb& out)
{
    const float big = 3.40282e38f;
    out.min = {big, big, big, big};
    out.max = {-big, -big, -big, -big};
    Transform placement;
    Quaternion q;
    q.vec = {part.rotation[0], part.rotation[1], part.rotation[2], part.rotation[3]};
    placement.rotation.set(q);
    placement.translation = {part.translation[0], part.translation[1], part.translation[2], part.translation[3]};
    for (int i = 0; i < part.numChildShapes; ++i) {
        Aabb child;
        part.childShapes[i]->getAabb(placement, 0.0f, child);
        out.min = {std::min(out.min.x, child.min.x), std::min(out.min.y, child.min.y),
                   std::min(out.min.z, child.min.z), std::min(out.min.w, child.min.w)};
        out.max = {std::max(out.max.x, child.max.x), std::max(out.max.y, child.max.y),
                   std::max(out.max.z, child.max.z), std::max(out.max.w, child.max.w)};
    }
}

void ExtendedMeshShape::growCachedAabb(const Aabb& by)
{
    if (m_numTrianglesSubparts + m_numShapesSubparts == 1) {
        m_cachedAabb = by;
        return;
    }
    Aabb& box = m_cachedAabb;
    box.min = {std::min(box.min.x, by.min.x), std::min(box.min.y, by.min.y), std::min(box.min.z, by.min.z), 0.0f};
    box.max = {std::max(box.max.x, by.max.x), std::max(box.max.y, by.max.y), std::max(box.max.z, by.max.z), 0.0f};
}

// @func 0x008924E8 hkpExtendedMeshShape::getNumDegenerateTriangles (NOTE: name from what it counts)
int ExtendedMeshShape::numDegenerateTriangles(int trianglesSubpart) const
{
    int count = 0;
    const int numTriangles = m_trianglesSubparts[trianglesSubpart].numTriangleShapes;
    for (int t = 0; t < numTriangles; ++t) {
        const std::uint32_t key = (std::uint32_t(trianglesSubpart) << (32 - m_numBitsForSubpartIndex)) | std::uint32_t(t);
        count += isValidChild(key) ? 0 : 1;
    }
    return count;
}

// @func 0x00892C88 hkpExtendedMeshShape::addTrianglesSubpart (NOTE: overload, name from its use)
int ExtendedMeshShape::addTrianglesSubpart(const TrianglesSubpart& part)
{
    const int numChildren = getNumChildShapes();
    addTrianglesSubpart() = part;
    const int index = m_numTrianglesSubparts - 1;
    Aabb box;
    calcTrianglesSubpartAabb(part, box);
    const Vector4 radius{m_triangleRadius, m_triangleRadius, m_triangleRadius, 0.0f};
    growCachedAabb({box.min - radius, box.max + radius});
    m_cachedNumChildShapes = numChildren + part.numTriangleShapes - numDegenerateTriangles(index);
    return index;
}

// NOTE: the console's list of child shapes is an array of its own with references; the port's shapes are not
// counted.
// @func 0x00891FF0 hkpExtendedMeshShape::addShapesSubpart (NOTE: overload, name from its use)
int ExtendedMeshShape::addShapesSubpart(const ShapesSubpart& part)
{
    const int numChildren = getNumChildShapes();
    addShapesSubpart() = part;
    Aabb box;
    calcShapesSubpartAabb(part, box);
    growCachedAabb(box);
    m_cachedNumChildShapes = numChildren + part.numChildShapes;
    return m_numShapesSubparts - 1;
}

void ExtendedMeshShape::ownTrianglesSubparts()
{
    if (m_trianglesSubparts == m_ownedTrianglesSubparts.data() &&
        int(m_ownedTrianglesSubparts.size()) == m_numTrianglesSubparts)
        return;
    m_ownedTrianglesSubparts.assign(m_trianglesSubparts, m_trianglesSubparts + m_numTrianglesSubparts);
    m_trianglesSubparts = m_ownedTrianglesSubparts.data();
}

// Numbers the welding entries: each triangles subpart starts after the previous one.
void ExtendedMeshShape::assignTriangleOffsets()
{
    ownTrianglesSubparts();
    int total = 0;
    for (TrianglesSubpart& part : m_ownedTrianglesSubparts) {
        part.triangleOffset = total;
        total += part.numTriangleShapes;
    }
    if (m_weldingInfo != m_ownedWeldingInfo.data())
        m_ownedWeldingInfo.assign(m_weldingInfo, m_weldingInfo + m_numWeldingInfo);
    m_ownedWeldingInfo.resize(std::size_t(total));
    m_weldingInfo = m_ownedWeldingInfo.data();
    m_numWeldingInfo = total;
}

// @func 0x0088FF60 hkpExtendedMeshShape::addTrianglesSubpart (expandOne)
ExtendedMeshShape::TrianglesSubpart& ExtendedMeshShape::addTrianglesSubpart()
{
    ownTrianglesSubparts();
    m_ownedTrianglesSubparts.emplace_back();
    m_trianglesSubparts = m_ownedTrianglesSubparts.data();
    m_numTrianglesSubparts = int(m_ownedTrianglesSubparts.size());
    m_cachedNumChildShapes = -1;
    return m_ownedTrianglesSubparts.back();
}

// @func 0x0088F5DC hkpExtendedMeshShape::addShapesSubpart (expandOne)
ExtendedMeshShape::ShapesSubpart& ExtendedMeshShape::addShapesSubpart()
{
    if (m_shapesSubparts != m_ownedShapesSubparts.data() || int(m_ownedShapesSubparts.size()) != m_numShapesSubparts)
        m_ownedShapesSubparts.assign(m_shapesSubparts, m_shapesSubparts + m_numShapesSubparts);
    m_ownedShapesSubparts.emplace_back();
    m_shapesSubparts = m_ownedShapesSubparts.data();
    m_numShapesSubparts = int(m_ownedShapesSubparts.size());
    m_cachedNumChildShapes = -1;
    return m_ownedShapesSubparts.back();
}

// @func 0x0088FDB8 hkpExtendedMeshShape::setWeldingType
void ExtendedMeshShape::setWeldingType(std::uint8_t weldingType)
{
    m_weldingType = weldingType;
    if (weldingType == kWeldingTypeNone) {
        m_ownedWeldingInfo.clear();
        m_ownedWeldingInfo.shrink_to_fit();
        m_weldingInfo = nullptr;
        m_numWeldingInfo = 0;
        return;
    }
    assignTriangleOffsets();
}

// @func 0x0088F800 hkpExtendedMeshShape::setWeldingInfo
void ExtendedMeshShape::setWeldingInfo(ShapeKey key, std::uint16_t weldingInfo)
{
    if (m_numWeldingInfo == 0)
        assignTriangleOffsets();
    else if (m_weldingInfo != m_ownedWeldingInfo.data())
        assignTriangleOffsets();   // loaded data: take a writable copy first
    if (key & kShapesSubpartBit)
        return;
    const int subpart = int(key >> (32 - m_numBitsForSubpartIndex));
    const int triangle = int(key & (0xFFFFFFFFu >> m_numBitsForSubpartIndex));
    m_ownedWeldingInfo[std::size_t(m_trianglesSubparts[subpart].triangleOffset + triangle)] = weldingInfo;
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

namespace hk {

namespace {

// Decodes vertex `i` of a chunk or convex piece: offset + quantised xyz * error.
Vector4 dequantize(const Vector4& offset, const std::uint16_t* quantised, int i, float error)
{
    const std::uint16_t* q = quantised + 3 * i;
    return {offset.x + float(q[0]) * error, offset.y + float(q[1]) * error,
            offset.z + float(q[2]) * error, offset.w};
}

// Index of the first triangle after `previous` in a chunk, stepping over the two
// indices that end each strip and keeping the plain list part on multiples of three.
// `winding` tells whether the strip triangle has to be flipped.
int nextChunkTriangle(const CompressedMeshShape::Chunk& data, int previous, int& winding)
{
    int t = previous + 1;
    int start = 0;
    winding = 0;
    for (int s = 0; s < data.stripLengths.size; ++s) {
        const int end = start + data.stripLengths.data[s];
        if (t < end) {
            if (t <= end - 3) {
                winding = (t - start) & 1;
                return t;
            }
            return end;   // first triangle of the next strip (or of the list)
        }
        start = end;
    }
    while ((t - start) % 3 != 0)
        ++t;
    return t;
}

// A convex piece handed out as a convex vertices shape.
class CompressedConvexPiece final : public ConvexVerticesShape {
public:
    int calcSizeForSpu(const CalcSizeForSpuInput&, int) const override { return -1; }
    void getCentre(Vector4& centreOut) const override { centreOut = m_aabbCenter; }
    int getNumCollisionSpheres() const override { return m_numVertices; }
    void getFirstVertex(Vector4& vertexOut) const override
    {
        const FourVectors& b = m_rotatedVertices[0];
        vertexOut = {b.x.x, b.y.x, b.z.x, 0.0f};
    }
};

// Per-thread scratch for the transposed vertices of the convex piece being handed out
// (the original keeps one 8-block area per thread as well).
constexpr int kMaxPieceBlocks = 8;
thread_local ConvexVerticesShape::FourVectors t_pieceVertices[kMaxPieceBlocks];

} // namespace

CompressedMeshShape::View<std::uint16_t> CompressedMeshShape::Storage::keep(std::vector<std::uint16_t> values)
{
    m_buffers.push_back(std::move(values));
    const std::vector<std::uint16_t>& kept = m_buffers.back();
    View<std::uint16_t> view;
    view.data = kept.data();
    view.size = int(kept.size());
    view.capacityAndFlags = int(kept.size());
    return view;
}

void CompressedMeshShape::takeStorage(std::unique_ptr<Storage> storage)
{
    m_storage = std::move(storage);
    Storage& s = *m_storage;
    m_materials = s.materials.data();
    m_materials16 = s.materials16.data();
    m_materials8 = s.materials8.data();
    m_transforms = s.transforms.data();
    m_bigVertices = s.bigVertices.data();
    m_bigTriangles = s.bigTriangles.data();
    m_numBigTriangles = int(s.bigTriangles.size());
    m_chunks = s.chunks.data();
    m_numChunks = int(s.chunks.size());
    m_convexPieces = s.convexPieces.data();
    m_numConvexPieces = int(s.convexPieces.size());
}

// The storage goes with the shape (the console frees each array in reverse member
// order, the named materials' strings first).
// @func 0x0088E358 hkpCompressedMeshShape::~hkpCompressedMeshShape
// @func 0x0088E350 hkpCompressedMeshShape::~hkpCompressedMeshShape (container thunk)
CompressedMeshShape::~CompressedMeshShape() = default;

// @func 0x0088DD48 hkpCompressedMeshShape::~hkpCompressedMeshShape (deleting)
// @func 0x0088DD40 hkpCompressedMeshShape::~hkpCompressedMeshShape (deleting, container thunk)
void CompressedMeshShape::destroyAndFree(CompressedMeshShape* shape) { delete shape; }

const QsTransform& CompressedMeshShape::transformOf(std::uint16_t index) const
{
    static const QsTransform identity = [] {
        QsTransform t;
        t.translation = {0.0f, 0.0f, 0.0f, 0.0f};
        return t;
    }();
    return index != 0xFFFF ? m_transforms[index] : identity;
}

// Big triangles first, then each chunk's strip and list triangles, then the convex
// pieces; degenerate triangles are skipped.
// @func 0x0088D7E0 hkpCompressedMeshShape::getNextKey
// @func 0x0088D7D8 hkpCompressedMeshShape::getNextKey (thunk via hkpShapeContainer)
ShapeKey CompressedMeshShape::getNextKey(ShapeKey key) const
{
    const std::uint32_t piecesId = convexPiecesId();
    std::uint32_t chunkId = 0;
    int index = -1;
    if (key != kInvalidShapeKey) {
        chunkId = key >> m_bitsPerIndex;
        index = int(key & m_wIndexMask);
    }

    if (chunkId == 0) {
        for (int i = index + 1; i < m_numBigTriangles; ++i) {
            const BigTriangle& t = m_bigTriangles[i];
            if (!isDegenerateTriangle(m_bigVertices[t.a], m_bigVertices[t.b], m_bigVertices[t.c]))
                return ShapeKey(i);
        }
        chunkId = 1;
        index = -1;
    }

    if (chunkId != piecesId) {
        for (; int(chunkId) - 1 < m_numChunks; ++chunkId, index = -1) {
            const Chunk& data = dataOf(m_chunks[chunkId - 1]);
            int t = index;
            for (;;) {
                int winding;
                t = nextChunkTriangle(data, t, winding);
                if (t >= data.indices.size)
                    break;
                const ShapeKey next = (chunkId << m_bitsPerIndex)
                                    | (std::uint32_t(winding) << m_bitsPerWIndex)
                                    | (std::uint32_t(t) & m_wIndexMaskWithWinding);
                ShapeBuffer buffer;
                const auto* triangle = static_cast<const TriangleShape*>(getChildShape(next, buffer));
                if (!isDegenerateTriangle(triangle->m_vertices[0], triangle->m_vertices[1], triangle->m_vertices[2]))
                    return next;
            }
        }
        index = -1;
    }

    const int next = index + 1;
    return next < m_numConvexPieces ? (ShapeKey(next) | (piecesId << m_bitsPerIndex)) : kInvalidShapeKey;
}

// Builds the child in `buffer`: a triangle for big-triangle and chunk keys (chunk
// vertices dequantised, winding restored, both placed by their optional transform),
// or a convex vertices shape for a convex piece.
// @func 0x0088D12C hkpCompressedMeshShape::calcSizeForSpu
int CompressedMeshShape::calcSizeForSpu(const CalcSizeForSpuInput& input, int) const
{
    constexpr int kSpuSize = 0xE0;
    if (input.midphaseAgent3Registered && !input.isFixedOrKeyframed)
        return -1;
    return kSpuSize;
}

// @func 0x0088E940 hkpCompressedMeshShape::getChildShape
// @func 0x0088E938 hkpCompressedMeshShape::getChildShape (thunk via hkpShapeContainer)
const Shape* CompressedMeshShape::getChildShape(ShapeKey key, ShapeBuffer& buffer) const
{
    const std::uint32_t chunkId = key >> m_bitsPerIndex;
    const std::uint32_t windingAndIndex = key & m_wIndexMaskWithWinding;

    if (chunkId == convexPiecesId()) {
        static_assert(sizeof(CompressedConvexPiece) <= sizeof(ShapeBuffer), "piece must fit the shape buffer");
        auto* shape = new (buffer.data) CompressedConvexPiece();
        shape->m_type = 5;   // hkcdShapeType::CONVEX_VERTICES
        shape->m_radius = m_radius;
        const ConvexPiece& piece = m_convexPieces[windingAndIndex];
        const QsTransform& transform = transformOf(piece.transformIndex);
        const ConvexPiece& data = piece.reference != 0xFFFF ? m_convexPieces[piece.reference] : piece;

        const int numVertices = data.vertices.size / 3;
        const int numBlocks = std::min((numVertices + 3) / 4, kMaxPieceBlocks);
        Vector4 lo{3.4e38f, 3.4e38f, 3.4e38f, 0.0f};
        Vector4 hi{-3.4e38f, -3.4e38f, -3.4e38f, 0.0f};
        for (int b = 0; b < numBlocks; ++b) {
            ConvexVerticesShape::FourVectors& block = t_pieceVertices[b];
            for (int lane = 0; lane < 4; ++lane) {
                // The last block repeats the final vertex in its unused lanes.
                const int i = std::min(b * 4 + lane, numVertices - 1);
                const Vector4 v = transform.transformPosition(dequantize(data.offset, data.vertices.data, i, m_error));
                (&block.x.x)[lane] = v.x;
                (&block.y.x)[lane] = v.y;
                (&block.z.x)[lane] = v.z;
                lo = {std::min(lo.x, v.x), std::min(lo.y, v.y), std::min(lo.z, v.z), 0.0f};
                hi = {std::max(hi.x, v.x), std::max(hi.y, v.y), std::max(hi.z, v.z), 0.0f};
            }
        }
        shape->m_rotatedVertices = t_pieceVertices;
        shape->m_numRotatedVertices = numBlocks;
        shape->m_numVertices = numVertices;
        shape->m_aabbHalfExtents = (hi - lo) * 0.5f;
        shape->m_aabbCenter = (lo + hi) * 0.5f;
        return shape;
    }

    TriangleShape* triangle = newTriangle(buffer);
    triangle->m_radius = m_radius;
    triangle->m_weldingType = m_weldingType;

    if (chunkId == 0) {
        const BigTriangle& t = m_bigTriangles[windingAndIndex];
        triangle->m_weldingInfo = t.weldingInfo;
        const QsTransform& transform = transformOf(t.transformIndex);
        triangle->m_vertices[0] = transform.transformPosition(m_bigVertices[t.a]);
        triangle->m_vertices[1] = transform.transformPosition(m_bigVertices[t.b]);
        triangle->m_vertices[2] = transform.transformPosition(m_bigVertices[t.c]);
        return triangle;
    }

    const Chunk& chunk = m_chunks[chunkId - 1];
    const QsTransform& transform = transformOf(chunk.transformIndex);
    const Chunk& data = dataOf(chunk);
    const int t = int(windingAndIndex & m_wIndexMask);
    const int winding = int(windingAndIndex >> m_bitsPerWIndex) & 1;
    if (m_weldingType != kWeldingTypeNone)
        triangle->m_weldingInfo = data.weldingInfo.data[t];
    Vector4 corners[3];
    for (int i = 0; i < 3; ++i)
        corners[i] = transform.transformPosition(dequantize(data.offset, data.vertices.data, data.indices.data[t + i], m_error));
    // Odd strip triangles swap their first and last corner to keep the winding.
    triangle->m_vertices[winding ? 2 : 0] = corners[0];
    triangle->m_vertices[1] = corners[1];
    triangle->m_vertices[winding ? 0 : 2] = corners[2];
    return triangle;
}

// Steps to the cell's second triangle, then to the next cell along x, then to the next
// row; the last cell sits one below each resolution.
// @func 0x008B36A8 hkpTriSampledHeightFieldCollection::getNextKey
// @func 0x008B36A0 hkpTriSampledHeightFieldCollection::getNextKey (thunk via hkpShapeContainer)
ShapeKey TriSampledHeightFieldCollection::getNextKey(ShapeKey key) const
{
    if ((key & 1) == 0)
        return key | 1;
    int x = int((key >> 1) & 0x7FFF) + 1;
    int z = int(key >> 16);
    if (x == m_xRes - 1) {
        x = 0;
        ++z;
        if (z == m_zRes - 1)
            return ShapeKey(0xFFFFFFFFu);
    }
    return (ShapeKey(z) << 16) | (ShapeKey(x) << 1);
}

// @func 0x008B3920 hkpTriSampledHeightFieldCollection::getChildShape
// @func 0x008B3918 hkpTriSampledHeightFieldCollection::getChildShape (thunk via hkpShapeContainer)
const Shape* TriSampledHeightFieldCollection::getChildShape(ShapeKey key, ShapeBuffer& buffer) const
{
    const auto& field = *static_cast<const SampledHeightFieldShape*>(m_heightfield);
    const int x = int((key >> 1) & 0x7FFF);
    const int z = int(key >> 16);
    const int triangle = int(key & 1);

    // The cell's corners: 0 = (x, z), 1 = (x, z + 1), 2 = (x + 1, z), 3 = (x + 1, z + 1).
    const Vector4& scale = field.m_intToFloatScale;
    auto corner = [&](int cx, int cz) {
        return Vector4{float(cx) * scale.x, field.getHeightAt(cx, cz) * scale.y, float(cz) * scale.z, 0.0f};
    };
    const Vector4 corners[4] = {corner(x, z), corner(x, z + 1), corner(x + 1, z), corner(x + 1, z + 1)};

    // Unflipped cells split along 1-2 into (0, 1, 2) and (3, 2, 1); flipped cells along
    // 0-3 into (0, 1, 3) and (0, 3, 2).
    static const int kCornerOf[2][2][3] = {{{0, 1, 2}, {3, 2, 1}}, {{0, 1, 3}, {0, 3, 2}}};
    const int* pick = kCornerOf[field.getTriangleFlip() ? 1 : 0][triangle];

    TriangleShape* shape = newTriangle(buffer);
    shape->m_radius = m_radius;
    for (int i = 0; i < 3; ++i)
        shape->m_vertices[i] = corners[pick[i]];
    if (m_weldingInfo) {
        shape->m_weldingInfo = std::uint16_t(m_weldingInfo[(z * (m_xRes - 1) + x) * 2 + triangle]);
        shape->m_weldingType = 0;   // hkpWeldingUtility::WELDING_TYPE_ANTICLOCKWISE
    } else {
        shape->m_weldingInfo = 0;
        shape->m_weldingType = kWeldingTypeNone;
    }
    const Vector4& e = m_triangleExtrusion;
    shape->m_isExtruded = e.x * e.x + e.y * e.y + e.z * e.z > 0.0f;
    shape->m_extrusion = e;
    return shape;
}

// @func 0x008A54F0 hkpMeshShape::getAabb
void MeshShape::getAabb(const Transform& localToWorld, float tolerance, Aabb& out) const
{
    constexpr float kBig = 3.40282e38f;
    out.min = {kBig, kBig, kBig, 0.0f};
    out.max = {-kBig, -kBig, -kBig, 0.0f};
    for (int s = 0; s < m_numSubparts; ++s) {
        const Subpart& part = m_subparts[s];
        for (int t = 0; t < part.numTriangles; ++t) {
            int indices[3];
            triangleIndices(part, t, indices);
            for (int index : indices) {
                float v[3];
                std::memcpy(v, part.vertexBase + index * part.vertexStriding, sizeof v);
                const Vector4 local{v[0] * m_scaling.x, v[1] * m_scaling.y, v[2] * m_scaling.z, 0.0f};
                const Vector4 p = rotatedDir(localToWorld.rotation, local) + localToWorld.translation;
                out.min = {std::min(out.min.x, p.x), std::min(out.min.y, p.y), std::min(out.min.z, p.z), 0.0f};
                out.max = {std::max(out.max.x, p.x), std::max(out.max.y, p.y), std::max(out.max.z, p.z), 0.0f};
            }
        }
    }
    const float grow = tolerance + m_radius;
    out.min = out.min - Vector4{grow, grow, grow, 0.0f};
    out.max = out.max + Vector4{grow, grow, grow, 0.0f};
}

// @func 0x008A8C68 hkpSampledHeightFieldShape::getAabb
void SampledHeightFieldShape::getAabb(const Transform& localToWorld, float tolerance, Aabb& out) const
{
    if (m_extents.y < 0.0f) {
        float lowest = getHeightAt(0, 0);
        float highest = lowest;
        for (int x = 0; x < m_xRes; ++x) {
            for (int z = 0; z < m_zRes; ++z) {
                const float height = getHeightAt(x, z);
                lowest = std::min(lowest, height);
                highest = std::max(highest, height);
            }
        }
        m_minHeight = lowest;
        m_maxHeight = highest;
        const float a = lowest * m_intToFloatScale.y;
        const float b = highest * m_intToFloatScale.y;
        m_extents.y = std::fabs(b - a);
        m_heightCenter = (a + b) * 0.5f;
    }

    const Vector4 half = m_extents * 0.5f;
    const Vector4 centre = rotatedDir(localToWorld.rotation, Vector4{half.x, m_heightCenter, half.z, 0.0f})
                         + localToWorld.translation;
    const auto& c = localToWorld.rotation.col;
    const Vector4 reach{
        std::fabs(c[0].x) * half.x + std::fabs(c[1].x) * half.y + std::fabs(c[2].x) * half.z + tolerance,
        std::fabs(c[0].y) * half.x + std::fabs(c[1].y) * half.y + std::fabs(c[2].y) * half.z + tolerance,
        std::fabs(c[0].z) * half.x + std::fabs(c[1].z) * half.y + std::fabs(c[2].z) * half.z + tolerance, 0.0f};
    out.min = centre - reach;
    out.max = centre + reach;
}

// @func 0x008A7BA8 hkpCompressedSampledHeightFieldShape::collideSpheres
// @func 0x008B1C98 hkpStorageSampledHeightFieldShape::collideSpheres (same template)
void SampledHeightFieldShape::collideSpheres(const Vector4* spheres, int numSpheres, Vector4* outputArray) const
{
    const Vector4& toGrid = m_floatToIntScale;
    const Vector4& offset = m_floatToIntOffsetFloorCorrected;
    for (int i = 0; i < numSpheres; ++i) {
        const Vector4& sphere = spheres[i];
        Vector4& out = outputArray[i];
        out = {0.0f, 1.0f, 0.0f, 3.40282e38f};

        const Vector4 grid{sphere.x * toGrid.x, sphere.y * toGrid.y, sphere.z * toGrid.z, 0.0f};
        const float gridX = (sphere.x + offset.x) * toGrid.x;
        const float gridZ = (sphere.z + offset.z) * toGrid.z;
        if (!(gridX > -1.0f && gridX < float(m_xRes - 1) && gridZ > -1.0f && gridZ < float(m_zRes - 1)))
            continue;
        const int x = int(gridX);
        const int z = int(gridZ);
        const float subX = grid.x - float(x);
        const float subZ = grid.z - float(z);

        // Slopes along x and z of the triangle under the centre, and its height there.
        float slopeX, slopeZ, height, anchorHeight;
        if (getTriangleFlip()) {
            const float h00 = getHeightAt(x, z);
            const float h11 = getHeightAt(x + 1, z + 1);
            if (subX > subZ) {
                const float h10 = getHeightAt(x + 1, z);
                slopeX = h10 - h00;
                slopeZ = h11 - h10;
            } else {
                const float h01 = getHeightAt(x, z + 1);
                slopeX = h11 - h01;
                slopeZ = h01 - h00;
            }
            height = h00 + slopeX * subX + slopeZ * subZ;
            anchorHeight = h00;
        } else {
            const float h10 = getHeightAt(x + 1, z);
            const float h01 = getHeightAt(x, z + 1);
            if (subX + subZ > 1.0f) {
                const float h11 = getHeightAt(x + 1, z + 1);
                slopeX = h11 - h01;
                slopeZ = h11 - h10;
                height = h10 + slopeX * (subX - 1.0f) + slopeZ * subZ;
            } else {
                const float h00 = getHeightAt(x, z);
                slopeX = h10 - h00;
                slopeZ = h01 - h00;
                height = h00 + slopeX * subX + slopeZ * subZ;
            }
            // NOTE: the console anchors the plane at (x, z) with the height of (x + 1, z)
            // here, which is off by one step of the slope; kept as it is.
            anchorHeight = h10;
        }

        Vector4 normal{-slopeX * toGrid.x, toGrid.y, -slopeZ * toGrid.z, 0.0f};
        normal = normal * (1.0f / std::sqrt(normal.lengthSquared3()));
        float distance = (grid.y - height) * m_intToFloatScale.y;
        if (m_useProjectionBasedHeight) {
            const Vector4 above{(grid.x - float(x)) * m_intToFloatScale.x, (grid.y - anchorHeight) * m_intToFloatScale.y,
                                (grid.z - float(z)) * m_intToFloatScale.z, 0.0f};
            distance = normal.dot3(above);
        }
        out = {normal.x, normal.y, normal.z, distance - sphere.w};
    }
}

// NOTE: the console has a second way through the grid that skips empty areas with the
// coarse min / max tree when the shape has one; both find the same triangles.
void SampledHeightFieldShape::castSegment(const Vector4& from, const Vector4& to, float minDescent,
                                          const CdBody& cdBody, RayHitCollector& collector) const
{
    // In grid space triangles are over unit cells and heights are samples.
    const Vector4& toGrid = m_floatToIntScale;
    const float start[3] = {from.x * toGrid.x, from.y * toGrid.y, from.z * toGrid.z};
    const float path[3] = {(to.x - from.x) * toGrid.x, (to.y - from.y) * toGrid.y, (to.z - from.z) * toGrid.z};
    const int numCells[3] = {m_xRes - 1, 0, m_zRes - 1};

    float enter = 0.0f, leave = 1.0f;   // of the grid
    for (int axis : {0, 2}) {
        if (path[axis] == 0.0f) {
            if (start[axis] < 0.0f || start[axis] >= float(numCells[axis]))
                return;
            continue;
        }
        const float a = -start[axis] / path[axis], b = (float(numCells[axis]) - start[axis]) / path[axis];
        enter = std::max(enter, std::min(a, b));
        leave = std::min(leave, std::max(a, b));
    }
    if (enter > leave)
        return;

    int cell[3];
    for (int axis : {0, 2})
        cell[axis] = std::clamp(int(std::floor(start[axis] + path[axis] * enter)), 0, numCells[axis] - 1);
    const bool flip = getTriangleFlip();
    while (enter <= leave && enter <= collector.m_earlyOutHitFraction) {
        // How far the segment stays over this cell, and which cell is next.
        float cellLeave = leave;
        int nextAxis = -1;
        for (int axis : {0, 2}) {
            if (path[axis] == 0.0f)
                continue;
            const float border = (float(cell[axis] + (path[axis] > 0.0f ? 1 : 0)) - start[axis]) / path[axis];
            if (border < cellLeave) {
                cellLeave = border;
                nextAxis = axis;
            }
        }
        cellLeave = std::max(cellLeave, enter);

        const int x = cell[0], z = cell[2];
        const float h00 = getHeightAt(x, z), h10 = getHeightAt(x + 1, z);
        const float h01 = getHeightAt(x, z + 1), h11 = getHeightAt(x + 1, z + 1);
        const float startX = start[0] - float(x), startZ = start[2] - float(z);
        // Which side of the cell's diagonal: triangle 0 where this is negative.
        const float side0 = flip ? startX - startZ : startX + startZ - 1.0f;
        const float sidePath = flip ? path[0] - path[2] : path[0] + path[2];
        // The two parts of the way, before and after the diagonal.
        float middle = cellLeave;
        if (sidePath != 0.0f)
            middle = std::clamp(-side0 / sidePath, enter, cellLeave);
        for (int part = 0; part < 2; ++part) {
            const float partEnter = part == 0 ? enter : middle, partLeave = part == 0 ? middle : cellLeave;
            // (A vertical ray stays in one point.)
            if (part == 1 && middle == cellLeave)
                break;
            if (partEnter == partLeave && part == 0 && middle != cellLeave)
                continue;
            const float side = side0 + sidePath * 0.5f * (partEnter + partLeave);
            // NOTE: keys number the triangles as collideSpheres and the triangle collection
            // do: with the flip, 1 is the one on the far side of x.
            const int triangle = side > 0.0f ? 1 : 0;
            float slopeX, slopeZ, height0;   // the triangle's plane
            if (flip) {
                slopeX = triangle ? h10 - h00 : h11 - h01;
                slopeZ = triangle ? h11 - h10 : h01 - h00;
                height0 = h00;
            } else {
                slopeX = triangle ? h11 - h01 : h10 - h00;
                slopeZ = triangle ? h11 - h10 : h01 - h00;
                height0 = triangle ? h10 - slopeX : h00;
            }
            const float above0 = start[1] - (height0 + slopeX * startX + slopeZ * startZ);
            const float climb = path[1] - (slopeX * path[0] + slopeZ * path[2]);
            if (above0 + climb * partEnter < 0.0f || above0 + climb * partLeave >= 0.0f || -climb < minDescent)
                continue;
            ShapeRayCastCollectorOutput hit;
            hit.hitFraction = std::clamp(above0 / -climb, partEnter, partLeave);
            if (hit.hitFraction > collector.m_earlyOutHitFraction)
                return;
            const Vector4 normal{-slopeX * toGrid.x, toGrid.y, -slopeZ * toGrid.z, 0.0f};
            hit.normal = normal * (1.0f / std::sqrt(normal.lengthSquared3()));
            hit.extraInfo = (z << 16) + (x << 1) + triangle;
            collector.addRayHit(cdBody, hit);
        }
        if (nextAxis < 0)
            return;
        enter = cellLeave;
        cell[nextAxis] += path[nextAxis] > 0.0f ? 1 : -1;
        if (cell[nextAxis] < 0 || cell[nextAxis] >= numCells[nextAxis])
            return;
    }
}

namespace {
Vector4 pointOf(const RayVector& v) { return {v.v[0], v.v[1], v.v[2], 0.0f}; }
} // namespace

// @func 0x008A9600 hkpSampledHeightFieldShape::castRay
bool SampledHeightFieldShape::castRay(const ShapeRayCastInput& input, ShapeRayCastOutput& output) const
{
    HeightFieldNearestHitCollector nearest;
    nearest.m_earlyOutHitFraction = output.hitFraction;
    nearest.m_output = &output;
    castSegment(pointOf(input.m_from), pointOf(input.m_to), 0.0f, CdBody{}, nearest);
    return nearest.m_hasHit;
}

// @func 0x008AEFD8 hkpSampledHeightFieldShape::castRayWithCollector
void SampledHeightFieldShape::castRayWithCollector(const ShapeRayCastInput& input, const CdBody& cdBody,
                                                   RayHitCollector& collector) const
{
    HeightFieldRayForwardingCollector forward;   // normals into world space
    forward.m_earlyOutHitFraction = collector.m_earlyOutHitFraction;
    forward.m_collector = &collector;
    castSegment(pointOf(input.m_from), pointOf(input.m_to), 0.0f, cdBody, forward);
}

// Only the lowest point of the sphere is cast.
// @func 0x008AC148 hkpSampledHeightFieldShape::castSphere
void SampledHeightFieldShape::castSphere(const SphereCastInput& input, const CdBody& cdBody,
                                         RayHitCollector& collector) const
{
    const Vector4 down{0.0f, std::copysign(input.m_radius, -m_intToFloatScale.y), 0.0f, 0.0f};
    castSegment(pointOf(input.m_from) + down, pointOf(input.m_to) + down, input.m_maxExtraPenetration, cdBody, collector);
}

// @func 0x008B45C8 hkpMultiRayShape::getAabb
void MultiRayShape::getAabb(const Transform& localToWorld, float /*tolerance*/, Aabb& out) const
{
    out = emptyAabb();
    const auto include = [&out](const Vector4& p) {
        out.min = {std::min(out.min.x, p.x), std::min(out.min.y, p.y), std::min(out.min.z, p.z), std::min(out.min.w, p.w)};
        out.max = {std::max(out.max.x, p.x), std::max(out.max.y, p.y), std::max(out.max.z, p.z), std::max(out.max.w, p.w)};
    };
    for (const Ray& ray : m_rays) {
        include(transformedPos(localToWorld, ray.start));
        include(transformedPos(localToWorld, ray.end));
    }
}

} // namespace hk

// hkpShapeContainer queries; see hkShapeContainer.h.
#include "middleware/havok/hkShapeContainer.h"

#include <algorithm>

#include "middleware/havok/hkCollidable.h"
#include "middleware/havok/hkConvexShape.h"
#include "middleware/havok/hkMeshShapes.h"
#include "middleware/havok/hkPairCollisionFilter.h"

namespace hk {

// @func 0x0088CAF0 hkpShapeContainer::getNumChildShapes
int ShapeContainer::getNumChildShapes() const
{
    int count = 0;
    for (ShapeKey key = getFirstKey(); key != kInvalidShapeKey; key = getNextKey(key))
        ++count;
    return count;
}

// @func 0x008EE5D8 hkpShapeCollection::hkpShapeCollection
ShapeCollection::ShapeCollection(std::uint8_t type, CollectionType collectionType)
    : m_disableWelding(false), m_collectionType(collectionType)
{
    m_type = type;
}

// @func 0x0088D0B8 hkpShapeCollection::isWeldingEnabled
// @func 0x0088D0B0 hkpShapeCollection::isWeldingEnabled (thunk via hkpShapeContainer)
bool ShapeCollection::isWeldingEnabled() const { return !m_disableWelding; }

// @func 0x008EDA00 hkpShapeCollection::getMaximumProjection
float ShapeCollection::getMaximumProjection(const Vector4& direction) const
{
    float best = -3.40282e38f;
    ShapeBuffer buffer;
    for (ShapeKey key = getFirstKey(); key != kInvalidShapeKey; key = getNextKey(key))
        best = std::max(best, getChildShape(key, buffer)->getMaximumProjection(direction));
    return best;
}

// The union of the children's boxes; an empty collection gives an inverted box.
// @func 0x008EDBB0 hkpShapeCollection::getAabb
// @func 0x008A2FE8 hkpConvexPieceMeshShape::getAabb (same walk over its pieces)
void ShapeCollection::getAabb(const Transform& localToWorld, float tolerance, Aabb& out) const
{
    constexpr float kBig = 3.40282e38f;
    out.min = {kBig, kBig, kBig, kBig};
    out.max = {-kBig, -kBig, -kBig, -kBig};
    ShapeBuffer buffer;
    for (ShapeKey key = getFirstKey(); key != kInvalidShapeKey; key = getNextKey(key)) {
        Aabb child;
        getChildShape(key, buffer)->getAabb(localToWorld, tolerance, child);
        out.min = {std::min(out.min.x, child.min.x), std::min(out.min.y, child.min.y),
                   std::min(out.min.z, child.min.z), std::min(out.min.w, child.min.w)};
        out.max = {std::max(out.max.x, child.max.x), std::max(out.max.y, child.max.y),
                   std::max(out.max.z, child.max.z), std::max(out.max.w, child.max.w)};
    }
}

// Each child that passes the ray's collection filter is cast; the key of the last
// child that improved the hit is recorded one level down.
// @func 0x008EE1D8 hkpShapeCollection::castRay
bool ShapeCollection::castRay(const ShapeRayCastInput& input, ShapeRayCastOutput& output) const
{
    ShapeKey hitKey = kInvalidShapeKey;
    ShapeBuffer buffer;
    output.changeLevel(+1);
    for (ShapeKey key = getFirstKey(); key != kInvalidShapeKey; key = getNextKey(key)) {
        if (input.m_rayShapeCollectionFilter && !input.m_rayShapeCollectionFilter->isCollisionEnabled(input, *this, key))
            continue;
        if (getChildShape(key, buffer)->castRay(input, output))
            hitKey = key;
    }
    output.changeLevel(-1);
    if (hitKey != kInvalidShapeKey)
        output.setKey(hitKey);
    return hitKey != kInvalidShapeKey;
}

// @func 0x008EDE40 hkpShapeCollection::castRayWithCollector
void ShapeCollection::castRayWithCollector(const ShapeRayCastInput& input, const CdBody& cdBody,
                                           RayHitCollector& collector) const
{
    ShapeBuffer buffer;
    for (ShapeKey key = getFirstKey(); key != kInvalidShapeKey; key = getNextKey(key)) {
        if (input.m_rayShapeCollectionFilter && !input.m_rayShapeCollectionFilter->isCollisionEnabled(input, *this, key))
            continue;
        const Shape* child = getChildShape(key, buffer);
        const CdBody childBody{child, key, cdBody.m_motion, &cdBody};
        child->castRayWithCollector(input, childBody, collector);
    }
}

// @func 0x0088F794 hkpExtendedMeshShape::getNumChildShapes
// @func 0x0088F78C hkpExtendedMeshShape::getNumChildShapes (thunk via hkpShapeContainer)
int ExtendedMeshShape::getNumChildShapes() const
{
    if (m_cachedNumChildShapes < 0)
        m_cachedNumChildShapes = ShapeContainer::getNumChildShapes();
    return m_cachedNumChildShapes;
}

// @func 0x008A37A4 hkpConvexPieceShape::getChildShape
// @func 0x008A379C hkpConvexPieceShape::getChildShape (thunk via hkpShapeContainer)
const Shape* ConvexPieceShape::getChildShape(ShapeKey key, ShapeBuffer& buffer) const
{
    return m_displayMesh->getContainer()->getChildShape(m_displayShapeKeys[key], buffer);
}

bool ConvexPieceShape::acceptsRay(const ShapeRayCastInput& input, int triangle) const
{
    const CollisionFilter* filter = input.m_rayShapeCollectionFilter;
    return !filter || filter->isCollisionEnabled(input, *m_displayMesh->getContainer(), m_displayShapeKeys[triangle]);
}

// @func 0x008A3A48 hkpConvexPieceShape::castRay
bool ConvexPieceShape::castRay(const ShapeRayCastInput& input, ShapeRayCastOutput& output) const
{
    ShapeKey hitKey = kInvalidShapeKey;
    output.changeLevel(+1);
    for (int i = 0; i < m_numDisplayShapeKeys; ++i) {
        if (!acceptsRay(input, i))
            continue;
        ShapeBuffer buffer;
        if (getChildShape(ShapeKey(i), buffer)->castRay(input, output))
            hitKey = ShapeKey(i);
    }
    output.changeLevel(-1);
    if (hitKey == kInvalidShapeKey)
        return false;
    output.setKey(hitKey);
    return true;
}

// @func 0x008A3810 hkpConvexPieceShape::castRayWithCollector
void ConvexPieceShape::castRayWithCollector(const ShapeRayCastInput& input, const CdBody& cdBody,
                                            RayHitCollector& collector) const
{
    for (int i = 0; i < m_numDisplayShapeKeys; ++i) {
        if (!acceptsRay(input, i))
            continue;
        ShapeBuffer buffer;
        const Shape* triangle = getChildShape(ShapeKey(i), buffer);
        const CdBody childBody{triangle, ShapeKey(i), cdBody.m_motion, &cdBody};
        triangle->castRayWithCollector(input, childBody, collector);
    }
}

// @func 0x008A3F20 hkpConvexPieceShape::getSupportingVertex
void ConvexPieceShape::getSupportingVertex(const Vector4& direction, Vector4& supportingVertexOut) const
{
    float best = -3.40282e38f;
    int bestId = 0;
    for (int i = 0; i < m_numDisplayShapeKeys; ++i) {
        ShapeBuffer buffer;
        const auto* triangle = static_cast<const TriangleShape*>(getChildShape(ShapeKey(i), buffer));
        for (int corner = 0; corner < 3; ++corner) {
            const Vector4& v = triangle->m_vertices[corner];
            const float d = v.dot3(direction);
            if (d > best) {
                best = d;
                supportingVertexOut = v;
                bestId = 3 * i + corner;
            }
        }
    }
    setVertexId(supportingVertexOut, bestId);
}

// @func 0x008A3CE8 hkpConvexPieceShape::convertVertexIdsToVertices
void ConvexPieceShape::convertVertexIdsToVertices(const std::uint16_t* ids, int numIds, Vector4* verticesOut) const
{
    for (int i = 0; i < numIds; ++i) {
        const int id = ids[i];
        ShapeBuffer buffer;
        const auto* triangle = static_cast<const TriangleShape*>(getChildShape(ShapeKey(id / 3), buffer));
        verticesOut[i] = triangle->m_vertices[id % 3];
        setVertexId(verticesOut[i], id);
    }
}

// @func 0x008A2EE0 hkpConvexPieceMeshShape::getCollisionFilterInfo
// @func 0x008A2ED8 hkpConvexPieceMeshShape::getCollisionFilterInfo (thunk via hkpShapeContainer)
std::uint32_t ConvexPieceMeshShape::getCollisionFilterInfo(ShapeKey key) const
{
    const StreamData& stream = *m_convexPieceStream;
    ShapeKey displayKey;
    if (key < stream.m_numConvexPieceOffsets) {
        const std::uint32_t pieceStart = stream.m_convexPieceOffsets[key];
        displayKey = stream.m_convexPieceStream[pieceStart + 1];
    } else {
        displayKey = stream.m_convexPieceSingleTriangles[key - stream.m_numConvexPieceOffsets];
    }
    return m_displayMesh->getContainer()->getCollisionFilterInfo(displayKey);
}

// @func 0x008A3278 hkpConvexPieceMeshShape::getChildShape
// @func 0x008A326C hkpConvexPieceMeshShape::getChildShape (thunk via hkpShapeContainer)
const Shape* ConvexPieceMeshShape::getChildShape(ShapeKey key, ShapeBuffer& buffer) const
{
    static_assert(sizeof(ConvexPieceShape) + 16 * sizeof(Vector4) <= sizeof(ShapeBuffer),
                  "piece and its vertices must fit the shape buffer");
    auto* piece = new (buffer.data) ConvexPieceShape(m_radius);
    piece->m_displayMesh = m_displayMesh;
    // The vertices follow the piece, 16-byte aligned.
    const std::size_t vertexStart = (sizeof(ConvexPieceShape) + 15) & ~std::size_t(15);
    auto* vertices = reinterpret_cast<Vector4*>(buffer.data + vertexStart);
    const std::size_t maxVertices = (sizeof(ShapeBuffer) - vertexStart) / sizeof(Vector4);
    piece->m_vertices = vertices;
    piece->m_numVertices = 0;

    const StreamData& stream = *m_convexPieceStream;
    const ShapeContainer& display = *m_displayMesh->getContainer();
    ShapeBuffer triangleBuffer;

    if (key >= stream.m_numConvexPieceOffsets) {
        // A lone triangle: a piece of one display triangle with all three corners.
        piece->m_displayShapeKeys = &stream.m_convexPieceSingleTriangles[key - stream.m_numConvexPieceOffsets];
        piece->m_numDisplayShapeKeys = 1;
        const auto* triangle =
            static_cast<const TriangleShape*>(display.getChildShape(piece->m_displayShapeKeys[0], triangleBuffer));
        for (int i = 0; i < 3; ++i)
            vertices[i] = triangle->m_vertices[i];
        piece->m_numVertices = 3;
        return piece;
    }

    // A piece in the stream: its triangle count, its display keys, then a bit field
    // (31 bits per word) saying which triangle corners are vertices of the piece.
    const std::uint32_t* entry = &stream.m_convexPieceStream[stream.m_convexPieceOffsets[key]];
    const int numTriangles = int(entry[0]);
    const std::uint32_t* displayKeys = entry + 1;
    const std::uint32_t* cornerBits = displayKeys + numTriangles;
    piece->m_displayShapeKeys = displayKeys;
    piece->m_numDisplayShapeKeys = numTriangles;

    for (int t = 0; t < numTriangles; ++t) {
        const auto* triangle = static_cast<const TriangleShape*>(display.getChildShape(displayKeys[t], triangleBuffer));
        for (int corner = 0; corner < 3; ++corner) {
            const unsigned bit = unsigned(3 * t + corner);
            if ((cornerBits[bit / 31] & (1u << (bit % 31))) && std::size_t(piece->m_numVertices) < maxVertices)
                vertices[piece->m_numVertices++] = triangle->m_vertices[corner];
        }
    }
    return piece;
}

// @func 0x00A87230 shape key depth of a shape hierarchy
int shapeKeyDepth(const Shape& shape)
{
    const ShapeContainer* container = shape.getContainer();
    if (!container)
        return 0;
    int deepestChild = 0;
    ShapeBuffer buffer;
    for (ShapeKey key = container->getFirstKey(); key != kInvalidShapeKey; key = container->getNextKey(key))
        if (const Shape* child = container->getChildShape(key, buffer))
            deepestChild = std::max(deepestChild, shapeKeyDepth(*child));
    return deepestChild + 1;
}

} // namespace hk

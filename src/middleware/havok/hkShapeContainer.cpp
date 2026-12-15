// hkpShapeContainer queries; see hkShapeContainer.h.
#include "middleware/havok/hkShapeContainer.h"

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

} // namespace hk

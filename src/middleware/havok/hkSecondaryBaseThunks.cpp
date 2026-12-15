// Entry points of Havok virtuals reached through a secondary base subobject
// (hkpShapeContainer at +0x10/+0x14 in the mesh and collection shapes, the
// hkpWorldPostSimulationListener-style interface at +8 in utilities). Each one steps
// back from the base subobject to the full object and runs the primary implementation.
#include "middleware/havok/hkMoreVirtuals.h"
#include "middleware/havok/hkReferencedObject.h"

#include <cstddef>

namespace hk {

// Primary implementations (hkMemberDtors.cpp).
void destroyConvexPieceMeshShape(void* obj);
void destroyAndFreeConvexPieceMeshShape(void* obj);
void destroyFastMeshShape(void* obj);
void destroyAndFreeFastMeshShape(void* obj);
void destroyTriSampledHeightFieldCollection(void* obj);
void destroyAndFreeTriSampledHeightFieldCollection(void* obj);
void destroyRemoveTerminalsMoppModifier(void* obj);
void destroyAndFreeRemoveTerminalsMoppModifier(void* obj);
void destroyEndOfStepCallbackUtil(void* obj);
void destroyAndFreeEndOfStepCallbackUtil(void* obj);
void destroyCollisionCallbackUtil(void* obj);
void destroyListShape(void* obj);
void destroyAndFreeListShape(void* obj);
void destroyConvexListShape(void* obj);
void destroyAndFreeConvexListShape(void* obj);
void destroyAndFreeCollisionCallbackUtil(void* obj);
void destroyAndFreeStorageMeshShape(void* obj);
void destroyAndFreeSimpleMeshShape(void* obj);
void destroyExtendedMeshShape(void* obj);

namespace {
// Offsets of the secondary base inside the full object.
constexpr std::ptrdiff_t kShapeContainerOffset = 0x10;       // mesh / collection shapes
constexpr std::ptrdiff_t kConvexPieceContainerOffset = 0x14; // hkpConvexPieceShape, hkpConvexListShape
constexpr std::ptrdiff_t kInterfaceOffset = 0x8;             // listener / modifier interface
constexpr std::ptrdiff_t kExtensionListenerOffset = 0x14;    // constraint listener of a world extension

void* fullObject(void* base, std::ptrdiff_t offset)
{
    return static_cast<char*>(base) - offset;
}
} // namespace

// @func 0x008A31E8 hkpConvexPieceMeshShape::~hkpConvexPieceMeshShape (thunk via hkpShapeContainer)
void destroyConvexPieceMeshShapeViaContainer(void* container)
{
    destroyConvexPieceMeshShape(fullObject(container, kShapeContainerOffset));
}

// @func 0x008A3620 hkpConvexPieceMeshShape::~hkpConvexPieceMeshShape (deleting, thunk via hkpShapeContainer)
void destroyAndFreeConvexPieceMeshShapeViaContainer(void* container)
{
    destroyAndFreeConvexPieceMeshShape(fullObject(container, kShapeContainerOffset));
}

// @func 0x008A4448 hkpFastMeshShape::~hkpFastMeshShape (thunk via hkpShapeContainer)
// @func 0x008A53B8 hkpMeshShape::~hkpMeshShape (thunk via hkpShapeContainer)
void destroyMeshShapeViaContainer(void* container)
{
    destroyFastMeshShape(fullObject(container, kShapeContainerOffset));
}

// @func 0x008A4578 hkpFastMeshShape::~hkpFastMeshShape (deleting, thunk via hkpShapeContainer)
// @func 0x008A5248 hkpMeshShape::~hkpMeshShape (deleting, thunk via hkpShapeContainer)
void destroyAndFreeMeshShapeViaContainer(void* container)
{
    destroyAndFreeFastMeshShape(fullObject(container, kShapeContainerOffset));
}

// @func 0x008B3F84 hkpTriSampledHeightFieldCollection::~hkpTriSampledHeightFieldCollection (thunk via hkpShapeContainer)
void destroyTriSampledHeightFieldCollectionViaContainer(void* container)
{
    destroyTriSampledHeightFieldCollection(fullObject(container, kShapeContainerOffset));
}

// @func 0x008B405C hkpTriSampledHeightFieldCollection::~hkpTriSampledHeightFieldCollection (deleting, thunk via hkpShapeContainer)
void destroyAndFreeTriSampledHeightFieldCollectionViaContainer(void* container)
{
    destroyAndFreeTriSampledHeightFieldCollection(fullObject(container, kShapeContainerOffset));
}

// hkpShapeCollection and hkpConvexPieceShape own nothing: trivial teardown of the full object.
// @func 0x008EE658 hkpShapeCollection::~hkpShapeCollection (deleting, thunk via hkpShapeContainer)
void deleteShapeCollectionViaContainer(void* container)
{
    ReferencedObject::deleteWithTrivialDestructor(
        static_cast<ReferencedObject*>(fullObject(container, kShapeContainerOffset)));
}

// @func 0x008A4148 hkpConvexPieceShape::~hkpConvexPieceShape (deleting, thunk via hkpShapeContainer)
void deleteConvexPieceShapeViaContainer(void* container)
{
    ReferencedObject::deleteWithTrivialDestructor(
        static_cast<ReferencedObject*>(fullObject(container, kConvexPieceContainerOffset)));
}

// @func 0x008A41E8 hkpConvexPieceShape::~hkpConvexPieceShape (thunk via hkpShapeContainer)
void destroyConvexPieceShapeViaContainer(void* container)
{
    ReferencedObject::destroyWithTrivialDestructor(
        static_cast<ReferencedObject*>(fullObject(container, kConvexPieceContainerOffset)));
}

// @func 0x008A2EA0 hkpConvexPieceMeshShape::getNextKey (thunk via hkpShapeContainer)
std::uint32_t convexPieceMeshShapeGetNextKeyViaContainer(const void* container, std::uint32_t key)
{
    auto* self = reinterpret_cast<const more::hkpConvexPieceMeshShape*>(
        static_cast<const char*>(container) - kShapeContainerOffset);
    return self->getNextKey(key);
}

// @func 0x00898A5C hkpRemoveTerminalsMoppModifier::~hkpRemoveTerminalsMoppModifier (thunk via modifier interface)
void destroyRemoveTerminalsMoppModifierViaInterface(void* iface)
{
    destroyRemoveTerminalsMoppModifier(fullObject(iface, kInterfaceOffset));
}

// @func 0x00898950 hkpRemoveTerminalsMoppModifier::~hkpRemoveTerminalsMoppModifier (deleting, thunk via modifier interface)
void destroyAndFreeRemoveTerminalsMoppModifierViaInterface(void* iface)
{
    destroyAndFreeRemoveTerminalsMoppModifier(fullObject(iface, kInterfaceOffset));
}

// @func 0x0097C530 hkpEndOfStepCallbackUtil::~hkpEndOfStepCallbackUtil (thunk via listener interface)
void destroyEndOfStepCallbackUtilViaInterface(void* iface)
{
    destroyEndOfStepCallbackUtil(fullObject(iface, kInterfaceOffset));
}

// @func 0x0097B7F0 hkpCollisionCallbackUtil::~hkpCollisionCallbackUtil (thunk via constraint listener)
void destroyCollisionCallbackUtilViaListener(void* listener)
{
    destroyCollisionCallbackUtil(fullObject(listener, kExtensionListenerOffset));
}

// @func 0x0097B9C0 hkpCollisionCallbackUtil::~hkpCollisionCallbackUtil (deleting, thunk via constraint listener)
void destroyAndFreeCollisionCallbackUtilViaListener(void* listener)
{
    destroyAndFreeCollisionCallbackUtil(fullObject(listener, kExtensionListenerOffset));
}

// @func 0x008943B8 hkpListShape::~hkpListShape (thunk via hkpShapeContainer)
void destroyListShapeViaContainer(void* container)
{
    destroyListShape(fullObject(container, kShapeContainerOffset));
}

// @func 0x0089426C hkpListShape::~hkpListShape (deleting, thunk via hkpShapeContainer)
void destroyAndFreeListShapeViaContainer(void* container)
{
    destroyAndFreeListShape(fullObject(container, kShapeContainerOffset));
}

// @func 0x008A2D80 hkpConvexListShape::~hkpConvexListShape (thunk via hkpShapeContainer)
void destroyConvexListShapeViaContainer(void* container)
{
    destroyConvexListShape(fullObject(container, kConvexPieceContainerOffset));
}

// @func 0x008A2C28 hkpConvexListShape::~hkpConvexListShape (deleting, thunk via hkpShapeContainer)
void destroyAndFreeConvexListShapeViaContainer(void* container)
{
    destroyAndFreeConvexListShape(fullObject(container, kConvexPieceContainerOffset));
}

// @func 0x008A75A0 hkpStorageMeshShape::~hkpStorageMeshShape (deleting, thunk via hkpShapeContainer)
void destroyAndFreeStorageMeshShapeViaContainer(void* container)
{
    destroyAndFreeStorageMeshShape(fullObject(container, kShapeContainerOffset));
}

// @func 0x0089515C hkpSimpleMeshShape::~hkpSimpleMeshShape (deleting, thunk via hkpShapeContainer)
void destroyAndFreeSimpleMeshShapeViaContainer(void* container)
{
    destroyAndFreeSimpleMeshShape(fullObject(container, kShapeContainerOffset));
}

// @func 0x00891268 hkpExtendedMeshShape::~hkpExtendedMeshShape (thunk via hkpShapeContainer)
void destroyExtendedMeshShapeViaContainer(void* container)
{
    destroyExtendedMeshShape(fullObject(container, kShapeContainerOffset));
}

// @func 0x0097BC3C hkpEndOfStepCallbackUtil::~hkpEndOfStepCallbackUtil (deleting, thunk via listener interface)
void destroyAndFreeEndOfStepCallbackUtilViaInterface(void* iface)
{
    destroyAndFreeEndOfStepCallbackUtil(fullObject(iface, kInterfaceOffset));
}

} // namespace hk

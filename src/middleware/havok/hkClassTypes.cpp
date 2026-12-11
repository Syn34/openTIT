// hkClass records and getClassType() virtuals (see hkClassTypes.h).
#include "middleware/havok/hkClassTypes.h"

namespace hk::reflect {

namespace {
// Builds a record that carries only a name, a parent and a size. Parents are referred
// to by address, so the definition order below does not matter.
Class simpleClass(const char* name, const Class* parent, int objectSize)
{
    return Class(name, parent, objectSize, nullptr, 0, nullptr, 0, nullptr, 0, nullptr, nullptr, 0, 0);
}
} // namespace

const Class hkBaseObjectClass = simpleClass("hkBaseObject", nullptr, 4);
const Class hkReferencedObjectClass = simpleClass("hkReferencedObject", &hkBaseObjectClass, 8);
const Class hkpBreakableMaterialClass = simpleClass("hkpBreakableMaterial", &hkReferencedObjectClass, 20);
const Class hkpBreakableMultiMaterialClass = simpleClass("hkpBreakableMultiMaterial", &hkpBreakableMaterialClass, 36);
const Class hkpStaticCompoundShapeBreakableMaterialClass = simpleClass("hkpStaticCompoundShapeBreakableMaterial", &hkpBreakableMultiMaterialClass, 36);
const Class hkpExtendedMeshShapeBreakableMaterialClass = simpleClass("hkpExtendedMeshShapeBreakableMaterial", &hkpBreakableMultiMaterialClass, 36);
const Class hkpListShapeBreakableMaterialClass = simpleClass("hkpListShapeBreakableMaterial", &hkpBreakableMultiMaterialClass, 36);
const Class hkpSimpleBreakableMaterialClass = simpleClass("hkpSimpleBreakableMaterial", &hkpBreakableMaterialClass, 20);
const Class hkpSimpleConstraintContactMgrClass = simpleClass("hkpSimpleConstraintContactMgr", &hkReferencedObjectClass, 128);
const Class hkpSimulationIslandClass = simpleClass("hkpSimulationIsland", &hkReferencedObjectClass, 128);
const Class hkpDefaultToiResourceMgrClass = simpleClass("hkpDefaultToiResourceMgr", &hkReferencedObjectClass, 16);
const Class hkpCollisionFilterClass = simpleClass("hkpCollisionFilter", &hkReferencedObjectClass, 48);
const Class hkpConstrainedSystemFilterClass = simpleClass("hkpConstrainedSystemFilter", &hkpCollisionFilterClass, 56);
const Class hkpActionClass = simpleClass("hkpAction", &hkReferencedObjectClass, 24);
const Class hkpBinaryActionClass = simpleClass("hkpBinaryAction", &hkpActionClass, 0);
const Class hkMeshMaterialClass = simpleClass("hkMeshMaterial", &hkReferencedObjectClass, 8);
const Class hkMeshShapeClass = simpleClass("hkMeshShape", &hkReferencedObjectClass, 8);
const Class hkMeshVertexBufferClass = simpleClass("hkMeshVertexBuffer", &hkReferencedObjectClass, 8);
const Class hkMemoryMeshMaterialClass = simpleClass("hkMemoryMeshMaterial", &hkMeshMaterialClass, 96);
const Class hkMemoryMeshShapeClass = simpleClass("hkMemoryMeshShape", &hkMeshShapeClass, 48);
const Class hkMultipleVertexBufferClass = simpleClass("hkMultipleVertexBuffer", &hkMeshVertexBufferClass, 324);
const Class hkSkinnedRefMeshShapeClass = simpleClass("hkSkinnedRefMeshShape", &hkMeshShapeClass, 40);
const Class hkStorageSkinnedMeshShapeClass = simpleClass("hkStorageSkinnedMeshShape", &hkMeshShapeClass, 36);
const Class hkxBlobMeshShapeClass = simpleClass("hkxBlobMeshShape", &hkMeshShapeClass, 32);
const Class hkaAnimationContainerClass = simpleClass("hkaAnimationContainer", &hkReferencedObjectClass, 68);

// @func 0x009179D8 hkpBreakableMultiMaterial::getClassType
const Class* hkpBreakableMultiMaterial_getClassType() { return &hkpBreakableMultiMaterialClass; }

// @func 0x009186E8 hkpStaticCompoundShapeBreakableMaterial::getClassType
const Class* hkpStaticCompoundShapeBreakableMaterial_getClassType() { return &hkpStaticCompoundShapeBreakableMaterialClass; }

// @func 0x00918F68 hkpExtendedMeshShapeBreakableMaterial::getClassType
const Class* hkpExtendedMeshShapeBreakableMaterial_getClassType() { return &hkpExtendedMeshShapeBreakableMaterialClass; }

// @func 0x009198D8 hkpListShapeBreakableMaterial::getClassType
const Class* hkpListShapeBreakableMaterial_getClassType() { return &hkpListShapeBreakableMaterialClass; }

// @func 0x00919FFC hkpSimpleBreakableMaterial::getClassType
const Class* hkpSimpleBreakableMaterial_getClassType() { return &hkpSimpleBreakableMaterialClass; }

// @func 0x009797A8 hkpSimpleConstraintContactMgr::getClassType
const Class* hkpSimpleConstraintContactMgr_getClassType() { return &hkpSimpleConstraintContactMgrClass; }

// @func 0x009864DC hkpSimulationIsland::getClassType
const Class* hkpSimulationIsland_getClassType() { return &hkpSimulationIslandClass; }

// @func 0x009C5290 hkpDefaultToiResourceMgr::getClassType
const Class* hkpDefaultToiResourceMgr_getClassType() { return &hkpDefaultToiResourceMgrClass; }

// @func 0x009DACE0 hkpConstrainedSystemFilter::getClassType
const Class* hkpConstrainedSystemFilter_getClassType() { return &hkpConstrainedSystemFilterClass; }

// @func 0x009E3380 hkpBinaryAction::getClassType
const Class* hkpBinaryAction_getClassType() { return &hkpBinaryActionClass; }

// @func 0x00A08358 hkMemoryMeshMaterial::getClassType
const Class* hkMemoryMeshMaterial_getClassType() { return &hkMemoryMeshMaterialClass; }

// @func 0x00A08B50 hkMemoryMeshShape::getClassType
const Class* hkMemoryMeshShape_getClassType() { return &hkMemoryMeshShapeClass; }

// @func 0x00A0A1E4 hkMultipleVertexBuffer::getClassType
const Class* hkMultipleVertexBuffer_getClassType() { return &hkMultipleVertexBufferClass; }

// @func 0x00A0E494 hkSkinnedRefMeshShape::getClassType
const Class* hkSkinnedRefMeshShape_getClassType() { return &hkSkinnedRefMeshShapeClass; }

// @func 0x00A0D0F8 hkStorageSkinnedMeshShape::getClassType
const Class* hkStorageSkinnedMeshShape_getClassType() { return &hkStorageSkinnedMeshShapeClass; }

// @func 0x00855CAC hkxBlobMeshShape::getClassType
const Class* hkxBlobMeshShape_getClassType() { return &hkxBlobMeshShapeClass; }

// @func 0x00A39858 hkaAnimationContainer::getClassType
const Class* hkaAnimationContainer_getClassType() { return &hkaAnimationContainerClass; }

// Default for classes without a reflection record (shared by many vtables).
// @func 0x007D44E8 hkReferencedObject::getClassType
const Class* hkReferencedObject_getClassType() { return nullptr; }

} // namespace hk::reflect

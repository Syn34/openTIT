// Reflection records (hkClass) for the Havok classes whose getClassType() the port
// implements, and those getClassType() virtuals. The original builds these records
// in static initialisers from the generated reflection tables; the port only needs the
// name / parent chain, so members, enums and defaults are left empty.
// NOTE: object sizes are the console (32-bit pointer) sizes passed to the original
// constructors; they are informational only.
#pragma once
#include "middleware/havok/hkString.h"

namespace hk::reflect {

extern const Class hkBaseObjectClass;
extern const Class hkReferencedObjectClass;
extern const Class hkpBreakableMaterialClass;
extern const Class hkpBreakableMultiMaterialClass;
extern const Class hkpStaticCompoundShapeBreakableMaterialClass;
extern const Class hkpExtendedMeshShapeBreakableMaterialClass;
extern const Class hkpListShapeBreakableMaterialClass;
extern const Class hkpSimpleBreakableMaterialClass;
extern const Class hkpSimpleConstraintContactMgrClass;
extern const Class hkpSimulationIslandClass;
extern const Class hkpDefaultToiResourceMgrClass;
extern const Class hkpCollisionFilterClass;
extern const Class hkpConstrainedSystemFilterClass;
extern const Class hkpActionClass;
extern const Class hkpBinaryActionClass;
extern const Class hkMeshMaterialClass;
extern const Class hkMeshShapeClass;
extern const Class hkMeshVertexBufferClass;
extern const Class hkMemoryMeshMaterialClass;
extern const Class hkMemoryMeshShapeClass;
extern const Class hkMultipleVertexBufferClass;
extern const Class hkSkinnedRefMeshShapeClass;
extern const Class hkStorageSkinnedMeshShapeClass;
extern const Class hkxBlobMeshShapeClass;
extern const Class hkaAnimationContainerClass;

// getClassType() of each class: the record describing the object's dynamic type.
const Class* hkpBreakableMultiMaterial_getClassType();
const Class* hkpStaticCompoundShapeBreakableMaterial_getClassType();
const Class* hkpExtendedMeshShapeBreakableMaterial_getClassType();
const Class* hkpListShapeBreakableMaterial_getClassType();
const Class* hkpSimpleBreakableMaterial_getClassType();
const Class* hkpSimpleConstraintContactMgr_getClassType();
const Class* hkpSimulationIsland_getClassType();
const Class* hkpDefaultToiResourceMgr_getClassType();
const Class* hkpConstrainedSystemFilter_getClassType();
const Class* hkpBinaryAction_getClassType();
const Class* hkMemoryMeshMaterial_getClassType();
const Class* hkMemoryMeshShape_getClassType();
const Class* hkMultipleVertexBuffer_getClassType();
const Class* hkSkinnedRefMeshShape_getClassType();
const Class* hkStorageSkinnedMeshShape_getClassType();
const Class* hkxBlobMeshShape_getClassType();
const Class* hkaAnimationContainer_getClassType();
const Class* hkOstream_getClassType();
// Default for classes that do not override getClassType(): no record.
const Class* hkReferencedObject_getClassType();

} // namespace hk::reflect


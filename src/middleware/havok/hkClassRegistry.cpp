// hkClass records of the Havok source files whose static initialiser does nothing but
// build reflection records (see hkClassRegistry.h). Each group below is one original
// source file; its "_GLOBAL__I_" start-up entry ran that file's initialiser, which the
// C++ static initialisation of the definitions here replaces.
// NOTE: object sizes are the console (32-bit pointer) sizes; informational only.
#include "middleware/havok/hkClassRegistry.h"

namespace hk::reflect {

namespace {
Class simpleClass(const char* name, const Class* parent, int objectSize)
{
    return Class(name, parent, objectSize, nullptr, 0, nullptr, 0, nullptr, 0, nullptr, nullptr, 0, 0);
}
} // namespace

extern const Class hkArrayStreamWriterClass;
// @func 0x007E0970 _GLOBAL__I_hkArrayStreamWriter (static init: hkArrayStreamWriterClass)
const Class hkArrayStreamWriterClass = simpleClass("hkArrayStreamWriter", nullptr, 20);

// Parents built by source files whose initialisers also construct other static state.
// @func 0x009077F8 _GLOBAL__I_hkWorldMemoryAvailableWatchDog (static init: hkWorldMemoryAvailableWatchDogClass)
const Class hkWorldMemoryAvailableWatchDogClass = simpleClass("hkWorldMemoryAvailableWatchDog", &hkReferencedObjectClass, 8);
const Class hkcdShapeClass = simpleClass("hkcdShape", &hkReferencedObjectClass, 12);
// @func 0x0087B0E0 _GLOBAL__I_hkpCdBody (static init: hkpCdBodyClass, hkpCdBodyTypeInfo (hkStaticInit.cpp))
const Class hkpCdBodyClass = simpleClass("hkpCdBody", nullptr, 16);
const Class hkpConstraintAtomClass = simpleClass("hkpConstraintAtom", nullptr, 2);
const Class hkpModifierConstraintAtomClass = simpleClass("hkpModifierConstraintAtom", &hkpConstraintAtomClass, 32);
// @func 0x00904958 _GLOBAL__I_hkpParametricCurve (static init: hkpParametricCurveClass)
const Class hkpParametricCurveClass = simpleClass("hkpParametricCurve", &hkReferencedObjectClass, 8);
const Class hkpShapeClass = simpleClass("hkpShape", &hkpShapeBaseClass, 16);
const Class hkpShapeBaseClass = simpleClass("hkpShapeBase", &hkcdShapeClass, 12);
const Class hkpSphereRepShapeClass = simpleClass("hkpSphereRepShape", &hkpShapeClass, 16);
// @func 0x009F768C _GLOBAL__I_hkpVehicleAerodynamics (static init: hkpVehicleAerodynamicsClass)
const Class hkpVehicleAerodynamicsClass = simpleClass("hkpVehicleAerodynamics", &hkReferencedObjectClass, 8);
// @func 0x009F7724 _GLOBAL__I_hkpVehicleBrake (static init: hkpVehicleBrakeClass)
const Class hkpVehicleBrakeClass = simpleClass("hkpVehicleBrake", &hkReferencedObjectClass, 8);
// @func 0x009F884C _GLOBAL__I_hkpVehicleDriverInput (static init: hkpVehicleDriverInputStatusClass, hkpVehicleDriverInputClass)
const Class hkpVehicleDriverInputClass = simpleClass("hkpVehicleDriverInput", nullptr, 8);
const Class hkpVehicleDriverInputStatusClass = simpleClass("hkpVehicleDriverInputStatus", nullptr, 8);
const Class hkpVehicleSuspensionClass = simpleClass("hkpVehicleSuspension", &hkReferencedObjectClass, 20);
// @func 0x009F9874 _GLOBAL__I_hkpVehicleTransmission (static init: hkpVehicleTransmissionClass)
const Class hkpVehicleTransmissionClass = simpleClass("hkpVehicleTransmission", &hkReferencedObjectClass, 8);
// @func 0x009F990C _GLOBAL__I_hkpVehicleVelocityDamper (static init: hkpVehicleVelocityDamperClass)
const Class hkpVehicleVelocityDamperClass = simpleClass("hkpVehicleVelocityDamper", &hkReferencedObjectClass, 8);

// @func 0x007C9460 _GLOBAL__I_hkBaseObject (static init: hkBaseObjectClass)
const Class hkBaseObjectClass = simpleClass("hkBaseObject", nullptr, 4);

// @func 0x007C9594 _GLOBAL__I_hkReferencedObject (static init: hkReferencedObjectClass)
const Class hkReferencedObjectClass = simpleClass("hkReferencedObject", &hkBaseObjectClass, 8);

// @func 0x007C9670 _GLOBAL__I_hkAabbHalf (static init: hkAabbHalfClass)
const Class hkAabbHalfClass = simpleClass("hkAabbHalf", nullptr, 16);

// @func 0x007C97F0 _GLOBAL__I_hkAabb (static init: hkAabbClass, hkAabbUint32Class)
const Class hkAabbClass = simpleClass("hkAabb", nullptr, 32);
const Class hkAabbUint32Class = simpleClass("hkAabbUint32", nullptr, 32);

// @func 0x007C9E70 _GLOBAL__I_hkRangeRealAttribute (static init: hkRangeRealAttributeClass, hkRangeInt32AttributeClass, hkUiAttributeClass, hkGizmoAttributeClass, hkModelerNodeTypeAttributeClass, hkLinkAttributeClass, hkSemanticsAttributeClass, hkDescriptionAttributeClass, hkArrayTypeAttributeClass, hkDataObjectTypeAttributeClass, hkDocumentationAttributeClass, hkPostFinishAttributeClass)
const Class hkRangeRealAttributeClass = simpleClass("hkRangeRealAttribute", nullptr, 16);
const Class hkRangeInt32AttributeClass = simpleClass("hkRangeInt32Attribute", nullptr, 16);
const Class hkUiAttributeClass = simpleClass("hkUiAttribute", nullptr, 20);
const Class hkGizmoAttributeClass = simpleClass("hkGizmoAttribute", nullptr, 12);
const Class hkModelerNodeTypeAttributeClass = simpleClass("hkModelerNodeTypeAttribute", nullptr, 1);
const Class hkLinkAttributeClass = simpleClass("hkLinkAttribute", nullptr, 1);
const Class hkSemanticsAttributeClass = simpleClass("hkSemanticsAttribute", nullptr, 1);
const Class hkDescriptionAttributeClass = simpleClass("hkDescriptionAttribute", nullptr, 4);
const Class hkArrayTypeAttributeClass = simpleClass("hkArrayTypeAttribute", nullptr, 1);
const Class hkDataObjectTypeAttributeClass = simpleClass("hkDataObjectTypeAttribute", nullptr, 4);
const Class hkDocumentationAttributeClass = simpleClass("hkDocumentationAttribute", nullptr, 4);
const Class hkPostFinishAttributeClass = simpleClass("hkPostFinishAttribute", nullptr, 4);

// @func 0x007C9F4C _GLOBAL__I_hkFloat16 (static init: hkFloat16Class)
const Class hkFloat16Class = simpleClass("hkFloat16", nullptr, 2);

// @func 0x007CA0B0 _GLOBAL__I_hkBitField (static init: hkBitFieldClass)
const Class hkBitFieldClass = simpleClass("hkBitField", nullptr, 16);

// @func 0x007CA25C _GLOBAL__I_hkClassEnumItem (static init: hkClassEnumItemClass, hkClassEnumClass)
const Class hkClassEnumItemClass = simpleClass("hkClassEnumItem", nullptr, 8);
const Class hkClassEnumClass = simpleClass("hkClassEnum", nullptr, 20);

// @func 0x007CA388 _GLOBAL__I_hkClassMember (static init: hkClassMemberClass)
const Class hkClassMemberClass = simpleClass("hkClassMember", nullptr, 24);

// @func 0x007CA49C _GLOBAL__I_hkClass (static init: hkClassClass)
const Class hkClassClass = simpleClass("hkClass", nullptr, 48);

// @func 0x007CA57C _GLOBAL__I_hkColor (static init: hkColorClass)
const Class hkColorClass = simpleClass("hkColor", nullptr, 1);

// @func 0x007CA668 _GLOBAL__I_hkContactPointMaterial (static init: hkContactPointMaterialClass)
const Class hkContactPointMaterialClass = simpleClass("hkContactPointMaterial", nullptr, 8);

// @func 0x007CA744 _GLOBAL__I_hkContactPoint (static init: hkContactPointClass)
const Class hkContactPointClass = simpleClass("hkContactPoint", nullptr, 32);

// @func 0x007CA8C8 _GLOBAL__I_hkCustomAttributesAttribute (static init: hkCustomAttributesAttributeClass, hkCustomAttributesClass)
const Class hkCustomAttributesAttributeClass = simpleClass("hkCustomAttributesAttribute", nullptr, 12);
const Class hkCustomAttributesClass = simpleClass("hkCustomAttributes", nullptr, 8);

// @func 0x007CA9A4 _GLOBAL__I_hkFloat16Transform (static init: hkFloat16TransformClass)
const Class hkFloat16TransformClass = simpleClass("hkFloat16Transform", nullptr, 24);

// @func 0x007CAA80 _GLOBAL__I_hkFourTransposedPoints (static init: hkFourTransposedPointsClass)
const Class hkFourTransposedPointsClass = simpleClass("hkFourTransposedPoints", nullptr, 48);

// @func 0x007CAD0C _GLOBAL__I_hkGeometryTriangle (static init: hkGeometryTriangleClass, hkGeometryClass)
const Class hkGeometryTriangleClass = simpleClass("hkGeometryTriangle", nullptr, 16);
const Class hkGeometryClass = simpleClass("hkGeometry", nullptr, 24);

// @func 0x007CB60C _GLOBAL__I_hkMonitorStreamStringMapStringMap (static init: hkMonitorStreamStringMapStringMapClass, hkMonitorStreamStringMapClass, hkMonitorStreamFrameInfoClass, hkMonitorStreamColorTableColorPairClass, hkMonitorStreamColorTableClass)
const Class hkMonitorStreamStringMapStringMapClass = simpleClass("hkMonitorStreamStringMapStringMap", nullptr, 16);
const Class hkMonitorStreamStringMapClass = simpleClass("hkMonitorStreamStringMap", nullptr, 12);
const Class hkMonitorStreamFrameInfoClass = simpleClass("hkMonitorStreamFrameInfo", nullptr, 36);
const Class hkMonitorStreamColorTableColorPairClass = simpleClass("hkMonitorStreamColorTableColorPair", nullptr, 8);
const Class hkMonitorStreamColorTableClass = simpleClass("hkMonitorStreamColorTable", &hkReferencedObjectClass, 24);

// @func 0x007CB98C _GLOBAL__I_hkMotionState (static init: hkMotionStateClass)
const Class hkMotionStateClass = simpleClass("hkMotionState", nullptr, 176);

// @func 0x007CBA68 _GLOBAL__I_hkMultiThreadCheck (static init: hkMultiThreadCheckClass)
const Class hkMultiThreadCheckClass = simpleClass("hkMultiThreadCheck", nullptr, 12);

// @func 0x007CBB44 _GLOBAL__I_hkPackedVector3 (static init: hkPackedVector3Class)
const Class hkPackedVector3Class = simpleClass("hkPackedVector3", nullptr, 8);

// @func 0x007CBC28 _GLOBAL__I_hkQTransform (static init: hkQTransformClass)
const Class hkQTransformClass = simpleClass("hkQTransform", nullptr, 32);

// @func 0x007CC090 _GLOBAL__I_hkSetUint32 (static init: hkSetUint32Class, hkSetunsignedinthkContainerHeapAllocatorhkMapOperationsunsignedintClass)
const Class hkSetUint32Class = simpleClass("hkSetUint32", &hkSetunsignedinthkContainerHeapAllocatorhkMapOperationsunsignedintClass, 16);
const Class hkSetunsignedinthkContainerHeapAllocatorhkMapOperationsunsignedintClass = simpleClass("hkSetunsignedinthkContainerHeapAllocatorhkMapOperationsunsignedint", nullptr, 16);

// @func 0x007CC1F4 _GLOBAL__I_hkSphere (static init: hkSphereClass)
const Class hkSphereClass = simpleClass("hkSphere", nullptr, 16);

// @func 0x007CC2D0 _GLOBAL__I_hkSweptTransform (static init: hkSweptTransformClass)
const Class hkSweptTransformClass = simpleClass("hkSweptTransform", nullptr, 80);

// @func 0x007CC3AC _GLOBAL__I_hkTraceStreamTitle (static init: hkTraceStreamTitleClass)
const Class hkTraceStreamTitleClass = simpleClass("hkTraceStreamTitle", nullptr, 32);

// @func 0x007DF2D8 _GLOBAL__I_hkOstream (static init: hkOstreamClass)
const Class hkOstreamClass = simpleClass("hkOstream", nullptr, 12);

// @func 0x007E0AD8 _GLOBAL__I_hkBufferedStreamWriter (static init: hkBufferedStreamWriterClass)
const Class hkBufferedStreamWriterClass = simpleClass("hkBufferedStreamWriter", nullptr, 28);

// @func 0x007FE73C _GLOBAL__I_hkPackfileHeader (static init: hkPackfileHeaderClass)
const Class hkPackfileHeaderClass = simpleClass("hkPackfileHeader", nullptr, 64);

// @func 0x007FE818 _GLOBAL__I_hkPackfileSectionHeader (static init: hkPackfileSectionHeaderClass)
const Class hkPackfileSectionHeaderClass = simpleClass("hkPackfileSectionHeader", nullptr, 48);

// @func 0x007FEEDC _GLOBAL__I_hkRootLevelContainerNamedVariant (static init: hkRootLevelContainerNamedVariantClass, hkRootLevelContainerClass)
const Class hkRootLevelContainerNamedVariantClass = simpleClass("hkRootLevelContainerNamedVariant", nullptr, 12);
const Class hkRootLevelContainerClass = simpleClass("hkRootLevelContainer", nullptr, 12);

// @func 0x00854D8C _GLOBAL__I_hkxAnimatedFloat (static init: hkxAnimatedFloatClass)
const Class hkxAnimatedFloatClass = simpleClass("hkxAnimatedFloat", &hkReferencedObjectClass, 24);

// @func 0x00855074 _GLOBAL__I_hkxAnimatedMatrix (static init: hkxAnimatedMatrixClass)
const Class hkxAnimatedMatrixClass = simpleClass("hkxAnimatedMatrix", &hkReferencedObjectClass, 24);

// @func 0x00855330 _GLOBAL__I_hkxAnimatedQuaternion (static init: hkxAnimatedQuaternionClass)
const Class hkxAnimatedQuaternionClass = simpleClass("hkxAnimatedQuaternion", &hkReferencedObjectClass, 20);

// @func 0x00855618 _GLOBAL__I_hkxAnimatedVector (static init: hkxAnimatedVectorClass)
const Class hkxAnimatedVectorClass = simpleClass("hkxAnimatedVector", &hkReferencedObjectClass, 24);

// @func 0x00855BF0 _GLOBAL__I_hkxAttribute (static init: hkxAttributeClass)
const Class hkxAttributeClass = simpleClass("hkxAttribute", nullptr, 8);

// @func 0x00856378 _GLOBAL__I_hkxBlob (static init: hkxBlobClass)
const Class hkxBlobClass = simpleClass("hkxBlob", &hkReferencedObjectClass, 20);

// @func 0x008564C4 _GLOBAL__I_hkxCamera (static init: hkxCameraClass)
const Class hkxCameraClass = simpleClass("hkxCamera", &hkReferencedObjectClass, 80);

// @func 0x00856660 _GLOBAL__I_hkxEdgeSelectionChannel (static init: hkxEdgeSelectionChannelClass)
const Class hkxEdgeSelectionChannelClass = simpleClass("hkxEdgeSelectionChannel", &hkReferencedObjectClass, 20);

// @func 0x00856CF4 _GLOBAL__I_hkxIndexBuffer (static init: hkxIndexBufferClass)
const Class hkxIndexBufferClass = simpleClass("hkxIndexBuffer", &hkReferencedObjectClass, 44);

// @func 0x00856FAC _GLOBAL__I_hkxLight (static init: hkxLightClass)
const Class hkxLightClass = simpleClass("hkxLight", &hkReferencedObjectClass, 64);

// @func 0x00858140 _GLOBAL__I_hkxMeshSection (static init: hkxMeshSectionClass)
const Class hkxMeshSectionClass = simpleClass("hkxMeshSection", &hkReferencedObjectClass, 40);

// @func 0x00858F88 _GLOBAL__I_hkxSkinBinding (static init: hkxSkinBindingClass)
const Class hkxSkinBindingClass = simpleClass("hkxSkinBinding", &hkReferencedObjectClass, 112);

// @func 0x008594C4 _GLOBAL__I_hkxSparselyAnimatedBool (static init: hkxSparselyAnimatedBoolClass)
const Class hkxSparselyAnimatedBoolClass = simpleClass("hkxSparselyAnimatedBool", &hkReferencedObjectClass, 32);

// @func 0x0085991C _GLOBAL__I_hkxEnumItem (static init: hkxEnumItemClass, hkxEnumClass, hkxSparselyAnimatedEnumClass)
const Class hkxEnumItemClass = simpleClass("hkxEnumItem", nullptr, 8);
const Class hkxEnumClass = simpleClass("hkxEnum", &hkReferencedObjectClass, 20);
const Class hkxSparselyAnimatedEnumClass = simpleClass("hkxSparselyAnimatedEnum", &hkxSparselyAnimatedIntClass, 36);

// @func 0x0085A188 _GLOBAL__I_hkxSparselyAnimatedInt (static init: hkxSparselyAnimatedIntClass)
const Class hkxSparselyAnimatedIntClass = simpleClass("hkxSparselyAnimatedInt", &hkReferencedObjectClass, 32);

// @func 0x0085AD4C _GLOBAL__I_hkxTriangleSelectionChannel (static init: hkxTriangleSelectionChannelClass)
const Class hkxTriangleSelectionChannelClass = simpleClass("hkxTriangleSelectionChannel", &hkReferencedObjectClass, 20);

// @func 0x0085B514 _GLOBAL__I_hkxVertexDescriptionElementDecl (static init: hkxVertexDescriptionElementDeclClass, hkxVertexDescriptionClass)
const Class hkxVertexDescriptionElementDeclClass = simpleClass("hkxVertexDescriptionElementDecl", nullptr, 16);
const Class hkxVertexDescriptionClass = simpleClass("hkxVertexDescription", nullptr, 12);

// @func 0x0085B674 _GLOBAL__I_hkxVertexFloatDataChannel (static init: hkxVertexFloatDataChannelClass)
const Class hkxVertexFloatDataChannelClass = simpleClass("hkxVertexFloatDataChannel", &hkReferencedObjectClass, 24);

// @func 0x0085B930 _GLOBAL__I_hkxVertexIntDataChannel (static init: hkxVertexIntDataChannelClass)
const Class hkxVertexIntDataChannelClass = simpleClass("hkxVertexIntDataChannel", &hkReferencedObjectClass, 20);

// @func 0x0085BBEC _GLOBAL__I_hkxVertexSelectionChannel (static init: hkxVertexSelectionChannelClass)
const Class hkxVertexSelectionChannelClass = simpleClass("hkxVertexSelectionChannel", &hkReferencedObjectClass, 20);

// @func 0x0085BEA8 _GLOBAL__I_hkxVertexVectorDataChannel (static init: hkxVertexVectorDataChannelClass)
const Class hkxVertexVectorDataChannelClass = simpleClass("hkxVertexVectorDataChannel", &hkReferencedObjectClass, 20);

// @func 0x0087AA3C _GLOBAL__I_hkpAgent1nSector (static init: hkpAgent1nSectorClass)
const Class hkpAgent1nSectorClass = simpleClass("hkpAgent1nSector", nullptr, 512);

// @func 0x0087AC70 _GLOBAL__I_hkpBroadPhaseHandle (static init: hkpBroadPhaseHandleClass)
const Class hkpBroadPhaseHandleClass = simpleClass("hkpBroadPhaseHandle", nullptr, 4);

// @func 0x0087AEA4 _GLOBAL__I_hkpBvTreeShape (static init: hkpBvTreeShapeClass)
const Class hkpBvTreeShapeClass = simpleClass("hkpBvTreeShape", &hkpShapeClass, 20);

// @func 0x0087B178 _GLOBAL__I_hkpCollidableCollidableFilter (static init: hkpCollidableCollidableFilterClass)
const Class hkpCollidableCollidableFilterClass = simpleClass("hkpCollidableCollidableFilter", nullptr, 4);

// @func 0x0087B340 _GLOBAL__I_hkpCollidableBoundingVolumeData (static init: hkpCollidableBoundingVolumeDataClass, hkpCollidableClass)
const Class hkpCollidableBoundingVolumeDataClass = simpleClass("hkpCollidableBoundingVolumeData", nullptr, 44);
const Class hkpCollidableClass = simpleClass("hkpCollidable", &hkpCdBodyClass, 80);

// @func 0x0087B67C _GLOBAL__I_hkpCollisionFilter (static init: hkpCollisionFilterClass)
const Class hkpCollisionFilterClass = simpleClass("hkpCollisionFilter", &hkReferencedObjectClass, 48);

// @func 0x0087BC78 _GLOBAL__I_hkpConvexListFilter (static init: hkpConvexListFilterClass)
const Class hkpConvexListFilterClass = simpleClass("hkpConvexListFilter", &hkReferencedObjectClass, 8);

// @func 0x0087C02C _GLOBAL__I_hkpConvexShape (static init: hkpConvexShapeClass, hkpConvexTransformShapeBaseClass)
const Class hkpConvexShapeClass = simpleClass("hkpConvexShape", &hkpSphereRepShapeClass, 20);
const Class hkpConvexTransformShapeBaseClass = simpleClass("hkpConvexTransformShapeBase", &hkpConvexShapeClass, 32);

// @func 0x0087C400 _GLOBAL__I_hkpConvexVerticesConnectivity (static init: hkpConvexVerticesConnectivityClass)
const Class hkpConvexVerticesConnectivityClass = simpleClass("hkpConvexVerticesConnectivity", &hkReferencedObjectClass, 32);

// @func 0x0087C804 _GLOBAL__I_hkpDefaultConvexListFilter (static init: hkpDefaultConvexListFilterClass)
const Class hkpDefaultConvexListFilterClass = simpleClass("hkpDefaultConvexListFilter", &hkpConvexListFilterClass, 8);

// @func 0x0087D284 _GLOBAL__I_hkpGroupFilter (static init: hkpGroupFilterClass)
const Class hkpGroupFilterClass = simpleClass("hkpGroupFilter", &hkpCollisionFilterClass, 256);

// @func 0x0087D4B8 _GLOBAL__I_hkpHeightFieldShape (static init: hkpHeightFieldShapeClass)
const Class hkpHeightFieldShapeClass = simpleClass("hkpHeightFieldShape", &hkpShapeClass, 16);

// @func 0x0087DECC _GLOBAL__I_hkpLinkedCollidable (static init: hkpLinkedCollidableClass)
const Class hkpLinkedCollidableClass = simpleClass("hkpLinkedCollidable", &hkpCollidableClass, 92);

// @func 0x0087E1AC _GLOBAL__I_hkpMeshMaterial (static init: hkpMeshMaterialClass)
const Class hkpMeshMaterialClass = simpleClass("hkpMeshMaterial", nullptr, 4);

// @func 0x0087EE84 _GLOBAL__I_hkpNamedMeshMaterial (static init: hkpNamedMeshMaterialClass)
const Class hkpNamedMeshMaterialClass = simpleClass("hkpNamedMeshMaterial", &hkpMeshMaterialClass, 8);

// @func 0x0087F2D4 _GLOBAL__I_hkpRayShapeCollectionFilter (static init: hkpRayShapeCollectionFilterClass)
const Class hkpRayShapeCollectionFilterClass = simpleClass("hkpRayShapeCollectionFilter", nullptr, 4);

// @func 0x0087F418 _GLOBAL__I_hkpRemoveTerminalsMoppModifier (static init: hkpRemoveTerminalsMoppModifierClass)
const Class hkpRemoveTerminalsMoppModifierClass = simpleClass("hkpRemoveTerminalsMoppModifier", &hkReferencedObjectClass, 28);

// @func 0x0087F70C _GLOBAL__I_hkpShapeCollection (static init: hkpShapeCollectionClass)
const Class hkpShapeCollectionClass = simpleClass("hkpShapeCollection", &hkpShapeClass, 24);

// @func 0x0087F89C _GLOBAL__I_hkpShapeContainer (static init: hkpShapeContainerClass, hkpSingleShapeContainerClass)
const Class hkpShapeContainerClass = simpleClass("hkpShapeContainer", nullptr, 4);
const Class hkpSingleShapeContainerClass = simpleClass("hkpSingleShapeContainer", &hkpShapeContainerClass, 8);

// @func 0x0087F9D0 _GLOBAL__I_hkpShapeInfo (static init: hkpShapeInfoClass)
const Class hkpShapeInfoClass = simpleClass("hkpShapeInfo", &hkReferencedObjectClass, 112);

// @func 0x008806F8 _GLOBAL__I_hkpTypedBroadPhaseHandle (static init: hkpTypedBroadPhaseHandleClass)
const Class hkpTypedBroadPhaseHandleClass = simpleClass("hkpTypedBroadPhaseHandle", &hkpBroadPhaseHandleClass, 12);

// @func 0x008807D8 _GLOBAL__I_hkpWeldingUtility (static init: hkpWeldingUtilityClass)
const Class hkpWeldingUtilityClass = simpleClass("hkpWeldingUtility", nullptr, 1);

// @func 0x008F9908 _GLOBAL__I_hkcdDynamicTreeCodec32 (static init: hkcdDynamicTreeCodec32Class, hkcdDynamicTreeCodec18Class, hkcdDynamicTreeCodecRawUlongClass, hkcdDynamicTreeCodecRawUintClass, hkcdDynamicTreeCodecRawunsignedlongClass, hkcdDynamicTreeCodecRawunsignedintClass)
const Class hkcdDynamicTreeCodec32Class = simpleClass("hkcdDynamicTreeCodec32", nullptr, 32);
const Class hkcdDynamicTreeCodec18Class = simpleClass("hkcdDynamicTreeCodec18", nullptr, 18);
const Class hkcdDynamicTreeCodecRawUlongClass = simpleClass("hkcdDynamicTreeCodecRawUlong", &hkcdDynamicTreeCodecRawunsignedlongClass, 48);
const Class hkcdDynamicTreeCodecRawUintClass = simpleClass("hkcdDynamicTreeCodecRawUint", &hkcdDynamicTreeCodecRawunsignedintClass, 48);
const Class hkcdDynamicTreeCodecRawunsignedlongClass = simpleClass("hkcdDynamicTreeCodecRawunsignedlong", nullptr, 48);
const Class hkcdDynamicTreeCodecRawunsignedintClass = simpleClass("hkcdDynamicTreeCodecRawunsignedint", nullptr, 48);

// @func 0x008F9B04 _GLOBAL__I_hkcdDynamicTreeCentroidMetric (static init: hkcdDynamicTreeCentroidMetricClass, hkcdDynamicTreeBalanceMetricClass, hkcdDynamicTreeAnisotropicMetricClass)
const Class hkcdDynamicTreeCentroidMetricClass = simpleClass("hkcdDynamicTreeCentroidMetric", nullptr, 1);
const Class hkcdDynamicTreeBalanceMetricClass = simpleClass("hkcdDynamicTreeBalanceMetric", nullptr, 1);
const Class hkcdDynamicTreeAnisotropicMetricClass = simpleClass("hkcdDynamicTreeAnisotropicMetric", nullptr, 1);

// @func 0x008FA01C _GLOBAL__I_hkcdDynamicTreeDefaultTreePtrStorage (static init: hkcdDynamicTreeDefaultTreePtrStorageClass, hkcdDynamicTreeDefaultTree48StorageClass, hkcdDynamicTreeDefaultTree32StorageClass, hkcdDynamicTreeTreehkcdDynamicTreeDynamicStoragePtrClass, hkcdDynamicTreeTreehkcdDynamicTreeDynamicStorage32Class, hkcdDynamicTreeTreehkcdDynamicTreeDynamicStorage16Class)
const Class hkcdDynamicTreeDefaultTreePtrStorageClass = simpleClass("hkcdDynamicTreeDefaultTreePtrStorage", &hkcdDynamicTreeTreehkcdDynamicTreeDynamicStoragePtrClass, 28);
const Class hkcdDynamicTreeDefaultTree48StorageClass = simpleClass("hkcdDynamicTreeDefaultTree48Storage", &hkcdDynamicTreeTreehkcdDynamicTreeDynamicStorage32Class, 28);
const Class hkcdDynamicTreeDefaultTree32StorageClass = simpleClass("hkcdDynamicTreeDefaultTree32Storage", &hkcdDynamicTreeTreehkcdDynamicTreeDynamicStorage16Class, 28);
const Class hkcdDynamicTreeTreehkcdDynamicTreeDynamicStoragePtrClass = simpleClass("hkcdDynamicTreeTreehkcdDynamicTreeDynamicStoragePtr", &hkcdDynamicTreeDynamicStoragePtrClass, 28);
const Class hkcdDynamicTreeTreehkcdDynamicTreeDynamicStorage32Class = simpleClass("hkcdDynamicTreeTreehkcdDynamicTreeDynamicStorage32", &hkcdDynamicTreeDynamicStorage32Class, 28);
const Class hkcdDynamicTreeTreehkcdDynamicTreeDynamicStorage16Class = simpleClass("hkcdDynamicTreeTreehkcdDynamicTreeDynamicStorage16", &hkcdDynamicTreeDynamicStorage16Class, 28);

// @func 0x008FA85C _GLOBAL__I_hkcdDynamicTreeDynamicStoragePtr (static init: hkcdDynamicTreeDynamicStoragePtrClass, hkcdDynamicTreeDynamicStorage32Class, hkcdDynamicTreeDynamicStorage16Class, hkcdDynamicTreeDynamicStorage0hkcdDynamicTreeAnisotropicMetrichkcdDynamicTreeCodecRawUlongClass, hkcdDynamicTreeDefaultDynamicStoragehkcdDynamicTreeCodecRawUlongClass, hkcdDynamicTreeDynamicStorage0hkcdDynamicTreeAnisotropicMetrichkcdDynamicTreeCodecRawUintClass, hkcdDynamicTreeDefaultDynamicStoragehkcdDynamicTreeCodecRawUintClass, hkcdDynamicTreeDynamicStorage0hkcdDynamicTreeAnisotropicMetrichkcdDynamicTreeCodec32Class, hkcdDynamicTreeDefaultDynamicStoragehkcdDynamicTreeCodec32Class)
const Class hkcdDynamicTreeDynamicStoragePtrClass = simpleClass("hkcdDynamicTreeDynamicStoragePtr", &hkcdDynamicTreeDefaultDynamicStoragehkcdDynamicTreeCodecRawUlongClass, 16);
const Class hkcdDynamicTreeDynamicStorage32Class = simpleClass("hkcdDynamicTreeDynamicStorage32", &hkcdDynamicTreeDefaultDynamicStoragehkcdDynamicTreeCodecRawUintClass, 16);
const Class hkcdDynamicTreeDynamicStorage16Class = simpleClass("hkcdDynamicTreeDynamicStorage16", &hkcdDynamicTreeDefaultDynamicStoragehkcdDynamicTreeCodec32Class, 16);
const Class hkcdDynamicTreeDynamicStorage0hkcdDynamicTreeAnisotropicMetrichkcdDynamicTreeCodecRawUlongClass = simpleClass("hkcdDynamicTreeDynamicStorage0hkcdDynamicTreeAnisotropicMetrichkcdDynamicTreeCodecRawUlong", &hkcdDynamicTreeAnisotropicMetricClass, 16);
const Class hkcdDynamicTreeDefaultDynamicStoragehkcdDynamicTreeCodecRawUlongClass = simpleClass("hkcdDynamicTreeDefaultDynamicStoragehkcdDynamicTreeCodecRawUlong", &hkcdDynamicTreeDynamicStorage0hkcdDynamicTreeAnisotropicMetrichkcdDynamicTreeCodecRawUlongClass, 16);
const Class hkcdDynamicTreeDynamicStorage0hkcdDynamicTreeAnisotropicMetrichkcdDynamicTreeCodecRawUintClass = simpleClass("hkcdDynamicTreeDynamicStorage0hkcdDynamicTreeAnisotropicMetrichkcdDynamicTreeCodecRawUint", &hkcdDynamicTreeAnisotropicMetricClass, 16);
const Class hkcdDynamicTreeDefaultDynamicStoragehkcdDynamicTreeCodecRawUintClass = simpleClass("hkcdDynamicTreeDefaultDynamicStoragehkcdDynamicTreeCodecRawUint", &hkcdDynamicTreeDynamicStorage0hkcdDynamicTreeAnisotropicMetrichkcdDynamicTreeCodecRawUintClass, 16);
const Class hkcdDynamicTreeDynamicStorage0hkcdDynamicTreeAnisotropicMetrichkcdDynamicTreeCodec32Class = simpleClass("hkcdDynamicTreeDynamicStorage0hkcdDynamicTreeAnisotropicMetrichkcdDynamicTreeCodec32", &hkcdDynamicTreeAnisotropicMetricClass, 16);
const Class hkcdDynamicTreeDefaultDynamicStoragehkcdDynamicTreeCodec32Class = simpleClass("hkcdDynamicTreeDefaultDynamicStoragehkcdDynamicTreeCodec32", &hkcdDynamicTreeDynamicStorage0hkcdDynamicTreeAnisotropicMetrichkcdDynamicTreeCodec32Class, 16);

// @func 0x008FB0BC _GLOBAL__I_hkcdStaticMeshTreeBaseSectionSharedVertices (static init: hkcdStaticMeshTreeBaseSectionSharedVerticesClass, hkcdStaticMeshTreeBaseSectionPrimitivesClass, hkcdStaticMeshTreeBaseSectionDataRunsClass, hkcdStaticMeshTreeBaseSectionClass, hkcdStaticMeshTreeBasePrimitiveClass, hkcdStaticMeshTreeBaseClass, hkcdStaticMeshTreeDefaultDataRunClass, hkcdStaticMeshTreeBasePrimitiveDataRunBaseunsignedshortClass)
const Class hkcdStaticMeshTreeBaseSectionSharedVerticesClass = simpleClass("hkcdStaticMeshTreeBaseSectionSharedVertices", nullptr, 4);
const Class hkcdStaticMeshTreeBaseSectionPrimitivesClass = simpleClass("hkcdStaticMeshTreeBaseSectionPrimitives", nullptr, 4);
const Class hkcdStaticMeshTreeBaseSectionDataRunsClass = simpleClass("hkcdStaticMeshTreeBaseSectionDataRuns", nullptr, 4);
const Class hkcdStaticMeshTreeBaseSectionClass = simpleClass("hkcdStaticMeshTreeBaseSection", &hkcdStaticTreeTreehkcdStaticTreeDynamicStorage4Class, 96);
const Class hkcdStaticMeshTreeBasePrimitiveClass = simpleClass("hkcdStaticMeshTreeBasePrimitive", nullptr, 4);
const Class hkcdStaticMeshTreeBaseClass = simpleClass("hkcdStaticMeshTreeBase", &hkcdStaticTreeTreehkcdStaticTreeDynamicStorage5Class, 96);
const Class hkcdStaticMeshTreeDefaultDataRunClass = simpleClass("hkcdStaticMeshTreeDefaultDataRun", &hkcdStaticMeshTreeBasePrimitiveDataRunBaseunsignedshortClass, 4);
const Class hkcdStaticMeshTreeBasePrimitiveDataRunBaseunsignedshortClass = simpleClass("hkcdStaticMeshTreeBasePrimitiveDataRunBaseunsignedshort", nullptr, 4);

// @func 0x008FB61C _GLOBAL__I_hkcdStaticTreeCodec3Axis (static init: hkcdStaticTreeCodec3AxisClass, hkcdStaticTreeCodec3Axis4Class, hkcdStaticTreeCodec3Axis5Class, hkcdStaticTreeCodec3Axis6Class, hkcdStaticTreeCodecRawClass)
const Class hkcdStaticTreeCodec3AxisClass = simpleClass("hkcdStaticTreeCodec3Axis", nullptr, 3);
const Class hkcdStaticTreeCodec3Axis4Class = simpleClass("hkcdStaticTreeCodec3Axis4", &hkcdStaticTreeCodec3AxisClass, 4);
const Class hkcdStaticTreeCodec3Axis5Class = simpleClass("hkcdStaticTreeCodec3Axis5", &hkcdStaticTreeCodec3AxisClass, 5);
const Class hkcdStaticTreeCodec3Axis6Class = simpleClass("hkcdStaticTreeCodec3Axis6", &hkcdStaticTreeCodec3AxisClass, 6);
const Class hkcdStaticTreeCodecRawClass = simpleClass("hkcdStaticTreeCodecRaw", nullptr, 32);

// @func 0x008FBC98 _GLOBAL__I_hkcdStaticTreeDefaultTreeStorage4 (static init: hkcdStaticTreeDefaultTreeStorage4Class, hkcdStaticTreeDefaultTreeStorage5Class, hkcdStaticTreeDefaultTreeStorage6Class, hkcdStaticTreeDefaultTreeStorage32Class, hkcdStaticTreeTreehkcdStaticTreeDynamicStorage4Class, hkcdStaticTreeTreehkcdStaticTreeDynamicStorage5Class, hkcdStaticTreeTreehkcdStaticTreeDynamicStorage6Class, hkcdStaticTreeTreehkcdStaticTreeDynamicStorage32Class)
const Class hkcdStaticTreeDefaultTreeStorage4Class = simpleClass("hkcdStaticTreeDefaultTreeStorage4", &hkcdStaticTreeTreehkcdStaticTreeDynamicStorage4Class, 48);
const Class hkcdStaticTreeDefaultTreeStorage5Class = simpleClass("hkcdStaticTreeDefaultTreeStorage5", &hkcdStaticTreeTreehkcdStaticTreeDynamicStorage5Class, 48);
const Class hkcdStaticTreeDefaultTreeStorage6Class = simpleClass("hkcdStaticTreeDefaultTreeStorage6", &hkcdStaticTreeTreehkcdStaticTreeDynamicStorage6Class, 48);
const Class hkcdStaticTreeDefaultTreeStorage32Class = simpleClass("hkcdStaticTreeDefaultTreeStorage32", &hkcdStaticTreeTreehkcdStaticTreeDynamicStorage32Class, 48);
const Class hkcdStaticTreeTreehkcdStaticTreeDynamicStorage4Class = simpleClass("hkcdStaticTreeTreehkcdStaticTreeDynamicStorage4", &hkcdStaticTreeDynamicStorage4Class, 48);
const Class hkcdStaticTreeTreehkcdStaticTreeDynamicStorage5Class = simpleClass("hkcdStaticTreeTreehkcdStaticTreeDynamicStorage5", &hkcdStaticTreeDynamicStorage5Class, 48);
const Class hkcdStaticTreeTreehkcdStaticTreeDynamicStorage6Class = simpleClass("hkcdStaticTreeTreehkcdStaticTreeDynamicStorage6", &hkcdStaticTreeDynamicStorage6Class, 48);
const Class hkcdStaticTreeTreehkcdStaticTreeDynamicStorage32Class = simpleClass("hkcdStaticTreeTreehkcdStaticTreeDynamicStorage32", &hkcdStaticTreeDynamicStorage32Class, 48);

// @func 0x008FC554 _GLOBAL__I_hkcdStaticTreeDynamicStorage4 (static init: hkcdStaticTreeDynamicStorage4Class, hkcdStaticTreeDynamicStorage5Class, hkcdStaticTreeDynamicStorage6Class, hkcdStaticTreeDynamicStorage32Class, hkcdStaticTreeDynamicStoragehkcdStaticTreeCodec3Axis4Class, hkcdStaticTreeDynamicStoragehkcdStaticTreeCodec3Axis5Class, hkcdStaticTreeDynamicStoragehkcdStaticTreeCodec3Axis6Class, hkcdStaticTreeDynamicStoragehkcdStaticTreeCodecRawClass)
const Class hkcdStaticTreeDynamicStorage4Class = simpleClass("hkcdStaticTreeDynamicStorage4", &hkcdStaticTreeDynamicStoragehkcdStaticTreeCodec3Axis4Class, 12);
const Class hkcdStaticTreeDynamicStorage5Class = simpleClass("hkcdStaticTreeDynamicStorage5", &hkcdStaticTreeDynamicStoragehkcdStaticTreeCodec3Axis5Class, 12);
const Class hkcdStaticTreeDynamicStorage6Class = simpleClass("hkcdStaticTreeDynamicStorage6", &hkcdStaticTreeDynamicStoragehkcdStaticTreeCodec3Axis6Class, 12);
const Class hkcdStaticTreeDynamicStorage32Class = simpleClass("hkcdStaticTreeDynamicStorage32", &hkcdStaticTreeDynamicStoragehkcdStaticTreeCodecRawClass, 12);
const Class hkcdStaticTreeDynamicStoragehkcdStaticTreeCodec3Axis4Class = simpleClass("hkcdStaticTreeDynamicStoragehkcdStaticTreeCodec3Axis4", nullptr, 12);
const Class hkcdStaticTreeDynamicStoragehkcdStaticTreeCodec3Axis5Class = simpleClass("hkcdStaticTreeDynamicStoragehkcdStaticTreeCodec3Axis5", nullptr, 12);
const Class hkcdStaticTreeDynamicStoragehkcdStaticTreeCodec3Axis6Class = simpleClass("hkcdStaticTreeDynamicStoragehkcdStaticTreeCodec3Axis6", nullptr, 12);
const Class hkcdStaticTreeDynamicStoragehkcdStaticTreeCodecRawClass = simpleClass("hkcdStaticTreeDynamicStoragehkcdStaticTreeCodecRaw", nullptr, 12);

// @func 0x008FEDD8 _GLOBAL__I_hkpBridgeConstraintAtom (static init: hkpBridgeConstraintAtomClass, hkpBridgeAtomsClass, hkpSimpleContactConstraintAtomClass, hkpSoftContactModifierConstraintAtomClass, hkpViscousSurfaceModifierConstraintAtomClass, hkpMovingSurfaceModifierConstraintAtomClass, hkpIgnoreModifierConstraintAtomClass)
const Class hkpBridgeConstraintAtomClass = simpleClass("hkpBridgeConstraintAtom", &hkpConstraintAtomClass, 12);
const Class hkpBridgeAtomsClass = simpleClass("hkpBridgeAtoms", nullptr, 12);
const Class hkpSimpleContactConstraintAtomClass = simpleClass("hkpSimpleContactConstraintAtom", &hkpConstraintAtomClass, 48);
const Class hkpSoftContactModifierConstraintAtomClass = simpleClass("hkpSoftContactModifierConstraintAtom", &hkpModifierConstraintAtomClass, 48);
const Class hkpViscousSurfaceModifierConstraintAtomClass = simpleClass("hkpViscousSurfaceModifierConstraintAtom", &hkpModifierConstraintAtomClass, 32);
const Class hkpMovingSurfaceModifierConstraintAtomClass = simpleClass("hkpMovingSurfaceModifierConstraintAtom", &hkpModifierConstraintAtomClass, 48);
const Class hkpIgnoreModifierConstraintAtomClass = simpleClass("hkpIgnoreModifierConstraintAtom", &hkpModifierConstraintAtomClass, 32);

// @func 0x008FFD98 _GLOBAL__I_hkpSimpleContactConstraintDataInfo (static init: hkpSimpleContactConstraintDataInfoClass)
const Class hkpSimpleContactConstraintDataInfoClass = simpleClass("hkpSimpleContactConstraintDataInfo", nullptr, 32);

// @func 0x0090058C _GLOBAL__I_hkpArrayAction (static init: hkpArrayActionClass)
const Class hkpArrayActionClass = simpleClass("hkpArrayAction", &hkpActionClass, 36);

// @func 0x0090078C _GLOBAL__I_hkpBallAndSocketConstraintDataAtoms (static init: hkpBallAndSocketConstraintDataAtomsClass, hkpBallAndSocketConstraintDataClass)
const Class hkpBallAndSocketConstraintDataAtomsClass = simpleClass("hkpBallAndSocketConstraintDataAtoms", nullptr, 80);
const Class hkpBallAndSocketConstraintDataClass = simpleClass("hkpBallAndSocketConstraintData", &hkpConstraintDataClass, 96);

// @func 0x00900AD8 _GLOBAL__I_hkpBinaryAction (static init: hkpBinaryActionClass)
const Class hkpBinaryActionClass = simpleClass("hkpBinaryAction", &hkpActionClass, 32);

// @func 0x00900C20 _GLOBAL__I_hkpBoxMotion (static init: hkpBoxMotionClass)
const Class hkpBoxMotionClass = simpleClass("hkpBoxMotion", &hkpMotionClass, 288);

// @func 0x00900E1C _GLOBAL__I_hkpBreakableBodyController (static init: hkpBreakableBodyControllerClass, hkpBreakableBodyClass)
const Class hkpBreakableBodyControllerClass = simpleClass("hkpBreakableBodyController", &hkReferencedObjectClass, 12);
const Class hkpBreakableBodyClass = simpleClass("hkpBreakableBody", &hkReferencedObjectClass, 20);

// @func 0x00901074 _GLOBAL__I_hkpBreakableMaterial (static init: hkpBreakableMaterialClass)
const Class hkpBreakableMaterialClass = simpleClass("hkpBreakableMaterial", &hkReferencedObjectClass, 20);

// @func 0x00901404 _GLOBAL__I_hkpBreakableShape (static init: hkpBreakableShapeClass)
const Class hkpBreakableShapeClass = simpleClass("hkpBreakableShape", &hkReferencedObjectClass, 16);

// @func 0x00901908 _GLOBAL__I_hkpCallbackConstraintMotor (static init: hkpCallbackConstraintMotorClass)
const Class hkpCallbackConstraintMotorClass = simpleClass("hkpCallbackConstraintMotor", &hkpLimitedForceConstraintMotorClass, 40);

// @func 0x00901B5C _GLOBAL__I_hkpCharacterMotion (static init: hkpCharacterMotionClass)
const Class hkpCharacterMotionClass = simpleClass("hkpCharacterMotion", &hkpMotionClass, 288);

// @func 0x00901D50 _GLOBAL__I_hkpCogWheelConstraintDataAtoms (static init: hkpCogWheelConstraintDataAtomsClass, hkpCogWheelConstraintDataClass)
const Class hkpCogWheelConstraintDataAtomsClass = simpleClass("hkpCogWheelConstraintDataAtoms", nullptr, 160);
const Class hkpCogWheelConstraintDataClass = simpleClass("hkpCogWheelConstraintData", &hkpConstraintDataClass, 176);

// @func 0x00901DEC _GLOBAL__I_hkpConstraintChainData (static init: hkpConstraintChainDataClass)
const Class hkpConstraintChainDataClass = simpleClass("hkpConstraintChainData", &hkpConstraintDataClass, 12);

// @func 0x00902574 _GLOBAL__I_hkpConstraintData (static init: hkpConstraintDataClass)
const Class hkpConstraintDataClass = simpleClass("hkpConstraintData", &hkReferencedObjectClass, 12);

// @func 0x0090290C _GLOBAL__I_hkpConstraintMotor (static init: hkpConstraintMotorClass)
const Class hkpConstraintMotorClass = simpleClass("hkpConstraintMotor", &hkReferencedObjectClass, 12);

// @func 0x00902A54 _GLOBAL__I_hkpDefaultWorldMemoryWatchDog (static init: hkpDefaultWorldMemoryWatchDogClass)
const Class hkpDefaultWorldMemoryWatchDogClass = simpleClass("hkpDefaultWorldMemoryWatchDog", &hkWorldMemoryAvailableWatchDogClass, 12);

// @func 0x0090312C _GLOBAL__I_hkpFixedRigidMotion (static init: hkpFixedRigidMotionClass)
const Class hkpFixedRigidMotionClass = simpleClass("hkpFixedRigidMotion", &hkpKeyframedRigidMotionClass, 288);

// @func 0x009035B8 _GLOBAL__I_hkpGenericConstraintDataSchemeConstraintInfo (static init: hkpGenericConstraintDataSchemeConstraintInfoClass, hkpGenericConstraintDataSchemeClass)
const Class hkpGenericConstraintDataSchemeConstraintInfoClass = simpleClass("hkpGenericConstraintDataSchemeConstraintInfo", nullptr, 16);
const Class hkpGenericConstraintDataSchemeClass = simpleClass("hkpGenericConstraintDataScheme", nullptr, 64);

// @func 0x009037B8 _GLOBAL__I_hkpHingeConstraintDataAtoms (static init: hkpHingeConstraintDataAtomsClass, hkpHingeConstraintDataClass)
const Class hkpHingeConstraintDataAtomsClass = simpleClass("hkpHingeConstraintDataAtoms", nullptr, 192);
const Class hkpHingeConstraintDataClass = simpleClass("hkpHingeConstraintData", &hkpConstraintDataClass, 208);

// @func 0x009039B0 _GLOBAL__I_hkpHingeLimitsDataAtoms (static init: hkpHingeLimitsDataAtomsClass, hkpHingeLimitsDataClass)
const Class hkpHingeLimitsDataAtomsClass = simpleClass("hkpHingeLimitsDataAtoms", nullptr, 144);
const Class hkpHingeLimitsDataClass = simpleClass("hkpHingeLimitsData", &hkpConstraintDataClass, 160);

// @func 0x00903C8C _GLOBAL__I_hkpKeyframedRigidMotion (static init: hkpKeyframedRigidMotionClass, hkpMaxSizeMotionClass)
const Class hkpKeyframedRigidMotionClass = simpleClass("hkpKeyframedRigidMotion", &hkpMotionClass, 288);
const Class hkpMaxSizeMotionClass = simpleClass("hkpMaxSizeMotion", &hkpKeyframedRigidMotionClass, 288);

// @func 0x00903D8C _GLOBAL__I_hkpLimitedForceConstraintMotor (static init: hkpLimitedForceConstraintMotorClass)
const Class hkpLimitedForceConstraintMotorClass = simpleClass("hkpLimitedForceConstraintMotor", &hkpConstraintMotorClass, 20);

// @func 0x00903F80 _GLOBAL__I_hkpLimitedHingeConstraintDataAtoms (static init: hkpLimitedHingeConstraintDataAtomsClass, hkpLimitedHingeConstraintDataClass)
const Class hkpLimitedHingeConstraintDataAtomsClass = simpleClass("hkpLimitedHingeConstraintDataAtoms", nullptr, 240);
const Class hkpLimitedHingeConstraintDataClass = simpleClass("hkpLimitedHingeConstraintData", &hkpConstraintDataClass, 256);

// @func 0x009040D8 _GLOBAL__I_hkpLinearParametricCurve (static init: hkpLinearParametricCurveClass)
const Class hkpLinearParametricCurveClass = simpleClass("hkpLinearParametricCurve", &hkpParametricCurveClass, 64);

// @func 0x009045D0 _GLOBAL__I_hkpMotion (static init: hkpMotionClass)
const Class hkpMotionClass = simpleClass("hkpMotion", &hkReferencedObjectClass, 288);

// @func 0x009049F8 _GLOBAL__I_hkpPhantom (static init: hkpPhantomClass)
const Class hkpPhantomClass = simpleClass("hkpPhantom", &hkpWorldObjectClass, 160);

// @func 0x00904D10 _GLOBAL__I_hkpPointToPathConstraintData (static init: hkpPointToPathConstraintDataClass)
const Class hkpPointToPathConstraintDataClass = simpleClass("hkpPointToPathConstraintData", &hkpConstraintDataClass, 176);

// @func 0x00904F04 _GLOBAL__I_hkpPointToPlaneConstraintDataAtoms (static init: hkpPointToPlaneConstraintDataAtomsClass, hkpPointToPlaneConstraintDataClass)
const Class hkpPointToPlaneConstraintDataAtomsClass = simpleClass("hkpPointToPlaneConstraintDataAtoms", nullptr, 160);
const Class hkpPointToPlaneConstraintDataClass = simpleClass("hkpPointToPlaneConstraintData", &hkpConstraintDataClass, 176);

// @func 0x00905048 _GLOBAL__I_hkpPositionConstraintMotor (static init: hkpPositionConstraintMotorClass)
const Class hkpPositionConstraintMotorClass = simpleClass("hkpPositionConstraintMotor", &hkpLimitedForceConstraintMotorClass, 36);

// @func 0x00905440 _GLOBAL__I_hkpPrismaticConstraintDataAtoms (static init: hkpPrismaticConstraintDataAtomsClass, hkpPrismaticConstraintDataClass)
const Class hkpPrismaticConstraintDataAtomsClass = simpleClass("hkpPrismaticConstraintDataAtoms", nullptr, 192);
const Class hkpPrismaticConstraintDataClass = simpleClass("hkpPrismaticConstraintData", &hkpConstraintDataClass, 208);

// @func 0x009055E8 _GLOBAL__I_hkpPropertyValue (static init: hkpPropertyValueClass, hkpPropertyClass)
const Class hkpPropertyValueClass = simpleClass("hkpPropertyValue", nullptr, 8);
const Class hkpPropertyClass = simpleClass("hkpProperty", nullptr, 16);

// @func 0x009057DC _GLOBAL__I_hkpPulleyConstraintDataAtoms (static init: hkpPulleyConstraintDataAtomsClass, hkpPulleyConstraintDataClass)
const Class hkpPulleyConstraintDataAtomsClass = simpleClass("hkpPulleyConstraintDataAtoms", nullptr, 112);
const Class hkpPulleyConstraintDataClass = simpleClass("hkpPulleyConstraintData", &hkpConstraintDataClass, 128);

// @func 0x009059D4 _GLOBAL__I_hkpRackAndPinionConstraintDataAtoms (static init: hkpRackAndPinionConstraintDataAtomsClass, hkpRackAndPinionConstraintDataClass)
const Class hkpRackAndPinionConstraintDataAtomsClass = simpleClass("hkpRackAndPinionConstraintDataAtoms", nullptr, 160);
const Class hkpRackAndPinionConstraintDataClass = simpleClass("hkpRackAndPinionConstraintData", &hkpConstraintDataClass, 176);

// @func 0x00905BCC _GLOBAL__I_hkpRagdollConstraintDataAtoms (static init: hkpRagdollConstraintDataAtomsClass, hkpRagdollConstraintDataClass)
const Class hkpRagdollConstraintDataAtomsClass = simpleClass("hkpRagdollConstraintDataAtoms", nullptr, 336);
const Class hkpRagdollConstraintDataClass = simpleClass("hkpRagdollConstraintData", &hkpConstraintDataClass, 352);

// @func 0x00905E14 _GLOBAL__I_hkpRagdollLimitsDataAtoms (static init: hkpRagdollLimitsDataAtomsClass, hkpRagdollLimitsDataClass)
const Class hkpRagdollLimitsDataAtomsClass = simpleClass("hkpRagdollLimitsDataAtoms", nullptr, 176);
const Class hkpRagdollLimitsDataClass = simpleClass("hkpRagdollLimitsData", &hkpConstraintDataClass, 192);

// @func 0x009061B0 _GLOBAL__I_hkpRotationalConstraintDataAtoms (static init: hkpRotationalConstraintDataAtomsClass, hkpRotationalConstraintDataClass)
const Class hkpRotationalConstraintDataAtomsClass = simpleClass("hkpRotationalConstraintDataAtoms", nullptr, 128);
const Class hkpRotationalConstraintDataClass = simpleClass("hkpRotationalConstraintData", &hkpConstraintDataClass, 144);

// @func 0x00906254 _GLOBAL__I_hkpShapePhantom (static init: hkpShapePhantomClass)
const Class hkpShapePhantomClass = simpleClass("hkpShapePhantom", &hkpPhantomClass, 336);

// @func 0x009067D8 _GLOBAL__I_hkpSimulation (static init: hkpSimulationClass)
const Class hkpSimulationClass = simpleClass("hkpSimulation", &hkReferencedObjectClass, 44);

// @func 0x00906920 _GLOBAL__I_hkpSphereMotion (static init: hkpSphereMotionClass)
const Class hkpSphereMotionClass = simpleClass("hkpSphereMotion", &hkpMotionClass, 288);

// @func 0x00906A60 _GLOBAL__I_hkpSpringDamperConstraintMotor (static init: hkpSpringDamperConstraintMotorClass)
const Class hkpSpringDamperConstraintMotorClass = simpleClass("hkpSpringDamperConstraintMotor", &hkpLimitedForceConstraintMotorClass, 28);

// @func 0x00906F9C _GLOBAL__I_hkpStiffSpringConstraintDataAtoms (static init: hkpStiffSpringConstraintDataAtomsClass, hkpStiffSpringConstraintDataClass)
const Class hkpStiffSpringConstraintDataAtomsClass = simpleClass("hkpStiffSpringConstraintDataAtoms", nullptr, 64);
const Class hkpStiffSpringConstraintDataClass = simpleClass("hkpStiffSpringConstraintData", &hkpConstraintDataClass, 80);

// @func 0x009070F0 _GLOBAL__I_hkpThinBoxMotion (static init: hkpThinBoxMotionClass)
const Class hkpThinBoxMotionClass = simpleClass("hkpThinBoxMotion", &hkpBoxMotionClass, 288);

// @func 0x00907238 _GLOBAL__I_hkpUnaryAction (static init: hkpUnaryActionClass)
const Class hkpUnaryActionClass = simpleClass("hkpUnaryAction", &hkpActionClass, 28);

// @func 0x00907378 _GLOBAL__I_hkpVelocityConstraintMotor (static init: hkpVelocityConstraintMotorClass)
const Class hkpVelocityConstraintMotorClass = simpleClass("hkpVelocityConstraintMotor", &hkpLimitedForceConstraintMotorClass, 32);

// @func 0x00907560 _GLOBAL__I_hkpWheelConstraintDataAtoms (static init: hkpWheelConstraintDataAtomsClass, hkpWheelConstraintDataClass)
const Class hkpWheelConstraintDataAtomsClass = simpleClass("hkpWheelConstraintDataAtoms", nullptr, 304);
const Class hkpWheelConstraintDataClass = simpleClass("hkpWheelConstraintData", &hkpConstraintDataClass, 352);

// @func 0x009078A8 _GLOBAL__I_hkpWorldObject (static init: hkpWorldObjectClass)
const Class hkpWorldObjectClass = simpleClass("hkpWorldObject", &hkReferencedObjectClass, 136);

// @func 0x009798C0 _GLOBAL__I_hkpSimpleConstraintContactMgr (static init: hkpSimpleConstraintContactMgrClass)
const Class hkpSimpleConstraintContactMgrClass = simpleClass("hkpSimpleConstraintContactMgr", &hkReferencedObjectClass, 128);

// @func 0x009865D4 _GLOBAL__I_hkpSimulationIsland (static init: hkpSimulationIslandClass)
const Class hkpSimulationIslandClass = simpleClass("hkpSimulationIsland", &hkReferencedObjectClass, 128);

// @func 0x0099CC20 _GLOBAL__I_hkpConvexPieceStreamData (static init: hkpConvexPieceStreamDataClass)
const Class hkpConvexPieceStreamDataClass = simpleClass("hkpConvexPieceStreamData", &hkReferencedObjectClass, 44);

// @func 0x0099D1AC _GLOBAL__I_hkpMoppCodeReindexedTerminal (static init: hkpMoppCodeReindexedTerminalClass, hkpMoppCodeCodeInfoClass, hkpMoppCodeClass)
const Class hkpMoppCodeReindexedTerminalClass = simpleClass("hkpMoppCodeReindexedTerminal", nullptr, 8);
const Class hkpMoppCodeCodeInfoClass = simpleClass("hkpMoppCodeCodeInfo", nullptr, 16);
const Class hkpMoppCodeClass = simpleClass("hkpMoppCode", &hkReferencedObjectClass, 48);

// @func 0x0099D520 _GLOBAL__I_hkpShapeKeyTableBlock (static init: hkpShapeKeyTableBlockClass, hkpShapeKeyTableClass)
const Class hkpShapeKeyTableBlockClass = simpleClass("hkpShapeKeyTableBlock", nullptr, 256);
const Class hkpShapeKeyTableClass = simpleClass("hkpShapeKeyTable", nullptr, 8);

// @func 0x0099DC34 _GLOBAL__I_hkcdStaticMeshTreeBasePrimitiveDataRunBaseunsignedint (static init: hkcdStaticMeshTreeBasePrimitiveDataRunBaseunsignedintClass, hkcdStaticMeshTreehkcdStaticMeshTreeCommonConfigunsignedintunsignedlonglong1121hkpBvCompressedMeshShapeTreeDataRunClass)
const Class hkcdStaticMeshTreeBasePrimitiveDataRunBaseunsignedintClass = simpleClass("hkcdStaticMeshTreeBasePrimitiveDataRunBaseunsignedint", nullptr, 8);
const Class hkcdStaticMeshTreehkcdStaticMeshTreeCommonConfigunsignedintunsignedlonglong1121hkpBvCompressedMeshShapeTreeDataRunClass = simpleClass("hkcdStaticMeshTreehkcdStaticMeshTreeCommonConfigunsignedintunsignedlonglong1121hkpBvCompressedMeshShapeTreeDataRun", &hkcdStaticMeshTreeBaseClass, 144);

// @func 0x0099E120 _GLOBAL__I_hkpBvCompressedMeshShapeTreeDataRun (static init: hkpBvCompressedMeshShapeTreeDataRunClass, hkpBvCompressedMeshShapeTreeClass)
const Class hkpBvCompressedMeshShapeTreeDataRunClass = simpleClass("hkpBvCompressedMeshShapeTreeDataRun", &hkcdStaticMeshTreeBasePrimitiveDataRunBaseunsignedintClass, 8);
const Class hkpBvCompressedMeshShapeTreeClass = simpleClass("hkpBvCompressedMeshShapeTree", &hkcdStaticMeshTreehkcdStaticMeshTreeCommonConfigunsignedintunsignedlonglong1121hkpBvCompressedMeshShapeTreeDataRunClass, 144);

// @func 0x009C53C8 _GLOBAL__I_hkpDefaultToiResourceMgr (static init: hkpDefaultToiResourceMgrClass)
const Class hkpDefaultToiResourceMgrClass = simpleClass("hkpDefaultToiResourceMgr", &hkReferencedObjectClass, 16);

// @func 0x009D5070 _GLOBAL__I_hkpCharacterControllerCinfo (static init: hkpCharacterControllerCinfoClass)
const Class hkpCharacterControllerCinfoClass = simpleClass("hkpCharacterControllerCinfo", &hkReferencedObjectClass, 8);

// @func 0x009D537C _GLOBAL__I_hkpCharacterProxyCinfo (static init: hkpCharacterProxyCinfoClass)
const Class hkpCharacterProxyCinfoClass = simpleClass("hkpCharacterProxyCinfo", &hkpCharacterControllerCinfoClass, 144);

// @func 0x009D5670 _GLOBAL__I_hkpCharacterRigidBodyCinfo (static init: hkpCharacterRigidBodyCinfoClass)
const Class hkpCharacterRigidBodyCinfoClass = simpleClass("hkpCharacterRigidBodyCinfo", &hkpCharacterControllerCinfoClass, 112);

// @func 0x009D58D0 _GLOBAL__I_hkpConstrainedSystemFilter (static init: hkpConstrainedSystemFilterClass)
const Class hkpConstrainedSystemFilterClass = simpleClass("hkpConstrainedSystemFilter", &hkpCollisionFilterClass, 56);

// @func 0x009D5CDC _GLOBAL__I_hkpDisableEntityCollisionFilter (static init: hkpDisableEntityCollisionFilterClass)
const Class hkpDisableEntityCollisionFilterClass = simpleClass("hkpDisableEntityCollisionFilter", &hkpCollisionFilterClass, 64);

// @func 0x009D601C _GLOBAL__I_hkpDisplayBindingDataRigidBody (static init: hkpDisplayBindingDataRigidBodyClass, hkpDisplayBindingDataPhysicsSystemClass, hkpDisplayBindingDataClass)
const Class hkpDisplayBindingDataRigidBodyClass = simpleClass("hkpDisplayBindingDataRigidBody", &hkReferencedObjectClass, 80);
const Class hkpDisplayBindingDataPhysicsSystemClass = simpleClass("hkpDisplayBindingDataPhysicsSystem", &hkReferencedObjectClass, 24);
const Class hkpDisplayBindingDataClass = simpleClass("hkpDisplayBindingData", &hkReferencedObjectClass, 32);

// @func 0x009D6F54 _GLOBAL__I_hkpGroupCollisionFilter (static init: hkpGroupCollisionFilterClass)
const Class hkpGroupCollisionFilterClass = simpleClass("hkpGroupCollisionFilter", &hkpCollisionFilterClass, 180);

// @func 0x009D760C _GLOBAL__I_hkpPhysicsData (static init: hkpPhysicsDataClass)
const Class hkpPhysicsDataClass = simpleClass("hkpPhysicsData", &hkReferencedObjectClass, 24);

// @func 0x009D7A08 _GLOBAL__I_hkpPoweredChainMapperTarget (static init: hkpPoweredChainMapperTargetClass, hkpPoweredChainMapperLinkInfoClass, hkpPoweredChainMapperClass)
const Class hkpPoweredChainMapperTargetClass = simpleClass("hkpPoweredChainMapperTarget", nullptr, 8);
const Class hkpPoweredChainMapperLinkInfoClass = simpleClass("hkpPoweredChainMapperLinkInfo", nullptr, 12);
const Class hkpPoweredChainMapperClass = simpleClass("hkpPoweredChainMapper", &hkReferencedObjectClass, 44);

// @func 0x009D8240 _GLOBAL__I_hkpSerializedDisplayMarkerList (static init: hkpSerializedDisplayMarkerListClass)
const Class hkpSerializedDisplayMarkerListClass = simpleClass("hkpSerializedDisplayMarkerList", &hkReferencedObjectClass, 20);

// @func 0x009D8580 _GLOBAL__I_hkpSerializedDisplayMarker (static init: hkpSerializedDisplayMarkerClass)
const Class hkpSerializedDisplayMarkerClass = simpleClass("hkpSerializedDisplayMarker", &hkReferencedObjectClass, 80);

// @func 0x009D87D0 _GLOBAL__I_hkpSerializedDisplayRbTransformsDisplayTransformPair (static init: hkpSerializedDisplayRbTransformsDisplayTransformPairClass, hkpSerializedDisplayRbTransformsClass)
const Class hkpSerializedDisplayRbTransformsDisplayTransformPairClass = simpleClass("hkpSerializedDisplayRbTransformsDisplayTransformPair", nullptr, 80);
const Class hkpSerializedDisplayRbTransformsClass = simpleClass("hkpSerializedDisplayRbTransforms", &hkReferencedObjectClass, 20);

// @func 0x009F7040 _GLOBAL__I_hkpMultithreadedVehicleManager (static init: hkpMultithreadedVehicleManagerClass)
const Class hkpMultithreadedVehicleManagerClass = simpleClass("hkpMultithreadedVehicleManager", &hkpVehicleManagerClass, 20);

// @func 0x009F7184 _GLOBAL__I_hkpRejectChassisListener (static init: hkpRejectChassisListenerClass)
const Class hkpRejectChassisListenerClass = simpleClass("hkpRejectChassisListener", &hkReferencedObjectClass, 16);

// @func 0x009F7454 _GLOBAL__I_hkpTyremarkPoint (static init: hkpTyremarkPointClass, hkpTyremarksWheelClass, hkpTyremarksInfoClass)
const Class hkpTyremarkPointClass = simpleClass("hkpTyremarkPoint", nullptr, 32);
const Class hkpTyremarksWheelClass = simpleClass("hkpTyremarksWheel", &hkReferencedObjectClass, 28);
const Class hkpTyremarksInfoClass = simpleClass("hkpTyremarksInfo", &hkReferencedObjectClass, 28);

// @func 0x009F77C4 _GLOBAL__I_hkpVehicleCastBatchingManager (static init: hkpVehicleCastBatchingManagerClass)
const Class hkpVehicleCastBatchingManagerClass = simpleClass("hkpVehicleCastBatchingManager", &hkpVehicleManagerClass, 24);

// @func 0x009F79BC _GLOBAL__I_hkpVehicleDataWheelComponentParams (static init: hkpVehicleDataWheelComponentParamsClass, hkpVehicleDataClass)
const Class hkpVehicleDataWheelComponentParamsClass = simpleClass("hkpVehicleDataWheelComponentParams", nullptr, 40);
const Class hkpVehicleDataClass = simpleClass("hkpVehicleData", &hkReferencedObjectClass, 416);

// @func 0x009F7AF0 _GLOBAL__I_hkpVehicleDefaultAerodynamics (static init: hkpVehicleDefaultAerodynamicsClass)
const Class hkpVehicleDefaultAerodynamicsClass = simpleClass("hkpVehicleDefaultAerodynamics", &hkpVehicleAerodynamicsClass, 48);

// @func 0x009F7D40 _GLOBAL__I_hkpVehicleDriverInputAnalogStatus (static init: hkpVehicleDriverInputAnalogStatusClass, hkpVehicleDefaultAnalogDriverInputClass)
const Class hkpVehicleDriverInputAnalogStatusClass = simpleClass("hkpVehicleDriverInputAnalogStatus", &hkpVehicleDriverInputStatusClass, 20);
const Class hkpVehicleDefaultAnalogDriverInputClass = simpleClass("hkpVehicleDefaultAnalogDriverInput", &hkpVehicleDriverInputClass, 24);

// @func 0x009F7F30 _GLOBAL__I_hkpVehicleDefaultBrakeWheelBrakingProperties (static init: hkpVehicleDefaultBrakeWheelBrakingPropertiesClass, hkpVehicleDefaultBrakeClass)
const Class hkpVehicleDefaultBrakeWheelBrakingPropertiesClass = simpleClass("hkpVehicleDefaultBrakeWheelBrakingProperties", nullptr, 12);
const Class hkpVehicleDefaultBrakeClass = simpleClass("hkpVehicleDefaultBrake", &hkpVehicleBrakeClass, 24);

// @func 0x009F8078 _GLOBAL__I_hkpVehicleDefaultEngine (static init: hkpVehicleDefaultEngineClass)
const Class hkpVehicleDefaultEngineClass = simpleClass("hkpVehicleDefaultEngine", &hkpVehicleEngineClass, 48);

// @func 0x009F8214 _GLOBAL__I_hkpVehicleDefaultSteering (static init: hkpVehicleDefaultSteeringClass)
const Class hkpVehicleDefaultSteeringClass = simpleClass("hkpVehicleDefaultSteering", &hkpVehicleSteeringClass, 28);

// @func 0x009F83F8 _GLOBAL__I_hkpVehicleDefaultSuspensionWheelSpringSuspensionParameters (static init: hkpVehicleDefaultSuspensionWheelSpringSuspensionParametersClass, hkpVehicleDefaultSuspensionClass)
const Class hkpVehicleDefaultSuspensionWheelSpringSuspensionParametersClass = simpleClass("hkpVehicleDefaultSuspensionWheelSpringSuspensionParameters", nullptr, 12);
const Class hkpVehicleDefaultSuspensionClass = simpleClass("hkpVehicleDefaultSuspension", &hkpVehicleSuspensionClass, 32);

// @func 0x009F8540 _GLOBAL__I_hkpVehicleDefaultTransmission (static init: hkpVehicleDefaultTransmissionClass)
const Class hkpVehicleDefaultTransmissionClass = simpleClass("hkpVehicleDefaultTransmission", &hkpVehicleTransmissionClass, 52);

// @func 0x009F86F0 _GLOBAL__I_hkpVehicleDefaultVelocityDamper (static init: hkpVehicleDefaultVelocityDamperClass)
const Class hkpVehicleDefaultVelocityDamperClass = simpleClass("hkpVehicleDefaultVelocityDamper", &hkpVehicleVelocityDamperClass, 20);

// @func 0x009F88E4 _GLOBAL__I_hkpVehicleEngine (static init: hkpVehicleEngineClass)
const Class hkpVehicleEngineClass = simpleClass("hkpVehicleEngine", &hkReferencedObjectClass, 8);

// @func 0x009F8B5C _GLOBAL__I_hkpVehicleFrictionDescriptionAxisDescription (static init: hkpVehicleFrictionDescriptionAxisDescriptionClass, hkpVehicleFrictionDescriptionClass, hkpVehicleFrictionStatusAxisStatusClass, hkpVehicleFrictionStatusClass)
const Class hkpVehicleFrictionDescriptionAxisDescriptionClass = simpleClass("hkpVehicleFrictionDescriptionAxisDescription", nullptr, 100);
const Class hkpVehicleFrictionDescriptionClass = simpleClass("hkpVehicleFrictionDescription", nullptr, 208);
const Class hkpVehicleFrictionStatusAxisStatusClass = simpleClass("hkpVehicleFrictionStatusAxisStatus", nullptr, 36);
const Class hkpVehicleFrictionStatusClass = simpleClass("hkpVehicleFrictionStatus", nullptr, 72);

// @func 0x009F8EEC _GLOBAL__I_hkpVehicleLinearCastBatchingManager (static init: hkpVehicleLinearCastBatchingManagerClass)
const Class hkpVehicleLinearCastBatchingManagerClass = simpleClass("hkpVehicleLinearCastBatchingManager", &hkpVehicleCastBatchingManagerClass, 24);

// @func 0x009F90F0 _GLOBAL__I_hkpVehicleLinearCastWheelCollideWheelState (static init: hkpVehicleLinearCastWheelCollideWheelStateClass, hkpVehicleLinearCastWheelCollideClass)
const Class hkpVehicleLinearCastWheelCollideWheelStateClass = simpleClass("hkpVehicleLinearCastWheelCollideWheelState", nullptr, 96);
const Class hkpVehicleLinearCastWheelCollideClass = simpleClass("hkpVehicleLinearCastWheelCollide", &hkpVehicleWheelCollideClass, 52);

// @func 0x009F9300 _GLOBAL__I_hkpVehicleManager (static init: hkpVehicleManagerClass)
const Class hkpVehicleManagerClass = simpleClass("hkpVehicleManager", &hkReferencedObjectClass, 20);

// @func 0x009F9438 _GLOBAL__I_hkpVehicleRayCastBatchingManager (static init: hkpVehicleRayCastBatchingManagerClass)
const Class hkpVehicleRayCastBatchingManagerClass = simpleClass("hkpVehicleRayCastBatchingManager", &hkpVehicleCastBatchingManagerClass, 24);

// @func 0x009F957C _GLOBAL__I_hkpVehicleRayCastWheelCollide (static init: hkpVehicleRayCastWheelCollideClass)
const Class hkpVehicleRayCastWheelCollideClass = simpleClass("hkpVehicleRayCastWheelCollide", &hkpVehicleWheelCollideClass, 36);

// @func 0x009F9688 _GLOBAL__I_hkpVehicleSteering (static init: hkpVehicleSteeringClass)
const Class hkpVehicleSteeringClass = simpleClass("hkpVehicleSteering", &hkReferencedObjectClass, 8);

// @func 0x009F99AC _GLOBAL__I_hkpVehicleWheelCollide (static init: hkpVehicleWheelCollideClass)
const Class hkpVehicleWheelCollideClass = simpleClass("hkpVehicleWheelCollide", &hkReferencedObjectClass, 12);

// @func 0x00A02370 _GLOBAL__I_hkpMassProperties (static init: hkpMassPropertiesClass)
const Class hkpMassPropertiesClass = simpleClass("hkpMassProperties", nullptr, 80);

// @func 0x00A02BB4 _GLOBAL__I_hkMeshBody (static init: hkMeshBodyClass)
const Class hkMeshBodyClass = simpleClass("hkMeshBody", &hkReferencedObjectClass, 8);

// @func 0x00A02EC0 _GLOBAL__I_hkMeshTexture (static init: hkMeshTextureClass)
const Class hkMeshTextureClass = simpleClass("hkMeshTexture", &hkReferencedObjectClass, 8);

// @func 0x00A030B0 _GLOBAL__I_hkVertexFormatElement (static init: hkVertexFormatElementClass, hkVertexFormatClass, hkMeshVertexBufferClass)
const Class hkVertexFormatElementClass = simpleClass("hkVertexFormatElement", nullptr, 8);
const Class hkVertexFormatClass = simpleClass("hkVertexFormat", nullptr, 260);
const Class hkMeshVertexBufferClass = simpleClass("hkMeshVertexBuffer", &hkReferencedObjectClass, 8);

// @func 0x00A39400 _GLOBAL__I_hkaAnimatedReferenceFrame (static init: hkaAnimatedReferenceFrameClass)
const Class hkaAnimatedReferenceFrameClass = simpleClass("hkaAnimatedReferenceFrame", &hkReferencedObjectClass, 8);

// @func 0x00A39988 _GLOBAL__I_hkaAnimationContainer (static init: hkaAnimationContainerClass)
const Class hkaAnimationContainerClass = simpleClass("hkaAnimationContainer", &hkReferencedObjectClass, 68);

// @func 0x00A3A378 _GLOBAL__I_hkaAnimation (static init: hkaAnimationClass)
const Class hkaAnimationClass = simpleClass("hkaAnimation", &hkReferencedObjectClass, 40);

// @func 0x00A3A658 _GLOBAL__I_hkaAnnotationTrackAnnotation (static init: hkaAnnotationTrackAnnotationClass, hkaAnnotationTrackClass)
const Class hkaAnnotationTrackAnnotationClass = simpleClass("hkaAnnotationTrackAnnotation", nullptr, 8);
const Class hkaAnnotationTrackClass = simpleClass("hkaAnnotationTrack", nullptr, 16);

// @func 0x00A3AA70 _GLOBAL__I_hkaBone (static init: hkaBoneClass)
const Class hkaBoneClass = simpleClass("hkaBone", nullptr, 8);

// @func 0x00A3AC00 _GLOBAL__I_hkaDefaultAnimatedReferenceFrame (static init: hkaDefaultAnimatedReferenceFrameClass)
const Class hkaDefaultAnimatedReferenceFrameClass = simpleClass("hkaDefaultAnimatedReferenceFrame", &hkaAnimatedReferenceFrameClass, 64);

// @func 0x00A3B01C _GLOBAL__I_hkaInterleavedUncompressedAnimation (static init: hkaInterleavedUncompressedAnimationClass)
const Class hkaInterleavedUncompressedAnimationClass = simpleClass("hkaInterleavedUncompressedAnimation", &hkaAnimationClass, 64);

// @func 0x00A3B50C hkaQuantizedAnimation static initialiser body (follows its loading constructor)
// @func 0x00A3B6C8 _GLOBAL__I_hkaQuantizedAnimationTrackCompressionParams (static init: hkaQuantizedAnimationTrackCompressionParamsClass, hkaQuantizedAnimationClass)
const Class hkaQuantizedAnimationTrackCompressionParamsClass = simpleClass("hkaQuantizedAnimationTrackCompressionParams", nullptr, 16);
const Class hkaQuantizedAnimationClass = simpleClass("hkaQuantizedAnimation", &hkaAnimationClass, 60);

// @func 0x00A3B940 _GLOBAL__I_hkaSkeletonMapperDataSimpleMapping (static init: hkaSkeletonMapperDataSimpleMappingClass, hkaSkeletonMapperDataChainMappingClass, hkaSkeletonMapperDataClass)
const Class hkaSkeletonMapperDataSimpleMappingClass = simpleClass("hkaSkeletonMapperDataSimpleMapping", nullptr, 64);
const Class hkaSkeletonMapperDataChainMappingClass = simpleClass("hkaSkeletonMapperDataChainMapping", nullptr, 112);
const Class hkaSkeletonMapperDataClass = simpleClass("hkaSkeletonMapperData", nullptr, 112);

// @func 0x00A3C464 hkaSplineCompressedAnimation static initialiser body (follows its loading constructor)
// @func 0x00A3C6B8 _GLOBAL__I_hkaSplineCompressedAnimationTrackCompressionParams (static init: hkaSplineCompressedAnimationTrackCompressionParamsClass, hkaSplineCompressedAnimationAnimationCompressionParamsClass, hkaSplineCompressedAnimationClass)
const Class hkaSplineCompressedAnimationTrackCompressionParamsClass = simpleClass("hkaSplineCompressedAnimationTrackCompressionParams", nullptr, 28);
const Class hkaSplineCompressedAnimationAnimationCompressionParamsClass = simpleClass("hkaSplineCompressedAnimationAnimationCompressionParams", nullptr, 4);
const Class hkaSplineCompressedAnimationClass = simpleClass("hkaSplineCompressedAnimation", &hkaAnimationClass, 132);

// @func 0x00A69418 _GLOBAL__I_hkaKeyFrameHierarchyUtilityControlData (static init: hkaKeyFrameHierarchyUtilityControlDataClass, hkaKeyFrameHierarchyUtilityClass)
const Class hkaKeyFrameHierarchyUtilityControlDataClass = simpleClass("hkaKeyFrameHierarchyUtilityControlData", nullptr, 48);
const Class hkaKeyFrameHierarchyUtilityClass = simpleClass("hkaKeyFrameHierarchyUtility", nullptr, 1);

} // namespace hk::reflect

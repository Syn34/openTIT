// hkClass, hkTypeInfo and hkSingletonInitNode records built by the static initialisers
// of Havok source files (see hkStaticInit.h). Each group below is one original source
// file; its "_GLOBAL__I_" start-up entry ran that file's initialiser, which the C++
// static initialisation of the definitions here replaces. Where the original built a
// default object on the stack only to read its vtable into the type record, the port
// has nothing to do: C++ installs vtables itself.
// NOTE: object sizes are the console (32-bit pointer) sizes; informational only.
#include "middleware/havok/hkBuiltinTypes.h"
#include "middleware/havok/hkStaticInit.h"
#include "middleware/havok/hkClassTypes.h"
#include "middleware/havok/hkColor.h"
#include "middleware/havok/hkTrivialVirtuals.h"
#include <cstring>

namespace hk {

namespace reflect {
extern const Class hkAlignSceneToNodeOptionsClass;
extern const Class hkIndexedTransformSetClass;
extern const Class hkLocalFrameClass;
extern const Class hkLocalFrameGroupClass;
extern const Class hkMemoryMeshBodyClass;
extern const Class hkMemoryMeshTextureClass;
extern const Class hkMemoryMeshVertexBufferClass;
extern const Class hkMemoryResourceContainerClass;
extern const Class hkMemoryResourceHandleClass;
extern const Class hkMemoryResourceHandleExternalLinkClass;
extern const Class hkMeshBoneIndexMappingClass;
extern const Class hkMoppBvTreeShapeBaseClass;
extern const Class hkMultipleVertexBufferElementInfoClass;
extern const Class hkMultipleVertexBufferLockedElementClass;
extern const Class hkMultipleVertexBufferVertexBufferInfoClass;
extern const Class hkRefCountedPropertiesClass;
extern const Class hkRefCountedPropertiesEntryClass;
extern const Class hkResourceBaseClass;
extern const Class hkResourceContainerClass;
extern const Class hkResourceHandleClass;
extern const Class hkSimpleLocalFrameClass;
extern const Class hkSkinnedMeshShapeClass;
extern const Class hkSkinnedMeshShapeBoneSectionClass;
extern const Class hkSkinnedMeshShapePartClass;
extern const Class hkaAnimationBindingClass;
extern const Class hkaFootstepAnalysisInfoClass;
extern const Class hkaFootstepAnalysisInfoContainerClass;
extern const Class hkaMeshBindingClass;
extern const Class hkaMeshBindingMappingClass;
extern const Class hkaPredictiveCompressedAnimationClass;
extern const Class hkaPredictiveCompressedAnimationTrackCompressionParamsClass;
extern const Class hkaRagdollInstanceClass;
extern const Class hkaSkeletonClass;
extern const Class hkaSkeletonLocalFrameOnBoneClass;
extern const Class hkaSkeletonMapperClass;
extern const Class hkcdShapeDispatchTypeClass;
extern const Class hkcdShapeInfoCodecTypeClass;
extern const Class hkcdShapeTypeClass;
extern const Class hkp2dAngConstraintAtomClass;
extern const Class hkpAngConstraintAtomClass;
extern const Class hkpAngFrictionConstraintAtomClass;
extern const Class hkpAngLimitConstraintAtomClass;
extern const Class hkpAngMotorConstraintAtomClass;
extern const Class hkpAngularDashpotActionClass;
extern const Class hkpBallSocketConstraintAtomClass;
extern const Class hkpBoxShapeClass;
extern const Class hkpBreakableConstraintDataClass;
extern const Class hkpBreakableMultiMaterialInverseMappingClass;
extern const Class hkpBreakableMultiMaterialInverseMappingDescriptorClass;
extern const Class hkpBvCompressedMeshShapeClass;
extern const Class hkpBvShapeClass;
extern const Class hkpCachingShapePhantomClass;
extern const Class hkpCapsuleShapeClass;
extern const Class hkpCenterOfMassChangerModifierConstraintAtomClass;
extern const Class hkpCogWheelConstraintAtomClass;
extern const Class hkpCompressedMeshShapeClass;
extern const Class hkpCompressedMeshShapeBigTriangleClass;
extern const Class hkpCompressedMeshShapeChunkClass;
extern const Class hkpCompressedMeshShapeConvexPieceClass;
extern const Class hkpConeLimitConstraintAtomClass;
extern const Class hkpConstraintChainInstanceClass;
extern const Class hkpConstraintChainInstanceActionClass;
extern const Class hkpConstraintInstanceClass;
extern const Class hkpConstraintInstanceSmallArraySerializeOverrideTypeClass;
extern const Class hkpConvexListShapeClass;
extern const Class hkpConvexPieceMeshShapeClass;
extern const Class hkpConvexTransformShapeClass;
extern const Class hkpConvexTranslateShapeClass;
extern const Class hkpConvexVerticesShapeClass;
extern const Class hkpCylinderShapeClass;
extern const Class hkpDashpotActionClass;
extern const Class hkpEntityClass;
extern const Class hkpEntityExtendedListenersClass;
extern const Class hkpEntitySmallArraySerializeOverrideTypeClass;
extern const Class hkpEntitySpuCollisionCallbackClass;
extern const Class hkpExtendedMeshShapeClass;
extern const Class hkpExtendedMeshShapeShapesSubpartClass;
extern const Class hkpExtendedMeshShapeSubpartClass;
extern const Class hkpExtendedMeshShapeTrianglesSubpartClass;
extern const Class hkpFastMeshShapeClass;
extern const Class hkpGenericConstraintDataClass;
extern const Class hkpLinConstraintAtomClass;
extern const Class hkpLinFrictionConstraintAtomClass;
extern const Class hkpLinLimitConstraintAtomClass;
extern const Class hkpLinMotorConstraintAtomClass;
extern const Class hkpLinSoftConstraintAtomClass;
extern const Class hkpListShapeClass;
extern const Class hkpListShapeChildInfoClass;
extern const Class hkpMalleableConstraintDataClass;
extern const Class hkpMassChangerModifierConstraintAtomClass;
extern const Class hkpMeshShapeClass;
extern const Class hkpMeshShapeSubpartClass;
extern const Class hkpMoppBvTreeShapeClass;
extern const Class hkpMotorActionClass;
extern const Class hkpMouseSpringActionClass;
extern const Class hkpMultiRayShapeClass;
extern const Class hkpMultiRayShapeRayClass;
extern const Class hkpMultiSphereShapeClass;
extern const Class hkpOverwritePivotConstraintAtomClass;
extern const Class hkpPhysicsSystemClass;
extern const Class hkpPhysicsSystemWithContactsClass;
extern const Class hkpPlaneShapeClass;
extern const Class hkpPoweredChainDataClass;
extern const Class hkpPoweredChainDataConstraintInfoClass;
extern const Class hkpPulleyConstraintAtomClass;
extern const Class hkpRackAndPinionConstraintAtomClass;
extern const Class hkpRagdollMotorConstraintAtomClass;
extern const Class hkpReorientActionClass;
extern const Class hkpRigidBodyClass;
extern const Class hkpSampledHeightFieldShapeClass;
extern const Class hkpSampledHeightFieldShapeCoarseMinMaxLevelClass;
extern const Class hkpSerializedAgentNnEntryClass;
extern const Class hkpSerializedSubTrack1nInfoClass;
extern const Class hkpSerializedTrack1nInfoClass;
extern const Class hkpSetLocalRotationsConstraintAtomClass;
extern const Class hkpSetLocalTransformsConstraintAtomClass;
extern const Class hkpSetLocalTranslationsConstraintAtomClass;
extern const Class hkpSetupStabilizationAtomClass;
extern const Class hkpSimpleMeshShapeClass;
extern const Class hkpSimpleMeshShapeTriangleClass;
extern const Class hkpSimpleShapePhantomClass;
extern const Class hkpSimpleShapePhantomCollisionDetailClass;
extern const Class hkpSphereShapeClass;
extern const Class hkpStaticCompoundShapeClass;
extern const Class hkpStaticCompoundShapeInstanceClass;
extern const Class hkpStiffSpringChainDataClass;
extern const Class hkpStiffSpringChainDataConstraintInfoClass;
extern const Class hkpStiffSpringConstraintAtomClass;
extern const Class hkpStorageExtendedMeshShapeClass;
extern const Class hkpStorageExtendedMeshShapeMaterialClass;
extern const Class hkpStorageExtendedMeshShapeMeshSubpartStorageClass;
extern const Class hkpStorageExtendedMeshShapeShapeSubpartStorageClass;
extern const Class hkpStorageMeshShapeClass;
extern const Class hkpStorageMeshShapeSubpartStorageClass;
extern const Class hkpStorageSampledHeightFieldShapeClass;
extern const Class hkpTransformShapeClass;
extern const Class hkpTriSampledHeightFieldBvTreeShapeClass;
extern const Class hkpTriSampledHeightFieldCollectionClass;
extern const Class hkpTriangleShapeClass;
extern const Class hkpTwistLimitConstraintAtomClass;
extern const Class hkpVehicleInstanceClass;
extern const Class hkpVehicleInstanceWheelInfoClass;
extern const Class hkpWorldClass;
extern const Class hkpWorldCinfoClass;
extern const Class hkxEnvironmentClass;
extern const Class hkxEnvironmentVariableClass;
extern const Class hkxMaterialClass;
extern const Class hkxMaterialEffectClass;
extern const Class hkxMaterialPropertyClass;
extern const Class hkxMaterialShaderClass;
extern const Class hkxMaterialShaderSetClass;
extern const Class hkxMaterialTextureStageClass;
extern const Class hkxMeshClass;
extern const Class hkxMeshUserChannelInfoClass;
extern const Class hkxNodeClass;
extern const Class hkxNodeAnnotationDataClass;
extern const Class hkxNodeSelectionSetClass;
extern const Class hkxSceneClass;
extern const Class hkxTextureFileClass;
extern const Class hkxTextureInplaceClass;
extern const Class hkxVertexBufferClass;
extern const Class hkxVertexBufferVertexDataClass;
extern const Class hkpBallGunClass;
extern const Class hkpFirstPersonGunClass;
extern const Class hkpGravityGunClass;
extern const Class hkpMountedBallGunClass;
extern const Class hkpProjectileGunClass;
extern const Class hkpSpringActionClass;
extern const Class hkpTriggerVolumeClass;
extern const Class hkpTriggerVolumeEventInfoClass;
} // namespace reflect

using reflect::hkReferencedObjectClass;
using reflect::hkBaseObjectClass;

// @func 0x007CB114 _GLOBAL__I_hkLocalFrame (static init: hkLocalFrameClass, hkLocalFrameGroupClass, hkSimpleLocalFrameClass, hkLocalFrameGroupTypeInfo, hkSimpleLocalFrameTypeInfo)
const Class reflect::hkLocalFrameClass = Class("hkLocalFrame", &reflect::hkReferencedObjectClass, 8, nullptr, 0, nullptr, 0, nullptr, 0, nullptr, nullptr, 0, 0);
const Class reflect::hkLocalFrameGroupClass = Class("hkLocalFrameGroup", &reflect::hkReferencedObjectClass, 12, nullptr, 0, nullptr, 0, nullptr, 0, nullptr, nullptr, 0, 0);
const Class reflect::hkSimpleLocalFrameClass = Class("hkSimpleLocalFrame", &reflect::hkLocalFrameClass, 112, nullptr, 0, nullptr, 0, nullptr, 0, nullptr, nullptr, 0, 0);
const TypeInfoRecord hkLocalFrameGroupTypeInfo = {"hkLocalFrameGroup", "!hkLocalFrameGroup", FinishKind::RestoreVtable, CleanupKind::Virtual, nullptr, 12};
const TypeInfoRecord hkSimpleLocalFrameTypeInfo = {"hkSimpleLocalFrame", "!hkSimpleLocalFrame", FinishKind::RestoreVtable, CleanupKind::Virtual, nullptr, 112};

// @func 0x007CBE7C _GLOBAL__I_hkRefCountedPropertiesEntry (static init: hkRefCountedPropertiesEntryClass, hkRefCountedPropertiesClass, hkRefCountedPropertiesEntryTypeInfo, hkRefCountedPropertiesTypeInfo)
const Class reflect::hkRefCountedPropertiesEntryClass = Class("hkRefCountedPropertiesEntry", nullptr, 8, nullptr, 0, nullptr, 0, nullptr, 0, nullptr, nullptr, 0, 0);
const Class reflect::hkRefCountedPropertiesClass = Class("hkRefCountedProperties", &reflect::hkReferencedObjectClass, 20, nullptr, 0, nullptr, 0, nullptr, 0, nullptr, nullptr, 0, 0);
const TypeInfoRecord hkRefCountedPropertiesEntryTypeInfo = {"hkRefCountedPropertiesEntry", "!hkRefCountedProperties::Entry", FinishKind::NoFixup, CleanupKind::Function, &cleanupReferenceStruct, 8};
const TypeInfoRecord hkRefCountedPropertiesTypeInfo = {"hkRefCountedProperties", "!hkRefCountedProperties", FinishKind::ViaConstructor, CleanupKind::Virtual, nullptr, 20};

// @func 0x007D4638 _GLOBAL__I_hkBaseObject (static init: hkBaseObjectTypeInfo, hkReferencedObjectLockSingleton)
const TypeInfoRecord hkBaseObjectTypeInfo = {"hkBaseObject", "!hkBaseObject", FinishKind::NoFixup, CleanupKind::Trivial, nullptr, 8};
const SingletonRecord hkReferencedObjectLockSingleton = {"hkReferencedObjectLock", true};

// @func 0x007DD54C _GLOBAL__I_hkDummySingleton (static init: hkDummySingletonSingleton)
const SingletonRecord hkDummySingletonSingleton = {"hkDummySingleton", true};

// @func 0x0085EC64 _GLOBAL__I_hkDebugDisplay (static init: hkDebugDisplaySingleton)
const SingletonRecord hkDebugDisplaySingleton = {"hkDebugDisplay", true};

// @func 0x007DE490 _GLOBAL__I_hkError (static init: hkErrorSingleton)
const SingletonRecord hkErrorSingleton = {"hkError", false};

// @func 0x007DE69C _GLOBAL__I_hkFileSystem (static init: hkFileSystemSingleton)
const SingletonRecord hkFileSystemSingleton = {"hkFileSystem", false};

// @func 0x007E1928 _GLOBAL__I_hkStackTracer (static init: hkStackTracerSingleton)
const SingletonRecord hkStackTracerSingleton = {"hkStackTracer", false};

// @func 0x007ED878 _GLOBAL__I_hkSemaphoreBusyAllocator (static init: hkSemaphoreBusyAllocatorSingleton)
const SingletonRecord hkSemaphoreBusyAllocatorSingleton = {"hkSemaphoreBusyAllocator", true};

// @func 0x007FEC30 _GLOBAL__I_hkResourceBase (static init: hkResourceBaseClass, hkResourceHandleClass, hkResourceContainerClass, hkMemoryResourceHandleExternalLinkClass, hkMemoryResourceHandleClass, hkMemoryResourceContainerClass, hkMemoryResourceHandleExternalLinkTypeInfo, hkMemoryResourceHandleTypeInfo, hkMemoryResourceContainerTypeInfo)
const Class reflect::hkResourceBaseClass = Class("hkResourceBase", &reflect::hkReferencedObjectClass, 8, nullptr, 0, nullptr, 0, nullptr, 0, nullptr, nullptr, 0, 0);
const Class reflect::hkResourceHandleClass = Class("hkResourceHandle", &reflect::hkResourceBaseClass, 8, nullptr, 0, nullptr, 0, nullptr, 0, nullptr, nullptr, 0, 0);
const Class reflect::hkResourceContainerClass = Class("hkResourceContainer", &reflect::hkResourceBaseClass, 8, nullptr, 0, nullptr, 0, nullptr, 0, nullptr, nullptr, 0, 0);
const Class reflect::hkMemoryResourceHandleExternalLinkClass = Class("hkMemoryResourceHandleExternalLink", nullptr, 8, nullptr, 0, nullptr, 0, nullptr, 0, nullptr, nullptr, 0, 0);
const Class reflect::hkMemoryResourceHandleClass = Class("hkMemoryResourceHandle", &reflect::hkResourceHandleClass, 28, nullptr, 0, nullptr, 0, nullptr, 0, nullptr, nullptr, 0, 0);
const Class reflect::hkMemoryResourceContainerClass = Class("hkMemoryResourceContainer", &reflect::hkResourceContainerClass, 40, nullptr, 0, nullptr, 0, nullptr, 0, nullptr, nullptr, 0, 0);
const TypeInfoRecord hkMemoryResourceHandleExternalLinkTypeInfo = {"hkMemoryResourceHandleExternalLink", "!hkMemoryResourceHandle::ExternalLink", FinishKind::NoFixup, CleanupKind::Function, &cleanupTwoStringStruct, 8};
const TypeInfoRecord hkMemoryResourceHandleTypeInfo = {"hkMemoryResourceHandle", "!hkMemoryResourceHandle", FinishKind::ViaConstructor, CleanupKind::Virtual, nullptr, 28};
const TypeInfoRecord hkMemoryResourceContainerTypeInfo = {"hkMemoryResourceContainer", "!hkMemoryResourceContainer", FinishKind::ViaConstructor, CleanupKind::Virtual, nullptr, 40};

// @func 0x00807CAC _GLOBAL__I_hkVersionPatchManager (static init: hkVersionPatchManagerSingleton)
const SingletonRecord hkVersionPatchManagerSingleton = {"hkVersionPatchManager", true};

// @func 0x0084AB50 _GLOBAL__I_hkSerializeDeprecated (static init: hkSerializeDeprecatedSingleton)
const SingletonRecord hkSerializeDeprecatedSingleton = {"hkSerializeDeprecated", true};

// @func 0x00854C08 _GLOBAL__I_hkAlignSceneToNodeOptions (static init: hkAlignSceneToNodeOptionsClass, hkAlignSceneToNodeOptionsTypeInfo)
const Class reflect::hkAlignSceneToNodeOptionsClass = Class("hkAlignSceneToNodeOptions", &reflect::hkReferencedObjectClass, 24, nullptr, 0, nullptr, 0, nullptr, 0, nullptr, nullptr, 0, 0);
const TypeInfoRecord hkAlignSceneToNodeOptionsTypeInfo = {"hkAlignSceneToNodeOptions", "!hkAlignSceneToNodeOptions", FinishKind::ViaConstructor, CleanupKind::Virtual, nullptr, 24};

// @func 0x0085587C _GLOBAL__I_hkxAttributeGroup (static init: hkxAttributeGroupClass, hkxAttributeGroupTypeInfo)
void cleanupAttributeGroup(void* obj);
const Class hkxAttributeGroupClass = Class("hkxAttributeGroup", nullptr, 16, nullptr, 0, nullptr, 0, nullptr, 0, nullptr, nullptr, 0, 0);
const TypeInfoRecord hkxAttributeGroupTypeInfo = {"hkxAttributeGroup", "!hkxAttributeGroup", FinishKind::ViaConstructor, CleanupKind::Function, &cleanupAttributeGroup, 16};

// @func 0x0085A2BC _GLOBAL__I_hkxSparselyAnimatedString (static init: hkxSparselyAnimatedStringClass, hkxSparselyAnimatedStringTypeInfo)
const Class hkxSparselyAnimatedStringClass = Class("hkxSparselyAnimatedString", &reflect::hkReferencedObjectClass, 32, nullptr, 0, nullptr, 0, nullptr, 0, nullptr, nullptr, 0, 0);
const TypeInfoRecord hkxSparselyAnimatedStringTypeInfo = {"hkxSparselyAnimatedString", "!hkxSparselyAnimatedString", FinishKind::RestoreVtable, CleanupKind::Virtual, nullptr, 32};

// @func 0x00855E54 _GLOBAL__I_hkxBlobMeshShape (static init: hkxBlobMeshShapeClass, hkxBlobMeshShapeTypeInfo)
const TypeInfoRecord hkxBlobMeshShapeTypeInfo = {"hkxBlobMeshShape", "!hkxBlobMeshShape", FinishKind::RestoreVtable, CleanupKind::Virtual, nullptr, 32};

// @func 0x00856A44 _GLOBAL__I_hkxEnvironmentVariable (static init: hkxEnvironmentVariableClass, hkxEnvironmentClass, hkxEnvironmentVariableTypeInfo, hkxEnvironmentTypeInfo)
const Class reflect::hkxEnvironmentVariableClass = Class("hkxEnvironmentVariable", nullptr, 8, nullptr, 0, nullptr, 0, nullptr, 0, nullptr, nullptr, 0, 0);
const Class reflect::hkxEnvironmentClass = Class("hkxEnvironment", &reflect::hkReferencedObjectClass, 20, nullptr, 0, nullptr, 0, nullptr, 0, nullptr, nullptr, 0, 0);
const TypeInfoRecord hkxEnvironmentVariableTypeInfo = {"hkxEnvironmentVariable", "!hkxEnvironment::Variable", FinishKind::NoFixup, CleanupKind::Function, &cleanupTwoStringStruct, 8};
const TypeInfoRecord hkxEnvironmentTypeInfo = {"hkxEnvironment", "!hkxEnvironment", FinishKind::ViaConstructor, CleanupKind::Virtual, nullptr, 20};

// @func 0x00857354 _GLOBAL__I_hkxMaterialEffect (static init: hkxMaterialEffectClass, hkxMaterialEffectTypeInfo)
// The original also copied 1 member-class pointers into its reflection member tables;
// the port records carry no member tables.
const Class reflect::hkxMaterialEffectClass = Class("hkxMaterialEffect", &reflect::hkReferencedObjectClass, 28, nullptr, 0, nullptr, 0, nullptr, 0, nullptr, nullptr, 0, 0);
const TypeInfoRecord hkxMaterialEffectTypeInfo = {"hkxMaterialEffect", "!hkxMaterialEffect", FinishKind::RestoreVtable, CleanupKind::Virtual, nullptr, 28};

// @func 0x00857674 _GLOBAL__I_hkxMaterialTextureStage (static init: hkxMaterialTextureStageClass, hkxMaterialPropertyClass, hkxMaterialClass, hkxMaterialTextureStageTypeInfo, hkxMaterialPropertyTypeInfo, hkxMaterialTypeInfo)
// The original also copied 1 member-class pointers into its reflection member tables;
// the port records carry no member tables.
const Class reflect::hkxMaterialTextureStageClass = Class("hkxMaterialTextureStage", nullptr, 12, nullptr, 0, nullptr, 0, nullptr, 0, nullptr, nullptr, 0, 0);
const Class reflect::hkxMaterialPropertyClass = Class("hkxMaterialProperty", nullptr, 8, nullptr, 0, nullptr, 0, nullptr, 0, nullptr, nullptr, 0, 0);
const Class reflect::hkxMaterialClass = Class("hkxMaterial", nullptr, 144, nullptr, 0, nullptr, 0, nullptr, 0, nullptr, nullptr, 0, 0);
const TypeInfoRecord hkxMaterialTextureStageTypeInfo = {"hkxMaterialTextureStage", "!hkxMaterial::TextureStage", FinishKind::NoFixup, CleanupKind::Function, &cleanupReferenceStruct, 12};
const TypeInfoRecord hkxMaterialPropertyTypeInfo = {"hkxMaterialProperty", "!hkxMaterial::Property", FinishKind::NoFixup, CleanupKind::Trivial, nullptr, 8};
const TypeInfoRecord hkxMaterialTypeInfo = {"hkxMaterial", "!hkxMaterial", FinishKind::RestoreVtable, CleanupKind::Virtual, nullptr, 144};

// @func 0x00857AAC _GLOBAL__I_hkxMaterialShader (static init: hkxMaterialShaderClass, hkxMaterialShaderTypeInfo)
// The original also copied 1 member-class pointers into its reflection member tables;
// the port records carry no member tables.
const Class reflect::hkxMaterialShaderClass = Class("hkxMaterialShader", &reflect::hkReferencedObjectClass, 40, nullptr, 0, nullptr, 0, nullptr, 0, nullptr, nullptr, 0, 0);
const TypeInfoRecord hkxMaterialShaderTypeInfo = {"hkxMaterialShader", "!hkxMaterialShader", FinishKind::RestoreVtable, CleanupKind::Virtual, nullptr, 40};

// @func 0x00857BD8 _GLOBAL__I_hkxMaterialShaderSet (static init: hkxMaterialShaderSetClass, hkxMaterialShaderSetTypeInfo)
const Class reflect::hkxMaterialShaderSetClass = Class("hkxMaterialShaderSet", &reflect::hkReferencedObjectClass, 20, nullptr, 0, nullptr, 0, nullptr, 0, nullptr, nullptr, 0, 0);
const TypeInfoRecord hkxMaterialShaderSetTypeInfo = {"hkxMaterialShaderSet", "!hkxMaterialShaderSet", FinishKind::ViaConstructor, CleanupKind::Virtual, nullptr, 20};

// @func 0x00857F00 _GLOBAL__I_hkxMeshUserChannelInfo (static init: hkxMeshUserChannelInfoClass, hkxMeshClass, hkxMeshUserChannelInfoTypeInfo, hkxMeshTypeInfo)
const Class reflect::hkxMeshUserChannelInfoClass = Class("hkxMeshUserChannelInfo", nullptr, 28, nullptr, 0, nullptr, 0, nullptr, 0, nullptr, nullptr, 0, 0);
const Class reflect::hkxMeshClass = Class("hkxMesh", &reflect::hkReferencedObjectClass, 32, nullptr, 0, nullptr, 0, nullptr, 0, nullptr, nullptr, 0, 0);
const TypeInfoRecord hkxMeshUserChannelInfoTypeInfo = {"hkxMeshUserChannelInfo", "!hkxMesh::UserChannelInfo", FinishKind::RestoreVtable, CleanupKind::Virtual, nullptr, 28};
const TypeInfoRecord hkxMeshTypeInfo = {"hkxMesh", "!hkxMesh", FinishKind::ViaConstructor, CleanupKind::Virtual, nullptr, 32};

// @func 0x0085886C _GLOBAL__I_hkxNodeAnnotationData (static init: hkxNodeAnnotationDataClass, hkxNodeClass, hkxNodeAnnotationDataTypeInfo, hkxNodeTypeInfo)
const Class reflect::hkxNodeAnnotationDataClass = Class("hkxNodeAnnotationData", nullptr, 8, nullptr, 0, nullptr, 0, nullptr, 0, nullptr, nullptr, 0, 0);
const Class reflect::hkxNodeClass = Class("hkxNode", nullptr, 72, nullptr, 0, nullptr, 0, nullptr, 0, nullptr, nullptr, 0, 0);
const TypeInfoRecord hkxNodeAnnotationDataTypeInfo = {"hkxNodeAnnotationData", "!hkxNode::AnnotationData", FinishKind::NoFixup, CleanupKind::Function, &cleanupValueAndStringStruct, 8};
const TypeInfoRecord hkxNodeTypeInfo = {"hkxNode", "!hkxNode", FinishKind::RestoreVtable, CleanupKind::Virtual, nullptr, 72};

// @func 0x00858C80 _GLOBAL__I_hkxNodeSelectionSet (static init: hkxNodeSelectionSetClass, hkxNodeSelectionSetTypeInfo)
const Class reflect::hkxNodeSelectionSetClass = Class("hkxNodeSelectionSet", nullptr, 36, nullptr, 0, nullptr, 0, nullptr, 0, nullptr, nullptr, 0, 0);
const TypeInfoRecord hkxNodeSelectionSetTypeInfo = {"hkxNodeSelectionSet", "!hkxNodeSelectionSet", FinishKind::RestoreVtable, CleanupKind::Virtual, nullptr, 36};

// @func 0x00858E50 _GLOBAL__I_hkxScene (static init: hkxSceneClass, hkxSceneTypeInfo)
const Class reflect::hkxSceneClass = Class("hkxScene", &reflect::hkReferencedObjectClass, 176, nullptr, 0, nullptr, 0, nullptr, 0, nullptr, nullptr, 0, 0);
const TypeInfoRecord hkxSceneTypeInfo = {"hkxScene", "!hkxScene", FinishKind::RestoreVtable, CleanupKind::Virtual, nullptr, 176};

// @func 0x0085A890 _GLOBAL__I_hkxTextureFile (static init: hkxTextureFileClass, hkxTextureFileTypeInfo)
const Class reflect::hkxTextureFileClass = Class("hkxTextureFile", &reflect::hkReferencedObjectClass, 20, nullptr, 0, nullptr, 0, nullptr, 0, nullptr, nullptr, 0, 0);
const TypeInfoRecord hkxTextureFileTypeInfo = {"hkxTextureFile", "!hkxTextureFile", FinishKind::RestoreVtable, CleanupKind::Virtual, nullptr, 20};

// @func 0x0085AC18 _GLOBAL__I_hkxTextureInplace (static init: hkxTextureInplaceClass, hkxTextureInplaceTypeInfo)
const Class reflect::hkxTextureInplaceClass = Class("hkxTextureInplace", &reflect::hkReferencedObjectClass, 32, nullptr, 0, nullptr, 0, nullptr, 0, nullptr, nullptr, 0, 0);
const TypeInfoRecord hkxTextureInplaceTypeInfo = {"hkxTextureInplace", "!hkxTextureInplace", FinishKind::RestoreVtable, CleanupKind::Virtual, nullptr, 32};

// @func 0x0085B2BC _GLOBAL__I_hkxVertexBufferVertexData (static init: hkxVertexBufferVertexDataClass, hkxVertexBufferClass, hkxVertexBufferVertexDataTypeInfo, hkxVertexBufferTypeInfo)
const Class reflect::hkxVertexBufferVertexDataClass = Class("hkxVertexBufferVertexData", nullptr, 84, nullptr, 0, nullptr, 0, nullptr, 0, nullptr, nullptr, 0, 0);
const Class reflect::hkxVertexBufferClass = Class("hkxVertexBuffer", &reflect::hkReferencedObjectClass, 104, nullptr, 0, nullptr, 0, nullptr, 0, nullptr, nullptr, 0, 0);
const TypeInfoRecord hkxVertexBufferVertexDataTypeInfo = {"hkxVertexBufferVertexData", "!hkxVertexBuffer::VertexData", FinishKind::NoFixup, CleanupKind::Custom, nullptr, 84};
const TypeInfoRecord hkxVertexBufferTypeInfo = {"hkxVertexBuffer", "!hkxVertexBuffer", FinishKind::ViaConstructor, CleanupKind::Virtual, nullptr, 104};

// @func 0x0087AB68 _GLOBAL__I_hkpBoxShape (static init: hkpBoxShapeClass, hkpBoxShapeTypeInfo)
const Class reflect::hkpBoxShapeClass = Class("hkpBoxShape", &reflect::hkpConvexShapeClass, 48, nullptr, 0, nullptr, 0, nullptr, 0, nullptr, nullptr, 0, 0);
const TypeInfoRecord hkpBoxShapeTypeInfo = {"hkpBoxShape", "!hkpBoxShape", FinishKind::ViaConstructor, CleanupKind::Virtual, nullptr, 48};

// @func 0x0087AD9C _GLOBAL__I_hkpBvShape (static init: hkpBvShapeClass, hkpBvShapeTypeInfo)
const Class reflect::hkpBvShapeClass = Class("hkpBvShape", &reflect::hkpShapeClass, 28, nullptr, 0, nullptr, 0, nullptr, 0, nullptr, nullptr, 0, 0);
const TypeInfoRecord hkpBvShapeTypeInfo = {"hkpBvShape", "!hkpBvShape", FinishKind::ViaConstructor, CleanupKind::Virtual, nullptr, 28};

// @func 0x0087AFD0 _GLOBAL__I_hkpCapsuleShape (static init: hkpCapsuleShapeClass, hkpCapsuleShapeTypeInfo)
const Class reflect::hkpCapsuleShapeClass = Class("hkpCapsuleShape", &reflect::hkpConvexShapeClass, 64, nullptr, 0, nullptr, 0, nullptr, 0, nullptr, nullptr, 0, 0);
const TypeInfoRecord hkpCapsuleShapeTypeInfo = {"hkpCapsuleShape", "!hkpCapsuleShape", FinishKind::ViaConstructor, CleanupKind::Virtual, nullptr, 64};

// @func 0x0087B9B4 _GLOBAL__I_hkpCompressedMeshShapeChunk (static init: hkpCompressedMeshShapeChunkClass, hkpCompressedMeshShapeBigTriangleClass, hkpCompressedMeshShapeConvexPieceClass, hkpCompressedMeshShapeClass, hkpCompressedMeshShapeChunkTypeInfo, hkpCompressedMeshShapeBigTriangleTypeInfo, hkpCompressedMeshShapeConvexPieceTypeInfo, hkpCompressedMeshShapeTypeInfo)
// The original also copied 2 member-class pointers into its reflection member tables;
// the port records carry no member tables.
const Class reflect::hkpCompressedMeshShapeChunkClass = Class("hkpCompressedMeshShapeChunk", nullptr, 80, nullptr, 0, nullptr, 0, nullptr, 0, nullptr, nullptr, 0, 0);
const Class reflect::hkpCompressedMeshShapeBigTriangleClass = Class("hkpCompressedMeshShapeBigTriangle", nullptr, 16, nullptr, 0, nullptr, 0, nullptr, 0, nullptr, nullptr, 0, 0);
const Class reflect::hkpCompressedMeshShapeConvexPieceClass = Class("hkpCompressedMeshShapeConvexPiece", nullptr, 32, nullptr, 0, nullptr, 0, nullptr, 0, nullptr, nullptr, 0, 0);
const Class reflect::hkpCompressedMeshShapeClass = Class("hkpCompressedMeshShape", &reflect::hkpShapeCollectionClass, 224, nullptr, 0, nullptr, 0, nullptr, 0, nullptr, nullptr, 0, 0);
const TypeInfoRecord hkpCompressedMeshShapeChunkTypeInfo = {"hkpCompressedMeshShapeChunk", "!hkpCompressedMeshShape::Chunk", FinishKind::NoFixup, CleanupKind::Custom, nullptr, 80};
const TypeInfoRecord hkpCompressedMeshShapeBigTriangleTypeInfo = {"hkpCompressedMeshShapeBigTriangle", "!hkpCompressedMeshShape::BigTriangle", FinishKind::None, CleanupKind::Trivial, nullptr, 16};
const TypeInfoRecord hkpCompressedMeshShapeConvexPieceTypeInfo = {"hkpCompressedMeshShapeConvexPiece", "!hkpCompressedMeshShape::ConvexPiece", FinishKind::NoFixup, CleanupKind::Custom, nullptr, 32};
const TypeInfoRecord hkpCompressedMeshShapeTypeInfo = {"hkpCompressedMeshShape", "!hkpCompressedMeshShape", FinishKind::ViaConstructor, CleanupKind::Virtual, nullptr, 224};

// @func 0x0087BDB4 _GLOBAL__I_hkpConvexListShape (static init: hkpConvexListShapeClass, hkpConvexListShapeTypeInfo)
const Class reflect::hkpConvexListShapeClass = Class("hkpConvexListShape", &reflect::hkpConvexShapeClass, 80, nullptr, 0, nullptr, 0, nullptr, 0, nullptr, nullptr, 0, 0);
const TypeInfoRecord hkpConvexListShapeTypeInfo = {"hkpConvexListShape", "!hkpConvexListShape", FinishKind::ViaConstructor, CleanupKind::Virtual, nullptr, 80};

// @func 0x0087BF04 _GLOBAL__I_hkpConvexPieceMeshShape (static init: hkpConvexPieceMeshShapeClass, hkpConvexPieceMeshShapeTypeInfo)
const Class reflect::hkpConvexPieceMeshShapeClass = Class("hkpConvexPieceMeshShape", &reflect::hkpShapeCollectionClass, 36, nullptr, 0, nullptr, 0, nullptr, 0, nullptr, nullptr, 0, 0);
const TypeInfoRecord hkpConvexPieceMeshShapeTypeInfo = {"hkpConvexPieceMeshShape", "!hkpConvexPieceMeshShape", FinishKind::ViaConstructor, CleanupKind::Virtual, nullptr, 36};

// @func 0x0087C158 _GLOBAL__I_hkpConvexTransformShape (static init: hkpConvexTransformShapeClass, hkpConvexTransformShapeTypeInfo)
const Class reflect::hkpConvexTransformShapeClass = Class("hkpConvexTransformShape", &reflect::hkpConvexTransformShapeBaseClass, 96, nullptr, 0, nullptr, 0, nullptr, 0, nullptr, nullptr, 0, 0);
const TypeInfoRecord hkpConvexTransformShapeTypeInfo = {"hkpConvexTransformShape", "!hkpConvexTransformShape", FinishKind::ViaConstructor, CleanupKind::Virtual, nullptr, 96};

// @func 0x0087C2A8 _GLOBAL__I_hkpConvexTranslateShape (static init: hkpConvexTranslateShapeClass, hkpConvexTranslateShapeTypeInfo)
const Class reflect::hkpConvexTranslateShapeClass = Class("hkpConvexTranslateShape", &reflect::hkpConvexTransformShapeBaseClass, 48, nullptr, 0, nullptr, 0, nullptr, 0, nullptr, nullptr, 0, 0);
const TypeInfoRecord hkpConvexTranslateShapeTypeInfo = {"hkpConvexTranslateShape", "!hkpConvexTranslateShape", FinishKind::ViaConstructor, CleanupKind::Virtual, nullptr, 48};

// @func 0x0087C540 _GLOBAL__I_hkpConvexVerticesShape (static init: hkpConvexVerticesShapeClass, hkpConvexVerticesShapeTypeInfo)
const Class reflect::hkpConvexVerticesShapeClass = Class("hkpConvexVerticesShape", &reflect::hkpConvexShapeClass, 112, nullptr, 0, nullptr, 0, nullptr, 0, nullptr, nullptr, 0, 0);
const TypeInfoRecord hkpConvexVerticesShapeTypeInfo = {"hkpConvexVerticesShape", "!hkpConvexVerticesShape", FinishKind::ViaConstructor, CleanupKind::Virtual, nullptr, 112};

// @func 0x0087C6A0 _GLOBAL__I_hkpCylinderShape (static init: hkpCylinderShapeClass, hkpCylinderShapeTypeInfo)
const Class reflect::hkpCylinderShapeClass = Class("hkpCylinderShape", &reflect::hkpConvexShapeClass, 96, nullptr, 0, nullptr, 0, nullptr, 0, nullptr, nullptr, 0, 0);
const TypeInfoRecord hkpCylinderShapeTypeInfo = {"hkpCylinderShape", "!hkpCylinderShape", FinishKind::ViaConstructor, CleanupKind::Virtual, nullptr, 96};

// @func 0x0087CBE8 _GLOBAL__I_hkpExtendedMeshShapeSubpart (static init: hkpExtendedMeshShapeSubpartClass, hkpExtendedMeshShapeTrianglesSubpartClass, hkpExtendedMeshShapeShapesSubpartClass, hkpExtendedMeshShapeClass, hkpExtendedMeshShapeSubpartTypeInfo, hkpExtendedMeshShapeTrianglesSubpartTypeInfo, hkpExtendedMeshShapeShapesSubpartTypeInfo, hkpExtendedMeshShapeTypeInfo)
// The original also copied 2 member-class pointers into its reflection member tables;
// the port records carry no member tables.
const Class reflect::hkpExtendedMeshShapeSubpartClass = Class("hkpExtendedMeshShapeSubpart", nullptr, 20, nullptr, 0, nullptr, 0, nullptr, 0, nullptr, nullptr, 0, 0);
const Class reflect::hkpExtendedMeshShapeTrianglesSubpartClass = Class("hkpExtendedMeshShapeTrianglesSubpart", &reflect::hkpExtendedMeshShapeSubpartClass, 112, nullptr, 0, nullptr, 0, nullptr, 0, nullptr, nullptr, 0, 0);
const Class reflect::hkpExtendedMeshShapeShapesSubpartClass = Class("hkpExtendedMeshShapeShapesSubpart", &reflect::hkpExtendedMeshShapeSubpartClass, 64, nullptr, 0, nullptr, 0, nullptr, 0, nullptr, nullptr, 0, 0);
const Class reflect::hkpExtendedMeshShapeClass = Class("hkpExtendedMeshShape", &reflect::hkpShapeCollectionClass, 240, nullptr, 0, nullptr, 0, nullptr, 0, nullptr, nullptr, 0, 0);
const TypeInfoRecord hkpExtendedMeshShapeSubpartTypeInfo = {"hkpExtendedMeshShapeSubpart", "!hkpExtendedMeshShape::Subpart", FinishKind::NoFixup, CleanupKind::Trivial, nullptr, 20};
const TypeInfoRecord hkpExtendedMeshShapeTrianglesSubpartTypeInfo = {"hkpExtendedMeshShapeTrianglesSubpart", "!hkpExtendedMeshShape::TrianglesSubpart", FinishKind::NoFixup, CleanupKind::Trivial, nullptr, 112};
const TypeInfoRecord hkpExtendedMeshShapeShapesSubpartTypeInfo = {"hkpExtendedMeshShapeShapesSubpart", "!hkpExtendedMeshShape::ShapesSubpart", FinishKind::ViaConstructor, CleanupKind::Function, &cleanupShapesSubpart, 64};
const TypeInfoRecord hkpExtendedMeshShapeTypeInfo = {"hkpExtendedMeshShape", "!hkpExtendedMeshShape", FinishKind::ViaConstructor, CleanupKind::Virtual, nullptr, 240};

// @func 0x0087D004 _GLOBAL__I_hkpStorageExtendedMeshShapeMaterial (static init: hkpStorageExtendedMeshShapeMaterialClass, hkpStorageExtendedMeshShapeMeshSubpartStorageClass, hkpStorageExtendedMeshShapeShapeSubpartStorageClass, hkpStorageExtendedMeshShapeClass, hkpStorageExtendedMeshShapeMaterialTypeInfo, hkpStorageExtendedMeshShapeMeshSubpartStorageTypeInfo, hkpStorageExtendedMeshShapeShapeSubpartStorageTypeInfo, hkpStorageExtendedMeshShapeTypeInfo)
const Class reflect::hkpStorageExtendedMeshShapeMaterialClass = Class("hkpStorageExtendedMeshShapeMaterial", &reflect::hkpMeshMaterialClass, 12, nullptr, 0, nullptr, 0, nullptr, 0, nullptr, nullptr, 0, 0);
const Class reflect::hkpStorageExtendedMeshShapeMeshSubpartStorageClass = Class("hkpStorageExtendedMeshShapeMeshSubpartStorage", &reflect::hkReferencedObjectClass, 104, nullptr, 0, nullptr, 0, nullptr, 0, nullptr, nullptr, 0, 0);
const Class reflect::hkpStorageExtendedMeshShapeShapeSubpartStorageClass = Class("hkpStorageExtendedMeshShapeShapeSubpartStorage", &reflect::hkReferencedObjectClass, 44, nullptr, 0, nullptr, 0, nullptr, 0, nullptr, nullptr, 0, 0);
const Class reflect::hkpStorageExtendedMeshShapeClass = Class("hkpStorageExtendedMeshShape", &reflect::hkpExtendedMeshShapeClass, 272, nullptr, 0, nullptr, 0, nullptr, 0, nullptr, nullptr, 0, 0);
const TypeInfoRecord hkpStorageExtendedMeshShapeMaterialTypeInfo = {"hkpStorageExtendedMeshShapeMaterial", "!hkpStorageExtendedMeshShape::Material", FinishKind::None, CleanupKind::Trivial, nullptr, 12};
const TypeInfoRecord hkpStorageExtendedMeshShapeMeshSubpartStorageTypeInfo = {"hkpStorageExtendedMeshShapeMeshSubpartStorage", "!hkpStorageExtendedMeshShape::MeshSubpartStorage", FinishKind::ViaConstructor, CleanupKind::Virtual, nullptr, 104};
const TypeInfoRecord hkpStorageExtendedMeshShapeShapeSubpartStorageTypeInfo = {"hkpStorageExtendedMeshShapeShapeSubpartStorage", "!hkpStorageExtendedMeshShape::ShapeSubpartStorage", FinishKind::ViaConstructor, CleanupKind::Virtual, nullptr, 44};
const TypeInfoRecord hkpStorageExtendedMeshShapeTypeInfo = {"hkpStorageExtendedMeshShape", "!hkpStorageExtendedMeshShape", FinishKind::ViaConstructor, CleanupKind::Virtual, nullptr, 272};

// @func 0x0087D5E4 _GLOBAL__I_hkpPlaneShape (static init: hkpPlaneShapeClass, hkpPlaneShapeTypeInfo)
const Class reflect::hkpPlaneShapeClass = Class("hkpPlaneShape", &reflect::hkpHeightFieldShapeClass, 64, nullptr, 0, nullptr, 0, nullptr, 0, nullptr, nullptr, 0, 0);
const TypeInfoRecord hkpPlaneShapeTypeInfo = {"hkpPlaneShape", "!hkpPlaneShape", FinishKind::ViaConstructor, CleanupKind::Virtual, nullptr, 64};

// @func 0x0087D8D4 _GLOBAL__I_hkpSampledHeightFieldShapeCoarseMinMaxLevel (static init: hkpSampledHeightFieldShapeCoarseMinMaxLevelClass, hkpSampledHeightFieldShapeClass, hkpSampledHeightFieldShapeCoarseMinMaxLevelTypeInfo, hkpSampledHeightFieldShapeTypeInfo)
// The original also copied 1 member-class pointers into its reflection member tables;
// the port records carry no member tables.
const Class reflect::hkpSampledHeightFieldShapeCoarseMinMaxLevelClass = Class("hkpSampledHeightFieldShapeCoarseMinMaxLevel", nullptr, 20, nullptr, 0, nullptr, 0, nullptr, 0, nullptr, nullptr, 0, 0);
const Class reflect::hkpSampledHeightFieldShapeClass = Class("hkpSampledHeightFieldShape", &reflect::hkpHeightFieldShapeClass, 128, nullptr, 0, nullptr, 0, nullptr, 0, nullptr, nullptr, 0, 0);
const TypeInfoRecord hkpSampledHeightFieldShapeCoarseMinMaxLevelTypeInfo = {"hkpSampledHeightFieldShapeCoarseMinMaxLevel", "!hkpSampledHeightFieldShape::CoarseMinMaxLevel", FinishKind::NoFixup, CleanupKind::Custom, nullptr, 20};
const TypeInfoRecord hkpSampledHeightFieldShapeTypeInfo = {"hkpSampledHeightFieldShape", "!hkpSampledHeightFieldShape", FinishKind::ViaConstructor, CleanupKind::Virtual, nullptr, 128};

// @func 0x0087DA74 _GLOBAL__I_hkpStorageSampledHeightFieldShape (static init: hkpStorageSampledHeightFieldShapeClass, hkpStorageSampledHeightFieldShapeTypeInfo)
const Class reflect::hkpStorageSampledHeightFieldShapeClass = Class("hkpStorageSampledHeightFieldShape", &reflect::hkpSampledHeightFieldShapeClass, 144, nullptr, 0, nullptr, 0, nullptr, 0, nullptr, nullptr, 0, 0);
const TypeInfoRecord hkpStorageSampledHeightFieldShapeTypeInfo = {"hkpStorageSampledHeightFieldShape", "!hkpStorageSampledHeightFieldShape", FinishKind::Custom, CleanupKind::Virtual, nullptr, 144};

// @func 0x0087DBA0 _GLOBAL__I_hkpTriSampledHeightFieldBvTreeShape (static init: hkpTriSampledHeightFieldBvTreeShapeClass, hkpTriSampledHeightFieldBvTreeShapeTypeInfo)
const Class reflect::hkpTriSampledHeightFieldBvTreeShapeClass = Class("hkpTriSampledHeightFieldBvTreeShape", &reflect::hkpBvTreeShapeClass, 48, nullptr, 0, nullptr, 0, nullptr, 0, nullptr, nullptr, 0, 0);
const TypeInfoRecord hkpTriSampledHeightFieldBvTreeShapeTypeInfo = {"hkpTriSampledHeightFieldBvTreeShape", "!hkpTriSampledHeightFieldBvTreeShape", FinishKind::ViaConstructor, CleanupKind::Virtual, nullptr, 48};

// @func 0x0087DCF0 _GLOBAL__I_hkpTriSampledHeightFieldCollection (static init: hkpTriSampledHeightFieldCollectionClass, hkpTriSampledHeightFieldCollectionTypeInfo)
const Class reflect::hkpTriSampledHeightFieldCollectionClass = Class("hkpTriSampledHeightFieldCollection", &reflect::hkpShapeCollectionClass, 64, nullptr, 0, nullptr, 0, nullptr, 0, nullptr, nullptr, 0, 0);
const TypeInfoRecord hkpTriSampledHeightFieldCollectionTypeInfo = {"hkpTriSampledHeightFieldCollection", "!hkpTriSampledHeightFieldCollection", FinishKind::ViaConstructor, CleanupKind::Virtual, nullptr, 64};

// @func 0x0087E0D0 _GLOBAL__I_hkpListShapeChildInfo (static init: hkpListShapeChildInfoClass, hkpListShapeClass, hkpListShapeChildInfoTypeInfo, hkpListShapeTypeInfo)
const Class reflect::hkpListShapeChildInfoClass = Class("hkpListShapeChildInfo", nullptr, 16, nullptr, 0, nullptr, 0, nullptr, 0, nullptr, nullptr, 0, 0);
const Class reflect::hkpListShapeClass = Class("hkpListShape", &reflect::hkpShapeCollectionClass, 112, nullptr, 0, nullptr, 0, nullptr, 0, nullptr, nullptr, 0, 0);
const TypeInfoRecord hkpListShapeChildInfoTypeInfo = {"hkpListShapeChildInfo", "!hkpListShape::ChildInfo", FinishKind::None, CleanupKind::Trivial, nullptr, 16};
const TypeInfoRecord hkpListShapeTypeInfo = {"hkpListShape", "!hkpListShape", FinishKind::ViaConstructor, CleanupKind::Virtual, nullptr, 112};

// @func 0x0087E2D0 _GLOBAL__I_hkpFastMeshShape (static init: hkpFastMeshShapeClass, hkpFastMeshShapeTypeInfo)
const Class reflect::hkpFastMeshShapeClass = Class("hkpFastMeshShape", &reflect::hkpMeshShapeClass, 96, nullptr, 0, nullptr, 0, nullptr, 0, nullptr, nullptr, 0, 0);
const TypeInfoRecord hkpFastMeshShapeTypeInfo = {"hkpFastMeshShape", "!hkpFastMeshShape", FinishKind::ViaConstructor, CleanupKind::Virtual, nullptr, 96};

// @func 0x0087E54C _GLOBAL__I_hkpMeshShapeSubpart (static init: hkpMeshShapeSubpartClass, hkpMeshShapeClass, hkpMeshShapeSubpartTypeInfo, hkpMeshShapeTypeInfo)
// The original also copied 3 member-class pointers into its reflection member tables;
// the port records carry no member tables.
const Class reflect::hkpMeshShapeSubpartClass = Class("hkpMeshShapeSubpart", nullptr, 56, nullptr, 0, nullptr, 0, nullptr, 0, nullptr, nullptr, 0, 0);
const Class reflect::hkpMeshShapeClass = Class("hkpMeshShape", &reflect::hkpShapeCollectionClass, 96, nullptr, 0, nullptr, 0, nullptr, 0, nullptr, nullptr, 0, 0);
const TypeInfoRecord hkpMeshShapeSubpartTypeInfo = {"hkpMeshShapeSubpart", "!hkpMeshShape::Subpart", FinishKind::None, CleanupKind::Trivial, nullptr, 56};
const TypeInfoRecord hkpMeshShapeTypeInfo = {"hkpMeshShape", "!hkpMeshShape", FinishKind::ViaConstructor, CleanupKind::Virtual, nullptr, 96};

// @func 0x0087E7B4 _GLOBAL__I_hkpStorageMeshShapeSubpartStorage (static init: hkpStorageMeshShapeSubpartStorageClass, hkpStorageMeshShapeClass, hkpStorageMeshShapeSubpartStorageTypeInfo, hkpStorageMeshShapeTypeInfo)
const Class reflect::hkpStorageMeshShapeSubpartStorageClass = Class("hkpStorageMeshShapeSubpartStorage", &reflect::hkReferencedObjectClass, 80, nullptr, 0, nullptr, 0, nullptr, 0, nullptr, nullptr, 0, 0);
const Class reflect::hkpStorageMeshShapeClass = Class("hkpStorageMeshShape", &reflect::hkpMeshShapeClass, 112, nullptr, 0, nullptr, 0, nullptr, 0, nullptr, nullptr, 0, 0);
const TypeInfoRecord hkpStorageMeshShapeSubpartStorageTypeInfo = {"hkpStorageMeshShapeSubpartStorage", "!hkpStorageMeshShape::SubpartStorage", FinishKind::ViaConstructor, CleanupKind::Virtual, nullptr, 80};
const TypeInfoRecord hkpStorageMeshShapeTypeInfo = {"hkpStorageMeshShape", "!hkpStorageMeshShape", FinishKind::ViaConstructor, CleanupKind::Virtual, nullptr, 112};

// @func 0x0087EA50 _GLOBAL__I_hkMoppBvTreeShapeBase (static init: hkMoppBvTreeShapeBaseClass, hkpMoppBvTreeShapeClass, hkpMoppBvTreeShapeTypeInfo)
const Class reflect::hkMoppBvTreeShapeBaseClass = Class("hkMoppBvTreeShapeBase", &reflect::hkpBvTreeShapeClass, 48, nullptr, 0, nullptr, 0, nullptr, 0, nullptr, nullptr, 0, 0);
const Class reflect::hkpMoppBvTreeShapeClass = Class("hkpMoppBvTreeShape", &reflect::hkMoppBvTreeShapeBaseClass, 64, nullptr, 0, nullptr, 0, nullptr, 0, nullptr, nullptr, 0, 0);
const TypeInfoRecord hkpMoppBvTreeShapeTypeInfo = {"hkpMoppBvTreeShape", "!hkpMoppBvTreeShape", FinishKind::Custom, CleanupKind::Virtual, nullptr, 64};

// @func 0x0087EC58 _GLOBAL__I_hkpMultiRayShapeRay (static init: hkpMultiRayShapeRayClass, hkpMultiRayShapeClass, hkpMultiRayShapeRayTypeInfo, hkpMultiRayShapeTypeInfo)
const Class reflect::hkpMultiRayShapeRayClass = Class("hkpMultiRayShapeRay", nullptr, 32, nullptr, 0, nullptr, 0, nullptr, 0, nullptr, nullptr, 0, 0);
const Class reflect::hkpMultiRayShapeClass = Class("hkpMultiRayShape", &reflect::hkpShapeClass, 32, nullptr, 0, nullptr, 0, nullptr, 0, nullptr, nullptr, 0, 0);
const TypeInfoRecord hkpMultiRayShapeRayTypeInfo = {"hkpMultiRayShapeRay", "!hkpMultiRayShape::Ray", FinishKind::None, CleanupKind::Trivial, nullptr, 32};
const TypeInfoRecord hkpMultiRayShapeTypeInfo = {"hkpMultiRayShape", "!hkpMultiRayShape", FinishKind::ViaConstructor, CleanupKind::Virtual, nullptr, 32};

// @func 0x0087ED84 _GLOBAL__I_hkpMultiSphereShape (static init: hkpMultiSphereShapeClass, hkpMultiSphereShapeTypeInfo)
const Class reflect::hkpMultiSphereShapeClass = Class("hkpMultiSphereShape", &reflect::hkpSphereRepShapeClass, 160, nullptr, 0, nullptr, 0, nullptr, 0, nullptr, nullptr, 0, 0);
const TypeInfoRecord hkpMultiSphereShapeTypeInfo = {"hkpMultiSphereShape", "!hkpMultiSphereShape", FinishKind::ViaConstructor, CleanupKind::Virtual, nullptr, 160};

// @func 0x0087F578 _GLOBAL__I_hkpShapeBase (static init: hkpShapeBaseClass, hkpShapeBaseTypeInfo)
const TypeInfoRecord hkpShapeBaseTypeInfo = {"hkpShapeBase", "!hkpShapeBase", FinishKind::ViaConstructor, CleanupKind::Virtual, nullptr, 12};

// @func 0x0087FE04 _GLOBAL__I_hkpShape (static init: hkpShapeClass, hkpShapeTypeInfo)
const TypeInfoRecord hkpShapeTypeInfo = {"hkpShape", "!hkpShape", FinishKind::ViaConstructor, CleanupKind::Virtual, nullptr, 16};

// @func 0x00880064 _GLOBAL__I_hkpSimpleMeshShapeTriangle (static init: hkpSimpleMeshShapeTriangleClass, hkpSimpleMeshShapeClass, hkpSimpleMeshShapeTriangleTypeInfo, hkpSimpleMeshShapeTypeInfo)
// The original also copied 1 member-class pointers into its reflection member tables;
// the port records carry no member tables.
const Class reflect::hkpSimpleMeshShapeTriangleClass = Class("hkpSimpleMeshShapeTriangle", nullptr, 16, nullptr, 0, nullptr, 0, nullptr, 0, nullptr, nullptr, 0, 0);
const Class reflect::hkpSimpleMeshShapeClass = Class("hkpSimpleMeshShape", &reflect::hkpShapeCollectionClass, 68, nullptr, 0, nullptr, 0, nullptr, 0, nullptr, nullptr, 0, 0);
const TypeInfoRecord hkpSimpleMeshShapeTriangleTypeInfo = {"hkpSimpleMeshShapeTriangle", "!hkpSimpleMeshShape::Triangle", FinishKind::None, CleanupKind::Trivial, nullptr, 16};
const TypeInfoRecord hkpSimpleMeshShapeTypeInfo = {"hkpSimpleMeshShape", "!hkpSimpleMeshShape", FinishKind::ViaConstructor, CleanupKind::Virtual, nullptr, 68};

// @func 0x008801EC _GLOBAL__I_hkpSphereRepShape (static init: hkpSphereRepShapeClass, hkpSphereRepShapeTypeInfo)
const TypeInfoRecord hkpSphereRepShapeTypeInfo = {"hkpSphereRepShape", "!hkpSphereRepShape", FinishKind::Custom, CleanupKind::Virtual, nullptr, 16};

// @func 0x00880318 _GLOBAL__I_hkpSphereShape (static init: hkpSphereShapeClass, hkpSphereShapeTypeInfo)
const Class reflect::hkpSphereShapeClass = Class("hkpSphereShape", &reflect::hkpConvexShapeClass, 32, nullptr, 0, nullptr, 0, nullptr, 0, nullptr, nullptr, 0, 0);
const TypeInfoRecord hkpSphereShapeTypeInfo = {"hkpSphereShape", "!hkpSphereShape", FinishKind::ViaConstructor, CleanupKind::Virtual, nullptr, 32};

// @func 0x00880468 _GLOBAL__I_hkpTransformShape (static init: hkpTransformShapeClass, hkpTransformShapeTypeInfo)
const Class reflect::hkpTransformShapeClass = Class("hkpTransformShape", &reflect::hkpShapeClass, 112, nullptr, 0, nullptr, 0, nullptr, 0, nullptr, nullptr, 0, 0);
const TypeInfoRecord hkpTransformShapeTypeInfo = {"hkpTransformShape", "!hkpTransformShape", FinishKind::ViaConstructor, CleanupKind::Virtual, nullptr, 112};

// @func 0x008805F0 _GLOBAL__I_hkpTriangleShape (static init: hkpTriangleShapeClass, hkpTriangleShapeTypeInfo)
// The original also copied 1 member-class pointers into its reflection member tables;
// the port records carry no member tables.
const Class reflect::hkpTriangleShapeClass = Class("hkpTriangleShape", &reflect::hkpConvexShapeClass, 96, nullptr, 0, nullptr, 0, nullptr, 0, nullptr, nullptr, 0, 0);
const TypeInfoRecord hkpTriangleShapeTypeInfo = {"hkpTriangleShape", "!hkpTriangleShape", FinishKind::ViaConstructor, CleanupKind::Virtual, nullptr, 96};

// @func 0x008FE98C _GLOBAL__I_hkcdShapeType (static init: hkcdShapeTypeClass, hkcdShapeDispatchTypeClass, hkcdShapeInfoCodecTypeClass, hkcdShapeClass, hkcdShapeTypeTypeInfo, hkcdShapeDispatchTypeTypeInfo, hkcdShapeInfoCodecTypeTypeInfo, hkcdShapeTypeInfo)
// The original also copied 2 member-class pointers into its reflection member tables;
// the port records carry no member tables.
const Class reflect::hkcdShapeTypeClass = Class("hkcdShapeType", nullptr, 1, nullptr, 0, nullptr, 0, nullptr, 0, nullptr, nullptr, 0, 0);
const Class reflect::hkcdShapeDispatchTypeClass = Class("hkcdShapeDispatchType", nullptr, 1, nullptr, 0, nullptr, 0, nullptr, 0, nullptr, nullptr, 0, 0);
const Class reflect::hkcdShapeInfoCodecTypeClass = Class("hkcdShapeInfoCodecType", nullptr, 1, nullptr, 0, nullptr, 0, nullptr, 0, nullptr, nullptr, 0, 0);
const TypeInfoRecord hkcdShapeTypeTypeInfo = {"hkcdShapeType", "!hkcdShapeType", FinishKind::None, CleanupKind::Trivial, nullptr, 0};
const TypeInfoRecord hkcdShapeDispatchTypeTypeInfo = {"hkcdShapeDispatchType", "!hkcdShapeDispatchType", FinishKind::None, CleanupKind::Trivial, nullptr, 0};
const TypeInfoRecord hkcdShapeInfoCodecTypeTypeInfo = {"hkcdShapeInfoCodecType", "!hkcdShapeInfoCodecType", FinishKind::None, CleanupKind::Trivial, nullptr, 0};
const TypeInfoRecord hkcdShapeTypeInfo = {"hkcdShape", "!hkcdShape", FinishKind::ViaConstructor, CleanupKind::Virtual, nullptr, 12};

// @func 0x008FFC3C _GLOBAL__I_hkpConstraintAtom (static init: hkpConstraintAtomClass, hkpSetupStabilizationAtomClass, hkpBallSocketConstraintAtomClass, hkpStiffSpringConstraintAtomClass, hkpSetLocalTransformsConstraintAtomClass, hkpSetLocalTranslationsConstraintAtomClass, hkpSetLocalRotationsConstraintAtomClass, hkpOverwritePivotConstraintAtomClass, hkpLinConstraintAtomClass, hkpLinSoftConstraintAtomClass, hkpLinLimitConstraintAtomClass, hkp2dAngConstraintAtomClass, hkpAngConstraintAtomClass, hkpAngLimitConstraintAtomClass, hkpTwistLimitConstraintAtomClass, hkpConeLimitConstraintAtomClass, hkpAngFrictionConstraintAtomClass, hkpAngMotorConstraintAtomClass, hkpRagdollMotorConstraintAtomClass, hkpLinFrictionConstraintAtomClass, hkpLinMotorConstraintAtomClass, hkpPulleyConstraintAtomClass, hkpRackAndPinionConstraintAtomClass, hkpCogWheelConstraintAtomClass, hkpModifierConstraintAtomClass, hkpMassChangerModifierConstraintAtomClass, hkpCenterOfMassChangerModifierConstraintAtomClass, hkpConstraintAtomTypeInfo, hkpSetupStabilizationAtomTypeInfo, hkpBallSocketConstraintAtomTypeInfo, hkpStiffSpringConstraintAtomTypeInfo, hkpSetLocalTransformsConstraintAtomTypeInfo, hkpSetLocalTranslationsConstraintAtomTypeInfo, hkpSetLocalRotationsConstraintAtomTypeInfo, hkpOverwritePivotConstraintAtomTypeInfo, hkpLinConstraintAtomTypeInfo, hkpLinSoftConstraintAtomTypeInfo, hkpLinLimitConstraintAtomTypeInfo, hkp2dAngConstraintAtomTypeInfo, hkpAngConstraintAtomTypeInfo, hkpAngLimitConstraintAtomTypeInfo, hkpTwistLimitConstraintAtomTypeInfo, hkpConeLimitConstraintAtomTypeInfo, hkpAngFrictionConstraintAtomTypeInfo, hkpAngMotorConstraintAtomTypeInfo, hkpRagdollMotorConstraintAtomTypeInfo, hkpLinFrictionConstraintAtomTypeInfo, hkpLinMotorConstraintAtomTypeInfo, hkpPulleyConstraintAtomTypeInfo, hkpRackAndPinionConstraintAtomTypeInfo, hkpCogWheelConstraintAtomTypeInfo, hkpModifierConstraintAtomTypeInfo, hkpMassChangerModifierConstraintAtomTypeInfo, hkpCenterOfMassChangerModifierConstraintAtomTypeInfo)
// The original also copied 3 member-class pointers into its reflection member tables;
// the port records carry no member tables.
const Class reflect::hkpSetupStabilizationAtomClass = Class("hkpSetupStabilizationAtom", &reflect::hkpConstraintAtomClass, 16, nullptr, 0, nullptr, 0, nullptr, 0, nullptr, nullptr, 0, 0);
const Class reflect::hkpBallSocketConstraintAtomClass = Class("hkpBallSocketConstraintAtom", &reflect::hkpConstraintAtomClass, 16, nullptr, 0, nullptr, 0, nullptr, 0, nullptr, nullptr, 0, 0);
const Class reflect::hkpStiffSpringConstraintAtomClass = Class("hkpStiffSpringConstraintAtom", &reflect::hkpConstraintAtomClass, 8, nullptr, 0, nullptr, 0, nullptr, 0, nullptr, nullptr, 0, 0);
const Class reflect::hkpSetLocalTransformsConstraintAtomClass = Class("hkpSetLocalTransformsConstraintAtom", &reflect::hkpConstraintAtomClass, 144, nullptr, 0, nullptr, 0, nullptr, 0, nullptr, nullptr, 0, 0);
const Class reflect::hkpSetLocalTranslationsConstraintAtomClass = Class("hkpSetLocalTranslationsConstraintAtom", &reflect::hkpConstraintAtomClass, 48, nullptr, 0, nullptr, 0, nullptr, 0, nullptr, nullptr, 0, 0);
const Class reflect::hkpSetLocalRotationsConstraintAtomClass = Class("hkpSetLocalRotationsConstraintAtom", &reflect::hkpConstraintAtomClass, 112, nullptr, 0, nullptr, 0, nullptr, 0, nullptr, nullptr, 0, 0);
const Class reflect::hkpOverwritePivotConstraintAtomClass = Class("hkpOverwritePivotConstraintAtom", &reflect::hkpConstraintAtomClass, 4, nullptr, 0, nullptr, 0, nullptr, 0, nullptr, nullptr, 0, 0);
const Class reflect::hkpLinConstraintAtomClass = Class("hkpLinConstraintAtom", &reflect::hkpConstraintAtomClass, 4, nullptr, 0, nullptr, 0, nullptr, 0, nullptr, nullptr, 0, 0);
const Class reflect::hkpLinSoftConstraintAtomClass = Class("hkpLinSoftConstraintAtom", &reflect::hkpConstraintAtomClass, 12, nullptr, 0, nullptr, 0, nullptr, 0, nullptr, nullptr, 0, 0);
const Class reflect::hkpLinLimitConstraintAtomClass = Class("hkpLinLimitConstraintAtom", &reflect::hkpConstraintAtomClass, 12, nullptr, 0, nullptr, 0, nullptr, 0, nullptr, nullptr, 0, 0);
const Class reflect::hkp2dAngConstraintAtomClass = Class("hkp2dAngConstraintAtom", &reflect::hkpConstraintAtomClass, 4, nullptr, 0, nullptr, 0, nullptr, 0, nullptr, nullptr, 0, 0);
const Class reflect::hkpAngConstraintAtomClass = Class("hkpAngConstraintAtom", &reflect::hkpConstraintAtomClass, 4, nullptr, 0, nullptr, 0, nullptr, 0, nullptr, nullptr, 0, 0);
const Class reflect::hkpAngLimitConstraintAtomClass = Class("hkpAngLimitConstraintAtom", &reflect::hkpConstraintAtomClass, 16, nullptr, 0, nullptr, 0, nullptr, 0, nullptr, nullptr, 0, 0);
const Class reflect::hkpTwistLimitConstraintAtomClass = Class("hkpTwistLimitConstraintAtom", &reflect::hkpConstraintAtomClass, 20, nullptr, 0, nullptr, 0, nullptr, 0, nullptr, nullptr, 0, 0);
const Class reflect::hkpConeLimitConstraintAtomClass = Class("hkpConeLimitConstraintAtom", &reflect::hkpConstraintAtomClass, 20, nullptr, 0, nullptr, 0, nullptr, 0, nullptr, nullptr, 0, 0);
const Class reflect::hkpAngFrictionConstraintAtomClass = Class("hkpAngFrictionConstraintAtom", &reflect::hkpConstraintAtomClass, 12, nullptr, 0, nullptr, 0, nullptr, 0, nullptr, nullptr, 0, 0);
const Class reflect::hkpAngMotorConstraintAtomClass = Class("hkpAngMotorConstraintAtom", &reflect::hkpConstraintAtomClass, 20, nullptr, 0, nullptr, 0, nullptr, 0, nullptr, nullptr, 0, 0);
const Class reflect::hkpRagdollMotorConstraintAtomClass = Class("hkpRagdollMotorConstraintAtom", &reflect::hkpConstraintAtomClass, 80, nullptr, 0, nullptr, 0, nullptr, 0, nullptr, nullptr, 0, 0);
const Class reflect::hkpLinFrictionConstraintAtomClass = Class("hkpLinFrictionConstraintAtom", &reflect::hkpConstraintAtomClass, 8, nullptr, 0, nullptr, 0, nullptr, 0, nullptr, nullptr, 0, 0);
const Class reflect::hkpLinMotorConstraintAtomClass = Class("hkpLinMotorConstraintAtom", &reflect::hkpConstraintAtomClass, 16, nullptr, 0, nullptr, 0, nullptr, 0, nullptr, nullptr, 0, 0);
const Class reflect::hkpPulleyConstraintAtomClass = Class("hkpPulleyConstraintAtom", &reflect::hkpConstraintAtomClass, 64, nullptr, 0, nullptr, 0, nullptr, 0, nullptr, nullptr, 0, 0);
const Class reflect::hkpRackAndPinionConstraintAtomClass = Class("hkpRackAndPinionConstraintAtom", &reflect::hkpConstraintAtomClass, 12, nullptr, 0, nullptr, 0, nullptr, 0, nullptr, nullptr, 0, 0);
const Class reflect::hkpCogWheelConstraintAtomClass = Class("hkpCogWheelConstraintAtom", &reflect::hkpConstraintAtomClass, 16, nullptr, 0, nullptr, 0, nullptr, 0, nullptr, nullptr, 0, 0);
const Class reflect::hkpMassChangerModifierConstraintAtomClass = Class("hkpMassChangerModifierConstraintAtom", &reflect::hkpModifierConstraintAtomClass, 64, nullptr, 0, nullptr, 0, nullptr, 0, nullptr, nullptr, 0, 0);
const Class reflect::hkpCenterOfMassChangerModifierConstraintAtomClass = Class("hkpCenterOfMassChangerModifierConstraintAtom", &reflect::hkpModifierConstraintAtomClass, 64, nullptr, 0, nullptr, 0, nullptr, 0, nullptr, nullptr, 0, 0);
const TypeInfoRecord hkpConstraintAtomTypeInfo = {"hkpConstraintAtom", "!hkpConstraintAtom", FinishKind::NoFixup, CleanupKind::Trivial, nullptr, 2};
const TypeInfoRecord hkpSetupStabilizationAtomTypeInfo = {"hkpSetupStabilizationAtom", "!hkpSetupStabilizationAtom", FinishKind::NoFixup, CleanupKind::Trivial, nullptr, 16};
const TypeInfoRecord hkpBallSocketConstraintAtomTypeInfo = {"hkpBallSocketConstraintAtom", "!hkpBallSocketConstraintAtom", FinishKind::NoFixup, CleanupKind::Trivial, nullptr, 16};
const TypeInfoRecord hkpStiffSpringConstraintAtomTypeInfo = {"hkpStiffSpringConstraintAtom", "!hkpStiffSpringConstraintAtom", FinishKind::NoFixup, CleanupKind::Trivial, nullptr, 8};
const TypeInfoRecord hkpSetLocalTransformsConstraintAtomTypeInfo = {"hkpSetLocalTransformsConstraintAtom", "!hkpSetLocalTransformsConstraintAtom", FinishKind::NoFixup, CleanupKind::Trivial, nullptr, 144};
const TypeInfoRecord hkpSetLocalTranslationsConstraintAtomTypeInfo = {"hkpSetLocalTranslationsConstraintAtom", "!hkpSetLocalTranslationsConstraintAtom", FinishKind::NoFixup, CleanupKind::Trivial, nullptr, 48};
const TypeInfoRecord hkpSetLocalRotationsConstraintAtomTypeInfo = {"hkpSetLocalRotationsConstraintAtom", "!hkpSetLocalRotationsConstraintAtom", FinishKind::NoFixup, CleanupKind::Trivial, nullptr, 112};
const TypeInfoRecord hkpOverwritePivotConstraintAtomTypeInfo = {"hkpOverwritePivotConstraintAtom", "!hkpOverwritePivotConstraintAtom", FinishKind::NoFixup, CleanupKind::Trivial, nullptr, 4};
const TypeInfoRecord hkpLinConstraintAtomTypeInfo = {"hkpLinConstraintAtom", "!hkpLinConstraintAtom", FinishKind::NoFixup, CleanupKind::Trivial, nullptr, 4};
const TypeInfoRecord hkpLinSoftConstraintAtomTypeInfo = {"hkpLinSoftConstraintAtom", "!hkpLinSoftConstraintAtom", FinishKind::NoFixup, CleanupKind::Trivial, nullptr, 12};
const TypeInfoRecord hkpLinLimitConstraintAtomTypeInfo = {"hkpLinLimitConstraintAtom", "!hkpLinLimitConstraintAtom", FinishKind::NoFixup, CleanupKind::Trivial, nullptr, 12};
const TypeInfoRecord hkp2dAngConstraintAtomTypeInfo = {"hkp2dAngConstraintAtom", "!hkp2dAngConstraintAtom", FinishKind::NoFixup, CleanupKind::Trivial, nullptr, 4};
const TypeInfoRecord hkpAngConstraintAtomTypeInfo = {"hkpAngConstraintAtom", "!hkpAngConstraintAtom", FinishKind::NoFixup, CleanupKind::Trivial, nullptr, 4};
const TypeInfoRecord hkpAngLimitConstraintAtomTypeInfo = {"hkpAngLimitConstraintAtom", "!hkpAngLimitConstraintAtom", FinishKind::NoFixup, CleanupKind::Trivial, nullptr, 16};
const TypeInfoRecord hkpTwistLimitConstraintAtomTypeInfo = {"hkpTwistLimitConstraintAtom", "!hkpTwistLimitConstraintAtom", FinishKind::NoFixup, CleanupKind::Trivial, nullptr, 20};
const TypeInfoRecord hkpConeLimitConstraintAtomTypeInfo = {"hkpConeLimitConstraintAtom", "!hkpConeLimitConstraintAtom", FinishKind::NoFixup, CleanupKind::Trivial, nullptr, 20};
const TypeInfoRecord hkpAngFrictionConstraintAtomTypeInfo = {"hkpAngFrictionConstraintAtom", "!hkpAngFrictionConstraintAtom", FinishKind::NoFixup, CleanupKind::Trivial, nullptr, 12};
const TypeInfoRecord hkpAngMotorConstraintAtomTypeInfo = {"hkpAngMotorConstraintAtom", "!hkpAngMotorConstraintAtom", FinishKind::NoFixup, CleanupKind::Trivial, nullptr, 20};
const TypeInfoRecord hkpRagdollMotorConstraintAtomTypeInfo = {"hkpRagdollMotorConstraintAtom", "!hkpRagdollMotorConstraintAtom", FinishKind::NoFixup, CleanupKind::Trivial, nullptr, 80};
const TypeInfoRecord hkpLinFrictionConstraintAtomTypeInfo = {"hkpLinFrictionConstraintAtom", "!hkpLinFrictionConstraintAtom", FinishKind::NoFixup, CleanupKind::Trivial, nullptr, 8};
const TypeInfoRecord hkpLinMotorConstraintAtomTypeInfo = {"hkpLinMotorConstraintAtom", "!hkpLinMotorConstraintAtom", FinishKind::NoFixup, CleanupKind::Trivial, nullptr, 16};
const TypeInfoRecord hkpPulleyConstraintAtomTypeInfo = {"hkpPulleyConstraintAtom", "!hkpPulleyConstraintAtom", FinishKind::NoFixup, CleanupKind::Trivial, nullptr, 64};
const TypeInfoRecord hkpRackAndPinionConstraintAtomTypeInfo = {"hkpRackAndPinionConstraintAtom", "!hkpRackAndPinionConstraintAtom", FinishKind::NoFixup, CleanupKind::Trivial, nullptr, 12};
const TypeInfoRecord hkpCogWheelConstraintAtomTypeInfo = {"hkpCogWheelConstraintAtom", "!hkpCogWheelConstraintAtom", FinishKind::NoFixup, CleanupKind::Trivial, nullptr, 16};
const TypeInfoRecord hkpModifierConstraintAtomTypeInfo = {"hkpModifierConstraintAtom", "!hkpModifierConstraintAtom", FinishKind::NoFixup, CleanupKind::Trivial, nullptr, 32};
const TypeInfoRecord hkpMassChangerModifierConstraintAtomTypeInfo = {"hkpMassChangerModifierConstraintAtom", "!hkpMassChangerModifierConstraintAtom", FinishKind::NoFixup, CleanupKind::Trivial, nullptr, 64};
const TypeInfoRecord hkpCenterOfMassChangerModifierConstraintAtomTypeInfo = {"hkpCenterOfMassChangerModifierConstraintAtom", "!hkpCenterOfMassChangerModifierConstraintAtom", FinishKind::NoFixup, CleanupKind::Trivial, nullptr, 64};

// @func 0x00900FB0 _GLOBAL__I_hkpBreakableConstraintData (static init: hkpBreakableConstraintDataClass, hkpBreakableConstraintDataTypeInfo)
const Class reflect::hkpBreakableConstraintDataClass = Class("hkpBreakableConstraintData", &reflect::hkpConstraintDataClass, 40, nullptr, 0, nullptr, 0, nullptr, 0, nullptr, nullptr, 0, 0);
const TypeInfoRecord hkpBreakableConstraintDataTypeInfo = {"hkpBreakableConstraintData", "!hkpBreakableConstraintData", FinishKind::ViaConstructor, CleanupKind::Virtual, nullptr, 40};

// @func 0x009012CC _GLOBAL__I_hkpBreakableMultiMaterialInverseMappingDescriptor (static init: hkpBreakableMultiMaterialInverseMappingDescriptorClass, hkpBreakableMultiMaterialInverseMappingClass, hkpBreakableMultiMaterialClass, hkpBreakableMultiMaterialInverseMappingDescriptorTypeInfo, hkpBreakableMultiMaterialInverseMappingTypeInfo)
const Class reflect::hkpBreakableMultiMaterialInverseMappingDescriptorClass = Class("hkpBreakableMultiMaterialInverseMappingDescriptor", nullptr, 4, nullptr, 0, nullptr, 0, nullptr, 0, nullptr, nullptr, 0, 0);
const Class reflect::hkpBreakableMultiMaterialInverseMappingClass = Class("hkpBreakableMultiMaterialInverseMapping", &reflect::hkReferencedObjectClass, 32, nullptr, 0, nullptr, 0, nullptr, 0, nullptr, nullptr, 0, 0);
const TypeInfoRecord hkpBreakableMultiMaterialInverseMappingDescriptorTypeInfo = {"hkpBreakableMultiMaterialInverseMappingDescriptor", "!hkpBreakableMultiMaterial::InverseMappingDescriptor", FinishKind::None, CleanupKind::Trivial, nullptr, 4};
const TypeInfoRecord hkpBreakableMultiMaterialInverseMappingTypeInfo = {"hkpBreakableMultiMaterialInverseMapping", "!hkpBreakableMultiMaterial::InverseMapping", FinishKind::ViaConstructor, CleanupKind::Virtual, nullptr, 32};

// @func 0x00901790 _GLOBAL__I_hkpCachingShapePhantom (static init: hkpCachingShapePhantomClass, hkpCachingShapePhantomTypeInfo)
const Class reflect::hkpCachingShapePhantomClass = Class("hkpCachingShapePhantom", &reflect::hkpShapePhantomClass, 352, nullptr, 0, nullptr, 0, nullptr, 0, nullptr, nullptr, 0, 0);
const TypeInfoRecord hkpCachingShapePhantomTypeInfo = {"hkpCachingShapePhantom", "!hkpCachingShapePhantom", FinishKind::Custom, CleanupKind::Virtual, nullptr, 352};

// @func 0x00901F84 _GLOBAL__I_hkpConstraintChainInstanceAction (static init: hkpConstraintChainInstanceActionClass, hkpConstraintChainInstanceActionTypeInfo)
const Class reflect::hkpConstraintChainInstanceActionClass = Class("hkpConstraintChainInstanceAction", nullptr, 28, nullptr, 0, nullptr, 0, nullptr, 0, nullptr, nullptr, 0, 0);
const TypeInfoRecord hkpConstraintChainInstanceActionTypeInfo = {"hkpConstraintChainInstanceAction", "!hkpConstraintChainInstanceAction", FinishKind::RestoreVtable, CleanupKind::Virtual, nullptr, 28};

// @func 0x0090217C _GLOBAL__I_hkpConstraintChainInstance (static init: hkpConstraintChainInstanceClass, hkpConstraintChainInstanceTypeInfo)
const Class reflect::hkpConstraintChainInstanceClass = Class("hkpConstraintChainInstance", &reflect::hkpConstraintInstanceClass, 72, nullptr, 0, nullptr, 0, nullptr, 0, nullptr, nullptr, 0, 0);
const TypeInfoRecord hkpConstraintChainInstanceTypeInfo = {"hkpConstraintChainInstance", "!hkpConstraintChainInstance", FinishKind::RestoreVtable, CleanupKind::Virtual, nullptr, 72};

// @func 0x009027E4 _GLOBAL__I_hkpConstraintInstanceSmallArraySerializeOverrideType (static init: hkpConstraintInstanceSmallArraySerializeOverrideTypeClass, hkpConstraintInstanceClass, hkpConstraintInstanceSmallArraySerializeOverrideTypeTypeInfo, hkpConstraintInstanceTypeInfo)
// The original also copied 2 member-class pointers into its reflection member tables;
// the port records carry no member tables.
const Class reflect::hkpConstraintInstanceSmallArraySerializeOverrideTypeClass = Class("hkpConstraintInstanceSmallArraySerializeOverrideType", nullptr, 8, nullptr, 0, nullptr, 0, nullptr, 0, nullptr, nullptr, 0, 0);
const Class reflect::hkpConstraintInstanceClass = Class("hkpConstraintInstance", &reflect::hkReferencedObjectClass, 56, nullptr, 0, nullptr, 0, nullptr, 0, nullptr, nullptr, 0, 0);
const TypeInfoRecord hkpConstraintInstanceSmallArraySerializeOverrideTypeTypeInfo = {"hkpConstraintInstanceSmallArraySerializeOverrideType", "!hkpConstraintInstance::SmallArraySerializeOverrideType", FinishKind::None, CleanupKind::Trivial, nullptr, 8};
const TypeInfoRecord hkpConstraintInstanceTypeInfo = {"hkpConstraintInstance", "!hkpConstraintInstance", FinishKind::RestoreVtable, CleanupKind::Virtual, nullptr, 56};

// @func 0x00902E70 _GLOBAL__I_hkpEntitySmallArraySerializeOverrideType (static init: hkpEntitySmallArraySerializeOverrideTypeClass, hkpEntitySpuCollisionCallbackClass, hkpEntityExtendedListenersClass, hkpEntityClass, hkpEntitySmallArraySerializeOverrideTypeTypeInfo, hkpEntitySpuCollisionCallbackTypeInfo, hkpEntityExtendedListenersTypeInfo, hkpEntityTypeInfo)
const Class reflect::hkpEntitySmallArraySerializeOverrideTypeClass = Class("hkpEntitySmallArraySerializeOverrideType", nullptr, 8, nullptr, 0, nullptr, 0, nullptr, 0, nullptr, nullptr, 0, 0);
const Class reflect::hkpEntitySpuCollisionCallbackClass = Class("hkpEntitySpuCollisionCallback", nullptr, 8, nullptr, 0, nullptr, 0, nullptr, 0, nullptr, nullptr, 0, 0);
const Class reflect::hkpEntityExtendedListenersClass = Class("hkpEntityExtendedListeners", nullptr, 16, nullptr, 0, nullptr, 0, nullptr, 0, nullptr, nullptr, 0, 0);
const Class reflect::hkpEntityClass = Class("hkpEntity", &reflect::hkpWorldObjectClass, 544, nullptr, 0, nullptr, 0, nullptr, 0, nullptr, nullptr, 0, 0);
const TypeInfoRecord hkpEntitySmallArraySerializeOverrideTypeTypeInfo = {"hkpEntitySmallArraySerializeOverrideType", "!hkpEntity::SmallArraySerializeOverrideType", FinishKind::None, CleanupKind::Trivial, nullptr, 8};
const TypeInfoRecord hkpEntitySpuCollisionCallbackTypeInfo = {"hkpEntitySpuCollisionCallback", "!hkpEntity::SpuCollisionCallback", FinishKind::NoFixup, CleanupKind::Trivial, nullptr, 8};
const TypeInfoRecord hkpEntityExtendedListenersTypeInfo = {"hkpEntityExtendedListeners", "!hkpEntity::ExtendedListeners", FinishKind::None, CleanupKind::Custom, nullptr, 16};
const TypeInfoRecord hkpEntityTypeInfo = {"hkpEntity", "!hkpEntity", FinishKind::ViaConstructor, CleanupKind::Virtual, nullptr, 544};

// @func 0x00902FB8 _GLOBAL__I_hkpExtendedMeshShapeBreakableMaterial (static init: hkpExtendedMeshShapeBreakableMaterialClass, hkpExtendedMeshShapeBreakableMaterialTypeInfo)
const TypeInfoRecord hkpExtendedMeshShapeBreakableMaterialTypeInfo = {"hkpExtendedMeshShapeBreakableMaterial", "!hkpExtendedMeshShapeBreakableMaterial", FinishKind::ViaConstructor, CleanupKind::Virtual, nullptr, 36};

// @func 0x00903258 _GLOBAL__I_hkpGenericConstraintData (static init: hkpGenericConstraintDataClass, hkpGenericConstraintDataTypeInfo)
const Class reflect::hkpGenericConstraintDataClass = Class("hkpGenericConstraintData", &reflect::hkpConstraintDataClass, 88, nullptr, 0, nullptr, 0, nullptr, 0, nullptr, nullptr, 0, 0);
const TypeInfoRecord hkpGenericConstraintDataTypeInfo = {"hkpGenericConstraintData", "!hkpGenericConstraintData", FinishKind::ViaConstructor, CleanupKind::Virtual, nullptr, 88};

// @func 0x00904264 _GLOBAL__I_hkpListShapeBreakableMaterial (static init: hkpListShapeBreakableMaterialClass, hkpListShapeBreakableMaterialTypeInfo)
const TypeInfoRecord hkpListShapeBreakableMaterialTypeInfo = {"hkpListShapeBreakableMaterial", "!hkpListShapeBreakableMaterial", FinishKind::ViaConstructor, CleanupKind::Virtual, nullptr, 36};

// @func 0x009043B4 _GLOBAL__I_hkpMalleableConstraintData (static init: hkpMalleableConstraintDataClass, hkpMalleableConstraintDataTypeInfo)
const Class reflect::hkpMalleableConstraintDataClass = Class("hkpMalleableConstraintData", &reflect::hkpConstraintDataClass, 32, nullptr, 0, nullptr, 0, nullptr, 0, nullptr, nullptr, 0, 0);
const TypeInfoRecord hkpMalleableConstraintDataTypeInfo = {"hkpMalleableConstraintData", "!hkpMalleableConstraintData", FinishKind::ViaConstructor, CleanupKind::Virtual, nullptr, 32};

// @func 0x00904B7C _GLOBAL__I_hkpPhysicsSystem (static init: hkpPhysicsSystemClass, hkpPhysicsSystemTypeInfo)
const Class reflect::hkpPhysicsSystemClass = Class("hkpPhysicsSystem", &reflect::hkReferencedObjectClass, 68, nullptr, 0, nullptr, 0, nullptr, 0, nullptr, nullptr, 0, 0);
const TypeInfoRecord hkpPhysicsSystemTypeInfo = {"hkpPhysicsSystem", "!hkpPhysicsSystem", FinishKind::RestoreVtable, CleanupKind::Virtual, nullptr, 68};

// @func 0x00905258 _GLOBAL__I_hkpPoweredChainDataConstraintInfo (static init: hkpPoweredChainDataConstraintInfoClass, hkpPoweredChainDataClass, hkpPoweredChainDataConstraintInfoTypeInfo, hkpPoweredChainDataTypeInfo)
const Class reflect::hkpPoweredChainDataConstraintInfoClass = Class("hkpPoweredChainDataConstraintInfo", nullptr, 80, nullptr, 0, nullptr, 0, nullptr, 0, nullptr, nullptr, 0, 0);
const Class reflect::hkpPoweredChainDataClass = Class("hkpPoweredChainData", &reflect::hkpConstraintChainDataClass, 64, nullptr, 0, nullptr, 0, nullptr, 0, nullptr, nullptr, 0, 0);
const TypeInfoRecord hkpPoweredChainDataConstraintInfoTypeInfo = {"hkpPoweredChainDataConstraintInfo", "!hkpPoweredChainData::ConstraintInfo", FinishKind::None, CleanupKind::Trivial, nullptr, 80};
const TypeInfoRecord hkpPoweredChainDataTypeInfo = {"hkpPoweredChainData", "!hkpPoweredChainData", FinishKind::ViaConstructor, CleanupKind::Virtual, nullptr, 64};

// @func 0x00905F98 _GLOBAL__I_hkpRigidBody (static init: hkpRigidBodyClass, hkpRigidBodyTypeInfo)
const Class reflect::hkpRigidBodyClass = Class("hkpRigidBody", &reflect::hkpEntityClass, 544, nullptr, 0, nullptr, 0, nullptr, 0, nullptr, nullptr, 0, 0);
const TypeInfoRecord hkpRigidBodyTypeInfo = {"hkpRigidBody", "!hkpRigidBody", FinishKind::ViaConstructor, CleanupKind::Virtual, nullptr, 544};

// @func 0x00906378 _GLOBAL__I_hkpSimpleBreakableMaterial (static init: hkpSimpleBreakableMaterialClass, hkpSimpleBreakableMaterialTypeInfo)
const TypeInfoRecord hkpSimpleBreakableMaterialTypeInfo = {"hkpSimpleBreakableMaterial", "!hkpSimpleBreakableMaterial", FinishKind::ViaConstructor, CleanupKind::Virtual, nullptr, 20};

// @func 0x0090666C _GLOBAL__I_hkpSimpleShapePhantomCollisionDetail (static init: hkpSimpleShapePhantomCollisionDetailClass, hkpSimpleShapePhantomClass, hkpSimpleShapePhantomCollisionDetailTypeInfo, hkpSimpleShapePhantomTypeInfo)
const Class reflect::hkpSimpleShapePhantomCollisionDetailClass = Class("hkpSimpleShapePhantomCollisionDetail", nullptr, 4, nullptr, 0, nullptr, 0, nullptr, 0, nullptr, nullptr, 0, 0);
const Class reflect::hkpSimpleShapePhantomClass = Class("hkpSimpleShapePhantom", &reflect::hkpShapePhantomClass, 352, nullptr, 0, nullptr, 0, nullptr, 0, nullptr, nullptr, 0, 0);
const TypeInfoRecord hkpSimpleShapePhantomCollisionDetailTypeInfo = {"hkpSimpleShapePhantomCollisionDetail", "!hkpSimpleShapePhantom::CollisionDetail", FinishKind::None, CleanupKind::Trivial, nullptr, 4};
const TypeInfoRecord hkpSimpleShapePhantomTypeInfo = {"hkpSimpleShapePhantom", "!hkpSimpleShapePhantom", FinishKind::Custom, CleanupKind::Virtual, nullptr, 352};

// @func 0x00906B84 _GLOBAL__I_hkpStaticCompoundShapeBreakableMaterial (static init: hkpStaticCompoundShapeBreakableMaterialClass, hkpStaticCompoundShapeBreakableMaterialTypeInfo)
const TypeInfoRecord hkpStaticCompoundShapeBreakableMaterialTypeInfo = {"hkpStaticCompoundShapeBreakableMaterial", "!hkpStaticCompoundShapeBreakableMaterial", FinishKind::ViaConstructor, CleanupKind::Virtual, nullptr, 36};

// @func 0x00906DA8 _GLOBAL__I_hkpStiffSpringChainDataConstraintInfo (static init: hkpStiffSpringChainDataConstraintInfoClass, hkpStiffSpringChainDataClass, hkpStiffSpringChainDataConstraintInfoTypeInfo, hkpStiffSpringChainDataTypeInfo)
const Class reflect::hkpStiffSpringChainDataConstraintInfoClass = Class("hkpStiffSpringChainDataConstraintInfo", nullptr, 48, nullptr, 0, nullptr, 0, nullptr, 0, nullptr, nullptr, 0, 0);
const Class reflect::hkpStiffSpringChainDataClass = Class("hkpStiffSpringChainData", &reflect::hkpConstraintChainDataClass, 48, nullptr, 0, nullptr, 0, nullptr, 0, nullptr, nullptr, 0, 0);
const TypeInfoRecord hkpStiffSpringChainDataConstraintInfoTypeInfo = {"hkpStiffSpringChainDataConstraintInfo", "!hkpStiffSpringChainData::ConstraintInfo", FinishKind::None, CleanupKind::Trivial, nullptr, 48};
const TypeInfoRecord hkpStiffSpringChainDataTypeInfo = {"hkpStiffSpringChainData", "!hkpStiffSpringChainData", FinishKind::ViaConstructor, CleanupKind::Virtual, nullptr, 48};

// @func 0x00907738 _GLOBAL__I_hkpWorldCinfo (static init: hkpWorldCinfoClass, hkpWorldCinfoTypeInfo)
// The original also copied 4 member-class pointers into its reflection member tables;
// the port records carry no member tables.
const Class reflect::hkpWorldCinfoClass = Class("hkpWorldCinfo", &reflect::hkReferencedObjectClass, 240, nullptr, 0, nullptr, 0, nullptr, 0, nullptr, nullptr, 0, 0);
const TypeInfoRecord hkpWorldCinfoTypeInfo = {"hkpWorldCinfo", "!hkpWorldCinfo", FinishKind::ViaConstructor, CleanupKind::Virtual, nullptr, 240};

// @func 0x009079E4 _GLOBAL__I_hkpWorld (static init: hkpWorldClass, hkpWorldTypeInfo)
const Class reflect::hkpWorldClass = Class("hkpWorld", &reflect::hkReferencedObjectClass, 944, nullptr, 0, nullptr, 0, nullptr, 0, nullptr, nullptr, 0, 0);
const TypeInfoRecord hkpWorldTypeInfo = {"hkpWorld", "!hkpWorld", FinishKind::ViaConstructor, CleanupKind::Virtual, nullptr, 944};

// @func 0x0099CAC8 _GLOBAL__I_hkpBvCompressedMeshShape (static init: hkpBvCompressedMeshShapeClass, hkpBvCompressedMeshShapeTypeInfo)
// The original also copied 1 member-class pointers into its reflection member tables;
// the port records carry no member tables.
const Class reflect::hkpBvCompressedMeshShapeClass = Class("hkpBvCompressedMeshShape", &reflect::hkpBvTreeShapeClass, 208, nullptr, 0, nullptr, 0, nullptr, 0, nullptr, nullptr, 0, 0);
const TypeInfoRecord hkpBvCompressedMeshShapeTypeInfo = {"hkpBvCompressedMeshShape", "!hkpBvCompressedMeshShape", FinishKind::ViaConstructor, CleanupKind::Virtual, nullptr, 208};

// @func 0x0099D720 _GLOBAL__I_hkpStaticCompoundShapeInstance (static init: hkpStaticCompoundShapeInstanceClass, hkpStaticCompoundShapeClass, hkpStaticCompoundShapeInstanceTypeInfo, hkpStaticCompoundShapeTypeInfo)
const Class reflect::hkpStaticCompoundShapeInstanceClass = Class("hkpStaticCompoundShapeInstance", nullptr, 64, nullptr, 0, nullptr, 0, nullptr, 0, nullptr, nullptr, 0, 0);
const Class reflect::hkpStaticCompoundShapeClass = Class("hkpStaticCompoundShape", &reflect::hkpBvTreeShapeClass, 112, nullptr, 0, nullptr, 0, nullptr, 0, nullptr, nullptr, 0, 0);
const TypeInfoRecord hkpStaticCompoundShapeInstanceTypeInfo = {"hkpStaticCompoundShapeInstance", "!hkpStaticCompoundShape::Instance", FinishKind::None, CleanupKind::Trivial, nullptr, 64};
const TypeInfoRecord hkpStaticCompoundShapeTypeInfo = {"hkpStaticCompoundShape", "!hkpStaticCompoundShape", FinishKind::ViaConstructor, CleanupKind::Virtual, nullptr, 112};

// @func 0x009D4C10 _GLOBAL__I_hkpAngularDashpotAction (static init: hkpAngularDashpotActionClass, hkpAngularDashpotActionTypeInfo)
const Class reflect::hkpAngularDashpotActionClass = Class("hkpAngularDashpotAction", &reflect::hkpBinaryActionClass, 64, nullptr, 0, nullptr, 0, nullptr, 0, nullptr, nullptr, 0, 0);
const TypeInfoRecord hkpAngularDashpotActionTypeInfo = {"hkpAngularDashpotAction", "!hkpAngularDashpotAction", FinishKind::RestoreVtable, CleanupKind::Virtual, nullptr, 64};

// @func 0x009D5A20 _GLOBAL__I_hkpDashpotAction (static init: hkpDashpotActionClass, hkpDashpotActionTypeInfo)
const Class reflect::hkpDashpotActionClass = Class("hkpDashpotAction", &reflect::hkpBinaryActionClass, 96, nullptr, 0, nullptr, 0, nullptr, 0, nullptr, nullptr, 0, 0);
const TypeInfoRecord hkpDashpotActionTypeInfo = {"hkpDashpotAction", "!hkpDashpotAction", FinishKind::RestoreVtable, CleanupKind::Virtual, nullptr, 96};

// @func 0x009D70A4 _GLOBAL__I_hkpMotorAction (static init: hkpMotorActionClass, hkpMotorActionTypeInfo)
const Class reflect::hkpMotorActionClass = Class("hkpMotorAction", &reflect::hkpUnaryActionClass, 64, nullptr, 0, nullptr, 0, nullptr, 0, nullptr, nullptr, 0, 0);
const TypeInfoRecord hkpMotorActionTypeInfo = {"hkpMotorAction", "!hkpMotorAction", FinishKind::RestoreVtable, CleanupKind::Virtual, nullptr, 64};

// @func 0x009D7464 _GLOBAL__I_hkpMouseSpringAction (static init: hkpMouseSpringActionClass, hkpMouseSpringActionTypeInfo)
const Class reflect::hkpMouseSpringActionClass = Class("hkpMouseSpringAction", &reflect::hkpUnaryActionClass, 96, nullptr, 0, nullptr, 0, nullptr, 0, nullptr, nullptr, 0, 0);
const TypeInfoRecord hkpMouseSpringActionTypeInfo = {"hkpMouseSpringAction", "!hkpMouseSpringAction", FinishKind::RestoreVtable, CleanupKind::Virtual, nullptr, 96};

// @func 0x009D77A4 _GLOBAL__I_hkpPhysicsSystemWithContacts (static init: hkpPhysicsSystemWithContactsClass, hkpPhysicsSystemWithContactsTypeInfo)
const Class reflect::hkpPhysicsSystemWithContactsClass = Class("hkpPhysicsSystemWithContacts", &reflect::hkpPhysicsSystemClass, 80, nullptr, 0, nullptr, 0, nullptr, 0, nullptr, nullptr, 0, 0);
const TypeInfoRecord hkpPhysicsSystemWithContactsTypeInfo = {"hkpPhysicsSystemWithContacts", "!hkpPhysicsSystemWithContacts", FinishKind::RestoreVtable, CleanupKind::Virtual, nullptr, 80};

// @func 0x009D7D90 _GLOBAL__I_hkpReorientAction (static init: hkpReorientActionClass, hkpReorientActionTypeInfo)
const Class reflect::hkpReorientActionClass = Class("hkpReorientAction", &reflect::hkpUnaryActionClass, 80, nullptr, 0, nullptr, 0, nullptr, 0, nullptr, nullptr, 0, 0);
const TypeInfoRecord hkpReorientActionTypeInfo = {"hkpReorientAction", "!hkpReorientAction", FinishKind::RestoreVtable, CleanupKind::Virtual, nullptr, 80};

// @func 0x009D80D0 _GLOBAL__I_hkpSerializedTrack1nInfo (static init: hkpSerializedTrack1nInfoClass, hkpSerializedSubTrack1nInfoClass, hkpSerializedAgentNnEntryClass, hkpSerializedTrack1nInfoTypeInfo, hkpSerializedSubTrack1nInfoTypeInfo, hkpSerializedAgentNnEntryTypeInfo)
// The original also copied 1 member-class pointers into its reflection member tables;
// the port records carry no member tables.
const Class reflect::hkpSerializedTrack1nInfoClass = Class("hkpSerializedTrack1nInfo", nullptr, 24, nullptr, 0, nullptr, 0, nullptr, 0, nullptr, nullptr, 0, 0);
const Class reflect::hkpSerializedSubTrack1nInfoClass = Class("hkpSerializedSubTrack1nInfo", &reflect::hkpSerializedTrack1nInfoClass, 32, nullptr, 0, nullptr, 0, nullptr, 0, nullptr, nullptr, 0, 0);
const Class reflect::hkpSerializedAgentNnEntryClass = Class("hkpSerializedAgentNnEntry", &reflect::hkReferencedObjectClass, 320, nullptr, 0, nullptr, 0, nullptr, 0, nullptr, nullptr, 0, 0);
const TypeInfoRecord hkpSerializedTrack1nInfoTypeInfo = {"hkpSerializedTrack1nInfo", "!hkpSerializedTrack1nInfo", FinishKind::NoFixup, CleanupKind::Function, &cleanupTrack1nInfo, 24};
const TypeInfoRecord hkpSerializedSubTrack1nInfoTypeInfo = {"hkpSerializedSubTrack1nInfo", "!hkpSerializedSubTrack1nInfo", FinishKind::NoFixup, CleanupKind::Function, &cleanupTrack1nInfo, 32};
const TypeInfoRecord hkpSerializedAgentNnEntryTypeInfo = {"hkpSerializedAgentNnEntry", "!hkpSerializedAgentNnEntry", FinishKind::Custom, CleanupKind::Virtual, nullptr, 320};

// @func 0x009F8DB4 _GLOBAL__I_hkpVehicleInstanceWheelInfo (static init: hkpVehicleInstanceWheelInfoClass, hkpVehicleInstanceClass, hkpVehicleInstanceWheelInfoTypeInfo, hkpVehicleInstanceTypeInfo)
const Class reflect::hkpVehicleInstanceWheelInfoClass = Class("hkpVehicleInstanceWheelInfo", nullptr, 224, nullptr, 0, nullptr, 0, nullptr, 0, nullptr, nullptr, 0, 0);
const Class reflect::hkpVehicleInstanceClass = Class("hkpVehicleInstance", &reflect::hkpUnaryActionClass, 216, nullptr, 0, nullptr, 0, nullptr, 0, nullptr, nullptr, 0, 0);
const TypeInfoRecord hkpVehicleInstanceWheelInfoTypeInfo = {"hkpVehicleInstanceWheelInfo", "!hkpVehicleInstance::WheelInfo", FinishKind::None, CleanupKind::Trivial, nullptr, 224};
const TypeInfoRecord hkpVehicleInstanceTypeInfo = {"hkpVehicleInstance", "!hkpVehicleInstance", FinishKind::RestoreVtable, CleanupKind::Virtual, nullptr, 216};

// @func 0x00A02288 _GLOBAL__I_hkMeshBoneIndexMapping (static init: hkMeshBoneIndexMappingClass, hkIndexedTransformSetClass, hkMeshBoneIndexMappingTypeInfo, hkIndexedTransformSetTypeInfo)
const Class reflect::hkMeshBoneIndexMappingClass = Class("hkMeshBoneIndexMapping", nullptr, 12, nullptr, 0, nullptr, 0, nullptr, 0, nullptr, nullptr, 0, 0);
const Class reflect::hkIndexedTransformSetClass = Class("hkIndexedTransformSet", &reflect::hkReferencedObjectClass, 72, nullptr, 0, nullptr, 0, nullptr, 0, nullptr, nullptr, 0, 0);
const TypeInfoRecord hkMeshBoneIndexMappingTypeInfo = {"hkMeshBoneIndexMapping", "!hkMeshBoneIndexMapping", FinishKind::NoFixup, CleanupKind::Custom, nullptr, 12};
const TypeInfoRecord hkIndexedTransformSetTypeInfo = {"hkIndexedTransformSet", "!hkIndexedTransformSet", FinishKind::ViaConstructor, CleanupKind::Virtual, nullptr, 72};

// @func 0x00A0249C _GLOBAL__I_hkMemoryMeshBody (static init: hkMemoryMeshBodyClass, hkMemoryMeshBodyTypeInfo)
const Class reflect::hkMemoryMeshBodyClass = Class("hkMemoryMeshBody", &reflect::hkMeshBodyClass, 112, nullptr, 0, nullptr, 0, nullptr, 0, nullptr, nullptr, 0, 0);
const TypeInfoRecord hkMemoryMeshBodyTypeInfo = {"hkMemoryMeshBody", "!hkMemoryMeshBody", FinishKind::ViaConstructor, CleanupKind::Virtual, nullptr, 112};

// @func 0x00A025F0 _GLOBAL__I_hkMemoryMeshMaterial (static init: hkMemoryMeshMaterialClass, hkMemoryMeshMaterialTypeInfo)
const TypeInfoRecord hkMemoryMeshMaterialTypeInfo = {"hkMemoryMeshMaterial", "!hkMemoryMeshMaterial", FinishKind::ViaConstructor, CleanupKind::Virtual, nullptr, 96};

// @func 0x00A02740 _GLOBAL__I_hkMemoryMeshShape (static init: hkMemoryMeshShapeClass, hkMemoryMeshShapeTypeInfo)
const TypeInfoRecord hkMemoryMeshShapeTypeInfo = {"hkMemoryMeshShape", "!hkMemoryMeshShape", FinishKind::ViaConstructor, CleanupKind::Virtual, nullptr, 48};

// @func 0x00A029C8 _GLOBAL__I_hkMemoryMeshTexture (static init: hkMemoryMeshTextureClass, hkMemoryMeshTextureTypeInfo)
// The original also copied 3 member-class pointers into its reflection member tables;
// the port records carry no member tables.
const Class reflect::hkMemoryMeshTextureClass = Class("hkMemoryMeshTexture", &reflect::hkMeshTextureClass, 32, nullptr, 0, nullptr, 0, nullptr, 0, nullptr, nullptr, 0, 0);
const TypeInfoRecord hkMemoryMeshTextureTypeInfo = {"hkMemoryMeshTexture", "!hkMemoryMeshTexture", FinishKind::RestoreVtable, CleanupKind::Virtual, nullptr, 32};

// @func 0x00A02AF8 _GLOBAL__I_hkMemoryMeshVertexBuffer (static init: hkMemoryMeshVertexBufferClass, hkMemoryMeshVertexBufferTypeInfo)
const Class reflect::hkMemoryMeshVertexBufferClass = Class("hkMemoryMeshVertexBuffer", &reflect::hkMeshVertexBufferClass, 424, nullptr, 0, nullptr, 0, nullptr, 0, nullptr, nullptr, 0, 0);
const TypeInfoRecord hkMemoryMeshVertexBufferTypeInfo = {"hkMemoryMeshVertexBuffer", "!hkMemoryMeshVertexBuffer", FinishKind::ViaConstructor, CleanupKind::Virtual, nullptr, 424};

// @func 0x00A033F8 _GLOBAL__I_hkMultipleVertexBufferVertexBufferInfo (static init: hkMultipleVertexBufferVertexBufferInfoClass, hkMultipleVertexBufferElementInfoClass, hkMultipleVertexBufferLockedElementClass, hkMultipleVertexBufferClass, hkMultipleVertexBufferVertexBufferInfoTypeInfo, hkMultipleVertexBufferElementInfoTypeInfo, hkMultipleVertexBufferLockedElementTypeInfo, hkMultipleVertexBufferTypeInfo)
const Class reflect::hkMultipleVertexBufferVertexBufferInfoClass = Class("hkMultipleVertexBufferVertexBufferInfo", nullptr, 12, nullptr, 0, nullptr, 0, nullptr, 0, nullptr, nullptr, 0, 0);
const Class reflect::hkMultipleVertexBufferElementInfoClass = Class("hkMultipleVertexBufferElementInfo", nullptr, 2, nullptr, 0, nullptr, 0, nullptr, 0, nullptr, nullptr, 0, 0);
const Class reflect::hkMultipleVertexBufferLockedElementClass = Class("hkMultipleVertexBufferLockedElement", nullptr, 7, nullptr, 0, nullptr, 0, nullptr, 0, nullptr, nullptr, 0, 0);
const TypeInfoRecord hkMultipleVertexBufferVertexBufferInfoTypeInfo = {"hkMultipleVertexBufferVertexBufferInfo", "!hkMultipleVertexBuffer::VertexBufferInfo", FinishKind::NoFixup, CleanupKind::Function, &cleanupReferenceStruct, 12};
const TypeInfoRecord hkMultipleVertexBufferElementInfoTypeInfo = {"hkMultipleVertexBufferElementInfo", "!hkMultipleVertexBuffer::ElementInfo", FinishKind::None, CleanupKind::Trivial, nullptr, 2};
const TypeInfoRecord hkMultipleVertexBufferLockedElementTypeInfo = {"hkMultipleVertexBufferLockedElement", "!hkMultipleVertexBuffer::LockedElement", FinishKind::None, CleanupKind::Trivial, nullptr, 7};
const TypeInfoRecord hkMultipleVertexBufferTypeInfo = {"hkMultipleVertexBuffer", "!hkMultipleVertexBuffer", FinishKind::ViaConstructor, CleanupKind::Virtual, nullptr, 324};

// @func 0x00A03714 _GLOBAL__I_hkSkinnedMeshShapeBoneSection (static init: hkSkinnedMeshShapeBoneSectionClass, hkSkinnedMeshShapePartClass, hkSkinnedMeshShapeClass, hkStorageSkinnedMeshShapeClass, hkSkinnedMeshShapeBoneSectionTypeInfo, hkSkinnedMeshShapePartTypeInfo, hkStorageSkinnedMeshShapeTypeInfo)
const Class reflect::hkSkinnedMeshShapeBoneSectionClass = Class("hkSkinnedMeshShapeBoneSection", nullptr, 8, nullptr, 0, nullptr, 0, nullptr, 0, nullptr, nullptr, 0, 0);
const Class reflect::hkSkinnedMeshShapePartClass = Class("hkSkinnedMeshShapePart", nullptr, 48, nullptr, 0, nullptr, 0, nullptr, 0, nullptr, nullptr, 0, 0);
const Class reflect::hkSkinnedMeshShapeClass = Class("hkSkinnedMeshShape", &reflect::hkReferencedObjectClass, 8, nullptr, 0, nullptr, 0, nullptr, 0, nullptr, nullptr, 0, 0);
const TypeInfoRecord hkSkinnedMeshShapeBoneSectionTypeInfo = {"hkSkinnedMeshShapeBoneSection", "!hkSkinnedMeshShape::BoneSection", FinishKind::ViaConstructor, CleanupKind::Function, &cleanupReferenceStruct, 8};
const TypeInfoRecord hkSkinnedMeshShapePartTypeInfo = {"hkSkinnedMeshShapePart", "!hkSkinnedMeshShape::Part", FinishKind::None, CleanupKind::Trivial, nullptr, 48};
const TypeInfoRecord hkStorageSkinnedMeshShapeTypeInfo = {"hkStorageSkinnedMeshShape", "!hkStorageSkinnedMeshShape", FinishKind::ViaConstructor, CleanupKind::Virtual, nullptr, 36};

// @func 0x00A03864 _GLOBAL__I_hkSkinnedRefMeshShape (static init: hkSkinnedRefMeshShapeClass, hkSkinnedRefMeshShapeTypeInfo)
const TypeInfoRecord hkSkinnedRefMeshShapeTypeInfo = {"hkSkinnedRefMeshShape", "!hkSkinnedRefMeshShape", FinishKind::ViaConstructor, CleanupKind::Virtual, nullptr, 40};

// @func 0x00A396D8 _GLOBAL__I_hkaAnimationBinding (static init: hkaAnimationBindingClass, hkaAnimationBindingTypeInfo)
// The original also copied 1 member-class pointers into its reflection member tables;
// the port records carry no member tables.
const Class reflect::hkaAnimationBindingClass = Class("hkaAnimationBinding", &reflect::hkReferencedObjectClass, 44, nullptr, 0, nullptr, 0, nullptr, 0, nullptr, nullptr, 0, 0);
const TypeInfoRecord hkaAnimationBindingTypeInfo = {"hkaAnimationBinding", "!hkaAnimationBinding", FinishKind::RestoreVtable, CleanupKind::Virtual, nullptr, 44};

// @func 0x00A3AEC4 _GLOBAL__I_hkaFootstepAnalysisInfo (static init: hkaFootstepAnalysisInfoClass, hkaFootstepAnalysisInfoContainerClass, hkaFootstepAnalysisInfoTypeInfo, hkaFootstepAnalysisInfoContainerTypeInfo)
const Class reflect::hkaFootstepAnalysisInfoClass = Class("hkaFootstepAnalysisInfo", &reflect::hkReferencedObjectClass, 152, nullptr, 0, nullptr, 0, nullptr, 0, nullptr, nullptr, 0, 0);
const Class reflect::hkaFootstepAnalysisInfoContainerClass = Class("hkaFootstepAnalysisInfoContainer", &reflect::hkReferencedObjectClass, 20, nullptr, 0, nullptr, 0, nullptr, 0, nullptr, nullptr, 0, 0);
const TypeInfoRecord hkaFootstepAnalysisInfoTypeInfo = {"hkaFootstepAnalysisInfo", "!hkaFootstepAnalysisInfo", FinishKind::ViaConstructor, CleanupKind::Virtual, nullptr, 152};
const TypeInfoRecord hkaFootstepAnalysisInfoContainerTypeInfo = {"hkaFootstepAnalysisInfoContainer", "!hkaFootstepAnalysisInfoContainer", FinishKind::RestoreVtable, CleanupKind::Virtual, nullptr, 20};

// @func 0x00A3B2AC _GLOBAL__I_hkaMeshBindingMapping (static init: hkaMeshBindingMappingClass, hkaMeshBindingClass, hkaMeshBindingMappingTypeInfo, hkaMeshBindingTypeInfo)
const Class reflect::hkaMeshBindingMappingClass = Class("hkaMeshBindingMapping", nullptr, 12, nullptr, 0, nullptr, 0, nullptr, 0, nullptr, nullptr, 0, 0);
const Class reflect::hkaMeshBindingClass = Class("hkaMeshBinding", &reflect::hkReferencedObjectClass, 48, nullptr, 0, nullptr, 0, nullptr, 0, nullptr, nullptr, 0, 0);
const TypeInfoRecord hkaMeshBindingMappingTypeInfo = {"hkaMeshBindingMapping", "!hkaMeshBinding::Mapping", FinishKind::NoFixup, CleanupKind::Custom, nullptr, 12};
const TypeInfoRecord hkaMeshBindingTypeInfo = {"hkaMeshBinding", "!hkaMeshBinding", FinishKind::ViaConstructor, CleanupKind::Virtual, nullptr, 48};

// @func 0x00A3B4B4 _GLOBAL__I_hkaPredictiveCompressedAnimationTrackCompressionParams (static init: hkaPredictiveCompressedAnimationTrackCompressionParamsClass, hkaPredictiveCompressedAnimationClass, hkaPredictiveCompressedAnimationTrackCompressionParamsTypeInfo, hkaPredictiveCompressedAnimationTypeInfo)
const Class reflect::hkaPredictiveCompressedAnimationTrackCompressionParamsClass = Class("hkaPredictiveCompressedAnimationTrackCompressionParams", nullptr, 32, nullptr, 0, nullptr, 0, nullptr, 0, nullptr, nullptr, 0, 0);
const Class reflect::hkaPredictiveCompressedAnimationClass = Class("hkaPredictiveCompressedAnimation", &reflect::hkaAnimationClass, 148, nullptr, 0, nullptr, 0, nullptr, 0, nullptr, nullptr, 0, 0);
const TypeInfoRecord hkaPredictiveCompressedAnimationTrackCompressionParamsTypeInfo = {"hkaPredictiveCompressedAnimationTrackCompressionParams", "!hkaPredictiveCompressedAnimation::TrackCompressionParams", FinishKind::None, CleanupKind::Trivial, nullptr, 32};
const TypeInfoRecord hkaPredictiveCompressedAnimationTypeInfo = {"hkaPredictiveCompressedAnimation", "!hkaPredictiveCompressedAnimation", FinishKind::ViaConstructor, CleanupKind::Virtual, nullptr, 148};

// @func 0x00A3BAB4 _GLOBAL__I_hkaSkeletonMapper (static init: hkaSkeletonMapperClass, hkaSkeletonMapperTypeInfo)
const Class reflect::hkaSkeletonMapperClass = Class("hkaSkeletonMapper", &reflect::hkReferencedObjectClass, 128, nullptr, 0, nullptr, 0, nullptr, 0, nullptr, nullptr, 0, 0);
const TypeInfoRecord hkaSkeletonMapperTypeInfo = {"hkaSkeletonMapper", "!hkaSkeletonMapper", FinishKind::Custom, CleanupKind::Virtual, nullptr, 128};

// @func 0x00A3C408 _GLOBAL__I_hkaSkeletonLocalFrameOnBone (static init: hkaSkeletonLocalFrameOnBoneClass, hkaSkeletonClass, hkaSkeletonLocalFrameOnBoneTypeInfo, hkaSkeletonTypeInfo)
const Class reflect::hkaSkeletonLocalFrameOnBoneClass = Class("hkaSkeletonLocalFrameOnBone", nullptr, 8, nullptr, 0, nullptr, 0, nullptr, 0, nullptr, nullptr, 0, 0);
const Class reflect::hkaSkeletonClass = Class("hkaSkeleton", &reflect::hkReferencedObjectClass, 84, nullptr, 0, nullptr, 0, nullptr, 0, nullptr, nullptr, 0, 0);
const TypeInfoRecord hkaSkeletonLocalFrameOnBoneTypeInfo = {"hkaSkeletonLocalFrameOnBone", "!hkaSkeleton::LocalFrameOnBone", FinishKind::NoFixup, CleanupKind::Function, &cleanupReferenceStruct, 8};
const TypeInfoRecord hkaSkeletonTypeInfo = {"hkaSkeleton", "!hkaSkeleton", FinishKind::RestoreVtable, CleanupKind::Virtual, nullptr, 84};

// @func 0x00A69544 _GLOBAL__I_hkaRagdollInstance (static init: hkaRagdollInstanceClass, hkaRagdollInstanceTypeInfo)
const Class reflect::hkaRagdollInstanceClass = Class("hkaRagdollInstance", &reflect::hkReferencedObjectClass, 48, nullptr, 0, nullptr, 0, nullptr, 0, nullptr, nullptr, 0, 0);
const TypeInfoRecord hkaRagdollInstanceTypeInfo = {"hkaRagdollInstance", "!hkaRagdollInstance", FinishKind::ViaConstructor, CleanupKind::Virtual, nullptr, 48};

// @func 0x00A7D98C hkDefaultClassNameRegistry static initialiser body
// @func 0x00A7D9E8 _GLOBAL__I_hkDefaultClassNameRegistry (static init: hkDefaultClassNameRegistrySingleton)
const SingletonRecord hkDefaultClassNameRegistrySingleton = {"hkDefaultClassNameRegistry", true};

// @func 0x00A7DAE4 _GLOBAL__I_hkTypeInfoRegistry (static init: hkTypeInfoRegistrySingleton)
const SingletonRecord hkTypeInfoRegistrySingleton = {"hkTypeInfoRegistry", true};

// @func 0x00A7DC9C _GLOBAL__I_hkVtableClassRegistry (static init: hkVtableClassRegistrySingleton)
const SingletonRecord hkVtableClassRegistrySingleton = {"hkVtableClassRegistry", true};

// @func 0x00A7E0D8 _GLOBAL__I_hkRegisterCheckUtil (static init: hkRegisterCheckUtilSingleton)
const SingletonRecord hkRegisterCheckUtilSingleton = {"hkRegisterCheckUtil", true};

// @func 0x00A88A7C _GLOBAL__I_[] (static init: )



// @func 0x009D4F44 _GLOBAL__I_hkpBallGun (static init: hkpBallGunClass, hkpBallGunTypeInfo)
// The original also filled the reflection attribute tables (UI ranges and defaults of the
// tweakable members) and resolved member-class pointers;
// the port records carry no member tables.
const Class reflect::hkpBallGunClass = Class("hkpBallGun", &reflect::hkpFirstPersonGunClass, 96, nullptr, 0, nullptr, 0, nullptr, 0, nullptr, nullptr, 0, 0);
const TypeInfoRecord hkpBallGunTypeInfo = {"hkpBallGun", "!hkpBallGun", FinishKind::ViaConstructor, CleanupKind::Virtual, nullptr, 96};

// @func 0x009D69FC _GLOBAL__I_hkpFirstPersonGun (static init: hkpFirstPersonGunClass, hkpFirstPersonGunTypeInfo)
// The original also filled the reflection attribute tables (UI ranges and defaults of the
// tweakable members) and resolved member-class pointers;
// the port records carry no member tables.
const Class reflect::hkpFirstPersonGunClass = Class("hkpFirstPersonGun", &reflect::hkReferencedObjectClass, 32, nullptr, 0, nullptr, 0, nullptr, 0, nullptr, nullptr, 0, 0);
const TypeInfoRecord hkpFirstPersonGunTypeInfo = {"hkpFirstPersonGun", "!hkpFirstPersonGun", FinishKind::ViaConstructor, CleanupKind::Virtual, nullptr, 32};

// @func 0x009D6D28 _GLOBAL__I_hkpGravityGun (static init: hkpGravityGunClass, hkpGravityGunTypeInfo)
// The original also filled the reflection attribute tables (UI ranges and defaults of the
// tweakable members) and resolved member-class pointers;
// the port records carry no member tables.
const Class reflect::hkpGravityGunClass = Class("hkpGravityGun", &reflect::hkpFirstPersonGunClass, 96, nullptr, 0, nullptr, 0, nullptr, 0, nullptr, nullptr, 0, 0);
const TypeInfoRecord hkpGravityGunTypeInfo = {"hkpGravityGun", "!hkpGravityGun", FinishKind::ViaConstructor, CleanupKind::Virtual, nullptr, 96};

// @func 0x009D72E4 _GLOBAL__I_hkpMountedBallGun (static init: hkpMountedBallGunClass, hkpMountedBallGunTypeInfo)
// The original also filled the reflection attribute tables (UI ranges and defaults of the
// tweakable members) and resolved member-class pointers;
// the port records carry no member tables.
const Class reflect::hkpMountedBallGunClass = Class("hkpMountedBallGun", &reflect::hkpBallGunClass, 112, nullptr, 0, nullptr, 0, nullptr, 0, nullptr, nullptr, 0, 0);
const TypeInfoRecord hkpMountedBallGunTypeInfo = {"hkpMountedBallGun", "!hkpMountedBallGun", FinishKind::ViaConstructor, CleanupKind::Virtual, nullptr, 112};

// @func 0x009D7C40 _GLOBAL__I_hkpProjectileGun (static init: hkpProjectileGunClass, hkpProjectileGunTypeInfo)
// The original also filled the reflection attribute tables (UI ranges and defaults of the
// tweakable members) and resolved member-class pointers;
// the port records carry no member tables.
const Class reflect::hkpProjectileGunClass = Class("hkpProjectileGun", &reflect::hkpFirstPersonGunClass, 64, nullptr, 0, nullptr, 0, nullptr, 0, nullptr, nullptr, 0, 0);
const TypeInfoRecord hkpProjectileGunTypeInfo = {"hkpProjectileGun", "!hkpProjectileGun", FinishKind::ViaConstructor, CleanupKind::Virtual, nullptr, 64};

// @func 0x009D8AF4 _GLOBAL__I_hkpSpringAction (static init: hkpSpringActionClass, hkpSpringActionTypeInfo)
// The original also filled the reflection attribute tables (UI ranges and defaults of the
// tweakable members) and resolved member-class pointers;
// the port records carry no member tables.
const Class reflect::hkpSpringActionClass = Class("hkpSpringAction", &reflect::hkpBinaryActionClass, 96, nullptr, 0, nullptr, 0, nullptr, 0, nullptr, nullptr, 0, 0);
const TypeInfoRecord hkpSpringActionTypeInfo = {"hkpSpringAction", "!hkpSpringAction", FinishKind::RestoreVtable, CleanupKind::Virtual, nullptr, 96};



// @func 0x00805F50 hkStaticClassNameRegistry::hkStaticClassNameRegistry
StaticClassNameRegistry::StaticClassNameRegistry(const Class* const* classes, int classVersion,
                                                 const char* name)
    : m_name(name)
    , m_classes(classes)
    , m_classVersion(classVersion)
    , m_ready(true)
{
}

// NOTE: on first use the console lays the listed classes out for the running
// platform (hkStructureLayout pass); the port's classes already describe the native
// layout, so the registry is ready from construction.
// @func 0x0080601C hkStaticClassNameRegistry::getClassByName
const Class* StaticClassNameRegistry::getClassByName(const char* name) const
{
    for (const Class* const* c = m_classes; *c; ++c)
        if (std::strcmp((*c)->getName(), name) == 0)
            return *c;
    return nullptr;
}

// @func 0x00806130 hkStaticClassNameRegistry::getClasses
void StaticClassNameRegistry::getClasses(Array<const Class*>& classesOut) const
{
    for (const Class* const* c = m_classes; *c; ++c)
        classesOut.pushBack(*c);
}

// The original's start-up entry constructed the built-in class name registry and linked
// the hkBuiltinTypeRegistry singleton; its shutdown entry reset the registry's vtables.
// @func 0x00802950 _GLOBAL__I_hkBuiltinTypeRegistry (static init: hkBuiltinClassNameRegistry, hkBuiltinTypeRegistrySingleton)
// @func 0x00802940 _GLOBAL__D_hkBuiltinTypeRegistry (static destruction: hkBuiltinClassNameRegistry)
const StaticClassNameRegistry hkBuiltinClassNameRegistry(hkBuiltinClasses, -1, "hk_2011.3.0-r1");
const SingletonRecord hkBuiltinTypeRegistrySingleton = {"hkBuiltinTypeRegistry", true};


// Debug-display colours (translucent white) of the character proxy and the trigger
// volume source files; only the debug display reads them.
// @func 0x009CEF50 _GLOBAL__I_hkpCharacterProxy (static init: hkpCharacterProxyDebugColor)
extern const color::Argb hkpCharacterProxyDebugColor;
const color::Argb hkpCharacterProxyDebugColor = color::rgbFromChars(0xFF, 0xFF, 0xFF, 0x70);
// @func 0x009D8DD0 _GLOBAL__I_hkpTriggerVolumeUtil (static init: hkpTriggerVolumeDebugColor)
extern const color::Argb hkpTriggerVolumeDebugColor;
const color::Argb hkpTriggerVolumeDebugColor = color::rgbFromChars(0xFF, 0xFF, 0xFF, 0x70);

// @func 0x009D8D28 _GLOBAL__I_hkpTriggerVolumeEventInfo (static init: hkpTriggerVolumeEventInfoClass, hkpTriggerVolumeClass, hkpTriggerVolumeEventInfoTypeInfo, hkpTriggerVolumeTypeInfo)
// The original also resolved 2 member-class pointers (the port records carry no member
// tables) and set the trigger volume debug colour.
const Class reflect::hkpTriggerVolumeEventInfoClass = Class("hkpTriggerVolumeEventInfo", nullptr, 16, nullptr, 0, nullptr, 0, nullptr, 0, nullptr, nullptr, 0, 0);
const Class reflect::hkpTriggerVolumeClass = Class("hkpTriggerVolume", &reflect::hkReferencedObjectClass, 52, nullptr, 0, nullptr, 0, nullptr, 0, nullptr, nullptr, 0, 0);
const TypeInfoRecord hkpTriggerVolumeEventInfoTypeInfo = {"hkpTriggerVolumeEventInfo", "!hkpTriggerVolume::EventInfo", FinishKind::None, CleanupKind::Trivial, nullptr, 16};
const TypeInfoRecord hkpTriggerVolumeTypeInfo = {"hkpTriggerVolume", "!hkpTriggerVolume", FinishKind::ViaConstructor, CleanupKind::Virtual, nullptr, 52};
extern const color::Argb hkpTriggerVolumeColor;
const color::Argb hkpTriggerVolumeColor = color::rgbFromChars(0xFF, 0xFF, 0xFF, 0x70);


// hkpNullAgent's shared instance: the agent the dispatcher hands out for shape pairs
// that need no collision processing (a reference-counted object with static storage).
// @func 0x008DC574 _GLOBAL__I_hkpNullAgent (static init: s_nullAgent)
// @func 0x008DC564 _GLOBAL__D_hkpNullAgent (static destruction: s_nullAgent)
extern trivial::hkpNullAgent hkpNullAgentInstance;
trivial::hkpNullAgent hkpNullAgentInstance;


// The member type table of hkClassMember.cpp, filled by its start-up entry.
// @func 0x007D6820 _GLOBAL__I_hkClassMember (static init: hkClassMember type properties)
namespace {
const ClassMemberTypeProperties kClassMemberTypeProperties[kNumClassMemberTypes] = {
    {0, "void", -1, -1},
    {1, "hkBool", 1, 1},
    {2, "hkChar", 1, 1},
    {3, "hkInt8", 1, 1},
    {4, "hkUint8", 1, 1},
    {5, "hkInt16", 2, 2},
    {6, "hkUint16", 2, 2},
    {7, "hkInt32", 4, 4},
    {8, "hkUint32", 4, 4},
    {9, "hkInt64", 8, 8},
    {10, "hkUint64", 8, 8},
    {11, "hkReal", 4, 4},
    {12, "hkVector4", 16, 16},
    {13, "hkQuaternion", 16, 16},
    {14, "hkMatrix3", 48, 16},
    {15, "hkRotation", 48, 16},
    {16, "hkQsTransform", 48, 16},
    {17, "hkMatrix4", 64, 16},
    {18, "hkTransform", 64, 16},
    {19, "hkZero", -1, -1},
    {20, "hkPointer", 4, 4},
    {21, "hkFunctionPointer", 4, 4},
    {22, "hkArray", 12, 4},
    {23, "hkInplaceArray", -1, -1},
    {24, "hkEnum", -1, -1},
    {25, "hkStruct", -1, -1},
    {26, "hkSimpleArray", 8, 4},
    {27, "hkHomogeneousArray", 12, 4},
    {28, "hkVariant", 8, 4},
    {29, "char*", 4, 4},
    {30, "hkUlong", 4, 4},
    {31, "hkFlags", -1, -1},
    {32, "hkHalf", 2, 2},
    {33, "hkStringPtr", 4, 4},
    {34, "hkRelArray", 4, 2},
    {35, "hkTypeMax", -1, -1},
};
} // namespace

const ClassMemberTypeProperties& classMemberTypeProperties(int type)
{
    if (type < 0 || type >= kNumClassMemberTypes)
        type = kNumClassMemberTypes - 1; // hkTypeMax
    return kClassMemberTypeProperties[type];
}

// -- Start-up records of source files whose class parents are defined elsewhere --
namespace reflect {
extern const Class hkpSampledHeightFieldShapeClass;
extern const Class hkpCompressedSampledHeightFieldShapeClass;
extern const Class hkpNullCollisionFilterClass;
extern const Class hkpPhantomCallbackShapeClass;
extern const Class hkpRayCollidableFilterClass;
extern const Class hkpShapeCollectionFilterClass;
extern const Class hkpPairCollisionFilterMapPairFilterKeyOverrideTypeClass;
extern const Class hkpPairCollisionFilterClass;
extern const Class hkpVehicleSuspensionSuspensionWheelParametersClass;
extern const Class hkMeshSectionClass;
extern const Class hkpConstraintCollisionFilterClass;
extern const Class hkpCollisionFilterListClass;
extern const Class hkpMaterialClass;
extern const Class hkaAnimationPreviewColorContainerClass;
extern const Class hkaBoneAttachmentClass;
extern const Class hkpAabbPhantomClass;
extern const Class hkxAttributeHolderClass;
extern const Class hkpBallSocketChainDataConstraintInfoClass;
extern const Class hkpBallSocketChainDataClass;
} // namespace reflect

namespace {
Class plainClass(const char* name, const Class* parent, int objectSize)
{
    return Class(name, parent, objectSize, nullptr, 0, nullptr, 0, nullptr, 0, nullptr, nullptr, 0, 0);
}
} // namespace

// hkpCdBody's file: the class record is in hkClassRegistry.cpp.
const TypeInfoRecord hkpCdBodyTypeInfo = {"hkpCdBody", "!hkpCdBody", FinishKind::None, CleanupKind::Trivial, nullptr, 16};

// @func 0x0087D420 _GLOBAL__I_hkpCompressedSampledHeightFieldShape (static init: hkpCompressedSampledHeightFieldShapeClass, TypeInfo)
const Class reflect::hkpCompressedSampledHeightFieldShapeClass = plainClass("hkpCompressedSampledHeightFieldShape", &reflect::hkpSampledHeightFieldShapeClass, 160);
const TypeInfoRecord hkpCompressedSampledHeightFieldShapeTypeInfo = {"hkpCompressedSampledHeightFieldShape", "!hkpCompressedSampledHeightFieldShape", FinishKind::ViaConstructor, CleanupKind::Virtual, nullptr, 160};

// @func 0x0087F10C _GLOBAL__I_hkpNullCollisionFilter (static init: hkpNullCollisionFilterClass, TypeInfo)
const Class reflect::hkpNullCollisionFilterClass = plainClass("hkpNullCollisionFilter", &reflect::hkpCollisionFilterClass, 48);
const TypeInfoRecord hkpNullCollisionFilterTypeInfo = {"hkpNullCollisionFilter", "!hkpNullCollisionFilter", FinishKind::ViaConstructor, CleanupKind::Virtual, nullptr, 48};

// @func 0x0087F1A4 _GLOBAL__I_hkpPhantomCallbackShape (static init: hkpPhantomCallbackShapeClass)
const Class reflect::hkpPhantomCallbackShapeClass = plainClass("hkpPhantomCallbackShape", &reflect::hkpShapeClass, 16);

// @func 0x0087F23C _GLOBAL__I_hkpRayCollidableFilter (static init: hkpRayCollidableFilterClass)
const Class reflect::hkpRayCollidableFilterClass = plainClass("hkpRayCollidableFilter", nullptr, 4);

// @func 0x0087F634 _GLOBAL__I_hkpShapeCollectionFilter (static init: hkpShapeCollectionFilterClass)
const Class reflect::hkpShapeCollectionFilterClass = plainClass("hkpShapeCollectionFilter", nullptr, 4);

// @func 0x0087B5B4 _GLOBAL__I_hkpCollisionFilterList (static init: hkpCollisionFilterListClass, TypeInfo)
const Class reflect::hkpCollisionFilterListClass = plainClass("hkpCollisionFilterList", &reflect::hkpCollisionFilterClass, 60);
const TypeInfoRecord hkpCollisionFilterListTypeInfo = {"hkpCollisionFilterList", "!hkpCollisionFilterList", FinishKind::ViaConstructor, CleanupKind::Virtual, nullptr, 60};

// @func 0x009048C0 _GLOBAL__I_hkpPairCollisionFilter (static init: hkpPairCollisionFilterMapPairFilterKeyOverrideTypeClass, hkpPairCollisionFilterClass, TypeInfo)
const Class reflect::hkpPairCollisionFilterMapPairFilterKeyOverrideTypeClass = plainClass("hkpPairCollisionFilterMapPairFilterKeyOverrideType", nullptr, 12);
const Class reflect::hkpPairCollisionFilterClass = plainClass("hkpPairCollisionFilter", &reflect::hkpCollisionFilterClass, 64);
const TypeInfoRecord hkpPairCollisionFilterTypeInfo = {"hkpPairCollisionFilter", "!hkpPairCollisionFilter", FinishKind::ViaConstructor, CleanupKind::Virtual, nullptr, 64};
const TypeInfoRecord hkpPairCollisionFilterMapPairFilterKeyOverrideTypeTypeInfo = {"hkpPairCollisionFilterMapPairFilterKeyOverrideType", "!hkpPairCollisionFilter::MapPairFilterKeyOverrideType", FinishKind::None, CleanupKind::Trivial, nullptr, 12};

// @func 0x009024C4 _GLOBAL__I_hkpConstraintCollisionFilter (static init: hkpConstraintCollisionFilterClass, TypeInfo)
const Class reflect::hkpConstraintCollisionFilterClass = plainClass("hkpConstraintCollisionFilter", &reflect::hkpPairCollisionFilterClass, 68);
const TypeInfoRecord hkpConstraintCollisionFilterTypeInfo = {"hkpConstraintCollisionFilter", "!hkpConstraintCollisionFilter", FinishKind::ViaConstructor, CleanupKind::Virtual, nullptr, 68};

// @func 0x009F97DC _GLOBAL__I_hkpVehicleSuspension (static init: hkpVehicleSuspensionSuspensionWheelParametersClass, hkpVehicleSuspensionClass (in hkClassRegistry.cpp), TypeInfo)
const Class reflect::hkpVehicleSuspensionSuspensionWheelParametersClass = plainClass("hkpVehicleSuspensionSuspensionWheelParameters", nullptr, 48);
const TypeInfoRecord hkpVehicleSuspensionSuspensionWheelParametersTypeInfo = {"hkpVehicleSuspensionSuspensionWheelParameters", "!hkpVehicleSuspension::SuspensionWheelParameters", FinishKind::None, CleanupKind::Trivial, nullptr, 48};

// @func 0x00A02E28 _GLOBAL__I_hkMeshSection (static init: hkMeshMaterialClass (in hkClassTypes.cpp), hkMeshSectionClass, TypeInfo)
const Class reflect::hkMeshSectionClass = plainClass("hkMeshSection", nullptr, 40);
const TypeInfoRecord hkMeshSectionTypeInfo = {"hkMeshSection", "!hkMeshSection", FinishKind::None, CleanupKind::Trivial, nullptr, 40};

// @func 0x00904504 _GLOBAL__I_hkpMaterial (static init: hkpMaterialClass, TypeInfo)
const Class reflect::hkpMaterialClass = plainClass("hkpMaterial", nullptr, 12);
const TypeInfoRecord hkpMaterialTypeInfo = {"hkpMaterial", "!hkpMaterial", FinishKind::NoFixup, CleanupKind::Trivial, nullptr, 12};

// @func 0x00A3A2AC _GLOBAL__I_hkaAnimationPreviewColorContainer (static init: hkaAnimationPreviewColorContainerClass, TypeInfo)
const Class reflect::hkaAnimationPreviewColorContainerClass = plainClass("hkaAnimationPreviewColorContainer", &reflect::hkReferencedObjectClass, 20);
const TypeInfoRecord hkaAnimationPreviewColorContainerTypeInfo = {"hkaAnimationPreviewColorContainer", "!hkaAnimationPreviewColorContainer", FinishKind::RestoreVtable, CleanupKind::Virtual, nullptr, 20};

// @func 0x00A3A994 _GLOBAL__I_hkaBoneAttachment (static init: hkaBoneAttachmentClass, TypeInfo)
const Class reflect::hkaBoneAttachmentClass = plainClass("hkaBoneAttachment", &reflect::hkReferencedObjectClass, 96);
const TypeInfoRecord hkaBoneAttachmentTypeInfo = {"hkaBoneAttachment", "!hkaBoneAttachment", FinishKind::ViaConstructor, CleanupKind::Virtual, nullptr, 96};

// @func 0x00900408 _GLOBAL__I_hkpAabbPhantom (static init: hkpAabbPhantomClass, TypeInfo)
const Class reflect::hkpAabbPhantomClass = plainClass("hkpAabbPhantom", &reflect::hkpPhantomClass, 208);
const TypeInfoRecord hkpAabbPhantomTypeInfo = {"hkpAabbPhantom", "!hkpAabbPhantom", FinishKind::ViaConstructor, CleanupKind::Virtual, nullptr, 208};

// @func 0x00855B04 _GLOBAL__I_hkxAttributeHolder (static init: hkxAttributeHolderClass, TypeInfo)
const Class reflect::hkxAttributeHolderClass = plainClass("hkxAttributeHolder", &reflect::hkReferencedObjectClass, 20);
const TypeInfoRecord hkxAttributeHolderTypeInfo = {"hkxAttributeHolder", "!hkxAttributeHolder", FinishKind::RestoreVtable, CleanupKind::Virtual, nullptr, 20};

// @func 0x00900994 _GLOBAL__I_hkpBallSocketChainData (static init: hkpBallSocketChainDataConstraintInfoClass, hkpBallSocketChainDataClass, TypeInfo x2)
const Class reflect::hkpBallSocketChainDataConstraintInfoClass = plainClass("hkpBallSocketChainDataConstraintInfo", nullptr, 32);
const Class reflect::hkpBallSocketChainDataClass = plainClass("hkpBallSocketChainData", &reflect::hkpConstraintChainDataClass, 52);
const TypeInfoRecord hkpBallSocketChainDataConstraintInfoTypeInfo = {"hkpBallSocketChainDataConstraintInfo", "!hkpBallSocketChainData::ConstraintInfo", FinishKind::None, CleanupKind::Trivial, nullptr, 32};
const TypeInfoRecord hkpBallSocketChainDataTypeInfo = {"hkpBallSocketChainData", "!hkpBallSocketChainData", FinishKind::ViaConstructor, CleanupKind::Virtual, nullptr, 52};

namespace {

const TypeInfoRecord* const kTypeInfoRecords[] = {
    &hkpCdBodyTypeInfo,
    &hkpCompressedSampledHeightFieldShapeTypeInfo,
    &hkpNullCollisionFilterTypeInfo,
    &hkpCollisionFilterListTypeInfo,
    &hkpPairCollisionFilterTypeInfo,
    &hkpPairCollisionFilterMapPairFilterKeyOverrideTypeTypeInfo,
    &hkpConstraintCollisionFilterTypeInfo,
    &hkpVehicleSuspensionSuspensionWheelParametersTypeInfo,
    &hkMeshSectionTypeInfo,
    &hkpMaterialTypeInfo,
    &hkaAnimationPreviewColorContainerTypeInfo,
    &hkaBoneAttachmentTypeInfo,
    &hkpAabbPhantomTypeInfo,
    &hkxAttributeHolderTypeInfo,
    &hkpBallSocketChainDataConstraintInfoTypeInfo,
    &hkpBallSocketChainDataTypeInfo,
    &hkpTriggerVolumeEventInfoTypeInfo,
    &hkpTriggerVolumeTypeInfo,
    &hkpBallGunTypeInfo,
    &hkpFirstPersonGunTypeInfo,
    &hkpGravityGunTypeInfo,
    &hkpMountedBallGunTypeInfo,
    &hkpProjectileGunTypeInfo,
    &hkpSpringActionTypeInfo,
    &hkLocalFrameGroupTypeInfo,
    &hkSimpleLocalFrameTypeInfo,
    &hkRefCountedPropertiesEntryTypeInfo,
    &hkRefCountedPropertiesTypeInfo,
    &hkBaseObjectTypeInfo,
    &hkMemoryResourceHandleExternalLinkTypeInfo,
    &hkMemoryResourceHandleTypeInfo,
    &hkMemoryResourceContainerTypeInfo,
    &hkAlignSceneToNodeOptionsTypeInfo,
    &hkxBlobMeshShapeTypeInfo,
    &hkxEnvironmentVariableTypeInfo,
    &hkxEnvironmentTypeInfo,
    &hkxMaterialEffectTypeInfo,
    &hkxMaterialTextureStageTypeInfo,
    &hkxMaterialPropertyTypeInfo,
    &hkxMaterialTypeInfo,
    &hkxMaterialShaderTypeInfo,
    &hkxMaterialShaderSetTypeInfo,
    &hkxMeshUserChannelInfoTypeInfo,
    &hkxMeshTypeInfo,
    &hkxNodeAnnotationDataTypeInfo,
    &hkxNodeTypeInfo,
    &hkxNodeSelectionSetTypeInfo,
    &hkxSceneTypeInfo,
    &hkxTextureFileTypeInfo,
    &hkxTextureInplaceTypeInfo,
    &hkxVertexBufferVertexDataTypeInfo,
    &hkxVertexBufferTypeInfo,
    &hkpBoxShapeTypeInfo,
    &hkpBvShapeTypeInfo,
    &hkpCapsuleShapeTypeInfo,
    &hkpCompressedMeshShapeChunkTypeInfo,
    &hkpCompressedMeshShapeBigTriangleTypeInfo,
    &hkpCompressedMeshShapeConvexPieceTypeInfo,
    &hkpCompressedMeshShapeTypeInfo,
    &hkpConvexListShapeTypeInfo,
    &hkpConvexPieceMeshShapeTypeInfo,
    &hkpConvexTransformShapeTypeInfo,
    &hkpConvexTranslateShapeTypeInfo,
    &hkpConvexVerticesShapeTypeInfo,
    &hkpCylinderShapeTypeInfo,
    &hkpExtendedMeshShapeSubpartTypeInfo,
    &hkpExtendedMeshShapeTrianglesSubpartTypeInfo,
    &hkpExtendedMeshShapeShapesSubpartTypeInfo,
    &hkpExtendedMeshShapeTypeInfo,
    &hkpStorageExtendedMeshShapeMaterialTypeInfo,
    &hkpStorageExtendedMeshShapeMeshSubpartStorageTypeInfo,
    &hkpStorageExtendedMeshShapeShapeSubpartStorageTypeInfo,
    &hkpStorageExtendedMeshShapeTypeInfo,
    &hkpPlaneShapeTypeInfo,
    &hkpSampledHeightFieldShapeCoarseMinMaxLevelTypeInfo,
    &hkpSampledHeightFieldShapeTypeInfo,
    &hkpStorageSampledHeightFieldShapeTypeInfo,
    &hkpTriSampledHeightFieldBvTreeShapeTypeInfo,
    &hkpTriSampledHeightFieldCollectionTypeInfo,
    &hkpListShapeChildInfoTypeInfo,
    &hkpListShapeTypeInfo,
    &hkpFastMeshShapeTypeInfo,
    &hkpMeshShapeSubpartTypeInfo,
    &hkpMeshShapeTypeInfo,
    &hkpStorageMeshShapeSubpartStorageTypeInfo,
    &hkpStorageMeshShapeTypeInfo,
    &hkpMoppBvTreeShapeTypeInfo,
    &hkpMultiRayShapeRayTypeInfo,
    &hkpMultiRayShapeTypeInfo,
    &hkpMultiSphereShapeTypeInfo,
    &hkpShapeBaseTypeInfo,
    &hkpShapeTypeInfo,
    &hkpSimpleMeshShapeTriangleTypeInfo,
    &hkpSimpleMeshShapeTypeInfo,
    &hkpSphereRepShapeTypeInfo,
    &hkpSphereShapeTypeInfo,
    &hkpTransformShapeTypeInfo,
    &hkpTriangleShapeTypeInfo,
    &hkcdShapeTypeTypeInfo,
    &hkcdShapeDispatchTypeTypeInfo,
    &hkcdShapeInfoCodecTypeTypeInfo,
    &hkcdShapeTypeInfo,
    &hkpConstraintAtomTypeInfo,
    &hkpSetupStabilizationAtomTypeInfo,
    &hkpBallSocketConstraintAtomTypeInfo,
    &hkpStiffSpringConstraintAtomTypeInfo,
    &hkpSetLocalTransformsConstraintAtomTypeInfo,
    &hkpSetLocalTranslationsConstraintAtomTypeInfo,
    &hkpSetLocalRotationsConstraintAtomTypeInfo,
    &hkpOverwritePivotConstraintAtomTypeInfo,
    &hkpLinConstraintAtomTypeInfo,
    &hkpLinSoftConstraintAtomTypeInfo,
    &hkpLinLimitConstraintAtomTypeInfo,
    &hkp2dAngConstraintAtomTypeInfo,
    &hkpAngConstraintAtomTypeInfo,
    &hkpAngLimitConstraintAtomTypeInfo,
    &hkpTwistLimitConstraintAtomTypeInfo,
    &hkpConeLimitConstraintAtomTypeInfo,
    &hkpAngFrictionConstraintAtomTypeInfo,
    &hkpAngMotorConstraintAtomTypeInfo,
    &hkpRagdollMotorConstraintAtomTypeInfo,
    &hkpLinFrictionConstraintAtomTypeInfo,
    &hkpLinMotorConstraintAtomTypeInfo,
    &hkpPulleyConstraintAtomTypeInfo,
    &hkpRackAndPinionConstraintAtomTypeInfo,
    &hkpCogWheelConstraintAtomTypeInfo,
    &hkpModifierConstraintAtomTypeInfo,
    &hkpMassChangerModifierConstraintAtomTypeInfo,
    &hkpCenterOfMassChangerModifierConstraintAtomTypeInfo,
    &hkpBreakableConstraintDataTypeInfo,
    &hkpBreakableMultiMaterialInverseMappingDescriptorTypeInfo,
    &hkpBreakableMultiMaterialInverseMappingTypeInfo,
    &hkpCachingShapePhantomTypeInfo,
    &hkpConstraintChainInstanceActionTypeInfo,
    &hkpConstraintChainInstanceTypeInfo,
    &hkpConstraintInstanceSmallArraySerializeOverrideTypeTypeInfo,
    &hkpConstraintInstanceTypeInfo,
    &hkpEntitySmallArraySerializeOverrideTypeTypeInfo,
    &hkpEntitySpuCollisionCallbackTypeInfo,
    &hkpEntityExtendedListenersTypeInfo,
    &hkpEntityTypeInfo,
    &hkpExtendedMeshShapeBreakableMaterialTypeInfo,
    &hkpGenericConstraintDataTypeInfo,
    &hkpListShapeBreakableMaterialTypeInfo,
    &hkpMalleableConstraintDataTypeInfo,
    &hkpPhysicsSystemTypeInfo,
    &hkpPoweredChainDataConstraintInfoTypeInfo,
    &hkpPoweredChainDataTypeInfo,
    &hkpRigidBodyTypeInfo,
    &hkpSimpleBreakableMaterialTypeInfo,
    &hkpSimpleShapePhantomCollisionDetailTypeInfo,
    &hkpSimpleShapePhantomTypeInfo,
    &hkpStaticCompoundShapeBreakableMaterialTypeInfo,
    &hkpStiffSpringChainDataConstraintInfoTypeInfo,
    &hkpStiffSpringChainDataTypeInfo,
    &hkpWorldCinfoTypeInfo,
    &hkpWorldTypeInfo,
    &hkpBvCompressedMeshShapeTypeInfo,
    &hkpStaticCompoundShapeInstanceTypeInfo,
    &hkpStaticCompoundShapeTypeInfo,
    &hkpAngularDashpotActionTypeInfo,
    &hkpDashpotActionTypeInfo,
    &hkpMotorActionTypeInfo,
    &hkpMouseSpringActionTypeInfo,
    &hkpPhysicsSystemWithContactsTypeInfo,
    &hkpReorientActionTypeInfo,
    &hkpSerializedTrack1nInfoTypeInfo,
    &hkpSerializedSubTrack1nInfoTypeInfo,
    &hkpSerializedAgentNnEntryTypeInfo,
    &hkpVehicleInstanceWheelInfoTypeInfo,
    &hkpVehicleInstanceTypeInfo,
    &hkMeshBoneIndexMappingTypeInfo,
    &hkIndexedTransformSetTypeInfo,
    &hkMemoryMeshBodyTypeInfo,
    &hkMemoryMeshMaterialTypeInfo,
    &hkMemoryMeshShapeTypeInfo,
    &hkMemoryMeshTextureTypeInfo,
    &hkMemoryMeshVertexBufferTypeInfo,
    &hkMultipleVertexBufferVertexBufferInfoTypeInfo,
    &hkMultipleVertexBufferElementInfoTypeInfo,
    &hkMultipleVertexBufferLockedElementTypeInfo,
    &hkMultipleVertexBufferTypeInfo,
    &hkSkinnedMeshShapeBoneSectionTypeInfo,
    &hkSkinnedMeshShapePartTypeInfo,
    &hkStorageSkinnedMeshShapeTypeInfo,
    &hkSkinnedRefMeshShapeTypeInfo,
    &hkaAnimationBindingTypeInfo,
    &hkaFootstepAnalysisInfoTypeInfo,
    &hkaFootstepAnalysisInfoContainerTypeInfo,
    &hkaMeshBindingMappingTypeInfo,
    &hkaMeshBindingTypeInfo,
    &hkaPredictiveCompressedAnimationTrackCompressionParamsTypeInfo,
    &hkaPredictiveCompressedAnimationTypeInfo,
    &hkaSkeletonMapperTypeInfo,
    &hkaSkeletonLocalFrameOnBoneTypeInfo,
    &hkaSkeletonTypeInfo,
    &hkaRagdollInstanceTypeInfo,
};

const SingletonRecord* const kSingletonRecords[] = {
    &hkBuiltinTypeRegistrySingleton,
    &hkReferencedObjectLockSingleton,
    &hkDummySingletonSingleton,
    &hkErrorSingleton,
    &hkFileSystemSingleton,
    &hkStackTracerSingleton,
    &hkSemaphoreBusyAllocatorSingleton,
    &hkVersionPatchManagerSingleton,
    &hkSerializeDeprecatedSingleton,
    &hkDefaultClassNameRegistrySingleton,
    &hkTypeInfoRegistrySingleton,
    &hkVtableClassRegistrySingleton,
    &hkRegisterCheckUtilSingleton,
};

} // namespace

const TypeInfoRecord* findTypeInfoRecord(const char* name)
{
    for (const TypeInfoRecord* record : kTypeInfoRecords) {
        if (std::strcmp(record->typeName, name) == 0 || std::strcmp(record->scopedName, name) == 0)
            return record;
    }
    return nullptr;
}

const SingletonRecord* findSingletonRecord(const char* name)
{
    for (const SingletonRecord* record : kSingletonRecords) {
        if (std::strcmp(record->name, name) == 0)
            return record;
    }
    return nullptr;
}

} // namespace hk

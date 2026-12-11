#include "middleware/havok/hkTypeInfo.h"

namespace hk {

// Every reflected Havok class has an hkTypeInfo record (name, scoped "!name", finish
// function, cleanup function, vtable). The packfile loader calls the finish function on
// each object after fixing up pointers in place, and the cleanup function when the
// loaded data is unloaded. Most classes only need one of the generic versions below.

// Classes whose loaded image needs no fix-ups (plain data, or no vtable / no members
// that need re-initialising).
// @func 0x007C9680 hkAabb::finishLoadedObject
// @func 0x007C9800 hkRangeRealAttribute::finishLoadedObject
// @func 0x007C9804 hkRangeInt32Attribute::finishLoadedObject
// @func 0x007C9808 hkUiAttribute::finishLoadedObject
// @func 0x007C980C hkGizmoAttribute::finishLoadedObject
// @func 0x007C9810 hkModelerNodeTypeAttribute::finishLoadedObject
// @func 0x007C9814 hkLinkAttribute::finishLoadedObject
// @func 0x007C9818 hkSemanticsAttribute::finishLoadedObject
// @func 0x007C981C hkDescriptionAttribute::finishLoadedObject
// @func 0x007C9820 hkArrayTypeAttribute::finishLoadedObject
// @func 0x007C9824 hkDataObjectTypeAttribute::finishLoadedObject
// @func 0x007C9828 hkDocumentationAttribute::finishLoadedObject
// @func 0x007C9F5C hkBitField::finishLoadedObject
// @func 0x007CA0C0 hkClassEnum::Item::finishLoadedObject
// @func 0x007CA754 hkCustomAttributes::Attribute::finishLoadedObject
// @func 0x007CAA90 hkGeometry::Triangle::finishLoadedObject
// @func 0x007CBB54 hkQTransform::finishLoadedObject
// @func 0x007CBE8C hkRefCountedProperties::Entry::finishLoadedObject
// @func 0x007CC0A0 hkSetUint32::finishLoadedObject
// @func 0x007CBE90 hkSetunsignedinthkContainerHeapAllocatorhkMapOperationsunsignedint_typename::finishLoadedObject
// @func 0x007D44E0 hkBaseObject::finishLoadedObject
// @func 0x00857364 hkxMaterial::TextureStage::finishLoadedObject
// @func 0x0085B2CC hkxVertexBuffer::VertexData::finishLoadedObject
// @func 0x0085B2D0 hkxVertexDescription::ElementDecl::finishLoadedObject
// @func 0x0087A968 hkpAgent1nSector::finishLoadedObject
// @func 0x0087AB9C hkpBroadPhaseHandle::finishLoadedObject
// @func 0x0087B9C4 hkpCompressedMeshShape::Chunk::finishLoadedObject
// @func 0x0087B68C hkpCompressedMeshShape::BigTriangle::finishLoadedObject
// @func 0x0087B690 hkpCompressedMeshShape::ConvexPiece::finishLoadedObject
// @func 0x0087CBF8 hkpExtendedMeshShape::Subpart::finishLoadedObject
// @func 0x0087C880 hkpExtendedMeshShape::TrianglesSubpart::finishLoadedObject
// @func 0x0087CC44 hkpStorageExtendedMeshShape::Material::finishLoadedObject
// @func 0x0087D8E4 hkpSampledHeightFieldShape::CoarseMinMaxLevel::finishLoadedObject
// @func 0x0087DEDC hkpListShape::ChildInfo::finishLoadedObject
// @func 0x0087E304 hkpMeshShape::Subpart::finishLoadedObject
// @func 0x0087EA60 hkpMultiRayShape::Ray::finishLoadedObject
// @func 0x0087FE38 hkpSimpleMeshShape::Triangle::finishLoadedObject
// @func 0x00880624 hkpTypedBroadPhaseHandle::finishLoadedObject
// @func 0x008F9918 hkcdDynamicTree::Codec32::finishLoadedObject
// @func 0x008F9920 hkcdDynamicTree::Codec18::finishLoadedObject
// @func 0x008F991C hkcdDynamicTree::CodecRawUlong::finishLoadedObject
// @func 0x008F959C hkcdDynamicTree::CodecRawUint::finishLoadedObject
// @func 0x008F9928 hkcdDynamicTreeCodecRawunsignedlong_typename::finishLoadedObject
// @func 0x008F9924 hkcdDynamicTreeCodecRawunsignedint_typename::finishLoadedObject
// @func 0x008F9B18 hkcdDynamicTree::CentroidMetric::finishLoadedObject
// @func 0x008F9B14 hkcdDynamicTree::BalanceMetric::finishLoadedObject
// @func 0x008F9934 hkcdDynamicTree::AnisotropicMetric::finishLoadedObject
// @func 0x008FA02C hkcdDynamicTree::DefaultTreePtrStorage::finishLoadedObject
// @func 0x008FA034 hkcdDynamicTree::DefaultTree48Storage::finishLoadedObject
// @func 0x008FA030 hkcdDynamicTree::DefaultTree32Storage::finishLoadedObject
// @func 0x008F9B1C hkcdDynamicTreeTreehkcdDynamicTreeDynamicStoragePtr_typename::finishLoadedObject
// @func 0x008FA03C hkcdDynamicTreeTreehkcdDynamicTreeDynamicStorage32_typename::finishLoadedObject
// @func 0x008FA038 hkcdDynamicTreeTreehkcdDynamicTreeDynamicStorage16_typename::finishLoadedObject
// @func 0x008FA888 hkcdDynamicTree::DynamicStoragePtr::finishLoadedObject
// @func 0x008FA884 hkcdDynamicTree::DynamicStorage32::finishLoadedObject
// @func 0x008FA880 hkcdDynamicTree::DynamicStorage16::finishLoadedObject
// @func 0x008FA87C hkcdDynamicTreeDynamicStorage0hkcdDynamicTreeAnisotropicMetrichkcdDynamicTreeCodecRawUlong_typename::finishLoadedObject
// @func 0x008FA878 hkcdDynamicTreeDefaultDynamicStoragehkcdDynamicTreeCodecRawUlong_typename::finishLoadedObject
// @func 0x008FA874 hkcdDynamicTreeDynamicStorage0hkcdDynamicTreeAnisotropicMetrichkcdDynamicTreeCodecRawUint_typename::finishLoadedObject
// @func 0x008FA870 hkcdDynamicTreeDefaultDynamicStoragehkcdDynamicTreeCodecRawUint_typename::finishLoadedObject
// @func 0x008FA86C hkcdDynamicTreeDynamicStorage0hkcdDynamicTreeAnisotropicMetrichkcdDynamicTreeCodec32_typename::finishLoadedObject
// @func 0x008FA1E4 hkcdDynamicTreeDefaultDynamicStoragehkcdDynamicTreeCodec32_typename::finishLoadedObject
// @func 0x008FABD4 hkcdStaticMeshTreeBase::Section::SharedVertices::finishLoadedObject
// @func 0x008FABD8 hkcdStaticMeshTreeBase::Section::Primitives::finishLoadedObject
// @func 0x008FABDC hkcdStaticMeshTreeBase::Section::DataRuns::finishLoadedObject
// @func 0x008FB0CC hkcdStaticMeshTreeBase::Section::finishLoadedObject
// @func 0x008FABE0 hkcdStaticMeshTreeBase::Primitive::finishLoadedObject
// @func 0x008FABE4 hkcdStaticMeshTreeDefaultDataRun::finishLoadedObject
// @func 0x008FABE8 hkcdStaticMeshTreeBasePrimitiveDataRunBaseunsignedshort_typename::finishLoadedObject
// @func 0x008FB328 hkcdStaticTree::Codec3Axis::finishLoadedObject
// @func 0x008FB32C hkcdStaticTree::Codec3Axis4::finishLoadedObject
// @func 0x008FB330 hkcdStaticTree::Codec3Axis5::finishLoadedObject
// @func 0x008FB334 hkcdStaticTree::Codec3Axis6::finishLoadedObject
// @func 0x008FBCA8 hkcdStaticTree::DefaultTreeStorage4::finishLoadedObject
// @func 0x008FB62C hkcdStaticTree::DefaultTreeStorage5::finishLoadedObject
// @func 0x008FBCC0 hkcdStaticTree::DefaultTreeStorage6::finishLoadedObject
// @func 0x008FBCBC hkcdStaticTree::DefaultTreeStorage32::finishLoadedObject
// @func 0x008FBCB8 hkcdStaticTreeTreehkcdStaticTreeDynamicStorage4_typename::finishLoadedObject
// @func 0x008FBCB4 hkcdStaticTreeTreehkcdStaticTreeDynamicStorage5_typename::finishLoadedObject
// @func 0x008FBCB0 hkcdStaticTreeTreehkcdStaticTreeDynamicStorage6_typename::finishLoadedObject
// @func 0x008FBCAC hkcdStaticTreeTreehkcdStaticTreeDynamicStorage32_typename::finishLoadedObject
// @func 0x008FC564 hkcdStaticTree::DynamicStorage4::finishLoadedObject
// @func 0x008FBEE8 hkcdStaticTree::DynamicStorage5::finishLoadedObject
// @func 0x008FC57C hkcdStaticTree::DynamicStorage6::finishLoadedObject
// @func 0x008FC578 hkcdStaticTree::DynamicStorage32::finishLoadedObject
// @func 0x008FC574 hkcdStaticTreeDynamicStoragehkcdStaticTreeCodec3Axis4_typename::finishLoadedObject
// @func 0x008FC570 hkcdStaticTreeDynamicStoragehkcdStaticTreeCodec3Axis5_typename::finishLoadedObject
// @func 0x008FC56C hkcdStaticTreeDynamicStoragehkcdStaticTreeCodec3Axis6_typename::finishLoadedObject
// @func 0x008FC568 hkcdStaticTreeDynamicStoragehkcdStaticTreeCodecRaw_typename::finishLoadedObject
// @func 0x008FE68C hkcdShapeType::finishLoadedObject
// @func 0x008FE690 hkcdShapeDispatchType::finishLoadedObject
// @func 0x008FE694 hkcdShapeInfoCodecType::finishLoadedObject
// @func 0x008FEE2C hkpSoftContactModifierConstraintAtom::finishLoadedObject
// @func 0x008FEE28 hkpViscousSurfaceModifierConstraintAtom::finishLoadedObject
// @func 0x008FEE24 hkpMovingSurfaceModifierConstraintAtom::finishLoadedObject
// @func 0x008FEE20 hkpIgnoreModifierConstraintAtom::finishLoadedObject
// @func 0x008FFC4C hkpConstraintAtom::finishLoadedObject
// @func 0x008FFC5C hkpSetupStabilizationAtom::finishLoadedObject
// @func 0x008FFC58 hkpBallSocketConstraintAtom::finishLoadedObject
// @func 0x008FFC54 hkpStiffSpringConstraintAtom::finishLoadedObject
// @func 0x008FFC50 hkpSetLocalTransformsConstraintAtom::finishLoadedObject
// @func 0x008FEE7C hkpSetLocalTranslationsConstraintAtom::finishLoadedObject
// @func 0x008FFCB0 hkpSetLocalRotationsConstraintAtom::finishLoadedObject
// @func 0x008FFCAC hkpOverwritePivotConstraintAtom::finishLoadedObject
// @func 0x008FFCA8 hkpLinConstraintAtom::finishLoadedObject
// @func 0x008FFCA4 hkpLinSoftConstraintAtom::finishLoadedObject
// @func 0x008FFCA0 hkpLinLimitConstraintAtom::finishLoadedObject
// @func 0x008FFC9C hkp2dAngConstraintAtom::finishLoadedObject
// @func 0x008FFC98 hkpAngConstraintAtom::finishLoadedObject
// @func 0x008FFC94 hkpAngLimitConstraintAtom::finishLoadedObject
// @func 0x008FFC90 hkpTwistLimitConstraintAtom::finishLoadedObject
// @func 0x008FFC8C hkpConeLimitConstraintAtom::finishLoadedObject
// @func 0x008FFC88 hkpAngFrictionConstraintAtom::finishLoadedObject
// @func 0x008FFC84 hkpAngMotorConstraintAtom::finishLoadedObject
// @func 0x008FFC80 hkpRagdollMotorConstraintAtom::finishLoadedObject
// @func 0x008FFC7C hkpLinFrictionConstraintAtom::finishLoadedObject
// @func 0x008FFC78 hkpLinMotorConstraintAtom::finishLoadedObject
// @func 0x008FFC74 hkpPulleyConstraintAtom::finishLoadedObject
// @func 0x008FFC70 hkpRackAndPinionConstraintAtom::finishLoadedObject
// @func 0x008FFC6C hkpCogWheelConstraintAtom::finishLoadedObject
// @func 0x008FFC68 hkpModifierConstraintAtom::finishLoadedObject
// @func 0x008FFC64 hkpMassChangerModifierConstraintAtom::finishLoadedObject
// @func 0x008FFC60 hkpCenterOfMassChangerModifierConstraintAtom::finishLoadedObject
// @func 0x008FFCB4 hkpSimpleContactConstraintDataInfo::finishLoadedObject
// @func 0x0090079C hkpBallAndSocketConstraintData::Atoms::finishLoadedObject
// @func 0x009007A0 hkpBallSocketChainData::ConstraintInfo::finishLoadedObject
// @func 0x00901084 hkpBreakableMultiMaterial::InverseMappingDescriptor::finishLoadedObject
// @func 0x00902584 hkpConstraintInstance::SmallArraySerializeOverrideType::finishLoadedObject
// @func 0x00902ACC hkpEntity::SmallArraySerializeOverrideType::finishLoadedObject
// @func 0x00902AD0 hkpEntity::SpuCollisionCallback::finishLoadedObject
// @func 0x0090328C hkpGenericConstraintDataScheme::ConstraintInfo::finishLoadedObject
// @func 0x009037C8 hkpHingeConstraintData::Atoms::finishLoadedObject
// @func 0x009039C0 hkpHingeLimitsData::Atoms::finishLoadedObject
// @func 0x00903F90 hkpLimitedHingeConstraintData::Atoms::finishLoadedObject
// @func 0x009043E8 hkpMaterial::finishLoadedObject
// @func 0x009045E0 hkpPairCollisionFilter::MapPairFilterKeyOverrideType::finishLoadedObject
// @func 0x00904F14 hkpPointToPlaneConstraintData::Atoms::finishLoadedObject
// @func 0x00905058 hkpPoweredChainData::ConstraintInfo::finishLoadedObject
// @func 0x00905450 hkpPrismaticConstraintData::Atoms::finishLoadedObject
// @func 0x00905460 hkpPropertyValue::finishLoadedObject
// @func 0x00905464 hkpProperty::finishLoadedObject
// @func 0x009057EC hkpPulleyConstraintData::Atoms::finishLoadedObject
// @func 0x009059E4 hkpRackAndPinionConstraintData::Atoms::finishLoadedObject
// @func 0x00905BDC hkpRagdollConstraintData::Atoms::finishLoadedObject
// @func 0x00905E24 hkpRagdollLimitsData::Atoms::finishLoadedObject
// @func 0x009063AC hkpSimpleShapePhantom::CollisionDetail::finishLoadedObject
// @func 0x00906BB8 hkpStiffSpringChainData::ConstraintInfo::finishLoadedObject
// @func 0x00906FAC hkpStiffSpringConstraintData::Atoms::finishLoadedObject
// @func 0x00907570 hkpWheelConstraintData::Atoms::finishLoadedObject
// @func 0x0099CF28 hkpMoppCodeReindexedTerminal::finishLoadedObject
// @func 0x0099CF2C hkpMoppCode::CodeInfo::finishLoadedObject
// @func 0x0099D530 hkpStaticCompoundShape::Instance::finishLoadedObject
// @func 0x0099D730 hkcdStaticMeshTreeBasePrimitiveDataRunBaseunsignedint_typename::finishLoadedObject
// @func 0x0099DC44 hkpBvCompressedMeshShapeTreeDataRun::finishLoadedObject
// @func 0x009D77B4 hkpPoweredChainMapper::Target::finishLoadedObject
// @func 0x009D77B8 hkpPoweredChainMapper::LinkInfo::finishLoadedObject
// @func 0x009D7DFC hkpSerializedTrack1nInfo::finishLoadedObject
// @func 0x009D80E0 hkpSerializedSubTrack1nInfo::finishLoadedObject
// @func 0x009D85F8 hkpSerializedDisplayRbTransforms::DisplayTransformPair::finishLoadedObject
// @func 0x009D8B04 hkpTriggerVolume::EventInfo::finishLoadedObject
// @func 0x009F7194 hkpTyremarkPoint::finishLoadedObject
// @func 0x009F77D4 hkpVehicleData::WheelComponentParams::finishLoadedObject
// @func 0x009F7D5C hkpVehicleDefaultBrake::WheelBrakingProperties::finishLoadedObject
// @func 0x009F8224 hkpVehicleDefaultSuspension::WheelSpringSuspensionParameters::finishLoadedObject
// @func 0x009F88F4 hkpVehicleFrictionDescription::AxisDescription::finishLoadedObject
// @func 0x009F88F8 hkpVehicleFrictionDescription::finishLoadedObject
// @func 0x009F88FC hkpVehicleFrictionStatus::AxisStatus::finishLoadedObject
// @func 0x009F8900 hkpVehicleFrictionStatus::finishLoadedObject
// @func 0x009F8B6C hkpVehicleInstance::WheelInfo::finishLoadedObject
// @func 0x009F8F10 hkpVehicleLinearCastWheelCollide::WheelState::finishLoadedObject
// @func 0x00A02298 hkMeshBoneIndexMapping::finishLoadedObject
// @func 0x00A0229C hkpMassProperties::finishLoadedObject
// @func 0x00A02BC4 hkMeshSection::finishLoadedObject
// @func 0x00A02ED0 hkVertexFormat::Element::finishLoadedObject
// @func 0x00A02ED4 hkVertexFormat::finishLoadedObject
// @func 0x00A03408 hkMultipleVertexBuffer::VertexBufferInfo::finishLoadedObject
// @func 0x00A030C0 hkMultipleVertexBuffer::ElementInfo::finishLoadedObject
// @func 0x00A030C4 hkMultipleVertexBuffer::LockedElement::finishLoadedObject
// @func 0x00A0340C hkSkinnedMeshShape::Part::finishLoadedObject
// @func 0x00A3B2BC hkaMeshBinding::Mapping::finishLoadedObject
// @func 0x00A3B2C0 hkaPredictiveCompressedAnimation::TrackCompressionParams::finishLoadedObject
// @func 0x00A3B4C4 hkaQuantizedAnimation::TrackCompressionParams::finishLoadedObject
// @func 0x00A3B6D8 hkaSkeletonMapperData::SimpleMapping::finishLoadedObject
// @func 0x00A3B6DC hkaSkeletonMapperData::ChainMapping::finishLoadedObject
// @func 0x00A3BAC4 hkaSkeleton::LocalFrameOnBone::finishLoadedObject
// @func 0x00A3C418 hkaSplineCompressedAnimation::TrackCompressionParams::finishLoadedObject
// @func 0x00A3C41C hkaSplineCompressedAnimation::AnimationCompressionParams::finishLoadedObject
// @func 0x00A69168 hkaKeyFrameHierarchyUtility::ControlData::finishLoadedObject
void TypeInfo::finishLoadedObjectNoFixup(void* /*obj*/, int /*finishing*/) {}

// Trivially destructible classes: nothing to release on unload.
// @func 0x007D44E4 hkBaseObject::cleanupLoadedObject
// @func 0x00857368 hkxMaterial::Property::cleanupLoadedObject
// @func 0x0087B1B8 hkpCollidable::BoundingVolumeData::cleanupLoadedObject
// @func 0x0087C87C hkpExtendedMeshShape::Subpart::cleanupLoadedObject
// @func 0x0087C884 hkpExtendedMeshShape::TrianglesSubpart::cleanupLoadedObject
// @func 0x008F9590 hkcdDynamicTree::Codec32::cleanupLoadedObject
// @func 0x008F9594 hkcdDynamicTree::Codec18::cleanupLoadedObject
// @func 0x008F9598 hkcdDynamicTree::CodecRawUlong::cleanupLoadedObject
// @func 0x008F95A0 hkcdDynamicTree::CodecRawUint::cleanupLoadedObject
// @func 0x008F95A4 hkcdDynamicTreeCodecRawunsignedlong_typename::cleanupLoadedObject
// @func 0x008F992C hkcdDynamicTree::CentroidMetric::cleanupLoadedObject
// @func 0x008F9930 hkcdDynamicTree::BalanceMetric::cleanupLoadedObject
// @func 0x008FE9B4 hkpBridgeConstraintAtom::cleanupLoadedObject
// @func 0x008FE9B8 hkpBridgeAtoms::cleanupLoadedObject
// @func 0x008FE9BC hkpSimpleContactConstraintAtom::cleanupLoadedObject
// @func 0x008FE9C0 hkpSoftContactModifierConstraintAtom::cleanupLoadedObject
// @func 0x008FE9C4 hkpViscousSurfaceModifierConstraintAtom::cleanupLoadedObject
// @func 0x008FE9C8 hkpMovingSurfaceModifierConstraintAtom::cleanupLoadedObject
// @func 0x008FE9CC hkpIgnoreModifierConstraintAtom::cleanupLoadedObject
// @func 0x008FEE68 hkpConstraintAtom::cleanupLoadedObject
// @func 0x008FEE6C hkpSetupStabilizationAtom::cleanupLoadedObject
// @func 0x008FEE70 hkpBallSocketConstraintAtom::cleanupLoadedObject
// @func 0x008FEE74 hkpStiffSpringConstraintAtom::cleanupLoadedObject
// @func 0x008FEE78 hkpSetLocalTransformsConstraintAtom::cleanupLoadedObject
// @func 0x008FEE80 hkpSetLocalTranslationsConstraintAtom::cleanupLoadedObject
// @func 0x008FEE84 hkpSetLocalRotationsConstraintAtom::cleanupLoadedObject
// @func 0x008FEE88 hkpOverwritePivotConstraintAtom::cleanupLoadedObject
// @func 0x008FEE8C hkpLinConstraintAtom::cleanupLoadedObject
// @func 0x008FEE90 hkpLinSoftConstraintAtom::cleanupLoadedObject
// @func 0x008FEE94 hkpLinLimitConstraintAtom::cleanupLoadedObject
// @func 0x008FEE98 hkp2dAngConstraintAtom::cleanupLoadedObject
// @func 0x008FEE9C hkpAngConstraintAtom::cleanupLoadedObject
// @func 0x008FEEA0 hkpAngLimitConstraintAtom::cleanupLoadedObject
// @func 0x008FEEA4 hkpTwistLimitConstraintAtom::cleanupLoadedObject
// @func 0x008FEEA8 hkpConeLimitConstraintAtom::cleanupLoadedObject
// @func 0x008FEEAC hkpAngFrictionConstraintAtom::cleanupLoadedObject
// @func 0x008FEEB0 hkpAngMotorConstraintAtom::cleanupLoadedObject
// @func 0x008FEEB4 hkpRagdollMotorConstraintAtom::cleanupLoadedObject
// @func 0x008FEEB8 hkpLinFrictionConstraintAtom::cleanupLoadedObject
// @func 0x008FEEBC hkpLinMotorConstraintAtom::cleanupLoadedObject
// @func 0x008FEEC0 hkpPulleyConstraintAtom::cleanupLoadedObject
// @func 0x008FEEC4 hkpRackAndPinionConstraintAtom::cleanupLoadedObject
// @func 0x008FEEC8 hkpCogWheelConstraintAtom::cleanupLoadedObject
// @func 0x008FEECC hkpModifierConstraintAtom::cleanupLoadedObject
// @func 0x008FEED0 hkpMassChangerModifierConstraintAtom::cleanupLoadedObject
// @func 0x0090059C hkpBallAndSocketConstraintData::Atoms::cleanupLoadedObject
// @func 0x00901B6C hkpCogWheelConstraintData::Atoms::cleanupLoadedObject
// @func 0x00902AD4 hkpEntity::SpuCollisionCallback::cleanupLoadedObject
// @func 0x009035C8 hkpHingeConstraintData::Atoms::cleanupLoadedObject
// @func 0x009037CC hkpHingeLimitsData::Atoms::cleanupLoadedObject
// @func 0x00903D9C hkpLimitedHingeConstraintData::Atoms::cleanupLoadedObject
// @func 0x00904D20 hkpPointToPlaneConstraintData::Atoms::cleanupLoadedObject
// @func 0x00905268 hkpPrismaticConstraintData::Atoms::cleanupLoadedObject
// @func 0x009055F8 hkpPulleyConstraintData::Atoms::cleanupLoadedObject
// @func 0x009057F0 hkpRackAndPinionConstraintData::Atoms::cleanupLoadedObject
// @func 0x009059E8 hkpRagdollConstraintData::Atoms::cleanupLoadedObject
// @func 0x00905C3C hkpRagdollLimitsData::Atoms::cleanupLoadedObject
// @func 0x00905FCC hkpRotationalConstraintData::Atoms::cleanupLoadedObject
// @func 0x00906DB8 hkpStiffSpringConstraintData::Atoms::cleanupLoadedObject
// @func 0x00907388 hkpWheelConstraintData::Atoms::cleanupLoadedObject
// @func 0x009F7198 hkpTyremarkPoint::cleanupLoadedObject
// @func 0x00A6916C hkaKeyFrameHierarchyUtility::ControlData::cleanupLoadedObject
void TypeInfo::cleanupLoadedObjectTrivial(void* /*obj*/) {}

// Classes with a virtual destructor: unload runs the destructor in place (the storage
// itself belongs to the packfile and is not freed here).
// @func 0x007CAD1C hkLocalFrameGroup::cleanupLoadedObject
// @func 0x007CAD60 hkSimpleLocalFrame::cleanupLoadedObject
// @func 0x007CB124 hkMonitorStreamColorTable::cleanupLoadedObject
// @func 0x007CBC38 hkRefCountedProperties::cleanupLoadedObject
// @func 0x007FE828 hkMemoryResourceHandle::cleanupLoadedObject
// @func 0x007FE86C hkMemoryResourceContainer::cleanupLoadedObject
// @func 0x00855CB4 hkxBlobMeshShape::cleanupLoadedObject
// @func 0x008567F8 hkxEnvironment::cleanupLoadedObject
// @func 0x00856AB4 hkxIndexBuffer::cleanupLoadedObject
// @func 0x00857024 hkxMaterialEffect::cleanupLoadedObject
// @func 0x0085736C hkxMaterial::cleanupLoadedObject
// @func 0x00857684 hkxMaterialShader::cleanupLoadedObject
// @func 0x00857C0C hkxMesh::UserChannelInfo::cleanupLoadedObject
// @func 0x00857C50 hkxMesh::cleanupLoadedObject
// @func 0x008585A0 hkxNode::cleanupLoadedObject
// @func 0x0085887C hkxNodeSelectionSet::cleanupLoadedObject
// @func 0x00858C90 hkxScene::cleanupLoadedObject
// @func 0x008592AC hkxSparselyAnimatedBool::cleanupLoadedObject
// @func 0x00859618 hkxEnum::cleanupLoadedObject
// @func 0x0085965C hkxSparselyAnimatedEnum::cleanupLoadedObject
// @func 0x0085A598 hkxTextureFile::cleanupLoadedObject
// @func 0x0085A8A0 hkxTextureInplace::cleanupLoadedObject
// @func 0x0085AEE4 hkxVertexBuffer::cleanupLoadedObject
// @func 0x0087C888 hkpExtendedMeshShape::cleanupLoadedObject
// @func 0x0087CC48 hkpStorageExtendedMeshShape::MeshSubpartStorage::cleanupLoadedObject
// @func 0x0087CC8C hkpStorageExtendedMeshShape::ShapeSubpartStorage::cleanupLoadedObject
// @func 0x0087CCD0 hkpStorageExtendedMeshShape::cleanupLoadedObject
// @func 0x0087D294 hkpCompressedSampledHeightFieldShape::cleanupLoadedObject
// @func 0x0087D618 hkpSampledHeightFieldShape::cleanupLoadedObject
// @func 0x0087D8E8 hkpStorageSampledHeightFieldShape::cleanupLoadedObject
// @func 0x0087DEE0 hkpListShape::cleanupLoadedObject
// @func 0x0087E308 hkpMeshShape::cleanupLoadedObject
// @func 0x0087E55C hkpStorageMeshShape::SubpartStorage::cleanupLoadedObject
// @func 0x0087E5A0 hkpStorageMeshShape::cleanupLoadedObject
// @func 0x0087E7E8 hkpMoppBvTreeShape::cleanupLoadedObject
// @func 0x0087EA64 hkpMultiRayShape::cleanupLoadedObject
// @func 0x0087FE3C hkpSimpleMeshShape::cleanupLoadedObject
// @func 0x00880074 hkpSphereRepShape::cleanupLoadedObject
// @func 0x008FE698 hkcdShape::cleanupLoadedObject
// @func 0x009001EC hkpAabbPhantom::cleanupLoadedObject
// @func 0x009007A4 hkpBallSocketChainData::cleanupLoadedObject
// @func 0x00901088 hkpBreakableMultiMaterial::InverseMapping::cleanupLoadedObject
// @func 0x00901574 hkpCachingShapePhantom::cleanupLoadedObject
// @func 0x00901DFC hkpConstraintChainInstanceAction::cleanupLoadedObject
// @func 0x00901F94 hkpConstraintChainInstance::cleanupLoadedObject
// @func 0x009021B0 hkpConstraintCollisionFilter::cleanupLoadedObject
// @func 0x00902AD8 hkpEntity::cleanupLoadedObject
// @func 0x009039EC hkpKeyframedRigidMotion::cleanupLoadedObject
// @func 0x00903A30 hkpMaxSizeMotion::cleanupLoadedObject
// @func 0x009045E4 hkpPairCollisionFilter::cleanupLoadedObject
// @func 0x00904A08 hkpPhysicsSystem::cleanupLoadedObject
// @func 0x00904B8C hkpPointToPathConstraintData::cleanupLoadedObject
// @func 0x0090505C hkpPoweredChainData::cleanupLoadedObject
// @func 0x009063B0 hkpSimpleShapePhantom::cleanupLoadedObject
// @func 0x00906BBC hkpStiffSpringChainData::cleanupLoadedObject
// @func 0x0099D534 hkpStaticCompoundShape::cleanupLoadedObject
// @func 0x009D4C7C hkpBallGun::cleanupLoadedObject
// @func 0x009D5CF8 hkpDisplayBindingData::RigidBody::cleanupLoadedObject
// @func 0x009D5D3C hkpDisplayBindingData::PhysicsSystem::cleanupLoadedObject
// @func 0x009D6828 hkpFirstPersonGun::cleanupLoadedObject
// @func 0x009D6A0C hkpGravityGun::cleanupLoadedObject
// @func 0x009D7110 hkpMountedBallGun::cleanupLoadedObject
// @func 0x009D761C hkpPhysicsSystemWithContacts::cleanupLoadedObject
// @func 0x009D7A18 hkpProjectileGun::cleanupLoadedObject
// @func 0x009D7E00 hkpSerializedAgentNnEntry::cleanupLoadedObject
// @func 0x009D87E0 hkpSpringAction::cleanupLoadedObject
// @func 0x009D8B08 hkpTriggerVolume::cleanupLoadedObject
// @func 0x009F719C hkpTyremarksWheel::cleanupLoadedObject
// @func 0x009F7B0C hkpVehicleDriverInputAnalogStatus::cleanupLoadedObject
// @func 0x009F8B70 hkpVehicleInstance::cleanupLoadedObject
// @func 0x00A02008 hkIndexedTransformSet::cleanupLoadedObject
// @func 0x00A02774 hkMemoryMeshTexture::cleanupLoadedObject
// @func 0x00A030C8 hkMultipleVertexBuffer::cleanupLoadedObject
// @func 0x00A03410 hkStorageSkinnedMeshShape::cleanupLoadedObject
// @func 0x00A39410 hkaAnimationBinding::cleanupLoadedObject
// @func 0x00A3A68C hkaBoneAttachment::cleanupLoadedObject
// @func 0x00A3AC78 hkaFootstepAnalysisInfo::cleanupLoadedObject
// @func 0x00A3B02C hkaMeshBinding::cleanupLoadedObject
// @func 0x00A3B2C4 hkaPredictiveCompressedAnimation::cleanupLoadedObject
// @func 0x00A3B4C8 hkaQuantizedAnimation::cleanupLoadedObject
// @func 0x00A3B950 hkaSkeletonMapper::cleanupLoadedObject
// @func 0x00A3BAC8 hkaSkeleton::cleanupLoadedObject
// @func 0x00A3C420 hkaSplineCompressedAnimation::cleanupLoadedObject
void TypeInfo::cleanupLoadedObjectVirtual(void* obj)
{
    static_cast<BaseObject*>(obj)->~BaseObject();
}


// Classes whose finish function only re-installs the vtable(s): the loaded image already
// holds every member in final form, only the vtable pointer written by the tool is stale.
// Some classes (motors, batching managers) write the base vtable first and then the most
// derived one; the end result is the same single pointer.

// @func 0x007C9470 hkReferencedObject::finishLoadedObject
// @func 0x007CB61C hkMonitorStreamColorTable::finishLoadedObject
// @func 0x00854C3C hkxAnimatedFloat::finishLoadedObject
// @func 0x00854F24 hkxAnimatedMatrix::finishLoadedObject
// @func 0x0085520C hkxAnimatedQuaternion::finishLoadedObject
// @func 0x008554C8 hkxAnimatedVector::finishLoadedObject
// @func 0x008559DC hkxAttributeHolder::finishLoadedObject
// @func 0x00856254 hkxBlob::finishLoadedObject
// @func 0x00856388 hkxCamera::finishLoadedObject
// @func 0x0085653C hkxEdgeSelectionChannel::finishLoadedObject
// @func 0x00856AA8 hkxIndexBuffer::finishLoadedObject
// @func 0x00856E48 hkxLight::finishLoadedObject
// @func 0x00858018 hkxMeshSection::finishLoadedObject
// @func 0x00858E60 hkxSkinBinding::finishLoadedObject
// @func 0x008592A0 hkxSparselyAnimatedBool::finishLoadedObject
// @func 0x00859938 hkxEnum::finishLoadedObject
// @func 0x0085A060 hkxSparselyAnimatedInt::finishLoadedObject
// @func 0x0085A198 hkxSparselyAnimatedString::finishLoadedObject
// @func 0x0085AC28 hkxTriangleSelectionChannel::finishLoadedObject
// @func 0x0085B524 hkxVertexFloatDataChannel::finishLoadedObject
// @func 0x0085B80C hkxVertexIntDataChannel::finishLoadedObject
// @func 0x0085BAC8 hkxVertexSelectionChannel::finishLoadedObject
// @func 0x0085BD84 hkxVertexVectorDataChannel::finishLoadedObject
// @func 0x0087C2DC hkpConvexVerticesConnectivity::finishLoadedObject
// @func 0x0087F71C hkpSingleShapeContainer::finishLoadedObject
// @func 0x0087F8AC hkpShapeInfo::finishLoadedObject
// @func 0x00900C44 hkpBreakableBody::Controller::finishLoadedObject
// @func 0x009012DC hkpBreakableShape::finishLoadedObject
// @func 0x0090667C hkpSimulation::finishLoadedObject
// @func 0x0099CAFC hkpConvexPieceStreamData::finishLoadedObject
// @func 0x0099CF30 hkpMoppCode::finishLoadedObject
// @func 0x009D4F54 hkpCharacterControllerCinfo::finishLoadedObject
// @func 0x009D5CEC hkpDisplayBindingData::RigidBody::finishLoadedObject
// @func 0x009D6038 hkpDisplayBindingData::PhysicsSystem::finishLoadedObject
// @func 0x009D602C hkpDisplayBindingData::finishLoadedObject
// @func 0x009D74E8 hkpPhysicsData::finishLoadedObject
// @func 0x009D77BC hkpPoweredChainMapper::finishLoadedObject
// @func 0x009D811C hkpSerializedDisplayMarkerList::finishLoadedObject
// @func 0x009D8448 hkpSerializedDisplayMarker::finishLoadedObject
// @func 0x009D85FC hkpSerializedDisplayRbTransforms::finishLoadedObject
// @func 0x009F7470 hkpTyremarksWheel::finishLoadedObject
// @func 0x009F7464 hkpTyremarksInfo::finishLoadedObject
// @func 0x009F77D8 hkpVehicleData::finishLoadedObject
// @func 0x009F91DC hkpVehicleManager::finishLoadedObject
// @func 0x00A39860 hkaAnimationContainer::finishLoadedObject
// @func 0x00A3A188 hkaAnimationPreviewColorContainer::finishLoadedObject
// @func 0x00A3ACBC hkaFootstepAnalysisInfoContainer::finishLoadedObject
// @func 0x0085992C hkxSparselyAnimatedEnum::finishLoadedObject
// @func 0x0087C6E8 hkpDefaultConvexListFilter::finishLoadedObject
// @func 0x009005A0 hkpBallAndSocketConstraintData::finishLoadedObject
// @func 0x00901B70 hkpCogWheelConstraintData::finishLoadedObject
// @func 0x00902930 hkpDefaultWorldMemoryWatchDog::finishLoadedObject
// @func 0x009035CC hkpHingeConstraintData::finishLoadedObject
// @func 0x009037D0 hkpHingeLimitsData::finishLoadedObject
// @func 0x00903F94 hkpLimitedHingeConstraintData::finishLoadedObject
// @func 0x00903FB4 hkpLinearParametricCurve::finishLoadedObject
// @func 0x00904D24 hkpPointToPlaneConstraintData::finishLoadedObject
// @func 0x00905454 hkpPrismaticConstraintData::finishLoadedObject
// @func 0x009055FC hkpPulleyConstraintData::finishLoadedObject
// @func 0x009057F4 hkpRackAndPinionConstraintData::finishLoadedObject
// @func 0x00905FD0 hkpRotationalConstraintData::finishLoadedObject
// @func 0x00906DBC hkpStiffSpringConstraintData::finishLoadedObject
// @func 0x00907574 hkpWheelConstraintData::finishLoadedObject
// @func 0x009D5080 hkpCharacterProxyCinfo::finishLoadedObject
// @func 0x009D538C hkpCharacterRigidBodyCinfo::finishLoadedObject
// @func 0x009F6F24 hkpMultithreadedVehicleManager::finishLoadedObject
// @func 0x009F79CC hkpVehicleDefaultAerodynamics::finishLoadedObject
// @func 0x009F7B00 hkpVehicleDriverInputAnalogStatus::finishLoadedObject
// @func 0x009F7D50 hkpVehicleDefaultAnalogDriverInput::finishLoadedObject
// @func 0x009F7D60 hkpVehicleDefaultBrake::finishLoadedObject
// @func 0x009F7F54 hkpVehicleDefaultEngine::finishLoadedObject
// @func 0x009F80F0 hkpVehicleDefaultSteering::finishLoadedObject
// @func 0x009F8228 hkpVehicleDefaultSuspension::finishLoadedObject
// @func 0x009F841C hkpVehicleDefaultTransmission::finishLoadedObject
// @func 0x009F85CC hkpVehicleDefaultVelocityDamper::finishLoadedObject
// @func 0x00A3AADC hkaDefaultAnimatedReferenceFrame::finishLoadedObject
// @func 0x00A3AEF8 hkaInterleavedUncompressedAnimation::finishLoadedObject
// @func 0x009017A0 hkpCallbackConstraintMotor::finishLoadedObject
// @func 0x00904F18 hkpPositionConstraintMotor::finishLoadedObject
// @func 0x00906930 hkpSpringDamperConstraintMotor::finishLoadedObject
// @func 0x00907248 hkpVelocityConstraintMotor::finishLoadedObject
// @func 0x009F8DC4 hkpVehicleLinearCastBatchingManager::finishLoadedObject
// @func 0x009F9310 hkpVehicleRayCastBatchingManager::finishLoadedObject
void TypeInfo::restoreVtable(void* obj) const
{
    *static_cast<const void**>(obj) = vtable;
}

// Classes with a primary and a secondary (interface) vtable: the secondary one lives in
// the same vtable group, 0x20 bytes after the primary.

// @func 0x0087F2E4 hkpRemoveTerminalsMoppModifier::finishLoadedObject
// @func 0x009F7050 hkpRejectChassisListener::finishLoadedObject
void TypeInfo::restoreVtableWithInterface(void* obj) const
{
    auto* image = static_cast<TwoVtableImage*>(obj);
    image->primary = vtable;
    image->secondary = static_cast<const char*>(vtable) + 0x20;
}

// hkpMotion and its subclasses: re-install the vtable and, when the object is really
// being finished (not just re-typed), reset the half-precision gravity factor to 1.0.

// @func 0x00900AE8 hkpBoxMotion::finishLoadedObject
// @func 0x00901A24 hkpCharacterMotion::finishLoadedObject
// @func 0x009039C4 hkpKeyframedRigidMotion::finishLoadedObject
// @func 0x009067E8 hkpSphereMotion::finishLoadedObject
// @func 0x00902FEC hkpFixedRigidMotion::finishLoadedObject
// @func 0x00903C9C hkpMaxSizeMotion::finishLoadedObject
// @func 0x00906FB0 hkpThinBoxMotion::finishLoadedObject
void TypeInfo::finishMotion(void* obj, int finishing) const
{
    auto* motion = static_cast<MotionImage*>(obj);
    motion->vtable = vtable;
    if (finishing)
        motion->gravityFactor = kHalfOne;
}

// Classes whose finish function forwards to the class's own finish constructor (the
// "hkFinishLoadedObjectFlag" constructor), which fixes up the members (arrays, strings,
// referenced child objects) and then installs the vtable.

// @func 0x007CB670 hkMonitorStreamStringMap::finishLoadedObject
// @func 0x007CB64C hkMonitorStreamFrameInfo::finishLoadedObject
// @func 0x007CB628 hkMonitorStreamColorTable::ColorPair::finishLoadedObject
// @func 0x007CBC7C hkRefCountedProperties::finishLoadedObject
// @func 0x007FEC40 hkMemoryResourceHandle::finishLoadedObject
// @func 0x007FE8B0 hkMemoryResourceContainer::finishLoadedObject
// @func 0x007FEEEC hkRootLevelContainer::NamedVariant::finishLoadedObject
// @func 0x00854C18 hkAlignSceneToNodeOptions::finishLoadedObject
// @func 0x008559B8 hkxAttributeGroup::finishLoadedObject
// @func 0x00855C60 hkxAttribute::finishLoadedObject
// @func 0x0085683C hkxEnvironment::finishLoadedObject
// @func 0x00857BE8 hkxMaterialShaderSet::finishLoadedObject
// @func 0x0087AB78 hkpBoxShape::finishLoadedObject
// @func 0x0087AFE0 hkpCapsuleShape::finishLoadedObject
// @func 0x0087B9C8 hkpCompressedMeshShape::finishLoadedObject
// @func 0x0087BDC4 hkpConvexListShape::finishLoadedObject
// @func 0x0087C168 hkpConvexTransformShape::finishLoadedObject
// @func 0x0087C2B8 hkpConvexTranslateShape::finishLoadedObject
// @func 0x0087C550 hkpConvexVerticesShape::finishLoadedObject
// @func 0x0087C6B0 hkpCylinderShape::finishLoadedObject
// @func 0x0087CC20 hkpExtendedMeshShape::ShapesSubpart::finishLoadedObject
// @func 0x0087CBFC hkpExtendedMeshShape::finishLoadedObject
// @func 0x0087D014 hkpStorageExtendedMeshShape::MeshSubpartStorage::finishLoadedObject
// @func 0x0087D038 hkpStorageExtendedMeshShape::finishLoadedObject
// @func 0x0087D5F4 hkpPlaneShape::finishLoadedObject
// @func 0x0087DBB0 hkpTriSampledHeightFieldBvTreeShape::finishLoadedObject
// @func 0x0087DD00 hkpTriSampledHeightFieldCollection::finishLoadedObject
// @func 0x0087E2E0 hkpFastMeshShape::finishLoadedObject
// @func 0x0087E7C4 hkpStorageMeshShape::SubpartStorage::finishLoadedObject
// @func 0x0087FE14 hkpShape::finishLoadedObject
// @func 0x00880328 hkpSphereShape::finishLoadedObject
// @func 0x00880478 hkpTransformShape::finishLoadedObject
// @func 0x00880600 hkpTriangleShape::finishLoadedObject
// @func 0x00902E80 hkpEntity::finishLoadedObject
// @func 0x00902FC8 hkpExtendedMeshShapeBreakableMaterial::finishLoadedObject
// @func 0x00903268 hkpGenericConstraintData::finishLoadedObject
// @func 0x00904274 hkpListShapeBreakableMaterial::finishLoadedObject
// @func 0x009043C4 hkpMalleableConstraintData::finishLoadedObject
// @func 0x00905FA8 hkpRigidBody::finishLoadedObject
// @func 0x00906388 hkpSimpleBreakableMaterial::finishLoadedObject
// @func 0x00906B94 hkpStaticCompoundShapeBreakableMaterial::finishLoadedObject
// @func 0x009079F4 hkpWorld::finishLoadedObject
// @func 0x0099CAD8 hkpBvCompressedMeshShape::finishLoadedObject
// @func 0x0099D360 hkpShapeKeyTable::finishLoadedObject
// @func 0x00A024AC hkMemoryMeshBody::finishLoadedObject
// @func 0x00A02600 hkMemoryMeshMaterial::finishLoadedObject
// @func 0x00A02750 hkMemoryMeshShape::finishLoadedObject
// @func 0x00A0310C hkMultipleVertexBuffer::finishLoadedObject
// @func 0x00A03724 hkStorageSkinnedMeshShape::finishLoadedObject
// @func 0x00A03874 hkSkinnedRefMeshShape::finishLoadedObject
// @func 0x00A3A668 hkaAnnotationTrack::finishLoadedObject
// @func 0x00A3AAA4 hkaBone::finishLoadedObject
// @func 0x00A3AED4 hkaFootstepAnalysisInfo::finishLoadedObject
void TypeInfo::finishViaConstructor(void* obj, int finishing) const
{
    if (finishConstructorFn)
        finishConstructorFn(obj, finishing);
    else
        restoreVtable(obj);
}

BaseObject::~BaseObject() = default;

} // namespace hk

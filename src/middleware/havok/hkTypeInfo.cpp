#include "middleware/havok/hkTypeInfo.h"

namespace hk {

// Every reflected Havok class has an hkTypeInfo record (name, scoped "!name", finish
// function, cleanup function, vtable). The packfile loader calls the finish function on
// each object after fixing up pointers in place, and the cleanup function when the
// loaded data is unloaded. Most classes only need one of the generic versions below.

// Classes whose loaded image needs no fix-ups (plain data, or no vtable / no members
// that need re-initialising).
// @func 0x007C9680 hkAabb::finishLoadedObject
// @func 0x007C95A4 hkAabbHalf::finishLoadedObject (empty; the static initialiser of the next source file follows it)
// @func 0x007C9E80 hkFloat16::finishLoadedObject (empty; the static initialiser of the next source file follows it)
// @func 0x007CA678 hkContactPoint::finishLoadedObject (empty; the static initialiser of the next source file follows it)
// @func 0x007CA8D8 hkFloat16Transform::finishLoadedObject (empty; the static initialiser of the next source file follows it)
// @func 0x007CA9B4 hkFourTransposedPoints::finishLoadedObject (empty; the static initialiser of the next source file follows it)
// @func 0x007CB99C hkMultiThreadCheck::finishLoadedObject (empty; the static initialiser of the next source file follows it)
// @func 0x007CBA78 hkPackedVector3::finishLoadedObject (empty; the static initialiser of the next source file follows it)
// @func 0x007CC128 hkSphere::finishLoadedObject (empty; the static initialiser of the next source file follows it)
// @func 0x007CC204 hkSweptTransform::finishLoadedObject (empty; the static initialiser of the next source file follows it)
// @func 0x007CC2E0 hkTraceStream::Title::finishLoadedObject (empty; the static initialiser of the next source file follows it)
// @func 0x007FE74C hkPackfileSectionHeader::finishLoadedObject (empty; the static initialiser of the next source file follows it)
// @func 0x0087E0E0 hkpMeshMaterial::finishLoadedObject (empty; the static initialiser of the next source file follows it)
// @func 0x007CA4AC hkColor::finishLoadedObject (empty; the static initialiser of the next source file follows it)
// @func 0x00880708 hkpWeldingUtility::finishLoadedObject (empty; the static initialiser of the next source file follows it)
// @func 0x007CA58C hkContactPointMaterial::finishLoadedObject (empty; the static initialiser of the next source file follows it)
// @func 0x007CB8B0 hkMotionState::finishLoadedObject (empty; the static initialiser of the next source file follows it)
// @func 0x007FE660 hkPackfileHeader::finishLoadedObject (empty; the static initialiser of the next source file follows it)
// @func 0x0087B004 hkpCdBody::finishLoadedObject (empty; the static initialiser of the next source file follows it)
// @func 0x007CA398 hkClass::finishLoadedObject (empty; the static initialiser of the next source file follows it)
// @func 0x007CA26C hkClassMember::finishLoadedObject (empty; the static initialiser of the next source file follows it)
// @func 0x009F9698 hkpVehicleSuspension::SuspensionWheelParameters::finishLoadedObject (empty; the static initialiser of the next source file follows it)
// @func 0x007C9684 hkAabbUint32::finishLoadedObject (empty; the static initialiser of the next source file follows it)
// @func 0x007CA758 hkCustomAttributes::finishLoadedObject (empty; the static initialiser of the next source file follows it)
// @func 0x007CA0C4 hkClassEnum::finishLoadedObject (empty; the static initialiser of the next source file follows it)
// @func 0x00A02BC8 hkMeshSectionCinfo::finishLoadedObject (empty; the static initialiser of the next source file follows it)
// @func 0x00A69170 hkaKeyFrameHierarchyUtility::finishLoadedObject (empty; the static initialiser of the next source file follows it)
// @func 0x008FB338 hkcdStaticTree::CodecRaw::finishLoadedObject (empty; the static initialiser of the next source file follows it)
// @func 0x00901D60 hkpCogWheelConstraintData::Atoms::finishLoadedObject (empty; the static initialiser of the next source file follows it)
// @func 0x009061C0 hkpRotationalConstraintData::Atoms::finishLoadedObject (empty; the static initialiser of the next source file follows it)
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
// @func 0x007C982C hkPostFinishAttribute::finishLoadedObject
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
// @func 0x007FEC64 hkMemoryResourceHandle::ExternalLink::finishLoadedObject
// @func 0x00856A54 hkxEnvironment::Variable::finishLoadedObject
// @func 0x00857430 hkxMaterial::Property::finishLoadedObject
// @func 0x00858670 hkxNode::AnnotationData::finishLoadedObject
// The same empty body also serves as the finish constructor of members that need no
// fix-up after loading (string pointers, arrays, reference pointers); finish functions
// and static initialisers call it on each such member.
// @func 0x007CE654 hkFinishLoadedObjectFlag member constructor (no fix-up)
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
// @func 0x007CBB58 hkQTransform::cleanupLoadedObject
// @func 0x0087A96C hkpAgent1nSector::cleanupLoadedObject
// @func 0x0087ABA0 hkpBroadPhaseHandle::cleanupLoadedObject
// @func 0x0087B1BC hkpCollidable::cleanupLoadedObject
// @func 0x00880628 hkpTypedBroadPhaseHandle::cleanupLoadedObject
// @func 0x008F95A8 hkcdDynamicTreeCodecRawunsignedint_typename::cleanupLoadedObject
// @func 0x008F9938 hkcdDynamicTree::AnisotropicMetric::cleanupLoadedObject
// @func 0x008FEED4 hkpCenterOfMassChangerModifierConstraintAtom::cleanupLoadedObject
// @func 0x008FFCB8 hkpSimpleContactConstraintDataInfo::cleanupLoadedObject
// @func 0x009043EC hkpMaterial::cleanupLoadedObject
// @func 0x00905468 hkpProperty::cleanupLoadedObject
// @func 0x009F8904 hkpVehicleFrictionStatus::cleanupLoadedObject
// @func 0x00A022A0 hkpMassProperties::cleanupLoadedObject
// @func 0x00A02ED8 hkVertexFormat::cleanupLoadedObject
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
// (These entries share their function range with the hkClass static initialiser
// that follows them in the binary.)
// @func 0x007C947C hkReferencedObject::cleanupLoadedObject
// @func 0x00854C48 hkxAnimatedFloat::cleanupLoadedObject
// @func 0x00854F30 hkxAnimatedMatrix::cleanupLoadedObject
// @func 0x00855218 hkxAnimatedQuaternion::cleanupLoadedObject
// @func 0x008554D4 hkxAnimatedVector::cleanupLoadedObject
// @func 0x008559E8 hkxAttributeHolder::cleanupLoadedObject
// @func 0x00856260 hkxBlob::cleanupLoadedObject
// @func 0x008563A8 hkxCamera::cleanupLoadedObject
// @func 0x00856548 hkxEdgeSelectionChannel::cleanupLoadedObject
// @func 0x00856E68 hkxLight::cleanupLoadedObject
// @func 0x00858024 hkxMeshSection::cleanupLoadedObject
// @func 0x00858E6C hkxSkinBinding::cleanupLoadedObject
// @func 0x0085A06C hkxSparselyAnimatedInt::cleanupLoadedObject
// @func 0x0085A1A4 hkxSparselyAnimatedString::cleanupLoadedObject
// @func 0x0085AC34 hkxTriangleSelectionChannel::cleanupLoadedObject
// @func 0x0085B530 hkxVertexFloatDataChannel::cleanupLoadedObject
// @func 0x0085B818 hkxVertexIntDataChannel::cleanupLoadedObject
// @func 0x0085BAD4 hkxVertexSelectionChannel::cleanupLoadedObject
// @func 0x0085BD90 hkxVertexVectorDataChannel::cleanupLoadedObject
// @func 0x0087B428 hkpCollisionFilterList::cleanupLoadedObject
// @func 0x0087C2E8 hkpConvexVerticesConnectivity::cleanupLoadedObject
// @func 0x0087C6F4 hkpDefaultConvexListFilter::cleanupLoadedObject
// @func 0x0087D0F8 hkpGroupFilter::cleanupLoadedObject
// @func 0x0087EF88 hkpNullCollisionFilter::cleanupLoadedObject
// @func 0x0087F2F8 hkpRemoveTerminalsMoppModifier::cleanupLoadedObject
// @func 0x0087F728 hkpSingleShapeContainer::cleanupLoadedObject
// @func 0x0087F8B8 hkpShapeInfo::cleanupLoadedObject
// @func 0x009005AC hkpBallAndSocketConstraintData::cleanupLoadedObject
// @func 0x00900B10 hkpBoxMotion::cleanupLoadedObject
// @func 0x00900C50 hkpBreakableBody::Controller::cleanupLoadedObject
// @func 0x009012E8 hkpBreakableShape::cleanupLoadedObject
// @func 0x009017B8 hkpCallbackConstraintMotor::cleanupLoadedObject
// @func 0x00901A4C hkpCharacterMotion::cleanupLoadedObject
// @func 0x00901B7C hkpCogWheelConstraintData::cleanupLoadedObject
// @func 0x0090293C hkpDefaultWorldMemoryWatchDog::cleanupLoadedObject
// @func 0x0090301C hkpFixedRigidMotion::cleanupLoadedObject
// @func 0x009035D8 hkpHingeConstraintData::cleanupLoadedObject
// @func 0x009037DC hkpHingeLimitsData::cleanupLoadedObject
// @func 0x00903DA0 hkpLimitedHingeConstraintData::cleanupLoadedObject
// @func 0x00903FC0 hkpLinearParametricCurve::cleanupLoadedObject
// @func 0x00904D30 hkpPointToPlaneConstraintData::cleanupLoadedObject
// @func 0x00904F30 hkpPositionConstraintMotor::cleanupLoadedObject
// @func 0x0090526C hkpPrismaticConstraintData::cleanupLoadedObject
// @func 0x00905608 hkpPulleyConstraintData::cleanupLoadedObject
// @func 0x00905800 hkpRackAndPinionConstraintData::cleanupLoadedObject
// @func 0x009059EC hkpRagdollConstraintData::cleanupLoadedObject
// @func 0x00905C40 hkpRagdollLimitsData::cleanupLoadedObject
// @func 0x00905FDC hkpRotationalConstraintData::cleanupLoadedObject
// @func 0x00906688 hkpSimulation::cleanupLoadedObject
// @func 0x00906810 hkpSphereMotion::cleanupLoadedObject
// @func 0x00906948 hkpSpringDamperConstraintMotor::cleanupLoadedObject
// @func 0x00906DC8 hkpStiffSpringConstraintData::cleanupLoadedObject
// @func 0x00906FE0 hkpThinBoxMotion::cleanupLoadedObject
// @func 0x00907260 hkpVelocityConstraintMotor::cleanupLoadedObject
// @func 0x0090738C hkpWheelConstraintData::cleanupLoadedObject
// @func 0x0099CB08 hkpConvexPieceStreamData::cleanupLoadedObject
// @func 0x009D4F60 hkpCharacterControllerCinfo::cleanupLoadedObject
// @func 0x009D5728 hkpConstrainedSystemFilter::cleanupLoadedObject
// @func 0x009D5B34 hkpDisableEntityCollisionFilter::cleanupLoadedObject
// @func 0x009D6DC8 hkpGroupCollisionFilter::cleanupLoadedObject
// @func 0x009D74F4 hkpPhysicsData::cleanupLoadedObject
// @func 0x009D8128 hkpSerializedDisplayMarkerList::cleanupLoadedObject
// @func 0x009D8468 hkpSerializedDisplayMarker::cleanupLoadedObject
// @func 0x009D8608 hkpSerializedDisplayRbTransforms::cleanupLoadedObject
// @func 0x009F6F30 hkpMultithreadedVehicleManager::cleanupLoadedObject
// @func 0x009F7064 hkpRejectChassisListener::cleanupLoadedObject
// @func 0x009F77E4 hkpVehicleData::cleanupLoadedObject
// @func 0x009F79D8 hkpVehicleDefaultAerodynamics::cleanupLoadedObject
// @func 0x009F7B50 hkpVehicleDefaultAnalogDriverInput::cleanupLoadedObject
// @func 0x009F7D6C hkpVehicleDefaultBrake::cleanupLoadedObject
// @func 0x009F7F60 hkpVehicleDefaultEngine::cleanupLoadedObject
// @func 0x009F80FC hkpVehicleDefaultSteering::cleanupLoadedObject
// @func 0x009F8234 hkpVehicleDefaultSuspension::cleanupLoadedObject
// @func 0x009F8428 hkpVehicleDefaultTransmission::cleanupLoadedObject
// @func 0x009F85D8 hkpVehicleDefaultVelocityDamper::cleanupLoadedObject
// @func 0x009F8DDC hkpVehicleLinearCastBatchingManager::cleanupLoadedObject
// @func 0x009F8F14 hkpVehicleLinearCastWheelCollide::cleanupLoadedObject
// @func 0x009F91E8 hkpVehicleManager::cleanupLoadedObject
// @func 0x009F9328 hkpVehicleRayCastBatchingManager::cleanupLoadedObject
// @func 0x009F9448 hkpVehicleRayCastWheelCollide::cleanupLoadedObject
// @func 0x00A3986C hkaAnimationContainer::cleanupLoadedObject
// @func 0x00A3A194 hkaAnimationPreviewColorContainer::cleanupLoadedObject
// @func 0x00A3AAE8 hkaDefaultAnimatedReferenceFrame::cleanupLoadedObject
// @func 0x00A3AF04 hkaInterleavedUncompressedAnimation::cleanupLoadedObject

// @func 0x00854AE8 hkAlignSceneToNodeOptions::cleanupLoadedObject
// @func 0x00857ABC hkxMaterialShaderSet::cleanupLoadedObject
// @func 0x0087AA4C hkpBoxShape::cleanupLoadedObject
// @func 0x0087AC80 hkpBvShape::cleanupLoadedObject
// @func 0x0087AEB4 hkpCapsuleShape::cleanupLoadedObject
// @func 0x0087B694 hkpCompressedMeshShape::cleanupLoadedObject
// @func 0x0087BC88 hkpConvexListShape::cleanupLoadedObject
// @func 0x0087BDE8 hkpConvexPieceMeshShape::cleanupLoadedObject
// @func 0x0087C03C hkpConvexTransformShape::cleanupLoadedObject
// @func 0x0087C18C hkpConvexTranslateShape::cleanupLoadedObject
// @func 0x0087C410 hkpConvexVerticesShape::cleanupLoadedObject
// @func 0x0087C574 hkpCylinderShape::cleanupLoadedObject
// @func 0x0087D4C8 hkpPlaneShape::cleanupLoadedObject
// @func 0x0087DA84 hkpTriSampledHeightFieldBvTreeShape::cleanupLoadedObject
// @func 0x0087DBD4 hkpTriSampledHeightFieldCollection::cleanupLoadedObject
// @func 0x0087E1BC hkpFastMeshShape::cleanupLoadedObject
// @func 0x0087EC68 hkpMultiSphereShape::cleanupLoadedObject
// @func 0x0087F464 hkpShapeBase::cleanupLoadedObject
// @func 0x0087FCE8 hkpShape::cleanupLoadedObject
// @func 0x008801FC hkpSphereShape::cleanupLoadedObject
// @func 0x0088034C hkpTransformShape::cleanupLoadedObject
// @func 0x0088049C hkpTriangleShape::cleanupLoadedObject
// @func 0x00900E94 hkpBreakableConstraintData::cleanupLoadedObject
// @func 0x00902588 hkpConstraintInstance::cleanupLoadedObject
// @func 0x00902EA4 hkpExtendedMeshShapeBreakableMaterial::cleanupLoadedObject
// @func 0x0090313C hkpGenericConstraintData::cleanupLoadedObject
// @func 0x00904150 hkpListShapeBreakableMaterial::cleanupLoadedObject
// @func 0x00904298 hkpMalleableConstraintData::cleanupLoadedObject
// @func 0x00905E84 hkpRigidBody::cleanupLoadedObject
// @func 0x00906264 hkpSimpleBreakableMaterial::cleanupLoadedObject
// @func 0x00906A70 hkpStaticCompoundShapeBreakableMaterial::cleanupLoadedObject
// @func 0x00907580 hkpWorldCinfo::cleanupLoadedObject
// @func 0x009078B8 hkpWorld::cleanupLoadedObject
// @func 0x0099C970 hkpBvCompressedMeshShape::cleanupLoadedObject
// @func 0x0099CF3C hkpMoppCode::cleanupLoadedObject
// @func 0x009D4AD0 hkpAngularDashpotAction::cleanupLoadedObject
// @func 0x009D508C hkpCharacterProxyCinfo::cleanupLoadedObject
// @func 0x009D5398 hkpCharacterRigidBodyCinfo::cleanupLoadedObject
// @func 0x009D58E0 hkpDashpotAction::cleanupLoadedObject
// @func 0x009D5D80 hkpDisplayBindingData::cleanupLoadedObject
// @func 0x009D6F64 hkpMotorAction::cleanupLoadedObject
// @func 0x009D72F4 hkpMouseSpringAction::cleanupLoadedObject
// @func 0x009D77C8 hkpPoweredChainMapper::cleanupLoadedObject
// @func 0x009D7C50 hkpReorientAction::cleanupLoadedObject
// @func 0x009F71E0 hkpTyremarksInfo::cleanupLoadedObject
// @func 0x00A02380 hkMemoryMeshBody::cleanupLoadedObject
// @func 0x00A024D0 hkMemoryMeshMaterial::cleanupLoadedObject
// @func 0x00A02624 hkMemoryMeshShape::cleanupLoadedObject
// @func 0x00A029D8 hkMemoryMeshVertexBuffer::cleanupLoadedObject
// @func 0x00A03748 hkSkinnedRefMeshShape::cleanupLoadedObject
// @func 0x00A3ACC8 hkaFootstepAnalysisInfoContainer::cleanupLoadedObject
// @func 0x00A69428 hkaRagdollInstance::cleanupLoadedObject
void TypeInfo::cleanupLoadedObjectVirtual(void* obj)
{
    static_cast<BaseObject*>(obj)->~BaseObject();
}


// Classes whose finish function only re-installs the vtable(s): the loaded image already
// holds every member in final form, only the vtable pointer written by the tool is stale.
// Some classes (motors, batching managers) write the base vtable first and then the most
// derived one; the end result is the same single pointer.

// @func 0x007FA728 hkTypeInfo::finishLoadedObject
void TypeInfo::finishLoadedObject(void* obj, int finishing) const
{
    if (finishLoadedObjectFn)
        finishLoadedObjectFn(obj, finishing);
}

// @func 0x007FA774 hkTypeInfo::cleanupLoadedObject
void TypeInfo::cleanupLoadedObject(void* obj) const
{
    if (cleanupLoadedObjectFn)
        cleanupLoadedObjectFn(obj);
}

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
// @func 0x007CAE28 hkLocalFrameGroup::finishLoadedObject
// @func 0x007CADF0 hkSimpleLocalFrame::finishLoadedObject
// @func 0x00855CF8 hkxBlobMeshShape::finishLoadedObject
// @func 0x00857068 hkxMaterialEffect::finishLoadedObject
// @func 0x008573F8 hkxMaterial::finishLoadedObject
// @func 0x008576C8 hkxMaterialShader::finishLoadedObject
// @func 0x00857FB8 hkxMesh::UserChannelInfo::finishLoadedObject
// @func 0x008585E4 hkxNode::finishLoadedObject
// @func 0x008588C0 hkxNodeSelectionSet::finishLoadedObject
// @func 0x00858CD4 hkxScene::finishLoadedObject
// @func 0x0085A5DC hkxTextureFile::finishLoadedObject
// @func 0x0085A8E4 hkxTextureInplace::finishLoadedObject
// @func 0x00901E40 hkpConstraintChainInstanceAction::finishLoadedObject
// @func 0x00901FD8 hkpConstraintChainInstance::finishLoadedObject
// @func 0x009027F4 hkpConstraintInstance::finishLoadedObject
// @func 0x00904A4C hkpPhysicsSystem::finishLoadedObject
// @func 0x009D4C20 hkpAngularDashpotAction::finishLoadedObject
// @func 0x009D5A30 hkpDashpotAction::finishLoadedObject
// @func 0x009D70B4 hkpMotorAction::finishLoadedObject
// @func 0x009D7474 hkpMouseSpringAction::finishLoadedObject
// @func 0x009D7660 hkpPhysicsSystemWithContacts::finishLoadedObject
// @func 0x009D7DA0 hkpReorientAction::finishLoadedObject
// @func 0x009D8824 hkpSpringAction::finishLoadedObject
// @func 0x009F8BB4 hkpVehicleInstance::finishLoadedObject
// @func 0x00A027B8 hkMemoryMeshTexture::finishLoadedObject
// @func 0x00A39454 hkaAnimationBinding::finishLoadedObject
// @func 0x00A3BB0C hkaSkeleton::finishLoadedObject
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
// @func 0x00857D00 hkxMesh::finishLoadedObject
// @func 0x0085B100 hkxVertexBuffer::finishLoadedObject
// @func 0x0087ADAC hkpBvShape::finishLoadedObject
// @func 0x0087BF14 hkpConvexPieceMeshShape::finishLoadedObject
// @func 0x0087CD14 hkpStorageExtendedMeshShape::ShapeSubpartStorage::finishLoadedObject
// @func 0x0087D6E0 hkpSampledHeightFieldShape::finishLoadedObject
// @func 0x0087DF24 hkpListShape::finishLoadedObject
// @func 0x0087E34C hkpMeshShape::finishLoadedObject
// @func 0x0087E5E4 hkpStorageMeshShape::finishLoadedObject
// @func 0x0087EAA8 hkpMultiRayShape::finishLoadedObject
// @func 0x0087ED94 hkpMultiSphereShape::finishLoadedObject
// @func 0x0087F588 hkpShapeBase::finishLoadedObject
// @func 0x0087FE80 hkpSimpleMeshShape::finishLoadedObject
// @func 0x008FE6DC hkcdShape::finishLoadedObject
// @func 0x00900FC0 hkpBreakableConstraintData::finishLoadedObject
// @func 0x009010CC hkpBreakableMultiMaterial::InverseMapping::finishLoadedObject
// @func 0x009050A0 hkpPoweredChainData::finishLoadedObject
// @func 0x00906C00 hkpStiffSpringChainData::finishLoadedObject
// @func 0x00907748 hkpWorldCinfo::finishLoadedObject
// @func 0x0099D578 hkpStaticCompoundShape::finishLoadedObject
// @func 0x009D4CC0 hkpBallGun::finishLoadedObject
// @func 0x009D686C hkpFirstPersonGun::finishLoadedObject
// @func 0x009D6A50 hkpGravityGun::finishLoadedObject
// @func 0x009D7154 hkpMountedBallGun::finishLoadedObject
// @func 0x009D7A5C hkpProjectileGun::finishLoadedObject
// @func 0x009D8B4C hkpTriggerVolume::finishLoadedObject
// @func 0x00A020CC hkIndexedTransformSet::finishLoadedObject
// @func 0x00A02B08 hkMemoryMeshVertexBuffer::finishLoadedObject
// @func 0x00A0349C hkSkinnedMeshShape::BoneSection::finishLoadedObject
// @func 0x00A3B0F0 hkaMeshBinding::finishLoadedObject
// @func 0x00A3B308 hkaPredictiveCompressedAnimation::finishLoadedObject
// @func 0x00A69554 hkaRagdollInstance::finishLoadedObject
void TypeInfo::finishViaConstructor(void* obj, int finishing) const
{
    if (finishConstructorFn)
        finishConstructorFn(obj, finishing);
    else
        restoreVtable(obj);
}

BaseObject::~BaseObject() = default;

} // namespace hk

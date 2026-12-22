// Deleting destructors of Havok classes whose own destructor does nothing.
//
// Each of these classes derives from hkReferencedObject and adds no members that
// need cleaning up, so the compiler-generated deleting destructor only resets the
// vtable pointers down the hierarchy and hands the object back to the thread's
// heap allocator with the size recorded in m_memSizeAndFlags (hkReferencedObject's
// class-specific operator delete). One routine does that job for all of them.
#include "middleware/havok/hkMemory.h"
#include "middleware/havok/hkReferencedObject.h"

namespace hk {

// @func 0x007D5D78 hkCrcStreamWriter::~hkCrcStreamWriter (deleting)
// @func 0x007D5E38 hkCrc32StreamWriter::~hkCrc32StreamWriter (deleting)
// @func 0x007DD570 hkDummySingleton::~hkDummySingleton (deleting)
// @func 0x007DD5EC hkFileSystem::~hkFileSystem (deleting)
// @func 0x007DEC04 hkNativeFileSystem::~hkNativeFileSystem (deleting)
// @func 0x007DFA2C hkStreamReader::~hkStreamReader (deleting)
// @func 0x007E238C hkJobThreadPool::~hkJobThreadPool (deleting)
// @func 0x007ED8B4 hkSemaphoreBusyAllocator::~hkSemaphoreBusyAllocator (deleting)
// @func 0x007EE8D8 hkLocalFrame::~hkLocalFrame (deleting)
// @func 0x007FF730 hkResourceBase::~hkResourceBase (deleting)
// @func 0x007FFCA8 hkResourceContainer::~hkResourceContainer (deleting)
// @func 0x007FFF58 hkResourceHandle::~hkResourceHandle (deleting)
// @func 0x008022E0 hkDefaultBuiltinTypeRegistry::~hkDefaultBuiltinTypeRegistry (deleting)
// @func 0x00802430 hkBuiltinTypeRegistry::~hkBuiltinTypeRegistry (deleting)
// @func 0x008024CC hkClassNameRegistry::~hkClassNameRegistry (deleting)
// @func 0x00802D08 hkTagfileReader::~hkTagfileReader (deleting)
// @func 0x00802D84 hkVersionPatchManager::ClassWrapper::~ClassWrapper (deleting)
// @func 0x00805F8C hkStaticClassNameRegistry::~hkStaticClassNameRegistry (deleting)
// @func 0x008110CC _GLOBAL__N_Data_Dict_hkDataObjectDict.cpp_00000000_784D74AF::InternedStringRefCounted::~InternedStringRefCounted (deleting)
// @func 0x00813310 hkDataRefCounted::~hkDataRefCounted (deleting)
// @func 0x00814B14 StructArrayImplementation::Object::~Object (deleting)
// @func 0x0081A3E0 RealArrayView::~RealArrayView (deleting)
// @func 0x0081BA60 ArrayOfTuplesImplementation::View::~View (deleting)
// @func 0x00829EE8 hkResource::~hkResource (deleting)
// @func 0x0082AB20 hkBinaryTagfileReader::~hkBinaryTagfileReader (deleting)
// @func 0x0083DD88 hkXmlTagfileReader::~hkXmlTagfileReader (deleting)
// @func 0x0084AC84 hkSerializeDeprecated::~hkSerializeDeprecated (deleting)
// @func 0x0084CFD8 hkDataWorld::~hkDataWorld (deleting)
// @func 0x00855FE4 hkMeshShape::~hkMeshShape (deleting)
// @func 0x008564D4 hkxCamera::~hkxCamera (deleting)
// @func 0x00856FBC hkxLight::~hkxLight (deleting)
// @func 0x0087C814 hkpConvexListFilter::~hkpConvexListFilter (deleting)
// @func 0x00884D58 hkpDefaultConvexListFilter::~hkpDefaultConvexListFilter (deleting)
// @func 0x0088C898 hkpShape::~hkpShape (deleting)
// @func 0x0088CA54 hkpShapeBase::~hkpShapeBase (deleting)
// @func 0x00897E88 hkpBvTreeShape::~hkpBvTreeShape (deleting)
// @func 0x00898F8C hkpConvexShape::~hkpConvexShape (deleting)
// @func 0x008997DC hkpBoxShape::~hkpBoxShape (deleting)
// @func 0x00899BCC hkpCapsuleShape::~hkpCapsuleShape (deleting)
// @func 0x0089F378 hkpCylinderShape::~hkpCylinderShape (deleting)
// @func 0x008A0828 hkpSphereShape::~hkpSphereShape (deleting)
// @func 0x008A1850 hkpTriangleShape::~hkpTriangleShape (deleting)
// @func 0x008A5F78 hkpMultiSphereShape::~hkpMultiSphereShape (deleting)
// @func 0x008A8218 hkpHeightFieldShape::~hkpHeightFieldShape (deleting)
// @func 0x008A88DC hkpPlaneShape::~hkpPlaneShape (deleting)
// @func 0x008B53E8 hkpCollisionAgent::~hkpCollisionAgent (deleting)
// @func 0x008C74E0 hkpSymmetricAgentLinearCast::~hkpSymmetricAgentLinearCast (deleting) (one template instantiation; NOTE: the wrapped agent type is not recorded)
// @func 0x008C76D4 hkpCapsuleTriangleAgent::~hkpCapsuleTriangleAgent (deleting)
// @func 0x008CB590 hkpPredGskfAgent::~hkpPredGskfAgent (deleting)
// @func 0x008CBCB0 hkpSymmetricAgentLinearCast::~hkpSymmetricAgentLinearCast (deleting) (one template instantiation; NOTE: the wrapped agent type is not recorded)
// @func 0x008CBEA4 hkpSphereTriangleAgent::~hkpSphereTriangleAgent (deleting)
// @func 0x008CE6C4 hkpContactMgr::~hkpContactMgr (deleting)
// @func 0x008CE760 hkpMapPointsToSubShapeContactMgr::~hkpMapPointsToSubShapeContactMgr (deleting)
// @func 0x008CE860 hkpConvexListAgent::~hkpConvexListAgent (deleting)
// @func 0x008CE918 hkpSymmetricAgentLinearCast::~hkpSymmetricAgentLinearCast (deleting) (one template instantiation; NOTE: the wrapped agent type is not recorded)
// @func 0x008D6B9C hkpSymmetricAgentLinearCast::~hkpSymmetricAgentLinearCast (deleting) (one template instantiation; NOTE: the wrapped agent type is not recorded)
// @func 0x008D6C0C hkpBvAgent::~hkpBvAgent (deleting)
// @func 0x008D6CDC hkpSymmetricAgent::~hkpSymmetricAgent (deleting) (one template instantiation; NOTE: the wrapped agent type is not recorded)
// @func 0x008D97F8 hkpPhantomAgent::~hkpPhantomAgent (deleting)
// @func 0x008DA578 hkpSymmetricAgent::~hkpSymmetricAgent (deleting) (one template instantiation; NOTE: the wrapped agent type is not recorded)
// @func 0x008DA5E8 hkpTransformAgent::~hkpTransformAgent (deleting)
// @func 0x008DB034 hkpSymmetricAgentLinearCast::~hkpSymmetricAgentLinearCast (deleting) (one template instantiation; NOTE: the wrapped agent type is not recorded)
// @func 0x008DB7E8 hkpIterativeLinearCastAgent::~hkpIterativeLinearCastAgent (deleting)
// @func 0x008F1C88 hkpGskBaseAgent::~hkpGskBaseAgent (deleting)
// @func 0x008F25D0 hkpGskfAgent::~hkpGskfAgent (deleting)
// @func 0x00900E2C hkpBreakableBody::Controller::~Controller (deleting)
// @func 0x0090194C hkpConstraintMotor::~hkpConstraintMotor (deleting)
// @func 0x009019B4 hkpLimitedForceConstraintMotor::~hkpLimitedForceConstraintMotor (deleting)
// @func 0x00902A64 hkWorldMemoryAvailableWatchDog::~hkWorldMemoryAvailableWatchDog (deleting)
// @func 0x009040E8 hkpParametricCurve::~hkpParametricCurve (deleting)
// @func 0x0090A3AC hkpConstraintData::~hkpConstraintData (deleting)
// @func 0x0090C38C hkpBallAndSocketConstraintData::~hkpBallAndSocketConstraintData (deleting)
// @func 0x0090C574 hkpCogWheelConstraintData::~hkpCogWheelConstraintData (deleting)
// @func 0x0090C914 hkpHingeConstraintData::~hkpHingeConstraintData (deleting)
// @func 0x0090F584 hkpPointToPlaneConstraintData::~hkpPointToPlaneConstraintData (deleting)
// @func 0x0090F978 hkpRackAndPinionConstraintData::~hkpRackAndPinionConstraintData (deleting)
// @func 0x00910240 hkpRotationalConstraintData::~hkpRotationalConstraintData (deleting)
// @func 0x009103E0 hkpStiffSpringConstraintData::~hkpStiffSpringConstraintData (deleting)
// @func 0x00910794 hkpWheelConstraintData::~hkpWheelConstraintData (deleting)
// @func 0x00911BCC hkpConstraintChainData::~hkpConstraintChainData (deleting)
// @func 0x00911E1C hkpHingeLimitsData::~hkpHingeLimitsData (deleting)
// @func 0x00913570 hkpRagdollLimitsData::~hkpRagdollLimitsData (deleting)
// @func 0x00915BB8 hkpCallbackConstraintMotor::~hkpCallbackConstraintMotor (deleting)
// @func 0x00915D14 hkpPositionConstraintMotor::~hkpPositionConstraintMotor (deleting)
// @func 0x00915EAC hkpSpringDamperConstraintMotor::~hkpSpringDamperConstraintMotor (deleting)
// @func 0x00916000 hkpVelocityConstraintMotor::~hkpVelocityConstraintMotor (deleting)
// @func 0x009161D0 hkpPulleyConstraintData::~hkpPulleyConstraintData (deleting)
// @func 0x00922C74 hkpMotion::~hkpMotion (deleting)
// @func 0x00923394 hkpBoxMotion::~hkpBoxMotion (deleting)
// @func 0x00923BBC hkpCharacterMotion::~hkpCharacterMotion (deleting)
// @func 0x00924748 hkpSphereMotion::~hkpSphereMotion (deleting)
// @func 0x00927004 hkpConstraintOwner::~hkpConstraintOwner (deleting)
// @func 0x0092EDDC hkpContactMgrFactory::~hkpContactMgrFactory (deleting)
// @func 0x0092EE44 hkpNullContactMgr::~hkpNullContactMgr (deleting)
// @func 0x0092EEB4 hkpNullContactMgrFactory::~hkpNullContactMgrFactory (deleting)
// @func 0x009429F8 hkpWorldExtension::~hkpWorldExtension (deleting)
// @func 0x00942E3C hkpWorldMaintenanceMgr::~hkpWorldMaintenanceMgr (deleting)
// @func 0x00942EA4 hkpDefaultWorldMaintenanceMgr::~hkpDefaultWorldMaintenanceMgr (deleting)
// @func 0x00943250 hkpDefaultWorldMemoryWatchDog::~hkpDefaultWorldMemoryWatchDog (deleting)
// @func 0x0094350C hkpSimulation::~hkpSimulation (deleting)
// @func 0x0095C1DC hkpDeferredConstraintOwner::~hkpDeferredConstraintOwner (deleting)
// @func 0x009790E0 hkpBroadPhaseBorderListener::~hkpBroadPhaseBorderListener (deleting)
// @func 0x009792EC hkpEntityEntityBroadPhaseListener::~hkpEntityEntityBroadPhaseListener (deleting)
// @func 0x0097A374 hkpSimpleConstraintContactMgr::Factory::~Factory (deleting)
// @func 0x0097A424 hkpDynamicsContactMgr::~hkpDynamicsContactMgr (deleting)
// @func 0x0097DCFC hkpReportContactMgr::Factory::~Factory (deleting)
// @func 0x0097E03C hkpReportContactMgr::~hkpReportContactMgr (deleting)
// @func 0x00986448 hkpPhantomBroadPhaseListener::~hkpPhantomBroadPhaseListener (deleting)
// @func 0x009C549C hkpToiResourceMgr::~hkpToiResourceMgr (deleting)
// @func 0x009C5518 hkpDefaultToiResourceMgr::~hkpDefaultToiResourceMgr (deleting)
// @func 0x009D8590 hkpSerializedDisplayMarker::~hkpSerializedDisplayMarker (deleting)
// @func 0x009F5E30 hkpVehicleDefaultAerodynamics::~hkpVehicleDefaultAerodynamics (deleting)
// @func 0x009F5EA0 hkpVehicleAerodynamics::~hkpVehicleAerodynamics (deleting)
// @func 0x009F62C4 hkpVehicleBrake::~hkpVehicleBrake (deleting)
// @func 0x009F69F8 hkp1dAngularFollowCam::~hkp1dAngularFollowCam (deleting)
// @func 0x009F8088 hkpVehicleEngine::~hkpVehicleEngine (deleting)
// @func 0x009F8550 hkpVehicleTransmission::~hkpVehicleTransmission (deleting)
// @func 0x009F9100 hkpVehicleWheelCollide::~hkpVehicleWheelCollide (deleting)
// @func 0x009F9F48 hkpVehicleDefaultAnalogDriverInput::~hkpVehicleDefaultAnalogDriverInput (deleting)
// @func 0x009F9FD8 hkpVehicleDriverInputAnalogStatus::~hkpVehicleDriverInputAnalogStatus (deleting)
// @func 0x009FA214 hkpVehicleDefaultEngine::~hkpVehicleDefaultEngine (deleting)
// @func 0x009FF08C hkpVehicleDefaultVelocityDamper::~hkpVehicleDefaultVelocityDamper (deleting)
// @func 0x00A01F98 hkpRejectChassisListener::~hkpRejectChassisListener (deleting)
// @func 0x00A027F0 hkMeshTexture::~hkMeshTexture (deleting)
// @func 0x00A08000 hkMeshBody::~hkMeshBody (deleting)
// @func 0x00A089B0 hkMeshMaterial::~hkMeshMaterial (deleting)
// @func 0x00A096C0 hkMeshVertexBuffer::~hkMeshVertexBuffer (deleting)
// @func 0x00A0D490 hkSkinnedMeshShape::~hkSkinnedMeshShape (deleting)
// @func 0x00A3AC10 hkaAnimatedReferenceFrame::~hkaAnimatedReferenceFrame (deleting)
// @func 0x00A3D644 hkaFootPlacementIkSolver::~hkaFootPlacementIkSolver (deleting)
// @func 0x00A889B8 hkpNullBroadPhaseListener::~hkpNullBroadPhaseListener (deleting)
// @func 0x008A4150 hkpConvexPieceShape::~hkpConvexPieceShape (deleting)
// @func 0x008CE7D0 hkpSymmetricAgent<hkpConvexListAgent>::~hkpSymmetricAgent (deleting)
// @func 0x008EE660 hkpShapeCollection::~hkpShapeCollection (deleting)
// @func 0x009F8700 hkpVehicleVelocityDamper::~hkpVehicleVelocityDamper (deleting)
// @func 0x008DC488 hkpNullAgent::~hkpNullAgent (deleting)
// @func 0x007E0880 hkStreamWriter::~hkStreamWriter (deleting)
// @func 0x00907120 hkpThinBoxMotion::~hkpThinBoxMotion (deleting)
// @func 0x007D480C hkReferencedObject::~hkReferencedObject (deleting)
void ReferencedObject::deleteWithTrivialDestructor(ReferencedObject* object)
{
    const int size = object->m_memSizeAndFlags;
    if (size == 0xffff) {
        // Made by a plain new, which leaves the size to the class.
        delete object;
        return;
    }
    object->ReferencedObject::~ReferencedObject();
    MemoryRouter::getInstance().heap().blockFree(object, size);
}

// The matching complete-object destructors: they only step the vtable pointer
// back through the base classes.
// @func 0x007D5DE8 hkCrcStreamWriter::~hkCrcStreamWriter
// @func 0x007D5E08 hkCrc32StreamWriter::~hkCrc32StreamWriter
// @func 0x007DEBE4 hkNativeFileSystem::~hkNativeFileSystem
// @func 0x007FFD18 hkResourceContainer::~hkResourceContainer
// @func 0x007FFFC8 hkResourceHandle::~hkResourceHandle
// @func 0x008024AC hkDefaultBuiltinTypeRegistry::~hkDefaultBuiltinTypeRegistry
// @func 0x00805FFC hkStaticClassNameRegistry::~hkStaticClassNameRegistry
// @func 0x0082AB00 hkBinaryTagfileReader::~hkBinaryTagfileReader
// @func 0x0083DEE0 hkXmlTagfileReader::~hkXmlTagfileReader
// @func 0x0084ACEC hkSerializeDeprecated::~hkSerializeDeprecated
// @func 0x0084AAF0 hkSerializeDeprecated::~hkSerializeDeprecated (second copy, ahead of the file's static initialiser)
// @func 0x00884D38 hkpDefaultConvexListFilter::~hkpDefaultConvexListFilter
// @func 0x00897E68 hkpBvTreeShape::~hkpBvTreeShape
// @func 0x008A5FF0 hkpMultiSphereShape::~hkpMultiSphereShape
// @func 0x008A7B88 hkpHeightFieldShape::~hkpHeightFieldShape
// @func 0x008A8954 hkpPlaneShape::~hkpPlaneShape
// @func 0x008C7744 hkpCapsuleTriangleAgent::~hkpCapsuleTriangleAgent
// @func 0x008C7764 hkpSymmetricAgentLinearCast::~hkpSymmetricAgentLinearCast (one template instantiation)
// @func 0x008CABC0 hkpPredGskfAgent::~hkpPredGskfAgent
// @func 0x008CBF14 hkpSphereTriangleAgent::~hkpSphereTriangleAgent
// @func 0x008CBF34 hkpSymmetricAgentLinearCast::~hkpSymmetricAgentLinearCast (one template instantiation)
// @func 0x008CE740 hkpMapPointsToSubShapeContactMgr::~hkpMapPointsToSubShapeContactMgr
// @func 0x008D6C7C hkpBvAgent::~hkpBvAgent
// @func 0x008D6C9C hkpSymmetricAgent::~hkpSymmetricAgent (one template instantiation)
// @func 0x008D6CBC hkpSymmetricAgentLinearCast::~hkpSymmetricAgentLinearCast (one template instantiation)
// @func 0x008D9340 hkpPhantomAgent::~hkpPhantomAgent
// @func 0x008DA658 hkpTransformAgent::~hkpTransformAgent
// @func 0x008DA678 hkpSymmetricAgent::~hkpSymmetricAgent (one template instantiation)
// @func 0x008DB398 hkpSymmetricAgentLinearCast::~hkpSymmetricAgentLinearCast (one template instantiation)
// @func 0x008DB858 hkpIterativeLinearCastAgent::~hkpIterativeLinearCastAgent
// @func 0x008DC468 hkpNullAgent::~hkpNullAgent
// @func 0x008F1C68 hkpGskBaseAgent::~hkpGskBaseAgent
// @func 0x008F2640 hkpGskfAgent::~hkpGskfAgent
// @func 0x0090192C hkpLimitedForceConstraintMotor::~hkpLimitedForceConstraintMotor
// @func 0x00907100 hkpThinBoxMotion::~hkpThinBoxMotion
// @func 0x0090C208 hkpBallAndSocketConstraintData::~hkpBallAndSocketConstraintData
// @func 0x0090C418 hkpCogWheelConstraintData::~hkpCogWheelConstraintData
// @func 0x0090C674 hkpHingeConstraintData::~hkpHingeConstraintData
// @func 0x0090F564 hkpPointToPlaneConstraintData::~hkpPointToPlaneConstraintData
// @func 0x0090FB10 hkpRackAndPinionConstraintData::~hkpRackAndPinionConstraintData
// @func 0x009102B0 hkpRotationalConstraintData::~hkpRotationalConstraintData
// @func 0x00910304 hkpStiffSpringConstraintData::~hkpStiffSpringConstraintData
// @func 0x00910484 hkpWheelConstraintData::~hkpWheelConstraintData
// @func 0x00911D2C hkpConstraintChainData::~hkpConstraintChainData
// @func 0x00912034 hkpHingeLimitsData::~hkpHingeLimitsData
// @func 0x009132DC hkpRagdollLimitsData::~hkpRagdollLimitsData
// @func 0x00915C28 hkpCallbackConstraintMotor::~hkpCallbackConstraintMotor
// @func 0x00915D84 hkpPositionConstraintMotor::~hkpPositionConstraintMotor
// @func 0x00915F1C hkpSpringDamperConstraintMotor::~hkpSpringDamperConstraintMotor
// @func 0x00916070 hkpVelocityConstraintMotor::~hkpVelocityConstraintMotor
// @func 0x009160C4 hkpPulleyConstraintData::~hkpPulleyConstraintData
// @func 0x00923374 hkpBoxMotion::~hkpBoxMotion
// @func 0x00923C2C hkpCharacterMotion::~hkpCharacterMotion
// @func 0x00924290 hkpSphereMotion::~hkpSphereMotion
// @func 0x0092EF40 hkpNullContactMgr::~hkpNullContactMgr
// @func 0x0092EF60 hkpNullContactMgrFactory::~hkpNullContactMgrFactory
// @func 0x00942E1C hkpDefaultWorldMaintenanceMgr::~hkpDefaultWorldMaintenanceMgr
// @func 0x00943224 hkpDefaultWorldMemoryWatchDog::~hkpDefaultWorldMemoryWatchDog
// @func 0x0095C1BC hkpDeferredConstraintOwner::~hkpDeferredConstraintOwner
// @func 0x0097A3E4 hkpSimpleConstraintContactMgr::Factory::~Factory
// @func 0x0097A404 hkpDynamicsContactMgr::~hkpDynamicsContactMgr
// @func 0x0097DD6C hkpReportContactMgr::Factory::~Factory
// @func 0x0097E01C hkpReportContactMgr::~hkpReportContactMgr
// @func 0x009C5588 hkpDefaultToiResourceMgr::~hkpDefaultToiResourceMgr
// @func 0x009F5F08 hkpVehicleDefaultAerodynamics::~hkpVehicleDefaultAerodynamics
// @func 0x009F9FB8 hkpVehicleDriverInputAnalogStatus::~hkpVehicleDriverInputAnalogStatus
// @func 0x009FA284 hkpVehicleDefaultEngine::~hkpVehicleDefaultEngine
// @func 0x009FF06C hkpVehicleDefaultVelocityDamper::~hkpVehicleDefaultVelocityDamper
// The same, for classes whose destructor stores the class vtable and then the base's
// directly (the trivial intermediate level folded away).
// @func 0x0084CF50 hkDataWorld::~hkDataWorld
// @func 0x00811F98 InternedStringRefCounted::~InternedStringRefCounted (hkDataObjectDict.cpp)
// @func 0x007EE8BC hkLocalFrame::~hkLocalFrame
// @func 0x00802DEC hkVersionPatchManager::ClassWrapper::~ClassWrapper
// @func 0x00814550 StructArrayImplementation::Object::~Object
// @func 0x0081BAC8 ArrayOfTuplesImplementation::View::~View
// @func 0x00900C30 hkpBreakableBody::Controller::~Controller
// @func 0x0089985C hkpBoxShape::~hkpBoxShape
// @func 0x00899C4C hkpCapsuleShape::~hkpCapsuleShape
// @func 0x0089F97C hkpCylinderShape::~hkpCylinderShape
// @func 0x008A107C hkpTriangleShape::~hkpTriangleShape
// @func 0x008A41F0 hkpConvexPieceShape::~hkpConvexPieceShape
// @func 0x008CE9A0 hkpConvexListAgent::~hkpConvexListAgent
// @func 0x008CE8E0 hkpSymmetricAgent<hkpConvexListAgent>::~hkpSymmetricAgent
// @func 0x008D11D8 hkpSymmetricAgentLinearCast<hkpConvexListAgent>::~hkpSymmetricAgentLinearCast
// @func 0x007D486C hkReferencedObject::~hkReferencedObject
void ReferencedObject::destroyWithTrivialDestructor(ReferencedObject* object)
{
    object->ReferencedObject::~ReferencedObject();
}

// Complete destructors of the broad-phase / vehicle listener helpers. These derive from
// hkBaseObject (primary base, vtable at +0) and a pure listener interface (vtable at +8,
// hkpBroadPhaseListener or hkpVehicle... listener); neither base owns resources, so the
// destructor only rewinds the two vtable pointers. In the port these objects are plain
// polymorphic structs and the compiler-generated destructor does the same.
namespace {
struct ListenerInterface { virtual ~ListenerInterface() = default; };
struct BaseObject { virtual ~BaseObject() = default; };
struct DualBaseListener : BaseObject, ListenerInterface {
    ~DualBaseListener() override = default;
};
} // namespace

// @func 0x00979158 hkpBroadPhaseBorderListener::~hkpBroadPhaseBorderListener
// @func 0x00979364 hkpEntityEntityBroadPhaseListener::~hkpEntityEntityBroadPhaseListener
// @func 0x009864C0 hkpPhantomBroadPhaseListener::~hkpPhantomBroadPhaseListener
// @func 0x00A01F74 hkpRejectChassisListener::~hkpRejectChassisListener
// @func 0x00A88A30 hkpNullBroadPhaseListener::~hkpNullBroadPhaseListener
void destroyDualBaseListener(void* object)
{
    static_cast<DualBaseListener*>(object)->~DualBaseListener();
}

// Entry points for the same destructors when called through the listener interface
// (secondary base at +8): step back to the full object and destroy it.
// @func 0x00979150 hkpBroadPhaseBorderListener::~hkpBroadPhaseBorderListener (thunk via listener base)
// @func 0x0097935C hkpEntityEntityBroadPhaseListener::~hkpEntityEntityBroadPhaseListener (thunk via listener base)
// @func 0x009864B8 hkpPhantomBroadPhaseListener::~hkpPhantomBroadPhaseListener (thunk via listener base)
// @func 0x00A01F6C hkpRejectChassisListener::~hkpRejectChassisListener (thunk via listener base)
// @func 0x00A88A28 hkpNullBroadPhaseListener::~hkpNullBroadPhaseListener (thunk via listener base)
void destroyDualBaseListenerFromInterface(void* listenerInterface)
{
    static_cast<DualBaseListener*>(static_cast<ListenerInterface*>(listenerInterface))->~DualBaseListener();
}

// Deleting destructors of the same listener helpers (and hkpNullBroadPhaseListener)
// entered through the listener interface at +8: these objects are hkReferencedObjects,
// so step back to the full object and free it with its recorded size.
namespace {
struct RefCountedDualBaseListener : ReferencedObject, ListenerInterface {};
} // namespace

// @func 0x009790D8 hkpBroadPhaseBorderListener::~hkpBroadPhaseBorderListener (deleting, thunk via listener base)
// @func 0x009792E4 hkpEntityEntityBroadPhaseListener::~hkpEntityEntityBroadPhaseListener (deleting, thunk via listener base)
// @func 0x00986440 hkpPhantomBroadPhaseListener::~hkpPhantomBroadPhaseListener (deleting, thunk via listener base)
// @func 0x00A01F90 hkpRejectChassisListener::~hkpRejectChassisListener (deleting, thunk via listener base)
// @func 0x00A889B0 hkpNullBroadPhaseListener::~hkpNullBroadPhaseListener (deleting, thunk via listener base)
void deleteDualBaseListenerFromInterface(void* listenerInterface)
{
    auto* object = static_cast<RefCountedDualBaseListener*>(static_cast<ListenerInterface*>(listenerInterface));
    ReferencedObject::deleteWithTrivialDestructor(object);
}

// Complete destructors of the query collectors (hkpCdPointCollector /
// hkpCdBodyPairCollector subclasses). The collectors own no resources (their hit
// storage is inline or borrowed), so destruction only rewinds the vtable to the
// collector interface. In the port they are plain polymorphic structs.
namespace {
struct CollectorInterface { virtual ~CollectorInterface() = default; };
struct InlineCollector : CollectorInterface {
    ~InlineCollector() override = default;
};
} // namespace

// @func 0x008888F0 hkpFixedBufferCdPointCollector::~hkpFixedBufferCdPointCollector
// @func 0x008ED778 hkpClosestCdPointCollector::~hkpClosestCdPointCollector
// @func 0x008ED858 hkpSimpleClosestContactCollector::~hkpSimpleClosestContactCollector
// @func 0x008ED5D8 hkpFlagCdBodyPairCollector::~hkpFlagCdBodyPairCollector
// @func 0x0085F3B4 hkHeightFieldRayForwardingCollector::~hkHeightFieldRayForwardingCollector
// @func 0x00866FC8 hkpSymmetricAgentFlipCastCollector::~hkpSymmetricAgentFlipCastCollector
// @func 0x00866FD4 hkpSymmetricAgentFlipBodyCollector::~hkpSymmetricAgentFlipBodyCollector
// @func 0x00867040 hkpSymmetricAgentFlipCollector::~hkpSymmetricAgentFlipCollector
// @func 0x0088A1D4 hkpFixedBufferRayHitCollector::~hkpFixedBufferRayHitCollector
// @func 0x008B59F8 hkpAabbCastCollector::~hkpAabbCastCollector
// @func 0x00A86EA8 hkpClosestRayHitCollector::~hkpClosestRayHitCollector
void destroyQueryCollector(void* collector)
{
    static_cast<InlineCollector*>(collector)->~InlineCollector();
}

// Deleting destructors of interface-only classes that are allocated with the global
// operator new (listeners, collectors, MOPP modifiers): rewind the vtable and hand the
// object to operator delete.
namespace {
struct InterfaceObject { virtual ~InterfaceObject() = default; };
} // namespace

// @func 0x0085F760 hkHeightFieldRayForwardingCollector::~hkHeightFieldRayForwardingCollector (deleting)
// @func 0x0087F428 hkpMoppModifier::~hkpMoppModifier (deleting)
// @func 0x00889120 hkpBroadPhaseCastCollector::~hkpBroadPhaseCastCollector (deleting)
// @func 0x0092D974 hkpBroadPhaseListener::~hkpBroadPhaseListener (deleting)
// @func 0x00940ADC hkpWorldPostSimulationListener::~hkpWorldPostSimulationListener (deleting)
// @func 0x00940B18 hkpWorldDeletionListener::~hkpWorldDeletionListener (deleting)
// @func 0x009CEF94 hkpPhantomListener::~hkpPhantomListener (deleting)
void deleteInterfaceObject(void* object)
{
    delete static_cast<InterfaceObject*>(object);
}

// Deleting destructors of the same collectors: destroy, then return the object's
// fixed size (console layout) to the heap allocator.
namespace {
void destroyAndFreeQueryCollector(void* collector, int size)
{
    destroyQueryCollector(collector);
    MemoryRouter::getInstance().heap().blockFree(collector, size);
}
} // namespace

// @func 0x00888890 hkpFixedBufferCdPointCollector::~hkpFixedBufferCdPointCollector (deleting)
void deleteFixedBufferCdPointCollector(void* c) { destroyAndFreeQueryCollector(c, 0x40); }

// @func 0x008ED718 hkpClosestCdPointCollector::~hkpClosestCdPointCollector (deleting)
void deleteClosestCdPointCollector(void* c) { destroyAndFreeQueryCollector(c, 0x50); }

// @func 0x008ED7F8 hkpSimpleClosestContactCollector::~hkpSimpleClosestContactCollector (deleting)
void deleteSimpleClosestContactCollector(void* c) { destroyAndFreeQueryCollector(c, 0x30); }

// @func 0x0088A1E0 hkpFixedBufferRayHitCollector::~hkpFixedBufferRayHitCollector (deleting)
void deleteFixedBufferRayHitCollector(void* c) { destroyAndFreeQueryCollector(c, 0x60); }

// @func 0x008ED5E4 hkpFlagCdBodyPairCollector::~hkpFlagCdBodyPairCollector (deleting)
void deleteFlagCdBodyPairCollector(void* c) { destroyAndFreeQueryCollector(c, 0x8); }

// Deleting destructors of the broad-phase cast collectors (the world ray / linear /
// closest-point casters and the broad-phase helpers derive from
// hkpBroadPhaseCastCollector). Their destructors only rewind the vtable; the
// deleting variant then frees the object's fixed size.
// NOTE: the concrete subclass of each entry is not named in the binary; they are
// told apart by their allocation size.
namespace {
struct BroadPhaseCastCollector { virtual ~BroadPhaseCastCollector() = default; };
void destroyAndFreeCastCollector(void* collector, int size)
{
    static_cast<BroadPhaseCastCollector*>(collector)->~BroadPhaseCastCollector();
    MemoryRouter::getInstance().heap().blockFree(collector, size);
}
} // namespace

// @func 0x008892A0 hkpBroadPhaseCastCollector::~hkpBroadPhaseCastCollector (deleting, 0xF0-byte subclass)
// @func 0x008897B4 hkpBroadPhaseCastCollector::~hkpBroadPhaseCastCollector (deleting, 0xF0-byte subclass)
// @func 0x00A86A40 hkpBroadPhaseCastCollector::~hkpBroadPhaseCastCollector (deleting, 0xF0-byte subclass)
void deleteCastCollectorF0(void* c) { destroyAndFreeCastCollector(c, 0xF0); }

// @func 0x0088AC48 hkpBroadPhaseCastCollector::~hkpBroadPhaseCastCollector (deleting, 0x70-byte subclass)
void deleteCastCollector70(void* c) { destroyAndFreeCastCollector(c, 0x70); }

// @func 0x00A865D8 hkpBroadPhaseCastCollector::~hkpBroadPhaseCastCollector (deleting, 0x40-byte subclass)
void deleteCastCollector40(void* c) { destroyAndFreeCastCollector(c, 0x40); }

// @func 0x00A86C00 hkpBroadPhaseCastCollector::~hkpBroadPhaseCastCollector (deleting, 0x50-byte subclass)
void deleteCastCollector50(void* c) { destroyAndFreeCastCollector(c, 0x50); }

} // namespace hk

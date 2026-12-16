// Trivial virtual overrides of Havok 2011.3 classes (empty bodies, constant returns,
// pass-through returns). Attributed via the vtables and RTTI names in the EBOOT.
// NOTE: slot method names are by vtable index; the original method names are not in the binary.
#pragma once
#include <cstdint>

namespace hk::trivial {

struct ArrayArrayImplementation {
    int slot7() const;
    int slot9() const;
    int slot10() const;
    int slot11() const;
    int slot12() const;
    void slot13();
    int slot14() const;
    void slot15();
    void slot17();
    void slot19();
    int slot20() const;
    void slot21();
    int slot22() const;
    void slot23();
    int slot24() const;
    void slot25();
    void slot28();
    void slot29();
    void slot30();
    void slot31();
    void slot32();
    void slot33();
    void slot34();
    void slot35();
    void slot36();
    void slot37();
    void slot38();
    void slot39();
};

struct ArrayOfTuplesImplementation {
    int slot9() const;
    void slot50();
    void slot51();
    int slot55() const;
};

struct BasicArrayImplementation_T_IP15hkDataArrayImplE {
    int slot26() const;
    void slot27();
};

struct ByteArrayImplementation {
    int slot7() const;
};

struct CstringArrayImplementation {
    int slot7() const;
    int slot9() const;
};

struct PointerArrayImplementation {
    int slot7() const;
    int slot9() const;
};

struct RealArrayImplementation {
    int slot7() const;
};

struct RealArrayView {
    ~RealArrayView();
    void slot3();
    void slot4();
    void slot5();
    int slot7() const;
};

struct StructArrayImplementation {
    int slot9() const;
    int slot52() const;
    int slot74() const;
    void slot75();
    void slot78();
};

struct VariableIntArrayImplementation {
    int slot7() const;
};

struct VecArrayImplementation {
    int slot7() const;
    void slot28();
    void slot29();
    void slot30();
    void slot31();
    void slot32();
    void slot33();
    void slot34();
    void slot35();
    void slot36();
    void slot37();
    void slot39();
};

struct hkBuiltinTypeRegistry {
    ~hkBuiltinTypeRegistry();
};

struct hkClassNameRegistry {
    ~hkClassNameRegistry();
};

struct hkCrc32StreamWriter {
    bool slot4() const;
    void slot6();
    bool slot7() const;
    int slot8() const;
    int slot9() const;
};

struct hkDataObjectDict {
    int getMemberIterator() const;
};

struct hkDataRefCounted {
    ~hkDataRefCounted();
};

struct hkDataWorld {
    void slot13();
    void slot14();
    void slot15();
    void slot16();
    void slot17();
    void slot18();
    void slot19();
    void slot20();
    void slot21();
    void slot22();
    void slot23();
    int slot24() const;
};

struct hkDummySingleton {
    // The singleton's create function: a new instance from the Havok heap.
    static hkDummySingleton* create();
    ~hkDummySingleton();
    void slot4();
};

struct hkFileSystem {
    ~hkFileSystem();
    int slot6() const;
};

struct hkFixedSizeAllocator {
    void* slot6(void* value) const;
};

struct hkFreeListMemorySystem {
    int slot19() const;
};

struct hkJobThreadPool {
    ~hkJobThreadPool();
};

struct hkLargeBlockAllocator {
    void slot13();
    int slot14() const;
    int slot15() const;
    int slot34() const;
    void slot35();
    void* slot42(void*, void* value) const;
};

struct hkLifoAllocator {
    void slot9();
    void* slot10(void*, void* value) const;
};

struct hkMemoryAllocator {
    ~hkMemoryAllocator();
};

struct hkMemoryMeshBody {
    int slot16() const;
    void slot17();
    void slot18();
};

struct hkMemoryMeshShape {
    void slot6();
};

struct hkMemoryResourceContainer {
    int slot4() const;
};

struct hkMemoryStreamReader {
    bool slot10() const;
};

struct hkMemorySystem {
    ~hkMemorySystem();
    int setHeapSoftLimit() const;
    int getHeapSoftLimit() const;
    int solverCanAllocSingleBlock() const;
    int heapCanAllocTotal() const;
    void garbageCollectThread();
    void garbageCollectShared();
    void slot17();
    int slot18() const;
    int slot19() const;
    void slot20();
    void slot21();
    void slot22();
    int slot23() const;
    int slot24() const;
};

struct hkMeshBody {
    ~hkMeshBody();
    int slot12() const;
    int slot13() const;
    int slot14() const;
    int slot15() const;
    int slot16() const;
    int slot19() const;
    void slot20();
};

struct hkMeshMaterial {
    ~hkMeshMaterial();
};

struct hkMeshShape {
    ~hkMeshShape();
    int slot7() const;
    void slot8();
};

struct hkMeshVertexBuffer {
    ~hkMeshVertexBuffer();
};

struct hkResource {
    ~hkResource();
    void slot5();
};

struct hkResourceBase {
    ~hkResourceBase();
};

struct hkResourceHandle {
    int slot4() const;
};

struct hkSeekableStreamReader {
    bool slot7() const;
    bool slot10() const;
};

struct hkSemaphoreBusyAllocator {
    ~hkSemaphoreBusyAllocator();
};

struct hkSerializeDeprecated {
    int slot5() const;
};

struct hkSkinnedMeshShape {
    ~hkSkinnedMeshShape();
    int slot9() const;
    void slot10();
    void slot11();
    void slot12();
    void slot13();
};

struct hkSkinnedRefMeshShape {
    int slot4() const;
    void slot5();
    void slot6();
};

struct hkSolverAllocator {
    void* slot10(void*, void* value) const;
};

struct hkStatsAllocator {
    void* slot10(void*, void* value) const;
};

struct hkStdioStreamReader {
    bool slot7() const;
    bool slot10() const;
};

struct hkStdioStreamWriter {
    bool slot7() const;
    bool slot10() const;
};

struct hkStreamReader {
    bool slot7() const;
    int slot8() const;
    int slot9() const;
    bool slot10() const;
    int slot11() const;
    int slot12() const;
};

struct hkStreamWriter {
    ~hkStreamWriter();
};

struct hkTagfileReader {
    ~hkTagfileReader();
};

// hkBinaryTagfileReader: a reference-counted reader with no state of its own; the
// constructor only starts the reference count at one (the size field is set by
// operator new).
struct hkBinaryTagfileReader : hkTagfileReader {
    hkBinaryTagfileReader();
    std::uint16_t m_memSizeAndFlags;       // +0x04 (left as operator new set it)
    std::int16_t m_referenceCount = 0;     // +0x06
};

struct hkWorldMemoryAvailableWatchDog {
    ~hkWorldMemoryAvailableWatchDog();
};

struct hkaAnimatedReferenceFrame {
    ~hkaAnimatedReferenceFrame();
};

struct hkaAnimation {
    int slot9() const;
    int slot11() const;
};

struct hkaAnimationControl {
    int slot15() const;
};

struct hkaFootPlacementIkSolver {
    ~hkaFootPlacementIkSolver();
};

struct hkaInterleavedUncompressedAnimation {
    int slot12() const;
    int slot17() const;
    int slot18() const;
    void slot19();
};

struct hkaPredictiveCompressedAnimation {
    void slot6();
    void slot7();
    int slot9() const;
    int slot17() const;
};

struct hkaQuantizedAnimation {
    void slot6();
    void slot7();
    int slot9() const;
    int slot17() const;
};

struct hkaRaycastInterface {
    ~hkaRaycastInterface();
    bool slot2() const;
    bool slot3() const;
};

struct hkaSplineCompressedAnimation {
    int slot9() const;
    void slot26();
    void slot27();
};

struct hkp1dAngularFollowCam {
    ~hkp1dAngularFollowCam();
};

struct hkp3AxisSweep {
    int slot4() const;
    void slot15();
};

struct hkpAabbPhantom {
    int slot6() const;
    int slot7() const;
    void slot14();
};

struct hkpBallAndSocketConstraintData {
    int slot12() const;
};

struct hkpBallGun {
    void slot4();
    void slot6();
};

struct hkpBallSocketChainData {
    bool slot11() const;
    int slot12() const;
};

struct hkpBoxShape {
    int slot12() const;
    int slot17() const;
};

struct hkpBreakableConstraintData {
    int slot12() const;
    bool slot17() const;
};

struct hkpBreakableMultiMaterial {
    int slot7() const;
    int slot8() const;
    void* slot9(void* value) const;
    void slot10();
    void slot11();
    void slot13();
    void slot14();
};

struct hkpBroadPhase {
    void slot15();
};

struct hkpBroadPhaseBorder {
    void slot7();
};

struct hkpBroadPhaseCastCollector {
    ~hkpBroadPhaseCastCollector();
};

struct hkpBroadPhaseListener {
    ~hkpBroadPhaseListener();
};

struct hkpBvCompressedMeshShape {
    int slot17() const;
};

struct hkpCachingShapePhantom {
    int slot7() const;
};

struct hkpCapsuleShape {
    int slot12() const;
    int slot17() const;
};

struct hkpCharacterProxy {
    void slot21();
    void slot24();
};

struct hkpCogWheelConstraintData {
    int slot12() const;
};

struct hkpCollisionAgent {
    ~hkpCollisionAgent();
};

struct hkpConstrainedSystemFilter {
    void slot12();
};

struct hkpConstraintChainInstance {
    int slot7() const;
};

struct hkpConstraintChainInstanceAction {
    void slot4();
    int slot8() const;
};

struct hkpConstraintData {
    ~hkpConstraintData();
    void* slot14(void* value) const;
    void slot16();
};

struct hkpConstraintInstance {
    void slot4();
    void slot6();
    int slot7() const;
};

struct hkpConstraintListener {
    ~hkpConstraintListener();
    void slot2();
    void slot3();
    void slot4();
    void slot5();
    void slot6();
    void slot7();
};

struct hkpConstraintMotor {
    ~hkpConstraintMotor();
};

struct hkpConstraintOwner {
    ~hkpConstraintOwner();
    void slot4();
    void slot5();
    void slot6();
    void slot7();
};

struct hkpContactMgr {
    ~hkpContactMgr();
    void slot10();
};

struct hkpContactMgrFactory {
    ~hkpContactMgrFactory();
};

struct hkpContinuousSimulation {
    void slot14();
    void slot16();
};

struct hkpConvexListFilter {
    ~hkpConvexListFilter();
};

struct hkpConvexListShape {
    int slot20() const;
    int slot22() const;
};

struct hkpConvexPieceMeshShape {
    int slot21() const;
};

struct hkpConvexPieceShape {
    int slot19() const;
};

struct hkpConvexShape {
    int slot4() const;
    int slot14() const;
};

struct hkpConvexVerticesShape {
    int slot17() const;
};

struct hkpCylinderShape {
    int slot12() const;
    int slot17() const;
};

struct hkpDefaultToiResourceMgr {
    int slot5() const;
    int slot6() const;
};

struct hkpDisableEntityCollisionFilter {
    bool slot6() const;
    bool slot7() const;
    bool slot9() const;
    bool slot10() const;
    void slot12();
};

struct hkpDynamicsContactMgr {
    int slot11() const;
    int slot12() const;
    void slot13();
    void slot15();
    void slot16();
    int slot17() const;
    bool slot18() const;
    void slot19();
};

struct hkpEntity {
    int slot4() const;
    int slot5() const;
    int slot6() const;
};

struct hkpFirstPersonGun {
    void slot5();
    void slot9();
};

struct hkpFixedRigidMotion {
    void slot17();
    void slot18();
    void slot28();
};

struct hkpGenericConstraintData {
    bool slot11() const;
    int slot12() const;
};

struct hkpGskBaseAgent {
    void slot7();
};

struct hkpHeightFieldAgent {
    void slot9();
    void slot10();
    void slot11();
    void slot12();
    void slot13();
    void slot14();
};

struct hkpHingeConstraintData {
    int slot12() const;
};

struct hkpHingeLimitsData {
    int slot12() const;
};

struct hkpLimitedHingeConstraintData {
    int slot12() const;
};

struct hkpListShape {
    void slot19();
    void slot20();
};

struct hkpMalleableConstraintData {
    int slot12() const;
};

struct hkpMaxSizeMotion {
    void slot4();
    void slot5();
    void slot8();
    void slot9();
    void slot21();
    void slot22();
    void slot23();
    void slot24();
    void slot25();
    void slot26();
    void slot28();
};

struct hkpMoppModifier {
    ~hkpMoppModifier();
};

struct hkpMotion {
    ~hkpMotion();
};

struct hkpMultiRayShape {
    bool slot6() const;
    void slot7();
};

struct hkpMultiThreadedSimulation {
    void slot14();
    void slot16();
};

struct hkpNullAgent {
    void slot4();
    void slot5();
    void slot6();
    void slot7();
    void slot8();

    // Dispatcher entry points registered for shape pairs that never collide: the
    // creation function hands out the shared instance, the queries report nothing.
    static hkpNullAgent* createNullAgent();
    static hkpNullAgent* getNullAgent();
    static void staticGetPenetrations();
    static void staticGetClosestPoints();
    static void staticLinearCast();
};

struct hkpNullBroadPhaseListener {
    void slot4();
    void slot5();
};

struct hkpNullCollisionFilter {
    bool slot5() const;
    bool slot6() const;
    bool slot7() const;
    bool slot9() const;
    bool slot10() const;
};

struct hkpNullContactMgr {
    int slot4() const;
    int slot5() const;
    void slot6();
    void slot7();
    int slot8() const;
    void slot9();
    void slot10();
};

struct hkpParametricCurve {
    ~hkpParametricCurve();
};

struct hkpPhantomAgent {
    void slot5();
    void slot6();
    void slot7();

    // A phantom has no closest points and no linear cast result.
    static void staticGetClosestPoints();
    static void staticLinearCast();
};

struct hkpPhantomListener {
    ~hkpPhantomListener();
    void slot3();
};

struct hkpPhysicsSystemWithContacts {
    // clone(): a system with contacts cannot be cloned; returns null.
    void* clone() const;
    bool slot5() const;
};

struct hkpPointToPathConstraintData {
    int slot12() const;
};

struct hkpPointToPlaneConstraintData {
    int slot12() const;
};

struct hkpPoweredChainData {
    bool slot11() const;
    int slot12() const;
    void* slot14(void* value) const;
};

struct hkpPrismaticConstraintData {
    int slot12() const;
};

struct hkpProjectileGun {
    void slot10();
};

struct hkpPulleyConstraintData {
    int slot12() const;
};

struct hkpRackAndPinionConstraintData {
    int slot12() const;
};

struct hkpRagdollConstraintData {
    int slot12() const;
};

struct hkpRagdollLimitsData {
    int slot12() const;
};

struct hkpRejectChassisListener {
    void slot5();
};

struct hkpReportContactMgr {
    int slot5() const;
    int slot14() const;
};

struct hkpRotationalConstraintData {
    int slot12() const;
};

struct hkpSerializedDisplayMarker {
    ~hkpSerializedDisplayMarker();
};

struct hkpShape {
    void slot5();
    bool slot6() const;
    void slot7();
    // A zero vector (the default for shapes without one).
    void slot8(float out[4]) const;
    void slot9();
    void slot10();
    void slot11();
    int slot12() const;
    int slot13() const;
    int slot14() const;
    int slot17() const;
};

struct hkpShapeContainer {
    ~hkpShapeContainer();
};

struct hkpSimpleBreakableMaterial {
    void slot4();
    void slot8();
    int slot12() const;
};

struct hkpSimpleConstraintContactMgr {
    int slot14() const;
};

struct hkpSimpleContactConstraintData {
    bool slot11() const;
    int slot12() const;
    int slot14() const;
};

struct hkpSimpleShapePhantom {
    int slot7() const;
};

struct hkpSimulation {
    ~hkpSimulation();
    int slot8() const;
    int slot9() const;
    void slot10();
    void slot11();
    void slot14();
    void slot15();
    void slot16();
    void slot19();
};

struct hkpSingleShapeContainer {
    int slot2() const;
    int slot3() const;
    int slot5() const;
    int slot7() const;
};

struct hkpSphereShape {
    int slot12() const;
    int slot17() const;
};

struct hkpSpringAction {
    int slot28() const;
};

struct hkpStiffSpringChainData {
    bool slot11() const;
    int slot12() const;
};

struct hkpStiffSpringConstraintData {
    int slot12() const;
};

struct hkpSymmetricAgentLinearCast_T_I22hkpSphereTriangleAgentE {
    void slot9();
};

struct hkpSymmetricAgentLinearCast_T_I23hkpCapsuleTriangleAgentE {
    void slot9();
};

struct hkpSymmetricAgent_T_I19hkpHeightFieldAgentE {
    void slot9();
};

struct hkpSymmetricAgent_T_I19hkpMultiSphereAgentE {
    void slot9();
};

struct hkpToiResourceMgr {
    ~hkpToiResourceMgr();
    int slot5() const;
    int slot6() const;
};

struct hkpTreeBroadPhase {
    int slot4() const;
};

struct hkpTriSampledHeightFieldCollection {
    int slot21() const;
    int slot24() const;
};

struct hkpTriangleShape {
    int slot17() const;
};

struct hkpTriggerVolume {
    void slot4();
    void slot5();
};

struct hkpVehicleAerodynamics {
    ~hkpVehicleAerodynamics();
};

struct hkpVehicleBrake {
    ~hkpVehicleBrake();
};

struct hkpVehicleEngine {
    ~hkpVehicleEngine();
};

struct hkpVehicleTransmission {
    ~hkpVehicleTransmission();
};

struct hkpVehicleVelocityDamper {
    ~hkpVehicleVelocityDamper();
};

struct hkpVehicleWheelCollide {
    ~hkpVehicleWheelCollide();
};

struct hkpWheelConstraintData {
    int slot12() const;
};

struct hkpWorldDeletionListener {
    ~hkpWorldDeletionListener();
};

struct hkpWorldExtension {
    ~hkpWorldExtension();
};

struct hkpWorldMaintenanceMgr {
    ~hkpWorldMaintenanceMgr();
};

struct hkpWorldPostSimulationListener {
    ~hkpWorldPostSimulationListener();
};

struct hkxBlobMeshShape {
    int slot4() const;
    void slot5();
    void slot6();
};

struct hkxCamera {
    ~hkxCamera();
};

struct hkxLight {
    ~hkxLight();
};

} // namespace hk::trivial

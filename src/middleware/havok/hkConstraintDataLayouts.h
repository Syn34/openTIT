// The concrete hkp*ConstraintData objects as the solver sees them: a reference-counted
// header followed by a fixed list of constraint atoms (pivot frames, limits, motors,
// friction). This file declares the atoms with named fields, the per-constraint atom
// lists, the default constructors and the setInWorldSpace / setInBodySpace helpers that
// fill the pivot frames.
//
// Offsets given in comments are the PS3 offsets from the start of the data object.
#pragma once
#include <cstdint>
#include <vector>

#include "middleware/havok/hkConstraintAtoms.h"
#include "middleware/havok/hkConstraintMotors.h"
#include "middleware/havok/hkMath.h"
#include "middleware/havok/hkReferencedObject.h"
#include "middleware/havok/hkUFloat8.h"

namespace hk::constraint {

// hkpConstraintAtom::AtomType values used here (see hkConstraintAtoms.h for the full list).
enum : std::uint16_t {
    kAtomSetLocalTransforms = 2,
    kAtomSetLocalTranslations = 3,
    kAtomSetLocalRotations = 4,
    kAtomBallSocket = 5,
    kAtomStiffSpring = 6,
    kAtomLin = 7,
    kAtomLinSoft = 8,
    kAtomLinLimit = 9,
    kAtomLinFriction = 10,
    kAtomLinMotor = 11,
    kAtomAng2d = 12,
    kAtomAng = 13,
    kAtomAngLimit = 14,
    kAtomTwistLimit = 15,
    kAtomConeLimit = 16,
    kAtomAngFriction = 17,
    kAtomAngMotor = 18,
    kAtomRagdollMotor = 19,
    kAtomSetupStabilization = 23,
};

constexpr float kRealMax = 3.40282e38f;
constexpr float kPi = 3.14159265f;

using hk::ConstraintMotor;

// Pivot frames of both bodies, each in its body's local space.
struct SetLocalTransformsAtom {
    std::uint16_t type = kAtomSetLocalTransforms;
    Transform transformA; // +0x10 in the atom
    Transform transformB; // +0x50
};
struct SetLocalTranslationsAtom {
    std::uint16_t type = kAtomSetLocalTranslations;
    Vector4 translationA;
    Vector4 translationB;
};
struct SetLocalRotationsAtom {
    std::uint16_t type = kAtomSetLocalRotations;
    Rotation rotationA;
    Rotation rotationB;
};
// Switches the extra stabilisation pass of the ball-socket solver.
struct SetupStabilizationAtom {
    std::uint16_t type = kAtomSetupStabilization;
    std::uint8_t enabled = 0;
    float maxAngle = 1.8446726e19f; // effectively unlimited
};
struct BallSocketAtom {
    std::uint16_t type = kAtomBallSocket;
    std::uint8_t solvingMethod = 1;  // hkpConstraintAtom::METHOD_OLD
    std::uint8_t bodiesToNotify = 0;
    UFloat8 velocityStabilizationFactor;
    float maxImpulse = kRealMax;
    float inertiaStabilizationFactor = 0.0f;
    BallSocketAtom() { velocityStabilizationFactor = 1.0f; }
};
struct StiffSpringAtom {
    std::uint16_t type = kAtomStiffSpring;
    float length = 0.0f;
};
// Locks the linear motion along one axis of the A frame.
struct LinAtom {
    std::uint16_t type = kAtomLin;
    std::uint8_t axisIndex = 0;
};
struct LinSoftAtom {
    std::uint16_t type = kAtomLinSoft;
    std::uint8_t axisIndex = 0;
    float tau = 0.0f;
    float damping = 0.0f;
};
struct LinLimitAtom {
    std::uint16_t type = kAtomLinLimit;
    std::uint8_t axisIndex = 0;
    float min = -kRealMax;
    float max = kRealMax;
};
struct LinFrictionAtom {
    std::uint16_t type = kAtomLinFriction;
    std::uint8_t isEnabled = 1;
    std::uint8_t frictionAxis = 0;
    float maxFrictionForce = 0.0f;
};
struct LinMotorAtom {
    std::uint16_t type = kAtomLinMotor;
    std::uint8_t isEnabled = 0;
    std::uint8_t motorAxis = 0;
    std::uint16_t initializedOffset = 0;          // runtime offsets of the motor state
    std::uint16_t previousTargetPositionOffset = 0;
    float targetPosition = 0.0f;
    ConstraintMotor* motor = nullptr;
};
// Two rotational axes locked, the free one is the hinge axis.
struct Ang2dAtom {
    std::uint16_t type = kAtomAng2d;
    std::uint8_t freeRotationAxis = 0;
};
struct AngAtom {
    std::uint16_t type = kAtomAng;
    std::uint8_t firstConstrainedAxis = 0;
    std::uint8_t numConstrainedAxes = 3;
};
struct AngLimitAtom {
    std::uint16_t type = kAtomAngLimit;
    std::uint8_t isEnabled = 1;
    std::uint8_t limitAxis = 0;
    float minAngle = -kPi;
    float maxAngle = kPi;
    float angularLimitsTauFactor = 1.0f;
};
struct TwistLimitAtom {
    std::uint16_t type = kAtomTwistLimit;
    std::uint8_t isEnabled = 1;
    std::uint8_t twistAxis = 0;
    std::uint8_t refAxis = 1;
    float minAngle = -0.5235988f; // -30 degrees
    float maxAngle = 0.5235988f;
    float angularLimitsTauFactor = 0.8f;
};
struct ConeLimitAtom {
    std::uint16_t type = kAtomConeLimit;
    std::uint8_t isEnabled = 1;
    std::uint8_t twistAxisInA = 0;
    std::uint8_t refAxisInB = 0;
    std::uint8_t angleMeasurementMode = 0; // 0 = cone, 1 = plane (zero angle at 90 degrees)
    std::uint8_t memOffsetToAngleOffset = 0;
    float minAngle = 0.0f;
    float maxAngle = 0.0f;
    float angularLimitsTauFactor = 0.8f;
};
struct AngFrictionAtom {
    std::uint16_t type = kAtomAngFriction;
    std::uint8_t isEnabled = 1;
    std::uint8_t firstFrictionAxis = 0;
    std::uint8_t numFrictionAxes = 1;
    float maxFrictionTorque = 0.0f;
};
struct AngMotorAtom {
    std::uint16_t type = kAtomAngMotor;
    std::uint8_t isEnabled = 0;
    std::uint8_t motorAxis = 0;
    std::uint16_t initializedOffset = 0;
    std::uint16_t previousTargetAngleOffset = 0;
    std::uint16_t correspondingAngLimitSolverResultOffset = 0;
    float targetAngle = 0.0f;
    ConstraintMotor* motor = nullptr;
};
struct RagdollMotorAtom {
    std::uint16_t type = kAtomRagdollMotor;
    std::uint8_t isEnabled = 0;
    std::uint16_t initializedOffset = 0;
    std::uint16_t previousTargetAnglesOffset = 0;
    Matrix3 targetBRca = Matrix3::identity();
    ConstraintMotor* motors[3] = {nullptr, nullptr, nullptr}; // twist, cone, plane
};

// hkpConstraintData: reference counted, with a user data word.
class ConstraintDataBase : public ReferencedObject {
public:
    // hkpConstraintData::ConstraintType (the values the cloning code tells apart).
    enum class Type : int {
        BallAndSocket = 0,
        Hinge = 1,
        LimitedHinge = 2,
        PointToPath = 3,
        Prismatic = 6,
        Ragdoll = 7,
        StiffSpring = 8,
        Wheel = 9,
        Generic = 10,
        Breakable = 12,
        Malleable = 13,
        PointToPlane = 14,
        Pulley = 15,
        Rotational = 16,
        HingeLimits = 18,
        RagdollLimits = 19,
        RackAndPinion = 21,
        CogWheel = 22,
        Unknown = -1,
    };

    virtual ~ConstraintDataBase() = default;
    virtual Type getType() const { return Type::Unknown; }
    // Builds the solver jacobians for datas that use a bridge atom.
    virtual void buildJacobian(const void* /*params*/, void* /*out*/) {}
    struct RuntimeInfo {
        int sizeOfExternalRuntime = 0;
        int numSolverResults = 0;
    };
    virtual void getRuntimeInfo(bool /*wantRuntime*/, RuntimeInfo& out) const { out = {}; }
    virtual void getConstraintInfo(atoms::ConstraintInfo& info) const { info = {}; }

    std::uintptr_t m_userData = 0; // +0x08
};

// Fills a pivot frame atom from world-space pivot data: each body's frame is the world
// frame expressed in that body's local space.
void setPivotFramesFromWorld(SetLocalTransformsAtom& atom, const Transform& bodyA,
                             const Transform& bodyB, const Vector4& pivot,
                             const Rotation& worldFrame);
// The orthonormal frame (axis, perp, axis x perp) built around a world axis.
Rotation frameAroundAxis(const Vector4& axis);

// hkpBallAndSocketConstraintData
class BallAndSocketData : public ConstraintDataBase {
public:
    BallAndSocketData();
    Type getType() const override { return Type::BallAndSocket; }
    void setInWorldSpace(const Transform& bodyA, const Transform& bodyB, const Vector4& pivot);
    void setInBodySpace(const Vector4& pivotA, const Vector4& pivotB);

    struct Atoms {
        SetLocalTranslationsAtom pivots;            // +0x10
        SetupStabilizationAtom setupStabilization;  // +0x40
        BallSocketAtom ballSocket;                  // +0x50
    } m_atoms;
};

// hkpHingeConstraintData
class HingeData : public ConstraintDataBase {
public:
    HingeData();
    Type getType() const override { return Type::Hinge; }
    void setInWorldSpace(const Transform& bodyA, const Transform& bodyB, const Vector4& pivot,
                         const Vector4& axis);
    void setInBodySpace(const Vector4& pivotA, const Vector4& pivotB, const Vector4& axisA,
                        const Vector4& axisB);

    struct Atoms {
        SetLocalTransformsAtom transforms;          // +0x10
        SetupStabilizationAtom setupStabilization;  // +0xA0
        Ang2dAtom twoDofAngular;                    // +0xB0
        BallSocketAtom ballSocket;                  // +0xB4
    } m_atoms;
};

// hkpLimitedHingeConstraintData
class LimitedHingeData : public ConstraintDataBase {
public:
    LimitedHingeData();
    ~LimitedHingeData() override;   // releases the motors
    Type getType() const override { return Type::LimitedHinge; }
    // `axis` is the hinge axis; the zero angle of the limit is a perpendicular to it.
    void setInWorldSpace(const Transform& bodyA, const Transform& bodyB, const Vector4& pivot,
                         const Vector4& axis);
    void setInBodySpace(const Vector4& pivotA, const Vector4& pivotB, const Vector4& axisA,
                        const Vector4& axisB, const Vector4& perpA, const Vector4& perpB);

    struct Atoms {
        SetLocalTransformsAtom transforms;          // +0x10
        SetupStabilizationAtom setupStabilization;  // +0xA0
        AngMotorAtom angMotor;                      // +0xB0
        AngFrictionAtom angFriction;                // +0xC4
        AngLimitAtom angLimit;                      // +0xD0
        Ang2dAtom twoDofAngular;                    // +0xE0
        BallSocketAtom ballSocket;                  // +0xE4
    } m_atoms;
};

// hkpPointToPlaneConstraintData: the pivot of B stays on the plane through A's pivot
// whose normal is A's frame axis `planeNormalAxis`.
class PointToPlaneData : public ConstraintDataBase {
public:
    PointToPlaneData();
    Type getType() const override { return Type::PointToPlane; }

    struct Atoms {
        SetLocalTransformsAtom transforms; // +0x10
        LinAtom lin;                       // +0xA0
    } m_atoms;
};

// hkpPrismaticConstraintData
class PrismaticData : public ConstraintDataBase {
public:
    PrismaticData();
    ~PrismaticData() override;   // releases the motors
    Type getType() const override { return Type::Prismatic; }

    struct Atoms {
        SetLocalTransformsAtom transforms; // +0x10
        LinMotorAtom motor;                // +0xA0
        LinFrictionAtom friction;          // +0xB0
        AngAtom ang;                       // +0xB8
        LinAtom lin0;                      // +0xBC
        LinAtom lin1;                      // +0xC0
        LinLimitAtom linLimit;             // +0xC4
    } m_atoms;
};

// hkpRagdollConstraintData
class RagdollData : public ConstraintDataBase {
public:
    RagdollData();
    ~RagdollData() override;   // releases the motors
    Type getType() const override { return Type::Ragdoll; }

    struct Atoms {
        SetLocalTransformsAtom transforms;          // +0x10
        SetupStabilizationAtom setupStabilization;  // +0xA0
        RagdollMotorAtom ragdollMotors;             // +0xB0
        AngFrictionAtom angFriction;                // +0x100
        TwistLimitAtom twistLimit;                  // +0x10C
        ConeLimitAtom coneLimit;                    // +0x120
        ConeLimitAtom planesLimit;                  // +0x134
        BallSocketAtom ballSocket;                  // +0x148
    } m_atoms;
};

// hkpStiffSpringConstraintData
class StiffSpringData : public ConstraintDataBase {
public:
    StiffSpringData();
    Type getType() const override { return Type::StiffSpring; }

    struct Atoms {
        SetLocalTranslationsAtom pivots; // +0x10
        StiffSpringAtom spring;          // +0x40
    } m_atoms;
};

// hkpWheelConstraintData
class WheelData : public ConstraintDataBase {
public:
    WheelData();
    Type getType() const override { return Type::Wheel; }

    struct Atoms {
        SetLocalTransformsAtom suspensionBase;  // +0x10
        LinLimitAtom lin0Limit;                 // +0xA0: suspension travel
        LinSoftAtom lin0Soft;                   // +0xAC: suspension spring
        LinAtom lin1;                           // +0xB8
        LinAtom lin2;                           // +0xBC
        SetLocalRotationsAtom steeringBase;     // +0xC0
        Ang2dAtom twoDofAngular;                // +0x130
    } m_atoms;
};

// hkpPulleyConstraintData: a rope from A over two fixed world pivots to B.
struct PulleyAtom {
    std::uint16_t type = 20;            // hkpConstraintAtom::TYPE_PULLEY
    Vector4 fixedPivotAinWorld;         // +0x10 in the atom
    Vector4 fixedPivotBinWorld;         // +0x20
    float ropeLength = 0.0f;            // +0x30
    float leverageOnBodyB = 1.0f;       // +0x34
};
class PulleyData : public ConstraintDataBase {
public:
    PulleyData();
    Type getType() const override { return Type::Pulley; }

    struct Atoms {
        SetLocalTranslationsAtom translations; // +0x10
        PulleyAtom pulley;                     // +0x40
    } m_atoms;
};

// A rack (or nut) on B moved by a pinion (or screw) on A. Offsets are into the runtime, from the
// atom's own solver results.
struct RackAndPinionAtom {
    std::uint16_t type = 21;                      // hkpConstraintAtom::TYPE_RACK_AND_PINION
    float pinionRadiusOrScrewPitch = 0.0f;        // +0x04
    bool isScrew = false;                         // +0x08
    std::int8_t initialAngleOffset = 0;           // +0x09
    std::int8_t previousAngleOffset = 0;          // +0x0A
    std::int8_t revolutionCounterOffset = 0;      // +0x0B
};
// Two wheels that roll on each other. Each offset leads to a pair of values, A's and B's.
struct CogWheelAtom {
    std::uint16_t type = 22;                      // hkpConstraintAtom::TYPE_COG_WHEEL
    float cogWheelRadiusA = 0.0f;                 // +0x04
    float cogWheelRadiusB = 0.0f;                 // +0x08
    bool isScrew = false;                         // +0x0C NOTE: not read by the solver set-up
    std::int8_t initialAnglesOffset = 0;          // +0x0D
    std::int8_t previousAnglesOffset = 0;         // +0x0E
    std::int8_t revolutionCountersOffset = 0;     // +0x0F
};

// hkpRotationalConstraintData: the bodies keep their orientation to each other.
class RotationalData : public ConstraintDataBase {
public:
    RotationalData();
    Type getType() const override { return Type::Rotational; }

    struct Atoms {
        SetLocalRotationsAtom rotations; // +0x10
        AngAtom ang;                     // +0x80
    } m_atoms;
};

// hkpRackAndPinionConstraintData
class RackAndPinionData : public ConstraintDataBase {
public:
    RackAndPinionData();
    Type getType() const override { return Type::RackAndPinion; }

    struct Atoms {
        SetLocalTransformsAtom transforms; // +0x10
        RackAndPinionAtom rackAndPinion;   // +0xA0
    } m_atoms;
};

// hkpCogWheelConstraintData
class CogWheelData : public ConstraintDataBase {
public:
    CogWheelData();
    Type getType() const override { return Type::CogWheel; }

    struct Atoms {
        SetLocalTransformsAtom transforms; // +0x10
        CogWheelAtom cogWheels;            // +0xA0
    } m_atoms;
};

// hkpHingeLimitsData: only the angular part of a limited hinge.
class HingeLimitsData : public ConstraintDataBase {
public:
    HingeLimitsData();
    Type getType() const override { return Type::HingeLimits; }

    struct Atoms {
        SetLocalRotationsAtom rotations; // +0x10
        AngLimitAtom angLimit;           // +0x80
        Ang2dAtom twoDofAngular;         // +0x90
    } m_atoms;
};

// hkpRagdollLimitsData: only the angular limits of a ragdoll joint.
class RagdollLimitsData : public ConstraintDataBase {
public:
    RagdollLimitsData();
    Type getType() const override { return Type::RagdollLimits; }

    struct Atoms {
        SetLocalRotationsAtom rotations; // +0x10
        TwistLimitAtom twistLimit;       // +0x80
        ConeLimitAtom coneLimit;         // +0x94
        ConeLimitAtom planesLimit;       // +0xA8
    } m_atoms;
};

// hkpBridgeConstraintAtom: hands the solver set-up back to the constraint data object
// (for datas whose jacobians are not built from plain atoms).
struct BridgeAtom {
    using BuildJacobianFunc = void (*)(ConstraintDataBase* data, const void* params, void* out);
    std::uint16_t type = 1;
    BuildJacobianFunc buildJacobianFunc = nullptr;
    ConstraintDataBase* constraintData = nullptr;
    void init(ConstraintDataBase* data);
};

// The data's virtual buildJacobian as a plain function pointer.
void buildJacobianCallback(ConstraintDataBase* data, const void* params, void* out);

class ParametricCurve; // hkpParametricCurve (a ReferencedObject)

// hkpPointToPathConstraintData: A's pivot follows a curve fixed to B.
class PointToPathData : public ConstraintDataBase {
public:
    // How the path guides B's orientation: not at all, spinning about the tangent only, or
    // fixed to the path's own frame.
    enum class OrientationType : std::uint8_t { Invalid = 0, None = 1, AllowSpin = 2, ToPath = 3 };

    PointToPathData();
    ~PointToPathData() override;   // releases the path
    Type getType() const override { return Type::PointToPath; }
    // Holds a reference to `path`; both pivot frames are reset to identity rotation.
    void setInBodySpace(const Vector4& pivotA, const Vector4& pivotB, ReferencedObject* path);

    BridgeAtom m_atoms;                              // +0x0C
    ReferencedObject* m_path = nullptr;              // +0x18
    float m_maxFrictionForce = 0.0f;                 // +0x1C
    OrientationType m_angularConstrainedDOF = OrientationType::None; // +0x20
    Transform m_transformOSA;                        // +0x30: pivot frame in A
    Transform m_transformB;                          // +0x70: path space in B
};

// hkpBreakableConstraintData: wraps another constraint and breaks it when the solver
// impulse exceeds the threshold.
class BreakableData : public ConstraintDataBase {
public:
    explicit BreakableData(ConstraintDataBase* constraintData);
    ~BreakableData() override;   // releases the wrapped constraint data
    Type getType() const override { return Type::Breakable; }
    // Loaded from a packfile: only the bridge atom needs re-pointing.
    struct FinishLoading {};
    BreakableData(FinishLoading, bool finishing);
    // The wrapped constraint's schema needs, with this data's own bridge atom as atoms.
    void getConstraintInfo(atoms::ConstraintInfo& info) const override;

    BridgeAtom m_atoms;                              // +0x0C
    ConstraintDataBase* m_constraintData = nullptr;  // +0x18
    std::uint16_t m_childRuntimeSize = 0;            // +0x1C
    std::uint16_t m_childNumSolverResults = 0;       // +0x1E
    float m_solverResultLimit = 10.0f;               // +0x20
    bool m_removeWhenBroken = false;                 // +0x24
    bool m_revertBackVelocityOnBreak = false;        // +0x25
};

// hkpMalleableConstraintData: wraps another constraint and scales its strength.
class MalleableData : public ConstraintDataBase {
public:
    explicit MalleableData(ConstraintDataBase* constraintData);
    ~MalleableData() override;   // releases the wrapped constraint data
    Type getType() const override { return Type::Malleable; }

    void getConstraintInfo(atoms::ConstraintInfo& info) const override;
    // @func 0x009157D4 hkpMalleableConstraintData::getWrappedConstraintData
    ConstraintDataBase* getWrappedConstraintData() const { return m_constraintData; }

    ConstraintDataBase* m_constraintData = nullptr;  // +0x0C
    BridgeAtom m_atoms;                              // +0x10
    float m_strength = 0.01f;                        // +0x1C
};

} // namespace hk::constraint
namespace hk::solver {
// What the commands of a generic constraint work on, all in world space.
struct GenericConstraintWorkspace {
    Vector4 pivotA;
    Vector4 pivotB;
    Vector4 linearDofs[3];                   // +0x20 directions picked by index
    Matrix3 basisA;                          // +0x50
    Matrix3 basisB;                          // +0x80
    const Transform* transformA = nullptr;   // +0xB0
    const Transform* transformB = nullptr;   // +0xB4
    int numResults = 0;                      // +0xB8 solver results used so far
};
} // namespace hk::solver
namespace hk::constraint {

// hkpConstraintModifier: lets the owner of a generic constraint change the workspace in the
// middle of the commands. NOTE: the method's name is a guess.
class GenericConstraintModifier : public ReferencedObject {
public:
    virtual void modify(solver::GenericConstraintWorkspace& workspace, int parameter) = 0;
};

// hkpGenericConstraintDataScheme: the command stream a generic constraint was built from
// and the solver needs it adds up to.
struct GenericConstraintScheme {
    // Words after a command: the index of a linear direction or basis axis where it needs one
    // (two for the twist limit). NOTE: the names follow what the commands do.
    enum class Command : int {
        End = 0,
        SetPivotA, SetPivotB,
        SetLinearDofA, SetLinearDofB, SetLinearDofWorld,
        ConstrainLinearDof, ConstrainAllLinear,
        SetAngularBasisA, SetAngularBasisB, SetAngularBasisABodyFrame, SetAngularBasisBBodyFrame,
        ConstrainToAngularDof, ConstrainAllAngular,
        AngularMotor, LinearMotor,
        LinearLimit, AngularLimit, ConeLimit, TwistLimit,
        AngularFriction, LinearFriction,
        SetStrength, RestoreStrength,
        RunModifier,
    };
    atoms::ConstraintInfo info;          // +0x00 (first four fields)
    std::vector<Vector4> data;           // +0x10: vectors the commands refer to
    std::vector<int> commands;           // +0x1C: command words with inline operands
    std::vector<GenericConstraintModifier*> modifiers;   // +0x28
    std::vector<ReferencedObject*> motors; // +0x34 (each referenced)
    // Loaded from a packfile: recompute the solver needs from the commands.
    explicit GenericConstraintScheme(bool finishing);
    // Whether the commands come to an end and find every operand, vector and motor they ask for.
    bool isComplete() const;
    const ConstraintMotor* motor(int index) const { return static_cast<const ConstraintMotor*>(motors[index]); }
    // Adds the needs of every command up to the end marker.
    static void addCommandsInfo(const std::vector<int>& commands, atoms::ConstraintInfo& info);
};

// hkpGenericConstraintData
class GenericConstraintData : public ConstraintDataBase {
public:
    struct FinishLoading {};
    GenericConstraintData(FinishLoading, bool finishing);
    // Releases the motors the scheme references.
    ~GenericConstraintData() override;
    Type getType() const override { return Type::Generic; }

    BridgeAtom m_atoms;                  // +0x0C
    GenericConstraintScheme m_scheme;    // +0x18
};

// hkpPoweredChainData: per link a pivot pair, a target rotation and three motors.
class PoweredChainData : public ConstraintDataBase {
public:
    struct ConstraintInfo {
        Vector4 pivotInA;
        Vector4 pivotInB;
        Quaternion aTc;
        Quaternion bTc;
        ReferencedObject* motors[3] = {nullptr, nullptr, nullptr};   // +0x40 (referenced)
        bool switchBodies = false;
    };
    // Releases every link's motors.
    ~PoweredChainData() override;

    BridgeAtom m_atoms;                          // +0x0C
    std::vector<ConstraintInfo> m_infos;         // +0x18, 0x50 bytes each
};

// The hkFinishLoadedObjectFlag constructors of the datas whose only atom is a bridge
// atom: a loaded object gets its bridge re-pointed at itself.
void finishLoadedBridgeData(BridgeAtom& atom, ConstraintDataBase* self, bool finishing);

// hkpConstraintDataUtil::deepClone: a separate copy of the data with one reference. Motors
// (and a path) are shared with the original; wrapped constraints are cloned along. Null
// for the kinds that cannot be cloned (generic datas, chains, contacts).
ConstraintDataBase* deepClone(const ConstraintDataBase& data);
// hkpConstraintDataUtil::cloneIfHasMotors: limited hinge, prismatic and ragdoll datas are
// copied together with their motors, so the copy can be driven on its own; null for the
// other kinds, which have no motors and can be shared.
ConstraintDataBase* cloneIfHasMotors(const ConstraintDataBase& data);

} // namespace hk::constraint

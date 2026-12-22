// hkpJacobianSchema writers: the console's constraint setup turns every constraint atom
// into a stream of solver records ("schemas") that the SPU solver walks. This is a PC
// rewrite of the record builders as a stand-alone, typed stream.
//
// hkSolver.h reads the stream. The console stores each record's type in the low byte of its
// first float; here it is an explicit header.
#pragma once
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <vector>

#include "middleware/havok/hkMath.h"

namespace hk {
class ConstraintMotor;
struct SimpleContactConstraintDataInfo;
}

namespace hk::solver {

// The part of an hkpMotion the jacobian builders read.
struct SchemaMotion {
    Vector4 linearVelocity;      // +0x10
    Vector4 angularVelocity;     // +0x20 in the body's own inertia frame
    Vector4 invInertiaAndMass;   // +0x30 xyz: local inverse inertia, w: inverse mass
    Matrix3 rotation;            // +0x40 columns: world directions to the inertia frame
    Vector4 centerOfMass;        // +0x70 world space
};

// hkpConstraintQueryIn: the step values and the two bodies' motions.
struct SchemaBuildInfo {
    float subStepDeltaTime = 0.0f;   // +0x00
    float deltaTime = 0.0f;          // +0x10 length of one solver iteration (micro step)
    float errorFactor = 0.0f;        // +0x20 the inverse of deltaTime: position error -> velocity
    float frameDeltaTime = 0.0f;     // +0x30 the whole step
    float frameInvDeltaTime = 0.0f;  // +0x40
    float rhsFactor = 0.0f;          // +0x80 tau / dt: position error -> velocity
    float maxFrictionFactor = 0.0f;  // +0x60 contact impulse and friction -> friction impulse limit
    float virtMassFactor = 1.0f;     // +0x90 softening of the effective mass
    float frictionRhsFactor = 0.0f;  // +0xA0 the same for contact friction
    const SchemaMotion* bodyA = nullptr;   // +0xB0
    const SchemaMotion* bodyB = nullptr;   // +0xC0
    const Transform* transformA = nullptr; // +0xD0 body to world
    const Transform* transformB = nullptr; // +0xE0
    float tau = 0.0f;                // +0xF0 the solver's own stiffness ...
    float damping = 0.0f;            // +0x100 ... and damping
    // Ball sockets torn further apart than this (squared) are put on the list, when there is one.
    float maxConstraintErrorSquared = 0.0f;            // +0x110
    std::vector<const void*>* violatedConstraints = nullptr;   // +0x130
    static constexpr std::size_t kMaxViolatedConstraints = 128;
    const void* constraintInstance = nullptr;   // +0x120
    std::uint16_t bodyAOffset = 0;        // +0x140 the bodies' slots in the solver's body array
    std::uint16_t bodyBOffset = 0;        // +0x150
};

enum class SchemaType : std::uint8_t {
    Header = 1,             // starts each constraint's records, 0x10
    Skip = 3,               // nothing to solve; steps over the results of a switched-off atom, 0x10
    LinearLimited1D = 6,    // linear row with a max impulse in place of its diagonal, 0x30
    Pulley = 11,            // one row over a rope between the bodies, 0x40
    StabilizedBallSocket = 16,   // a ball socket whose rows the solver builds itself, 0x40
    // Contacts. The odd one of each pair of types ends a group of eight points.
    Contact = 0x12,                  // 0x30
    ContactEndOfGroup = 0x13,
    ContactMaxImpulse = 0x14,        // max impulse in place of the diagonal, 0x30
    ContactMaxImpulseEndOfGroup = 0x15,
    ContactPair = 0x16,              // two points solved together, 0x70
    ContactPairEndOfGroup = 0x17,
    Friction2D = 0x18,               // both friction directions at the contact centre, 0x70
    Friction3D = 0x19,               // ... and turning about the normal, 0x90
    RollingFriction2D = 0x1A,        // 0x50
    Linear1D = 5,           // one linear row (hkp1Lin2AngJacobian), 0x30
    LinearLimit1D = 8,      // linear row with a min/max position limit, 0x40
    LinearFriction1D = 9,   // linear row with a target speed and a max impulse, 0x40
    Angular1D = 12,         // one angular row (hkp2AngJacobian), 0x20
    LinearSoft1D = 7,       // linear row with its own tau and damping, 0x40
    LinearMotor1D = 10,     // linear row driven by a motor, 0x50
    AngularLimit1D = 13,    // angular row with a min/max angle limit, 0x30
    AngularFriction1D = 14, // angular row with a max impulse and the row's index, 0x30
    AngularMotor1D = 15,    // angular row driven by a motor, 0x40
    VectorPair = 0x1B,      // the bodies' inverse inertia and mass from here on, 0x20
    VectorAndIndex = 0x1C,  // a velocity added to one of the bodies, 0x20
    StiffSpringChain = 0x1F,
    BallSocketChain = 0x20,
    PoweredChain = 0x21,
    MatrixPair = 0x1D,      // per body: angular velocity to a change of linear velocity, 0x60
};

// hkp1Lin2AngJacobian: direction (rhs in w), body A's angular part (inverse effective
// mass scaled by the virtual mass factor in w), body B's angular part (diagonal in w).
struct LinearJacobian {
    Vector4 linear;
    Vector4 angularA;
    Vector4 angularB;
    float rhs() const { return linear.w; }
    float invJacDiag() const { return angularA.w; }
    float jacDiag() const { return angularB.w; }
};

// hkp2AngJacobian: body A's angular part (inverse effective mass in w) and body B's
// (rhs in w).
struct AngularJacobian {
    Vector4 angularA;
    Vector4 angularB;
};

struct LinearLimitRecord {
    LinearJacobian jacobian;
    float minRhs = 0.0f;
    float maxRhs = 0.0f;
};

struct LinearFrictionRecord {
    LinearJacobian jacobian;
    float maxImpulse = 0.0f;
};

// Two contact points that are solved together.
struct ContactPairRecord {
    LinearJacobian first;
    LinearJacobian second;    // the diagonals of both hold the inverted 2x2 effective mass
    float offDiagonal = 0.0f;
};

struct SkipRecord {
    std::uint8_t numResults = 1;
};
struct PulleyRecord {
    Vector4 linearA;    // w: rhs
    Vector4 linearB;    // scaled by the leverage
    Vector4 angularA;   // w: inverse effective mass
    Vector4 angularB;
};
struct StabilizedBallSocketRecord {
    Vector4 maxImpulseSquared;   // in every lane
    Vector4 armA;                // unit lever arm in A's inertia frame, w: its length
    Vector4 armB;
    float rhsFactor = 0.0f;
    float stabilizationLimit = 0.0f;
    float weightedArmA = 0.0f;   // the lengths, shortened for bodies that would spin too easily
    float weightedArmB = 0.0f;
};
struct Friction2DRecord {
    LinearJacobian first;
    LinearJacobian second;
    float offDiagonal = 0.0f;
    float maxImpulse = 0.0f;
    SimpleContactConstraintDataInfo* info = nullptr;
};
struct Friction3DRecord {
    LinearJacobian first;
    LinearJacobian second;
    AngularJacobian aboutNormal;   // angularB.w: rhs
    float offDiagonal = 0.0f;
    float maxImpulse = 0.0f;
    float contactRadius = 0.0f;
    SimpleContactConstraintDataInfo* info = nullptr;
};
struct RollingFrictionRecord {
    AngularJacobian first;
    AngularJacobian second;
    float maxImpulse = 0.0f;
    SimpleContactConstraintDataInfo* info = nullptr;
    std::uint16_t rollingFrictionMultiplier = 0;   // hkHalf
};
struct VectorPairRecord {
    Vector4 a, b;
};
struct VectorAndIndexRecord {
    Vector4 v;
    std::int32_t index = 0;   // 0: the first body, 1: the second
};
struct MatrixPairRecord {
    Matrix3 a, b;
};
// A chain's links are solved together; its matrices live outside the stream (hkConstraintChains.h).
template <class Chain>
struct ChainRecord {
    Chain* chain = nullptr;
};

class SchemaStream {
public:
    // The records written so far, each a SchemaType byte padded to 16 bytes and the
    // record body.
    const std::vector<std::uint8_t>& bytes() const { return m_bytes; }
    std::size_t numRecords() const { return m_numRecords; }
    void clear()
    {
        m_bytes.clear();
        m_numRecords = 0;
    }

    // Walks the records: type() of the current one, then take() its body.
    class Reader {
    public:
        explicit Reader(const SchemaStream& stream) : m_bytes(stream.m_bytes) {}
        bool atEnd() const { return m_at >= m_bytes.size(); }
        SchemaType type() const { return SchemaType(m_bytes[m_at]); }
        // The body of the current record; moves on to the next one.
        template <class Record>
        Record take()
        {
            Record record;
            std::memcpy(&record, m_bytes.data() + m_at + kHeaderSize, sizeof(Record));
            m_at += kHeaderSize + sizeof(Record);
            return record;
        }

    private:
        const std::vector<std::uint8_t>& m_bytes;
        std::size_t m_at = 0;
    };

    template <class Record>
    void append(SchemaType type, const Record& record)
    {
        const std::size_t at = m_bytes.size();
        m_bytes.resize(at + kHeaderSize + sizeof(Record));
        m_bytes[at] = static_cast<std::uint8_t>(type);
        std::memcpy(m_bytes.data() + at + kHeaderSize, &record, sizeof(Record));
        ++m_numRecords;
    }

private:
    static constexpr std::size_t kHeaderSize = 16;
    std::vector<std::uint8_t> m_bytes;
    std::size_t m_numRecords = 0;
};

// The row for a velocity along `direction` between a point of A at `pivotA` and one of B at
// `pivotB`; the rhs is left zero. Returns the inverse of the effective mass.
float buildLinearJacobianAtPivots(const Vector4& pivotA, const Vector4& pivotB, const Vector4& direction,
                                  const SchemaBuildInfo& info, float virtMassFactor, LinearJacobian& jacobian);

// Fills `jacobian` for a linear row along `direction` acting at `pivot` (both bodies'
// lever arms taken from it), with `rhs` as the velocity target.
void buildLinearJacobian(const Vector4& pivot, const Vector4& direction, float rhs, const SchemaBuildInfo& info,
                         LinearJacobian& jacobian);

// The same without softening (the inverse of the true effective mass goes to angularA.w and
// is returned); the rhs is left for the caller.
float buildLinearJacobianWithEffectiveMass(const Vector4& direction, const Vector4& pivot, const SchemaBuildInfo& info,
                                           LinearJacobian& jacobian);

// The three rows of a ball socket, along the world axes: they pull `pivotB` (on body B) onto
// `pivotA` (on body A).
void buildBallSocketJacobian(const Vector4& pivotA, const Vector4& pivotB, const SchemaBuildInfo& info,
                             LinearJacobian (&jacobians)[3]);
// The same for chains, which must not be torn at by a big error: once the pivots are further
// apart than `maxErrorDistance`, both are moved towards their bodies' centres of mass (the
// lever arms shrink) and the velocity targets are reduced, by the fourth root of the excess.
void buildLimitedBallSocketJacobian(const Vector4& pivotA, const Vector4& pivotB, float maxErrorDistance,
                                    const SchemaBuildInfo& info, LinearJacobian (&jacobians)[3]);

// hkpLinSoftConstraintAtom: one linear row (separation of pivotB from pivotA along the
// direction) with its own tau and damping.
struct LinearSoftParams {
    Vector4 pivotA;
    Vector4 pivotB;
    Vector4 direction;
    float tau = 0.0f;       // +0x30
    float damping = 0.0f;   // +0x40
};
struct LinearSoftRecord {
    LinearJacobian jacobian;
    float tau = 0.0f;
    float damping = 0.0f;
};
void writeLinearSoftSchema(const LinearSoftParams& params, const SchemaBuildInfo& info, SchemaStream& stream);

// The angle by which A's plane axis is turned about the common twist axis against B's, for a
// joint whose twist axes nearly line up. The twist axis used (the mean of the two, or B's when
// they point against each other) goes to `axisOut`.
float calcRelativeAngle(const Vector4& twistAxisA, const Vector4& twistAxisB, const Vector4& planeAxisA,
                        const Vector4& planeAxisB, Vector4& axisOut);

// One linear row whose rhs is the separation of `pivotB` from `pivotA` along the
// direction, times the info's rhs factor.
void writeLinearSchema(const Vector4& pivotA, const Vector4& pivotB, const Vector4& direction,
                       const SchemaBuildInfo& info, SchemaStream& stream);
// One linear row with an explicit `rhs` (scaled by the rhs factor).
void writeLinearSchemaWithRhs(const Vector4& pivot, const Vector4& direction, float rhs,
                              const SchemaBuildInfo& info, SchemaStream& stream);
// A linear limit row: the separation along the direction kept within [minLimit, maxLimit].
void writeLinearLimitSchema(const Vector4& pivotA, const Vector4& pivotB, const Vector4& direction, float minLimit,
                            float maxLimit, const SchemaBuildInfo& info, SchemaStream& stream);
// A linear friction / motor row: `targetVelocity` along the direction with an impulse
// cap of `maxForce` over the step.
void writeLinearFrictionSchema(const Vector4& pivot, const Vector4& direction, float targetVelocity, float maxForce,
                               const SchemaBuildInfo& info, SchemaStream& stream);
// One angular row about `axis`; rhs is minus the dot of the two error vectors times the
// rhs factor (zero when they are perpendicular).
void writeAngularSchema(const Vector4& errorA, const Vector4& axis, const Vector4& errorB,
                        const SchemaBuildInfo& info, SchemaStream& stream);

// hkp2AngJacobian for a row about `axis` (world space): body A turns about the axis,
// body B about its negation. The inverse effective mass goes to angularA.w and is
// returned; angularB.w (the rhs) is left zero.
// (0x00A88DB8)
float buildAngularJacobian(const Vector4& axis, const SchemaBuildInfo& info, AngularJacobian& jacobian);

// hkpMotorSolverParams: what a motor asks of its row (convertMotorToSolverParams).
struct MotorSolverParams {
    float error = 0.0f;           // +0x00 position error, scaled by errorFactor into the rhs
    float targetVelocity = 0.0f;  // +0x10
    float maxForce = 0.0f;        // +0x20
    float minForce = 0.0f;        // +0x30
    float tau = 0.0f;             // +0x40
    float damping = 0.0f;         // +0x50
};
struct AngularMotorRecord {
    AngularJacobian jacobian;
    float maxImpulse = 0.0f;
    float minImpulse = 0.0f;
    float targetVelocity = 0.0f;
    float tau = 0.0f;
    float damping = 0.0f;
};
// Completes `jacobian` (already built for the motor's axis) into an angular motor record.
void writeAngularMotorSchema(const MotorSolverParams& params, const SchemaBuildInfo& info,
                             const AngularJacobian& jacobian, SchemaStream& stream);

// The linear counterpart of the angular motor record.
struct LinearMotorRecord {
    LinearJacobian jacobian;
    float maxImpulse = 0.0f;
    float minImpulse = 0.0f;
    float targetVelocity = 0.0f;
    float tau = 0.0f;
    float damping = 0.0f;
};
void writeLinearMotorSchema(const MotorSolverParams& params, const SchemaBuildInfo& info,
                            const LinearJacobian& jacobian, SchemaStream& stream);

// What a motor is converted from.
struct MotorSolverInput {
    float effectiveMass = 1.0f;       // +0x00 of the row, without softening
    // From the step info:
    float subStepDeltaTime = 0.0f;    // spring constants act over it
    float frameDeltaTime = 0.0f;      // the target may be approached by a frame's recovery
    float frameInvDeltaTime = 0.0f;
    float previousError = 0.0f;       // +0x24 what the last step left to recover
    float deltaTarget = 0.0f;         // +0x30 how far the target moved since the last step
    float positionError = 0.0f;       // +0x40 how far the row is from its target
};
// hkpConstraintMotor to solver terms, by the kind of motor (position, velocity,
// spring-damper). Callback motors fill the terms in themselves; other kinds leave `out` alone.
void convertMotorToSolverParams(const ConstraintMotor& motor, const MotorSolverInput& input, MotorSolverParams& out);

// Angular friction about each of `numAxes` axes: per axis the jacobian, rhs from that
// axis' target (scaled by the rhs factor), the shared max impulse (max torque over the
// step) and the axis' index.
struct AngularFrictionRecord {
    AngularJacobian jacobian;
    float maxImpulse = 0.0f;
    std::int32_t axisIndex = 0;
};
void writeAngularFrictionSchemas(const Vector4* axes, const float* targetVelocities, int numAxes,
                                 float maxFrictionTorque, const SchemaBuildInfo& info, SchemaStream& stream);

// An angular row that keeps the angle between two limits: `tauFactor` replaces the virtual
// mass factor and scales the limits' velocity targets.
struct AngularLimitRecord {
    AngularJacobian jacobian;
    float minimum = 0.0f;
    float maximum = 0.0f;
    float tauFactor = 0.0f;
};
void writeAngularLimitSchema(const Vector4& axis, float minAngle, float maxAngle, float currentAngle, float tauFactor,
                             const SchemaBuildInfo& info, SchemaStream& stream);

// The record that opens a constraint's schemas: which bodies it joins, where its solver
// results go and how far apart they are.
struct HeaderRecord {
    std::uint8_t solverResultStride = 0;
    std::uint16_t bodyAOffset = 0;
    std::uint16_t bodyBOffset = 0;
    void* solverResults = nullptr;
    const void* constraintInstance = nullptr;
};
void writeHeaderSchema(const SchemaBuildInfo& info, void* solverResults, std::uint8_t solverResultStride,
                       SchemaStream& stream);

void writeVectorPairSchema(const Vector4& a, const Vector4& b, SchemaStream& stream);
void writeVectorAndIndexSchema(const Vector4& v, std::int32_t index, SchemaStream& stream);
void writeMatrixPairSchema(const Matrix3& a, const Matrix3& b, SchemaStream& stream);

} // namespace hk::solver

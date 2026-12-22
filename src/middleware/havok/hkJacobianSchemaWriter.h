// hkpJacobianSchema writers: the console's constraint setup turns every constraint atom
// into a stream of solver records ("schemas") that the SPU solver walks. This is a PC
// rewrite of the record builders as a stand-alone, typed stream.
//
// NOTE: nothing in the port consumes the stream yet. The PC solver
// (sly/physics/PhysicsConstraints) is a direct sequential-impulse solver that builds its
// own per-constraint rows; this builder exists so constraint setup code ported from the
// console has its counterpart and can be switched over later. The console stores each
// record's type in the low byte of its first float; here it is an explicit header.
#pragma once
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <vector>

#include "middleware/havok/hkMath.h"

namespace hk::solver {

// The part of an hkpMotion the jacobian builders read.
struct SchemaMotion {
    Vector4 invInertiaAndMass;   // +0x30 xyz: local inverse inertia, w: inverse mass
    Matrix3 rotation;            // +0x40 columns
    Vector4 centerOfMass;        // +0x70 world space
};

// hkpConstraintQueryIn: the step values and the two bodies' motions.
struct SchemaBuildInfo {
    float deltaTime = 0.0f;          // +0x10 sub-step length
    // NOTE: role inferred from use: scales position errors of the angular limit and
    // spring rows into velocities (an inverse step length).
    float errorFactor = 0.0f;        // +0x20
    float rhsFactor = 0.0f;          // +0x80 tau / dt: position error -> velocity
    float virtMassFactor = 1.0f;     // +0x90 softening of the effective mass
    const SchemaMotion* bodyA = nullptr;   // +0xB0
    const SchemaMotion* bodyB = nullptr;   // +0xC0
    const void* constraintInstance = nullptr;   // +0x120
    std::uint16_t bodyAOffset = 0;        // +0x140 the bodies' slots in the solver's body array
    std::uint16_t bodyBOffset = 0;        // +0x150
};

enum class SchemaType : std::uint8_t {
    Header = 1,             // starts each constraint's records, 0x10
    Linear1D = 5,           // one linear row (hkp1Lin2AngJacobian), 0x30
    LinearLimit1D = 8,      // linear row with a min/max position limit, 0x40
    LinearFriction1D = 9,   // linear row with a target speed and a max impulse, 0x40
    Angular1D = 12,         // one angular row (hkp2AngJacobian), 0x20
    LinearBounded1D = 10,   // NOTE: name inferred: linear row with min/max terms, 0x50
    AngularSpring1D = 13,   // NOTE: name inferred: angular row with soft (spring) terms, 0x30
    AngularFriction1D = 14, // angular row with a max impulse and the row's index, 0x30
    AngularLimit1D = 15,    // angular row with min/max terms, 0x40
    VectorPair = 0x1B,      // NOTE: role inferred: two vectors handed to the solver, 0x20
    VectorAndIndex = 0x1C,  // NOTE: role inferred: a vector and an index, 0x20
    MatrixPair = 0x1D,      // NOTE: role inferred: two 3x3 frames (one per body), 0x60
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

// Fills `jacobian` for a linear row along `direction` acting at `pivot` (both bodies'
// lever arms taken from it), with `rhs` as the velocity target.
void buildLinearJacobian(const Vector4& pivot, const Vector4& direction, float rhs, const SchemaBuildInfo& info,
                         LinearJacobian& jacobian);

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

// hkpAngLimitSchema-style record: the jacobian, then the min and max terms scaled by
// the step length and three solver values carried over as they are.
// NOTE: field roles past min/max are not identified.
struct AngularLimitParams {
    float error = 0.0f;      // +0x00 scaled by errorFactor into the rhs
    float value10 = 0.0f;    // +0x10
    float minimum = 0.0f;    // +0x20
    float maximum = 0.0f;    // +0x30
    float value40 = 0.0f;    // +0x40
    float value50 = 0.0f;    // +0x50
};
struct AngularLimitRecord {
    AngularJacobian jacobian;
    float minimum = 0.0f;
    float maximum = 0.0f;
    float value10 = 0.0f;
    float value40 = 0.0f;
    float value50 = 0.0f;
};
// Completes `jacobian` (already built for the limit axis) into an angular limit record.
void writeAngularLimitSchema(const AngularLimitParams& params, const SchemaBuildInfo& info,
                             const AngularJacobian& jacobian, SchemaStream& stream);

// The linear counterpart of the angular limit record (same parameter block).
struct LinearBoundedRecord {
    LinearJacobian jacobian;
    float minimum = 0.0f;
    float maximum = 0.0f;
    float value10 = 0.0f;
    float value40 = 0.0f;
    float value50 = 0.0f;
};
void writeLinearBoundedSchema(const AngularLimitParams& params, const SchemaBuildInfo& info,
                              const LinearJacobian& jacobian, SchemaStream& stream);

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

// An angular row with spring terms: `softness` replaces the virtual mass factor and the
// three error terms are turned into velocities by -errorFactor (the first two also
// scaled by the softness).
struct AngularSpringRecord {
    AngularJacobian jacobian;
    float term0 = 0.0f;
    float term1 = 0.0f;
    float softness = 0.0f;
};
void writeAngularSpringSchema(const Vector4& axis, float error0, float error1, float error2, float softness,
                              const SchemaBuildInfo& info, SchemaStream& stream);

// The record that opens a constraint's schemas: which bodies it joins, how many solver
// results it writes and where they go.
struct HeaderRecord {
    std::uint8_t numSolverResults = 0;
    std::uint16_t bodyAOffset = 0;
    std::uint16_t bodyBOffset = 0;
    void* solverResults = nullptr;
    const void* constraintInstance = nullptr;
};
void writeHeaderSchema(const SchemaBuildInfo& info, void* solverResults, std::uint8_t numSolverResults,
                       SchemaStream& stream);

void writeVectorPairSchema(const Vector4& a, const Vector4& b, SchemaStream& stream);
void writeVectorAndIndexSchema(const Vector4& v, std::int32_t index, SchemaStream& stream);
void writeMatrixPairSchema(const Matrix3& a, const Matrix3& b, SchemaStream& stream);

} // namespace hk::solver

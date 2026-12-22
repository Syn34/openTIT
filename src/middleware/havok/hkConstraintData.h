// hkpConstraintData family: the small per-constraint virtuals (impulse limits, body
// notification, inertia stabilisation, runtime size queries). Reimplemented with named
// members; the original PS3 offsets are given in comments only.
#pragma once
#include <cstdint>

#include "middleware/havok/hkMath.h"

namespace hk {

enum class ConstraintDataResult : int { Success = 0, Failure = 1 };

// What the solver needs to allocate for a constraint instance.
struct ConstraintRuntimeInfo {
    int sizeOfExternalRuntime = 0; // bytes of per-instance runtime data
    int numSolverResults = 0;      // hkpSolverResults entries (8 bytes each)
};

constexpr int kSolverResultsSize = 8;

// hkpConstraintInfo: schema sizes and the atom block the solver set-up walks.
struct ConstraintInfo {
    int maxSizeOfSchema = 0;
    int sizeOfSchemas = 0;
    int numSolverResults = 0;
    int numSolverElemTemps = 0;
    const void* atoms = nullptr;
    int sizeOfAllAtoms = 0;
};

// The atom block every constraint data object starts with (a bridge atom; 12 bytes
// on the PS3) that getConstraintInfo hands to the solver.
struct BridgeAtomsBlock {
    std::uint8_t bytes[0xC];
};

// getConstraintInfo of constraint datas whose schema needs are fixed or per link.
struct PointToPathConstraintAtoms {
    BridgeAtomsBlock atoms;
    void getConstraintInfo(ConstraintInfo& info) const;
};
struct StiffSpringChainAtoms {
    BridgeAtomsBlock atoms;
    int numConstraintInfos = 0;   // links
    void getConstraintInfo(ConstraintInfo& info) const;
};
// Ball-socket chain: per link a 3-row ball socket plus the chain's matrix block.
struct BallSocketChainAtoms {
    BridgeAtomsBlock atoms;
    int numConstraintInfos = 0;   // links
    void getConstraintInfo(ConstraintInfo& info) const;
};
// Powered chain: per link a ball socket and three motored angular rows.
struct PoweredChainAtoms {
    BridgeAtomsBlock atoms;
    int numConstraintInfos = 0;   // links
    void getConstraintInfo(ConstraintInfo& info) const;
};
// hkpGenericConstraintData copies the info its compiled scheme recorded.
struct GenericConstraintAtoms {
    BridgeAtomsBlock atoms;
    ConstraintInfo schemeInfo;    // first four fields used (sizes and counts)
    void getConstraintInfo(ConstraintInfo& info) const;
};

// Settings shared by the ball-socket style atoms (hkpBallSocketConstraintAtom).
struct BallSocketSettings {
    std::uint8_t bodiesToNotify = 0;          // bit per body that gets breach callbacks
    float maxImpulse = 3.40282e38f;           // linear impulse limit
    float inertiaStabilizationFactor = 0.0f;
    std::uint8_t solvingMethod = 0;           // hkpConstraintAtom::SolvingMethod
    std::int8_t stabilizationEnabled = 0;     // setup-stabilisation atom switch
};

// hkpConstraintAtom::SolvingMethod.
enum class SolvingMethod : int { Stabilized = 0, Old = 1 };

// Common interface of the constraint datas that own a ball-socket atom.
class BallSocketConstraintBase {
public:
    void setMaximumLinearImpulse(float maxImpulse);
    float getMaximumLinearImpulse() const;
    ConstraintDataResult getInertiaStabilizationFactor(float& factorOut) const;
    // Clamps the factor to [0, 1].
    ConstraintDataResult setInertiaStabilizationFactor(float factor);
    // The stabilised method also switches the setup-stabilisation atom on.
    void setSolvingMethod(SolvingMethod method);
    void setBodyToNotify(int bodyIndex);
    std::uint8_t getNotifiedBodyIndex() const;

protected:
    BallSocketSettings m_settings;
};

// hkpConstraintData::isValid for the constraint kinds that check their set-up.
class ConstraintDataValidity {
public:
    using RuntimeInfo = ConstraintRuntimeInfo;

    virtual ~ConstraintDataValidity() = default;
    virtual bool isValid() const = 0;
    virtual void getRuntimeInfo(bool wantRuntime, RuntimeInfo& infoOut) const
    {
        (void)wantRuntime;
        infoOut = RuntimeInfo{};
    }
};

class PulleyConstraintData : public ConstraintDataValidity {
public:
    bool isValid() const override;
    // hkpConstraintData::getRuntimeInfo: solver results only when asked for.
    void getRuntimeInfo(bool wantRuntime, RuntimeInfo& infoOut) const override;
    float m_ropeLength = 0.0f;        // +0x70
    float m_leverageOnBodyB = 0.0f;   // +0x74
};

class PointToPathConstraintData : public ConstraintDataValidity {
public:
    bool isValid() const override;
    // hkpConstraintData::getRuntimeInfo: always the same number of solver results.
    void getRuntimeInfo(bool wantRuntime, RuntimeInfo& infoOut) const override;
    const void* m_path = nullptr;                  // +0x18
    std::int8_t m_angularConstrainedDOF = 0;       // +0x20 (non-zero once set up)
};

// Constraints whose set-up is two constraint-space bases (one per body); they are
// valid when both bases are orthonormal (hkpPointToPlaneConstraintData,
// hkpRotationalConstraintData, hkpHingeLimitsData).
class TwoBasisConstraintData : public ConstraintDataValidity {
public:
    bool isValid() const override;
    Rotation m_basisA;   // +0x20
    Rotation m_basisB;   // +0x50 (+0x60 when the bases carry a pivot)
};

// The two-basis constraints that also check their limits or gear set-up. Each is
// valid when both constraint-space bases are orthonormal and its own parameters are
// consistent (see the isValid bodies). Members are listed at their console offsets.
class BallAndSocketConstraintData : public ConstraintDataValidity, public BallSocketConstraintBase {
public:
    bool isValid() const override;
    // hkpConstraintData::getRuntimeInfo: solver results only when asked for (or needed by an impulse limit).
    void getRuntimeInfo(bool wantRuntime, RuntimeInfo& infoOut) const override;
    // NOTE: two set-up flags of the atoms; either one marks the pivots as set.
    std::int8_t m_pivotsSet = 0;            // +0x42
    std::uint8_t m_stabilizationSet = 0;    // +0x52
};

class HingeConstraintData : public TwoBasisConstraintData, public BallSocketConstraintBase {
public:
    bool isValid() const override;
    // hkpConstraintData::getRuntimeInfo: solver results only when asked for (or needed by an impulse limit).
    void getRuntimeInfo(bool wantRuntime, RuntimeInfo& infoOut) const override;
    std::int8_t m_transformsSet = 0;        // +0xA2
    std::uint8_t m_stabilizationSet = 0;    // +0xB6
};

class LimitedHingeConstraintData : public TwoBasisConstraintData, public BallSocketConstraintBase {
public:
    bool isValid() const override;
    // hkpConstraintData::getRuntimeInfo: solver results only when asked for (or needed by an impulse limit).
    void getRuntimeInfo(bool wantRuntime, RuntimeInfo& infoOut) const override;
    std::int8_t m_transformsSet = 0;        // +0xA2
    std::uint8_t m_angularLimitsEnabled = 0;// +0xB2 (NOTE: role inferred)
    std::uint8_t m_frictionEnabled = 0;     // +0xD2 (NOTE: role inferred)
    std::uint8_t m_stabilizationSet = 0;    // +0xE6
};

class CogWheelConstraintData : public TwoBasisConstraintData {
public:
    bool isValid() const override;
    // hkpConstraintData::getRuntimeInfo: always the same number of solver results.
    void getRuntimeInfo(bool wantRuntime, RuntimeInfo& infoOut) const override;
    float m_cogWheelRadiusA = 0.0f;         // +0xA4
    float m_cogWheelRadiusB = 0.0f;         // +0xA8
};

class RackAndPinionConstraintData : public TwoBasisConstraintData {
public:
    bool isValid() const override;
    // hkpConstraintData::getRuntimeInfo: always the same number of solver results.
    void getRuntimeInfo(bool wantRuntime, RuntimeInfo& infoOut) const override;
    float m_pinionRadiusOrScrewPitch = 0.0f;   // +0xA4
};

class PrismaticConstraintData : public TwoBasisConstraintData {
public:
    bool isValid() const override;
    // hkpConstraintData::getRuntimeInfo: always the same number of solver results.
    void getRuntimeInfo(bool wantRuntime, RuntimeInfo& infoOut) const override;
    float m_minLinearLimit = 0.0f;          // +0xC8
    float m_maxLinearLimit = 0.0f;          // +0xCC
};

// Cone/twist/plane limits shared by hkpRagdollConstraintData and hkpRagdollLimitsData.
struct RagdollLimits {
    float m_planesMinAngle = 0.0f;
    float m_planesMaxAngle = 0.0f;
    float m_coneMinAngle = 0.0f;   // must be the "unused" marker -100
    float m_coneMaxAngle = 0.0f;
    float m_twistMinAngle = 0.0f;
    float m_twistMaxAngle = 0.0f;
};

class RagdollConstraintData : public TwoBasisConstraintData, public BallSocketConstraintBase {
public:
    bool isValid() const override;
    // hkpConstraintData::getRuntimeInfo: solver results only when asked for (or needed by an impulse limit).
    void getRuntimeInfo(bool wantRuntime, RuntimeInfo& infoOut) const override;
    std::int8_t m_transformsSet = 0;        // +0xA2
    std::uint8_t m_stabilizationSet = 0;    // +0x14A
    RagdollLimits m_limits;
};

class RagdollLimitsData : public TwoBasisConstraintData {
public:
    bool isValid() const override;
    // hkpConstraintData::getRuntimeInfo: always the same number of solver results.
    void getRuntimeInfo(bool wantRuntime, RuntimeInfo& infoOut) const override;
    RagdollLimits m_limits;
};

class WheelConstraintData : public TwoBasisConstraintData {
public:
    bool isValid() const override;
    // hkpConstraintData::getRuntimeInfo: solver results only when asked for.
    void getRuntimeInfo(bool wantRuntime, RuntimeInfo& infoOut) const override;
    float m_suspensionMin = 0.0f;           // +0xA4
    float m_suspensionMax = 0.0f;           // +0xA8
    Rotation m_steeringBasis;               // +0xD0 (axle / steering axes)
    Rotation m_suspensionBasis;             // +0x100
};

// hkpBreakableConstraintData / hkpMalleableConstraintData wrap another constraint.
class WrappingConstraintData : public ConstraintDataValidity {
public:
    bool isValid() const override;
    // The wrapped constraint decides what runtime data is needed.
    void getRuntimeInfo(bool wantRuntime, RuntimeInfo& infoOut) const override;
    const ConstraintDataValidity* m_constraintData = nullptr;
};

// Constraint datas that are only asked about their runtime here.
struct HingeLimitsData { void getRuntimeInfo(bool, ConstraintRuntimeInfo& out) const; };
struct PointToPlaneConstraintData { void getRuntimeInfo(bool wantRuntime, ConstraintRuntimeInfo& out) const; };
struct StiffSpringConstraintData { void getRuntimeInfo(bool wantRuntime, ConstraintRuntimeInfo& out) const; };
struct RotationalConstraintData { void getRuntimeInfo(bool wantRuntime, ConstraintRuntimeInfo& out) const; };

// Constraint chains: per-link solver results.
struct BallSocketChainData {
    int numConstraintInfos = 0; // +0x1C: links
    void getRuntimeInfo(bool wantRuntime, ConstraintRuntimeInfo& out) const;
};
struct StiffSpringChainData {
    int numConstraintInfos = 0; // +0x1C
    void getRuntimeInfo(bool wantRuntime, ConstraintRuntimeInfo& out) const;
};
// Powered chains always keep their runtime: 6 results per link, 2 more 8-byte motor
// states per link, and one (4-aligned) byte flag per link.
struct PoweredChainData {
    int numConstraintInfos = 0; // +0x1C
    void getRuntimeInfo(bool wantRuntime, ConstraintRuntimeInfo& out) const;
};

// hkpConstraintData::addInstance: a new instance starts with zeroed runtime data.
void clearConstraintRuntime(void* runtime, int sizeOfRuntime);

// Constraint data assembled from a command stream at runtime.
struct GenericConstraintData {
    int numSolverResults = 0; // +0x20
    void getRuntimeInfo(bool, ConstraintRuntimeInfo& out) const;
};

// Wraps another constraint and adds breaking; its runtime is the wrapped one's plus its own.
struct BreakableConstraintData {
    std::uint16_t childRuntimeSize = 0;    // +0x1C
    std::uint16_t childNumSolverResults = 0; // +0x1E
    static constexpr int kOwnRuntimeSize = 0x34;
    void getRuntimeInfo(bool, ConstraintRuntimeInfo& out) const;
};

} // namespace hk

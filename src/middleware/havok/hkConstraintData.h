// hkpConstraintData family: the small per-constraint virtuals (impulse limits, body
// notification, inertia stabilisation, runtime size queries). Reimplemented with named
// members; the original PS3 offsets are given in comments only.
#pragma once
#include <cstdint>

namespace hk {

enum class Result : int { Success = 0, Failure = 1 };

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
    Result getInertiaStabilizationFactor(float& factorOut) const;
    // Clamps the factor to [0, 1].
    Result setInertiaStabilizationFactor(float factor);
    // The stabilised method also switches the setup-stabilisation atom on.
    void setSolvingMethod(SolvingMethod method);
    void setBodyToNotify(int bodyIndex);
    std::uint8_t getNotifiedBodyIndex() const;

protected:
    BallSocketSettings m_settings;
};

class BallAndSocketConstraintData : public BallSocketConstraintBase {
public:
    // Needs runtime data (3 solver results) when asked for, or for an impulse limit.
    void getRuntimeInfo(bool wantRuntime, ConstraintRuntimeInfo& out) const;
};
class HingeConstraintData : public BallSocketConstraintBase {
public:
    void getRuntimeInfo(bool wantRuntime, ConstraintRuntimeInfo& out) const;
};
class LimitedHingeConstraintData : public BallSocketConstraintBase {
public:
    void getRuntimeInfo(bool wantRuntime, ConstraintRuntimeInfo& out) const;
};
class RagdollConstraintData : public BallSocketConstraintBase {
public:
    void getRuntimeInfo(bool wantRuntime, ConstraintRuntimeInfo& out) const;
};

// Constraint datas whose runtime requirement is fixed.
struct CogWheelConstraintData { void getRuntimeInfo(bool, ConstraintRuntimeInfo& out) const; };
struct PointToPathConstraintData { void getRuntimeInfo(bool, ConstraintRuntimeInfo& out) const; };
struct PrismaticConstraintData { void getRuntimeInfo(bool, ConstraintRuntimeInfo& out) const; };
struct RackAndPinionConstraintData { void getRuntimeInfo(bool, ConstraintRuntimeInfo& out) const; };
struct HingeLimitsData { void getRuntimeInfo(bool, ConstraintRuntimeInfo& out) const; };
struct RagdollLimitsData { void getRuntimeInfo(bool, ConstraintRuntimeInfo& out) const; };
struct SimpleContactConstraintData { void getRuntimeInfo(bool, ConstraintRuntimeInfo& out) const; };

// Constraint datas that need runtime data (solver results) only when asked for it.
struct PointToPlaneConstraintData { void getRuntimeInfo(bool wantRuntime, ConstraintRuntimeInfo& out) const; };
struct StiffSpringConstraintData { void getRuntimeInfo(bool wantRuntime, ConstraintRuntimeInfo& out) const; };
struct PulleyConstraintData { void getRuntimeInfo(bool wantRuntime, ConstraintRuntimeInfo& out) const; };
struct RotationalConstraintData { void getRuntimeInfo(bool wantRuntime, ConstraintRuntimeInfo& out) const; };
struct WheelConstraintData { void getRuntimeInfo(bool wantRuntime, ConstraintRuntimeInfo& out) const; };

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

struct ConstraintInstance;

// Contact manager that owns the contact constraint instance it feeds.
class SimpleConstraintContactMgr {
public:
    ConstraintInstance* getConstraintInstance();
    const ConstraintInstance* getConstraintInstance() const;

private:
    alignas(16) unsigned char m_constraint[0x60]; // embedded hkpConstraintInstance (+0x44)
};

} // namespace hk

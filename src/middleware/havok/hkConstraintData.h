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

// Settings shared by the ball-socket style atoms (hkpBallSocketConstraintAtom).
struct BallSocketSettings {
    std::uint8_t bodiesToNotify = 0;          // bit per body that gets breach callbacks
    float maxImpulse = 3.40282e38f;           // linear impulse limit
    float inertiaStabilizationFactor = 0.0f;
};

// Common interface of the constraint datas that own a ball-socket atom.
class BallSocketConstraintBase {
public:
    void setMaximumLinearImpulse(float maxImpulse);
    float getMaximumLinearImpulse() const;
    Result getInertiaStabilizationFactor(float& factorOut) const;
    void setBodyToNotify(int bodyIndex);
    std::uint8_t getNotifiedBodyIndex() const;

protected:
    BallSocketSettings m_settings;
};

class BallAndSocketConstraintData : public BallSocketConstraintBase {};
class HingeConstraintData : public BallSocketConstraintBase {};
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

// The solver matrices of constraint chains (hkpBallSocketChainData, hkpStiffSpringChainData,
// hkpPoweredChainData). The links of a chain are solved together: every link only shares a
// body with its two neighbours, so the system J M^-1 J^T x = b is block tridiagonal and is
// factorised and solved from one end of the chain to the other.
//
// NOTE: the physics data loader (sly/physics/PhysicsPackfileConstraints.cpp) turns the chains of
// the files into single joints, so these matrices are not used by the port's own world. On the
// console they follow a schema record in the solver's stream; here the record points at the chain
// object.
#pragma once
#include <cstdint>
#include <vector>

#include "middleware/havok/hkJacobianSchemaWriter.h"
#include "middleware/havok/hkMath.h"

namespace hk::solver {

// hkVector6 / hkMatrix6: the three linear and three angular rows of a link.
struct Vector6 {
    Vector4 linear;
    Vector4 angular;

    Vector6 operator+(const Vector6& o) const { return {linear + o.linear, angular + o.angular}; }
    Vector6 operator-(const Vector6& o) const { return {linear - o.linear, angular - o.angular}; }
    float& at(int row) { return row < 3 ? (&linear.x)[row] : (&angular.x)[row - 3]; }
};
struct Matrix6 {
    // block[column half][row half]; halves: 0 linear, 1 angular.
    Matrix3 block[2][2];

    void setIdentity();
    void setTranspose(const Matrix6& m);
    void setMul(const Matrix6& a, const Matrix6& b);
    void sub(const Matrix6& m);
    // Gauss-Jordan elimination without pivoting (the matrices are diagonally dominant).
    void setInverse(const Matrix6& m);
    float& at(int row, int column)
    {
        return (&block[column / 3][row / 3].col[column % 3].x)[row % 3];
    }
    // Sets a row to zero except for `diagonal` at its place on the diagonal.
    void clearRow(int row, float diagonal);
};
Vector6 operator*(const Matrix6& m, const Vector6& v);

// hkpVelocityAccumulator, as the chain solver uses it.
struct ChainBody {
    Vector4 linearVelocity;        // +0x10
    Vector4 angularVelocity;       // +0x20 in the body's frame
    Vector4 invInertiaAndMass;     // +0x30
    Vector4 sumLinearVelocity;     // +0x40 what the position correction asked for so far
    Vector4 sumAngularVelocity;    // +0x50
};

// Gives a linear row's impulse to its two bodies and adds it to the row's total.
void applyLinearImpulse(float impulse, const LinearJacobian& jacobian, ChainBody& bodyA, ChainBody& bodyB,
                        float& sumImpulse);

// --- ball sockets -----------------------------------------------------------------------------

struct ChainSolverParams {
    float tau = 0.6f;
    float damping = 1.0f;
    float cfm = 0.0f;   // added to the diagonal: softens the chain and keeps it solvable
};

class BallSocketChain {
public:
    struct Link {
        LinearJacobian rows[3];
    };
    // Factorises the chain whose link i joins the bodies bodyIndices[i] and bodyIndices[i+1].
    void build(const ChainSolverParams& params, const std::vector<Link>& links, const std::vector<int>& bodyIndices,
               const ChainBody* bodies);
    // The impulses that give the rows the velocities `rhs`.
    std::vector<Vector4> solve(const std::vector<Vector4>& rhs) const;

    // The jacobian rows behind the console's record header.
    // @func 0x00A95038 hkp3Dof chain schema: its first jacobian
    const Link* firstJacobian() const { return m_links.data(); }

    ChainSolverParams m_params;
    std::vector<Link> m_links;
    std::vector<int> m_bodyIndices;
    std::vector<int> m_solverSlots;   // of the bodies in the solver's array, first to last
    struct Block {
        Matrix3 lower;             // the coupling to the previous link
        Matrix3 inverseDiagonal;   // of what elimination leaves of the diagonal block
        Matrix3 upper;             // inverseDiagonal times the coupling to the next link
    };
    std::vector<Block> m_blocks;
};

// --- stiff springs ----------------------------------------------------------------------------

class StiffSpringChain {
public:
    void build(const ChainSolverParams& params, const std::vector<LinearJacobian>& links,
               const std::vector<int>& bodyIndices, const ChainBody* bodies);
    std::vector<float> solve(const std::vector<float>& rhs) const;

    // @func 0x00A9502C hkp1Dof chain schema: its first jacobian
    const LinearJacobian* firstJacobian() const { return m_links.data(); }

    ChainSolverParams m_params;
    std::vector<LinearJacobian> m_links;
    std::vector<int> m_bodyIndices;
    std::vector<int> m_solverSlots;   // of the bodies in the solver's array, first to last
    struct Block {
        float lower;      // coupling to the previous link
        float diagonal;   // what elimination leaves of the diagonal
        float upper;      // coupling to the next link over the diagonal
    };
    std::vector<Block> m_blocks;
};

// --- powered chains ---------------------------------------------------------------------------

// A chain whose links also have three motored angular rows. A motor that would need more than
// its maximum impulse gives just that: its row leaves the system and its impulse is held at the
// limit, until the rest of the chain would let it do with less.
class PoweredChain {
public:
    struct Params {
        float tau = 0.6f;
        float damping = 1.0f;
        float linearCfmAdd = 0.0f;
        float linearCfmMul = 1.0f;
        float angularCfmAdd = 0.0f;
        float angularCfmMul = 1.0f;
    };
    struct Link {
        LinearJacobian linear[3];
        AngularJacobian angular[3];
    };
    // How a motor row is held (two bits per row on the console, kept between steps).
    enum class Limit : std::uint8_t { Free = 0, AtMaximum = 1, AtMinimum = 3 };
    struct Motor {
        float maxImpulse = 0.0f;       // +0x04
        float minImpulse = 0.0f;       // +0x08
        float targetVelocity = 0.0f;   // +0x0C
        float tau = 0.0f;              // +0x10
        float damping = 0.0f;          // +0x14
        Limit limit = Limit::Free;
    };
    struct LinkMotors {
        Motor motors[3];
    };
    // A motor row of the chain; link < 0: none.
    struct MotorRow {
        int link = -1;
        int motor = -1;
        explicit operator bool() const { return link >= 0; }
    };

    // Takes over the chain and factorises it with the motors held as their limits say.
    void build(const Params& params, const std::vector<Link>& links, const std::vector<LinkMotors>& motors,
               const std::vector<int>& bodyIndices, const ChainBody* bodies);

    // The velocity every row still has to gain: its position error by tau plus the motor's
    // target, less what the bodies have (by the damping) and what was already corrected.
    // `inverseSubSteps` spreads the correction over the solver's sub-steps.
    void computeRhs(const ChainBody* bodies, float inverseSubSteps, float deltaTime);
    // Motor rows held at a limit take that limit in place of a velocity.
    void holdMotorRow(MotorRow row);
    void computeMotorRhs(MotorRow row, const ChainBody* bodies, float inverseSubSteps, float deltaTime);

    // The block factorisation from link `firstChanged` on, after the hold of one of its motors
    // changed.
    void factorize(int firstChanged);
    // First half of the solution: the eliminated right-hand sides.
    void solveForward();
    // Second half.
    void solveBackward();
    // The same. When motors ask for more than 1.05 times their limits, the one furthest
    // beyond them is marked as held there and returned.
    MotorRow solveBackwardAndHoldWorst();
    // Of the held motors whose row the rest of the chain now moves further than the motor was
    // asked to, frees the one with the largest excess and returns it.
    MotorRow releaseMostOverdriven(const ChainBody* bodies, float inverseSubSteps, float deltaTime);

    // The whole iteration, at most `maxIterations` changes of a motor's hold.
    const std::vector<Vector6>& solve(const ChainBody* bodies, float inverseSubSteps, float deltaTime,
                                      int maxIterations);

    // @func 0x00A95044 hkp6Dof chain schema: its first ball socket jacobian
    const Link* firstJacobian() const { return m_links.data(); }
    // On the console the angular rows of all links follow the linear ones of all links.
    // @func 0x00A95050 hkp6Dof chain schema: its first motor jacobian
    const AngularJacobian* firstMotorJacobian() const { return m_links.data()->angular; }

    Params m_params;
    std::vector<Link> m_links;
    std::vector<LinkMotors> m_motors;
    std::vector<int> m_bodyIndices;   // one more than links
    std::vector<int> m_solverSlots;   // of the bodies in the solver's array, first to last
    struct Block {
        Matrix6 lower;             // +0x000 coupling to the previous link, held rows cleared
        Matrix6 inverseDiagonal;   // +0x0C0
        Matrix6 upper;             // +0x180
        Matrix6 diagonal;          // +0x240 as built
        Matrix6 couplingToNext;    // +0x300 as built
    };
    std::vector<Block> m_blocks;
    std::vector<Vector6> m_rhs;
    std::vector<Vector6> m_eliminated;
    std::vector<Vector6> m_impulses;

private:
    float relativeMotion(int link, int motor, const Vector4 ChainBody::*angular, const ChainBody* bodies) const;
};

// --- from the constraint data --------------------------------------------------------------------

// The bodies of a chain, first to last, as its data's buildJacobian finds them.
struct ChainBodies {
    std::vector<SchemaMotion> motions;
    std::vector<Transform> transforms;   // body to world
    std::vector<int> solverSlots;        // their places in the solver's body array
};

struct BallSocketChainLink {
    Vector4 pivotInA;
    Vector4 pivotInB;
};
// hkpBallSocketChainData::buildJacobian: the header record goes to `stream`, the links'
// ball sockets into `chain`. `info` supplies the step values.
void buildBallSocketChain(const std::vector<BallSocketChainLink>& links, const ChainSolverParams& params,
                          const ChainBodies& bodies, const SchemaBuildInfo& info, SchemaStream& stream,
                          BallSocketChain& chain);

struct StiffSpringChainLink {
    Vector4 pivotInA;
    Vector4 pivotInB;
    float springLength = 0.0f;
};
// hkpStiffSpringChainData::buildJacobian: each link keeps its two pivots at a distance.
void buildStiffSpringChain(const std::vector<StiffSpringChainLink>& links, const ChainSolverParams& params,
                           const ChainBodies& bodies, const SchemaBuildInfo& info, SchemaStream& stream,
                           StiffSpringChain& chain);

struct PoweredChainLink {
    Vector4 pivotInA;
    Vector4 pivotInB;
    Quaternion aTc;   // the joint frame in A (the motors' target) ...
    Quaternion bTc;   // ... and in B
    const ConstraintMotor* motors[3] = {};
    bool switchBodies = false;   // the target is given in B's frame instead
};
// What a powered chain keeps from step to step.
struct PoweredChainRuntime {
    std::vector<PoweredChain::Limit> limits;    // three per link
    std::vector<Quaternion> previousTargets;    // per link; zero: none yet
    std::vector<float> previousErrors;          // three per link, from the last solve
};
// hkpPoweredChainData::buildJacobian. `runtime` is sized on first use and takes the new
// targets.
void buildPoweredChain(const std::vector<PoweredChainLink>& links, const PoweredChain::Params& params,
                       float maxErrorDistance, const ChainBodies& bodies, const SchemaBuildInfo& info,
                       PoweredChainRuntime& runtime, SchemaStream& stream, PoweredChain& chain);

} // namespace hk::solver

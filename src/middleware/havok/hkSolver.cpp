// hkpSolver; see hkSolver.h.
#include "middleware/havok/hkSolver.h"

#include <algorithm>
#include <cmath>

#include "middleware/havok/hkConstraintChains.h"
#include "middleware/havok/hkConstraintJacobians.h"
#include "middleware/havok/hkContactAtomUtil.h"
#include "middleware/havok/hkRigidMotionUtil.h"
#include "middleware/havok/hkSolverInfo.h"

namespace hk::solver {

namespace {

using Body = SolverAccumulator;

constexpr float kNearlyMax = 0.99f;   // from here on a row counts as having reached its largest impulse
constexpr float kTiny = 1.19209e-7f;

Vector4 scaled(const Vector4& v, const Vector4& factors)
{
    return {v.x * factors.x, v.y * factors.y, v.z * factors.z, 0.0f};
}
Vector4 xyz(const Vector4& v) { return {v.x, v.y, v.z, 0.0f}; }

// hkHalf: the upper half of a float.
std::uint16_t floatToHalf(float value)
{
    std::uint32_t bits;
    std::memcpy(&bits, &value, sizeof(bits));
    return std::uint16_t(bits >> 16);
}

struct Pair {
    Body* a = nullptr;
    Body* b = nullptr;
};

// ---- rows

// Which of a body's two velocities a row is measured with.
enum class Velocity { Current, Mean };
const Vector4& linearOf(const Body& body, Velocity which)
{
    return which == Velocity::Current ? body.linearVelocity : body.integrationLinearVelocity;
}
const Vector4& angularOf(const Body& body, Velocity which)
{
    return which == Velocity::Current ? body.angularVelocity : body.integrationAngularVelocity;
}

float velocityAlong(const LinearJacobian& row, const Pair& p, Velocity which = Velocity::Current)
{
    return row.linear.dot3(linearOf(*p.a, which) - linearOf(*p.b, which)) + row.angularA.dot3(angularOf(*p.a, which)) +
           row.angularB.dot3(angularOf(*p.b, which));
}
float velocityAlong(const AngularJacobian& row, const Pair& p, Velocity which = Velocity::Current)
{
    return row.angularA.dot3(angularOf(*p.a, which)) + row.angularB.dot3(angularOf(*p.b, which));
}
float velocityAlong(const PulleyRecord& row, const Pair& p, Velocity which = Velocity::Current)
{
    return row.linearA.dot3(linearOf(*p.a, which)) - row.linearB.dot3(linearOf(*p.b, which)) +
           row.angularA.dot3(angularOf(*p.a, which)) + row.angularB.dot3(angularOf(*p.b, which));
}

// Bodies that nothing pushes are left alone: several threads may be at work on constraints that share one.
bool isPushed(const Body& body)
{
    const Vector4& m = body.invMasses;
    return m.w != 0.0f || m.x != 0.0f || m.y != 0.0f || m.z != 0.0f;
}
void turn(Body& body, const Vector4& axis, float impulse)
{
    if (isPushed(body))
        body.angularVelocity = body.angularVelocity + scaled(axis, body.invMasses) * impulse;
}
void push(Body& body, const Vector4& direction, const Vector4& axis, float impulse, float sign)
{
    if (!isPushed(body))
        return;
    body.linearVelocity = body.linearVelocity + xyz(direction) * (sign * (body.invMasses.w * impulse));
    body.angularVelocity = body.angularVelocity + scaled(axis, body.invMasses) * impulse;
}
void push(const LinearJacobian& row, const Pair& p, float impulse)
{
    push(*p.a, row.linear, row.angularA, impulse, 1.0f);
    push(*p.b, row.linear, row.angularB, impulse, -1.0f);
}
void push(const AngularJacobian& row, const Pair& p, float impulse)
{
    turn(*p.a, row.angularA, impulse);
    turn(*p.b, row.angularB, impulse);
}
void push(const PulleyRecord& row, const Pair& p, float impulse)
{
    push(*p.a, row.linearA, row.angularA, impulse, 1.0f);
    push(*p.b, row.linearB, row.angularB, impulse, -1.0f);
}

float rhsOf(const LinearJacobian& row) { return row.linear.w; }
float rhsOf(const AngularJacobian& row) { return row.angularB.w; }
float rhsOf(const PulleyRecord& row) { return row.linearA.w; }
float inverseMassOf(const LinearJacobian& row) { return row.angularA.w; }
float inverseMassOf(const AngularJacobian& row) { return row.angularA.w; }
float inverseMassOf(const PulleyRecord& row) { return row.angularA.w; }

// The impulse that would give the row its target velocity.
template <class Row>
float impulseFor(const Row& row, const Pair& p)
{
    return (rhsOf(row) - velocityAlong(row, p)) * inverseMassOf(row);
}

// Applies the impulse and adds it to the row's total.
template <class Row>
void give(const Row& row, const Pair& p, float impulse, float& total)
{
    push(row, p, impulse);
    total += impulse;
}

// Friction: at most `maxImpulse` in a walk, either way. `cut` is the share that was left.
template <class Row>
void solveFriction(const Row& row, const Pair& p, float maxImpulse, float* temps)
{
    float impulse = impulseFor(row, p);
    const float size = std::fabs(impulse);
    float cut = 1.0f;
    if (maxImpulse < size) {
        cut = maxImpulse / size;
        impulse = std::copysign(maxImpulse, impulse);
    }
    temps[1] = cut;
    give(row, p, impulse, temps[0]);
}

// ---- rows with their own stiffness

// A row's velocity error when `tau` of the position error and `damping` of the velocity are to go: what the
// mean velocity already corrects of the position is taken off.
template <class Row>
float softError(const Row& row, const Pair& p, float target, float tau, float damping, const SolverInfo& info)
{
    const float corrected = velocityAlong(row, p, Velocity::Mean);
    const float moving = velocityAlong(row, p) - corrected;
    return target * tau - (corrected * info.invIntegrateVelocityFactor * tau + moving * damping);
}

template <class Record>
void solveMotor(const Record& motor, const Pair& p, float motorTime, const SolverInfo& info, float* temps)
{
    const auto& row = motor.jacobian;
    const float target = rhsOf(row) + motor.targetVelocity * motorTime;
    float impulse = softError(row, p, target, motor.tau, motor.damping, info) * inverseMassOf(row);
    float cut = 1.0f;
    if (motor.maxImpulse < impulse || impulse < motor.minImpulse) {
        const float limit = motor.maxImpulse < impulse ? motor.maxImpulse : motor.minImpulse;
        cut = limit / impulse;
        impulse = limit;
    }
    temps[1] = cut;
    give(row, p, impulse, temps[0]);
}

// ---- several rows at once

// Two contact points: together when both then push, else only one of them.
void solveContactPair(const ContactPairRecord& pair, const Pair& p, float* temps)
{
    const float error1 = rhsOf(pair.first) - velocityAlong(pair.first, p);
    const float error2 = rhsOf(pair.second) - velocityAlong(pair.second, p);
    const float impulse1 = error1 * pair.first.angularB.w + error2 * pair.offDiagonal;
    const float impulse2 = error2 * pair.second.angularB.w + error1 * pair.offDiagonal;
    if (-temps[0] < impulse1) {
        if (-temps[1] < impulse2) {
            give(pair.first, p, impulse1, temps[0]);
            give(pair.second, p, impulse2, temps[1]);
            return;
        }
    } else {
        const float alone = error2 * inverseMassOf(pair.second);
        if (-temps[1] < alone) {
            give(pair.second, p, alone, temps[1]);
            return;
        }
    }
    give(pair.first, p, std::max(-temps[0], error1 * inverseMassOf(pair.first)), temps[0]);
}

float shareWithin(float maxImpulse, float sizeSquared)
{
    return maxImpulse * maxImpulse < sizeSquared ? maxImpulse / std::sqrt(sizeSquared) : 1.0f;
}

struct FrictionImpulses {
    float first, second;
};
template <class Record>
FrictionImpulses planeFriction(const Record& friction, const Pair& p)
{
    const float error1 = rhsOf(friction.first) - velocityAlong(friction.first, p);
    const float error2 = rhsOf(friction.second) - velocityAlong(friction.second, p);
    return {error1 * friction.first.angularB.w + error2 * friction.offDiagonal,
            error2 * friction.second.angularB.w + error1 * friction.offDiagonal};
}

void solve(const Friction2DRecord& friction, const Pair& p, float* temps)
{
    const FrictionImpulses impulse = planeFriction(friction, p);
    const float cut =
        shareWithin(friction.maxImpulse, impulse.first * impulse.first + impulse.second * impulse.second);
    temps[2] = cut;
    give(friction.first, p, impulse.first * cut, temps[0]);
    give(friction.second, p, impulse.second * cut, temps[1]);
}

void solve(const Friction3DRecord& friction, const Pair& p, float* temps)
{
    const FrictionImpulses impulse = planeFriction(friction, p);
    const float turning = impulseFor(friction.aboutNormal, p);
    const float cut = shareWithin(friction.maxImpulse, impulse.first * impulse.first +
                                                           impulse.second * impulse.second + turning * turning);
    temps[3] = cut;
    give(friction.first, p, impulse.first * cut, temps[0]);
    give(friction.second, p, impulse.second * cut, temps[1]);
    give(friction.aboutNormal, p, turning * cut * friction.contactRadius, temps[2]);
}

void solve(const RollingFrictionRecord& friction, const Pair& p, float* temps)
{
    const float impulse1 = impulseFor(friction.first, p);
    const float impulse2 = impulseFor(friction.second, p);
    const float cut = shareWithin(friction.maxImpulse, impulse1 * impulse1 + impulse2 * impulse2);
    temps[2] = cut;
    give(friction.first, p, impulse1 * cut, temps[0]);
    give(friction.second, p, impulse2 * cut, temps[1]);
}

// ---- the stabilised ball socket

Quaternion product(const Quaternion& p, const Quaternion& q)
{
    Vector4 v = p.vec.cross(q.vec) + xyz(q.vec) * p.vec.w + xyz(p.vec) * q.vec.w;
    v.w = p.vec.w * q.vec.w - p.vec.dot3(q.vec);
    return Quaternion{v};
}

// Where the pivot of one body will be after the sub step, and how the body answers to an impulse there.
struct PredictedPivot {
    Vector4 position;
    Vector4 axisArms[3];   // the arm crossed with each world axis, in core space
    Vector4 invInertia;    // weighted by the arm

    PredictedPivot(const Body& body, const Vector4& unitArm, float weightedArm, const SolverInfo& info)
    {
        // The mean velocity is what moves the body; so far it is only a part of what it will be.
        const float more = info.invIntegrateVelocityFactor - 1.0f;
        const Vector4 linear = body.linearVelocity + body.integrationLinearVelocity * more;
        const Vector4 angular = body.angularVelocity + body.integrationAngularVelocity * more;

        Quaternion turn;
        turn.vec = xyz(angular) * (0.5f * info.deltaTime);
        turn.vec.w = 1.0f;
        Quaternion worldFromCore = body.coreFromWorldRotation;
        worldFromCore.vec = {-worldFromCore.vec.x, -worldFromCore.vec.y, -worldFromCore.vec.z, worldFromCore.vec.w};
        worldFromCore = product(worldFromCore, turn);
        worldFromCore.normalize();

        const Vector4 arm = xyz(rotatedDir(worldFromCore, xyz(unitArm)));
        position = xyz(body.centerOfMassInWorld) + xyz(linear) * info.deltaTime + arm * unitArm.w;
        for (int i = 0; i < 3; ++i) {
            Vector4 axis;
            (&axis.x)[i] = 1.0f;
            axisArms[i] = xyz(rotatedInverseDir(worldFromCore, arm.cross(axis)));
        }
        invInertia = xyz(body.invMasses) * (weightedArm * unitArm.w);
        impulseFactor = weightedArm;
    }

    float couple(int i, int k) const { return scaled(axisArms[i], invInertia).dot3(axisArms[k]); }
    // The change of the body's angular velocity from an impulse along the world axes.
    Vector4 turnedBy(const Body& body, const Vector4& impulse) const
    {
        const Vector4 torque = axisArms[0] * impulse.x + axisArms[1] * impulse.y + axisArms[2] * impulse.z;
        return scaled(torque, body.invMasses) * impulseFactor;
    }

private:
    float impulseFactor;
};

void solve(const StabilizedBallSocketRecord& socket, const Pair& p, const SolverInfo& info, float* temps)
{
    const PredictedPivot a(*p.a, socket.armA, socket.weightedArmA, info);
    const PredictedPivot b(*p.b, socket.armB, socket.weightedArmB, info);
    const Vector4 wanted = (b.position - a.position) * socket.rhsFactor;

    Matrix3 mass;
    for (int i = 0; i < 3; ++i)
        for (int k = 0; k < 3; ++k)
            (&mass.col[k].x)[i] =
                a.couple(i, k) + b.couple(i, k) + (i == k ? p.a->invMasses.w + p.b->invMasses.w : 0.0f);
    // Heavy pairs are scaled up before the inversion, so that the determinant does not vanish.
    const float scale = mass.col[0].x != 0.0f ? std::max(1.0f, 1.0f / mass.col[0].x) : 1.0f;
    for (Vector4& column : mass.col)
        column = xyz(column) * scale;
    const Vector4 row0 = mass.col[1].cross(mass.col[2]);
    const Vector4 row1 = mass.col[2].cross(mass.col[0]);
    const Vector4 row2 = mass.col[0].cross(mass.col[1]);
    const float determinant = mass.col[0].dot3(row0);
    const float inverse = determinant > kTiny ? scale / determinant : 0.0f;
    Vector4 impulse = {row0.dot3(wanted) * inverse, row1.dot3(wanted) * inverse, row2.dot3(wanted) * inverse, 0.0f};

    // Too large an impulse must not make the bodies spin: only its linear part is given in full.
    const float limit = std::max(socket.stabilizationLimit, kTiny);
    const float size = std::max(std::sqrt(impulse.lengthSquared3()), limit);
    const Vector4 turning = impulse * std::min(limit / size, 1.0f);
    if (isPushed(*p.a)) {
        p.a->angularVelocity = p.a->angularVelocity + a.turnedBy(*p.a, turning);
        p.a->linearVelocity = p.a->linearVelocity + impulse * p.a->invMasses.w;
    }
    if (isPushed(*p.b)) {
        p.b->angularVelocity = p.b->angularVelocity - b.turnedBy(*p.b, turning);
        p.b->linearVelocity = p.b->linearVelocity - impulse * p.b->invMasses.w;
    }
    temps[0] += impulse.x;
    temps[1] += impulse.y;
    temps[2] += impulse.z;
}

// ---- chains

Pair linkOf(const std::vector<int>& slots, std::size_t link, Body* bodies)
{
    return {&bodies[slots[link]], &bodies[slots[link + 1]]};
}

void solve(const StiffSpringChain& chain, Body* bodies, const SolverInfo& info, float* temps)
{
    std::vector<float> error(chain.m_links.size());
    for (std::size_t i = 0; i < error.size(); ++i)
        error[i] = softError(chain.m_links[i], linkOf(chain.m_solverSlots, i, bodies), rhsOf(chain.m_links[i]),
                             chain.m_params.tau, chain.m_params.damping, info);
    const std::vector<float> impulses = chain.solve(error);
    for (std::size_t i = 0; i < error.size(); ++i)
        give(chain.m_links[i], linkOf(chain.m_solverSlots, i, bodies), impulses[i], temps[i]);
}

void solve(const BallSocketChain& chain, Body* bodies, const SolverInfo& info, float* temps)
{
    std::vector<Vector4> error(chain.m_links.size());
    for (std::size_t i = 0; i < error.size(); ++i) {
        const Pair p = linkOf(chain.m_solverSlots, i, bodies);
        for (int k = 0; k < 3; ++k) {
            const LinearJacobian& row = chain.m_links[i].rows[k];
            (&error[i].x)[k] = softError(row, p, rhsOf(row), chain.m_params.tau, chain.m_params.damping, info);
        }
    }
    const std::vector<Vector4> impulses = chain.solve(error);
    for (std::size_t i = 0; i < error.size(); ++i)
        for (int k = 0; k < 3; ++k)
            give(chain.m_links[i].rows[k], linkOf(chain.m_solverSlots, i, bodies), (&impulses[i].x)[k],
                 temps[3 * i + std::size_t(k)]);
}

void solve(PoweredChain& chain, Body* bodies, const SolverInfo& info, float motorTime, float* temps)
{
    std::vector<ChainBody> own(chain.m_solverSlots.size());
    for (std::size_t i = 0; i < own.size(); ++i) {
        const Body& body = bodies[chain.m_solverSlots[i]];
        own[i] = {xyz(body.linearVelocity), xyz(body.angularVelocity), body.invMasses,
                  xyz(body.integrationLinearVelocity), xyz(body.integrationAngularVelocity)};
    }
    // Each motor may be held and freed again, more or less.
    const int maxIterations = 6 * int(chain.m_links.size()) + 1;
    const std::vector<Vector6> impulses =
        chain.solve(own.data(), info.invIntegrateVelocityFactor, motorTime, maxIterations);
    for (std::size_t i = 0; i < impulses.size(); ++i) {
        const Pair p = linkOf(chain.m_solverSlots, i, bodies);
        for (int k = 0; k < 3; ++k) {
            give(chain.m_links[i].linear[k], p, (&impulses[i].linear.x)[k], temps[6 * i + std::size_t(k)]);
            give(chain.m_links[i].angular[k], p, (&impulses[i].angular.x)[k], temps[6 * i + 3 + std::size_t(k)]);
        }
    }
}

// Angular velocity to extra linear velocity, for a shifted centre of mass.
void shift(const MatrixPairRecord& matrices, const Pair& p)
{
    const auto apply = [](Body& body, const Matrix3& m) {
        body.linearVelocity = body.linearVelocity + rotatedDir(m, body.angularVelocity);
        body.integrationLinearVelocity =
            body.integrationLinearVelocity + rotatedDir(m, body.integrationAngularVelocity);
    };
    apply(*p.a, matrices.a);
    apply(*p.b, matrices.b);
}

} // namespace

ConstraintSolver::ConstraintSolver(const SolverInfo& info, const SchemaStream& stream, SolverAccumulator* bodies,
                                   int numBodies, ElementTemps& temps)
    : m_info(info), m_stream(stream), m_bodies(bodies), m_numBodies(numBodies), m_temps(temps)
{
}

// The console has the walk three times: inside the whole solution, as the job of one thread (the sub step is
// given, bodies are looked up in a table) and for single constraints between the steps.
// @func 0x00AA6730 hkSolveStepJacobiansByColor (NOTE: name a guess)
// @func 0x00AAA838 hkSolveConstraintsLocally (NOTE: name a guess)
void ConstraintSolver::walk(int step, float motorTime)
{
    Pair p;
    std::size_t next = 0;
    // The record's temporaries; new ones start at zero.
    const auto temps = [&](int count) {
        const std::size_t at = next;
        next += std::size_t(count);
        if (m_temps.size() < next)
            m_temps.resize(next, 0.0f);
        return m_temps.data() + at;
    };

    for (SchemaStream::Reader reader(m_stream); !reader.atEnd();) {
        const SchemaType type = reader.type();
        switch (type) {
        case SchemaType::Header: {
            const auto header = reader.take<HeaderRecord>();
            p = {&m_bodies[header.bodyAOffset], &m_bodies[header.bodyBOffset]};
            break;
        }
        case SchemaType::Skip:
            reader.take<SkipRecord>();
            break;
        case SchemaType::Linear1D: {
            const auto row = reader.take<LinearJacobian>();
            give(row, p, impulseFor(row, p), *temps(1));
            break;
        }
        case SchemaType::LinearLimited1D: {
            const auto row = reader.take<LinearJacobian>();
            const float maxImpulse = row.angularB.w;
            float& total = *temps(1);
            const float impulse = std::max(-maxImpulse - total, impulseFor(row, p));
            give(row, p, std::min(maxImpulse - total, impulse), total);
            break;
        }
        case SchemaType::LinearSoft1D: {
            const auto soft = reader.take<LinearSoftRecord>();
            const float error = softError(soft.jacobian, p, rhsOf(soft.jacobian), soft.tau, soft.damping, m_info);
            give(soft.jacobian, p, error * inverseMassOf(soft.jacobian), *temps(1));
            break;
        }
        case SchemaType::LinearLimit1D: {
            const auto limit = reader.take<LinearLimitRecord>();
            float& total = *temps(1);
            const float before = total;
            const float error = rhsOf(limit.jacobian) - velocityAlong(limit.jacobian, p);
            const float toMin = (error - limit.minRhs) * inverseMassOf(limit.jacobian);
            const float toMax = (error - limit.maxRhs) * inverseMassOf(limit.jacobian);
            if (-before < toMin)
                give(limit.jacobian, p, toMin, total);
            if (-before > toMax)
                give(limit.jacobian, p, toMax, total);
            break;
        }
        case SchemaType::LinearFriction1D: {
            const auto friction = reader.take<LinearFrictionRecord>();
            solveFriction(friction.jacobian, p, friction.maxImpulse, temps(2));
            break;
        }
        case SchemaType::LinearMotor1D:
            solveMotor(reader.take<LinearMotorRecord>(), p, motorTime, m_info, temps(2));
            break;
        case SchemaType::Pulley: {
            const auto row = reader.take<PulleyRecord>();
            give(row, p, impulseFor(row, p), *temps(1));
            break;
        }
        case SchemaType::Angular1D: {
            const auto row = reader.take<AngularJacobian>();
            give(row, p, impulseFor(row, p), *temps(1));
            break;
        }
        case SchemaType::AngularLimit1D: {
            const auto limit = reader.take<AngularLimitRecord>();
            float& total = *temps(1);
            const float error =
                softError(limit.jacobian, p, rhsOf(limit.jacobian), limit.tauFactor, m_info.damping, m_info);
            const float toMin = (error - limit.minimum) * inverseMassOf(limit.jacobian);
            const float toMax = (error - limit.maximum) * inverseMassOf(limit.jacobian);
            if (-total < toMin)
                give(limit.jacobian, p, toMin, total);
            else if (-total > toMax)
                give(limit.jacobian, p, toMax, total);
            break;
        }
        case SchemaType::AngularFriction1D: {
            const auto friction = reader.take<AngularFrictionRecord>();
            solveFriction(friction.jacobian, p, friction.maxImpulse, temps(2));
            break;
        }
        case SchemaType::AngularMotor1D:
            solveMotor(reader.take<AngularMotorRecord>(), p, motorTime, m_info, temps(2));
            break;
        case SchemaType::StabilizedBallSocket:
            hk::solver::solve(reader.take<StabilizedBallSocketRecord>(), p, m_info, temps(3));
            break;
        case SchemaType::Contact:
        case SchemaType::ContactEndOfGroup: {
            const auto row = reader.take<LinearJacobian>();
            float& total = *temps(1);
            give(row, p, std::max(-total, impulseFor(row, p)), total);
            break;
        }
        case SchemaType::ContactMaxImpulse:
        case SchemaType::ContactMaxImpulseEndOfGroup: {
            const auto row = reader.take<LinearJacobian>();
            float& total = *temps(1);
            give(row, p, std::min(row.angularB.w - total, std::max(-total, impulseFor(row, p))), total);
            break;
        }
        case SchemaType::ContactPair:
        case SchemaType::ContactPairEndOfGroup:
            solveContactPair(reader.take<ContactPairRecord>(), p, temps(2));
            break;
        case SchemaType::Friction2D:
            hk::solver::solve(reader.take<Friction2DRecord>(), p, temps(3));
            break;
        case SchemaType::Friction3D:
            hk::solver::solve(reader.take<Friction3DRecord>(), p, temps(4));
            break;
        case SchemaType::RollingFriction2D:
            hk::solver::solve(reader.take<RollingFrictionRecord>(), p, temps(3));
            break;
        case SchemaType::VectorPair: {
            const auto masses = reader.take<VectorPairRecord>();
            if (isPushed(*p.a) || masses.a.w != 0.0f)
                p.a->invMasses = masses.a;
            if (isPushed(*p.b) || masses.b.w != 0.0f)
                p.b->invMasses = masses.b;
            break;
        }
        case SchemaType::VectorAndIndex: {
            const auto extra = reader.take<VectorAndIndexRecord>();
            Body& body = extra.index ? *p.b : *p.a;
            const Vector4 mean = xyz(extra.v) * (float(step) * m_info.integrateVelocityFactor);
            body.linearVelocity = body.linearVelocity + xyz(extra.v) + mean;
            body.integrationLinearVelocity = body.integrationLinearVelocity + mean;
            break;
        }
        case SchemaType::MatrixPair:
            shift(reader.take<MatrixPairRecord>(), p);
            break;
        case SchemaType::StiffSpringChain: {
            StiffSpringChain& chain = *reader.take<ChainRecord<StiffSpringChain>>().chain;
            hk::solver::solve(chain, m_bodies, m_info, temps(int(chain.m_links.size())));
            break;
        }
        case SchemaType::BallSocketChain: {
            BallSocketChain& chain = *reader.take<ChainRecord<BallSocketChain>>().chain;
            hk::solver::solve(chain, m_bodies, m_info, temps(3 * int(chain.m_links.size())));
            break;
        }
        case SchemaType::PoweredChain: {
            PoweredChain& chain = *reader.take<ChainRecord<PoweredChain>>().chain;
            hk::solver::solve(chain, m_bodies, m_info, motorTime, temps(6 * int(chain.m_links.size())));
            break;
        }
        }
    }
}

// @func 0x00AA5BD0 hkSolverInitAccumulators (NOTE: name a guess)
void ConstraintSolver::beginSteps(const SolverInfo& info, SolverAccumulator* bodies, int numBodies)
{
    for (int i = 0; i < numBodies; ++i) {
        Body& body = bodies[i];
        body.context = 1;
        body.coreFromWorldRotation = quaternionFromRotation(body.coreFromWorld);
        body.integrationLinearVelocity = body.integrationAngularVelocity = {};
        if (body.type == Body::RigidBody)
            body.linearVelocity = body.linearVelocity + info.gravitySubStep * body.gravityFactor;
    }
}

namespace {

// Bodies that nearly rest are slowed down or stopped, by their deactivation class. Velocities that are not
// numbers, or huge, are replaced.
void slowDown(const SolverInfo& info, Body& body)
{
    constexpr float kHugeVelocity = 1.0e6f;
    Vector4& linear = body.linearVelocity;
    Vector4& angular = body.angularVelocity;
    const auto isUsable = [](const Vector4& v) {   // false for NaNs too
        return std::fabs(v.x) < kHugeVelocity && std::fabs(v.y) < kHugeVelocity && std::fabs(v.z) < kHugeVelocity;
    };
    // NOTE: the console really puts the x axis there, so the body moves off visibly.
    if (!isUsable(linear) || !isUsable(angular))
        linear = angular = {1.0f, 0.0f, 0.0f, 0.0f};

    const auto& limits = info.deactivationInfo[body.deactivationClass];
    const auto speedWithin = [&](float limit) {
        for (int i = 0; i < 3; ++i)
            if (!(std::fabs((&linear.x)[i]) * limits.linearVelocityThresholdInv +
                      std::fabs((&angular.x)[i]) * limits.angularVelocityThresholdInv <=
                  limit))
                return false;
        return true;
    };
    if (!speedWithin(1.0f))
        return;
    const float kept = speedWithin(limits.relativeSleepVelocityThreshold) ? 0.0f : limits.slowObjectVelocityMultiplier;
    linear = linear * kept;
    angular = angular * kept;
}

} // namespace

// @func 0x00AA60F8 hkSolverIntegrateVelocities (NOTE: name a guess)
void ConstraintSolver::endStep(const SolverInfo& info, int step, SolverAccumulator* bodies, int numBodies)
{
    const bool isLast = step + 1 >= info.numSteps;
    for (int i = 0; i < numBodies; ++i) {
        Body& body = bodies[i];
        if (body.type != Body::Keyframed)
            slowDown(info, body);

        const Vector4 linearChange = body.linearVelocity - body.integrationLinearVelocity;
        const Vector4 angularChange = body.angularVelocity - body.integrationAngularVelocity;
        body.integrationLinearVelocity = body.integrationLinearVelocity + linearChange * info.integrateVelocityFactor;
        body.integrationAngularVelocity =
            body.integrationAngularVelocity + angularChange * info.integrateVelocityFactor;
        if (isLast) {
            const float share = info.invIntegrateVelocityFactor * info.invNumSteps;
            body.integrationLinearVelocity = xyz(body.integrationLinearVelocity) * share;
            body.integrationAngularVelocity = xyz(body.integrationAngularVelocity) * share;
            body.linearVelocity = linearChange;
            body.angularVelocity = angularChange;
        } else {
            body.linearVelocity = linearChange + body.integrationLinearVelocity;
            body.angularVelocity = angularChange + body.integrationAngularVelocity;
            if (body.type == Body::RigidBody)
                body.linearVelocity = body.linearVelocity + info.gravitySubStep * body.gravityFactor;
        }
    }
}

// NOTE: the console first runs its licence-key check here (0x00AB3A88) and gives up without a valid key.
// @func 0x00AAEBE0 hkSolveConstraints
void ConstraintSolver::solve()
{
    beginSteps(m_info, m_bodies, m_numBodies);
    for (int step = 0; step < m_info.numSteps; ++step) {
        for (int micro = 0; micro < m_info.numMicroSteps; ++micro)
            walk(step, float(step + 1));
        endStep(m_info, step, m_bodies, m_numBodies);
    }
}

namespace {

// The solver results of one constraint, a stride apart (contacts keep them in the points' properties).
class ResultWriter {
public:
    ResultWriter() = default;
    ResultWriter(void* first, int stride) : m_at(static_cast<std::uint8_t*>(first)), m_stride(stride) {}
    void* current() const { return m_at; }
    void skip(int count)
    {
        if (m_at)
            m_at += count * m_stride;
    }
    void put(float impulse, float solverData)
    {
        if (!m_at)
            return;
        const SolverResult result{impulse, solverData};
        std::memcpy(m_at, &result, sizeof(result));
        m_at += m_stride;
    }

private:
    std::uint8_t* m_at = nullptr;
    int m_stride = 0;
};

} // namespace

// The rest of a position error is what the row asked for over the step, less what the mean velocity (which
// is final now) does about it.
// @func 0x00AB3DE0 hkExportImpulsesAndRhs
void ConstraintSolver::exportResults(std::vector<ImpulseLimitBreach>& breaches)
{
    const float dt = m_info.deltaTime;
    const float wholeStep = dt * float(m_info.numSteps);
    const float positionFactor = dt * m_info.dampDivTau;
    const float frictionFactor = dt * m_info.dampDivFrictionTau;

    Pair p;
    Body shiftedA, shiftedB;   // the pair as a constraint's own changes make it
    ResultWriter results;
    HeaderRecord header;
    bool limitedBreached = false;
    const float* temps = m_temps.data();
    const auto rest = [&](const auto& row, float factor) {
        return factor * rhsOf(row) - wholeStep * velocityAlong(row, p, Velocity::Mean);
    };
    const auto motorRest = [&](const auto& motor) {
        return dt * (float(m_info.numSteps) * motor.targetVelocity + rhsOf(motor.jacobian)) -
               wholeStep * velocityAlong(motor.jacobian, p, Velocity::Mean);
    };

    for (SchemaStream::Reader reader(m_stream); !reader.atEnd();) {
        const SchemaType type = reader.type();
        if (type != SchemaType::LinearLimited1D && limitedBreached) {
            breaches.push_back({false, header.constraintInstance, nullptr});
            limitedBreached = false;
        }
        switch (type) {
        case SchemaType::Header:
            header = reader.take<HeaderRecord>();
            p = {&m_bodies[header.bodyAOffset], &m_bodies[header.bodyBOffset]};
            results = ResultWriter(header.solverResults, header.solverResultStride);
            break;
        case SchemaType::Skip:
            results.skip(reader.take<SkipRecord>().numResults);
            break;
        case SchemaType::LinearLimited1D: {
            const auto row = reader.take<LinearJacobian>();
            limitedBreached |= std::fabs(*temps) > row.angularB.w * kNearlyMax;
            results.put(*temps++, rest(row, positionFactor));
            break;
        }
        case SchemaType::Linear1D:
        case SchemaType::Contact:
        case SchemaType::ContactEndOfGroup:
            results.put(*temps++, rest(reader.take<LinearJacobian>(), positionFactor));
            break;
        case SchemaType::ContactMaxImpulse:
        case SchemaType::ContactMaxImpulseEndOfGroup: {
            const auto row = reader.take<LinearJacobian>();
            if (*temps > row.angularB.w * kNearlyMax)
                breaches.push_back({true, header.constraintInstance, results.current()});
            results.put(*temps++, rest(row, positionFactor));
            break;
        }
        case SchemaType::LinearSoft1D:
            results.put(*temps++, rest(reader.take<LinearSoftRecord>().jacobian, positionFactor));
            break;
        case SchemaType::LinearLimit1D:
            results.put(*temps++, rest(reader.take<LinearLimitRecord>().jacobian, positionFactor));
            break;
        case SchemaType::LinearFriction1D:
            results.put(temps[0], temps[1] * rest(reader.take<LinearFrictionRecord>().jacobian, positionFactor));
            temps += 2;
            break;
        case SchemaType::LinearMotor1D:
            results.put(temps[0], temps[1] * motorRest(reader.take<LinearMotorRecord>()));
            temps += 2;
            break;
        case SchemaType::Pulley:
            results.put(*temps++, rest(reader.take<PulleyRecord>(), positionFactor));
            break;
        case SchemaType::Angular1D:
            results.put(*temps++, rest(reader.take<AngularJacobian>(), dt));
            break;
        case SchemaType::AngularLimit1D:
            results.put(*temps++, rest(reader.take<AngularLimitRecord>().jacobian, dt));
            break;
        case SchemaType::AngularFriction1D:
            results.put(temps[0], temps[1] * rest(reader.take<AngularFrictionRecord>().jacobian, positionFactor));
            temps += 2;
            break;
        case SchemaType::AngularMotor1D:
            results.put(temps[0], temps[1] * motorRest(reader.take<AngularMotorRecord>()));
            temps += 2;
            break;
        case SchemaType::StabilizedBallSocket: {
            const auto socket = reader.take<StabilizedBallSocketRecord>();
            for (int i = 0; i < 3; ++i)
                results.put(temps[i], 0.0f);
            if (temps[0] * temps[0] + temps[1] * temps[1] + temps[2] * temps[2] > socket.maxImpulseSquared.w)
                breaches.push_back({false, header.constraintInstance, nullptr});
            temps += 3;
            break;
        }
        case SchemaType::ContactPair:
        case SchemaType::ContactPairEndOfGroup: {
            const auto pair = reader.take<ContactPairRecord>();
            results.put(temps[0], rest(pair.first, positionFactor));
            results.put(temps[1], rest(pair.second, positionFactor));
            temps += 2;
            break;
        }
        case SchemaType::Friction2D: {
            const auto friction = reader.take<Friction2DRecord>();
            friction.info->data[2] = temps[2] * rest(friction.first, frictionFactor);
            friction.info->data[3] = temps[2] * rest(friction.second, frictionFactor);
            friction.info->data[0] = temps[0] * temps[0] + temps[1] * temps[1];
            temps += 3;
            break;
        }
        case SchemaType::Friction3D: {
            const auto friction = reader.take<Friction3DRecord>();
            friction.info->data[2] = temps[3] * rest(friction.first, frictionFactor);
            friction.info->data[3] = temps[3] * rest(friction.second, frictionFactor);
            friction.info->data[1] = temps[3] * rest(friction.aboutNormal, frictionFactor);
            friction.info->data[0] = temps[0] * temps[0] + temps[1] * temps[1] + temps[2] * temps[2];
            temps += 4;
            break;
        }
        case SchemaType::RollingFriction2D: {
            // NOTE: the console adds the step length to the target where every other row multiplies by it.
            const auto friction = reader.take<RollingFrictionRecord>();
            const auto rollingRest = [&](const AngularJacobian& row) {
                return floatToHalf(temps[2] *
                                   (dt + rhsOf(row) - wholeStep * velocityAlong(row, p, Velocity::Mean)));
            };
            friction.info->internalData1 = floatToHalf(temps[0] * temps[0] + temps[1] * temps[1]);
            friction.info->rhsRolling[0] = rollingRest(friction.first);
            friction.info->rhsRolling[1] = rollingRest(friction.second);
            temps += 3;
            break;
        }
        case SchemaType::VectorPair:
            reader.take<VectorPairRecord>();
            break;
        case SchemaType::VectorAndIndex: {
            const auto extra = reader.take<VectorAndIndexRecord>();
            Body& shifted = extra.index ? shiftedB : shiftedA;
            Body*& body = extra.index ? p.b : p.a;
            shifted = *body;
            shifted.integrationLinearVelocity = shifted.integrationLinearVelocity + xyz(extra.v);
            body = &shifted;
            break;
        }
        case SchemaType::MatrixPair:
            shiftedA = *p.a;
            shiftedB = *p.b;
            p = {&shiftedA, &shiftedB};
            shift(reader.take<MatrixPairRecord>(), p);
            break;
        case SchemaType::StiffSpringChain: {
            const StiffSpringChain& chain = *reader.take<ChainRecord<StiffSpringChain>>().chain;
            for (std::size_t i = 0; i < chain.m_links.size(); ++i) {
                p = linkOf(chain.m_solverSlots, i, m_bodies);
                results.put(*temps++, rest(chain.m_links[i], dt));
            }
            break;
        }
        case SchemaType::BallSocketChain: {
            const BallSocketChain& chain = *reader.take<ChainRecord<BallSocketChain>>().chain;
            for (std::size_t i = 0; i < chain.m_links.size(); ++i) {
                p = linkOf(chain.m_solverSlots, i, m_bodies);
                for (const LinearJacobian& row : chain.m_links[i].rows)
                    results.put(*temps++, rest(row, dt));
            }
            break;
        }
        case SchemaType::PoweredChain: {
            const PoweredChain& chain = *reader.take<ChainRecord<PoweredChain>>().chain;
            for (std::size_t i = 0; i < chain.m_links.size(); ++i) {
                p = linkOf(chain.m_solverSlots, i, m_bodies);
                // NOTE: the console puts all three linear rows into the first of their results.
                for (const LinearJacobian& row : chain.m_links[i].linear)
                    results.put(*temps++, rest(row, 1.0f));
                for (int k = 0; k < 3; ++k) {
                    const AngularJacobian& row = chain.m_links[i].angular[k];
                    const PoweredChain::Motor& motor = chain.m_motors[i].motors[k];
                    float error = dt * (float(m_info.numSteps) * motor.targetVelocity + rhsOf(row)) -
                                  wholeStep * velocityAlong(row, p, Velocity::Mean);
                    // A motor at its limit asks for no more than half again what the limit can do.
                    const auto reach = [&](float limit) {
                        return 1.5f * limit / inverseMassOf(row) * dt / motor.tau;
                    };
                    if (motor.limit == PoweredChain::Limit::AtMinimum)
                        error = std::max(error, reach(motor.minImpulse));
                    else if (motor.limit == PoweredChain::Limit::AtMaximum)
                        error = std::min(error, reach(motor.maxImpulse));
                    results.put(*temps++, error);
                }
            }
            break;
        }
        }
    }
    if (limitedBreached)
        breaches.push_back({false, header.constraintInstance, nullptr});
}

// @func 0x00AB5A20 hkSolverCalcRelativeVelocities (NOTE: name a guess)
int calcRowVelocities(const SchemaStream& stream, const SolverAccumulator* bodies, int maxRows, float* velocities)
{
    SchemaStream::Reader reader(stream);
    if (reader.atEnd())
        return 0;
    const auto header = reader.take<HeaderRecord>();
    Body a = bodies[header.bodyAOffset], b = bodies[header.bodyBOffset];
    const Pair p{&a, &b};
    int count = 0;
    const auto put = [&](float velocity) {
        if (count == maxRows)
            return false;
        velocities[count++] = velocity;
        return true;
    };
    while (!reader.atEnd()) {
        bool room = true;
        switch (reader.type()) {
        case SchemaType::Linear1D:
        case SchemaType::LinearLimited1D:
            room = put(velocityAlong(reader.take<LinearJacobian>(), p));
            break;
        case SchemaType::LinearSoft1D:
            room = put(velocityAlong(reader.take<LinearSoftRecord>().jacobian, p));
            break;
        case SchemaType::StabilizedBallSocket: {
            const auto socket = reader.take<StabilizedBallSocketRecord>();
            if (count + 3 > maxRows)
                return count;
            // NOTE: like the console, takes B's arm to be as long as A's.
            const auto pivotVelocity = [&](const Body& body, const Vector4& arm) {
                return body.linearVelocity +
                       rotatedInverseDir(body.coreFromWorldRotation, body.angularVelocity.cross(xyz(arm) * socket.armA.w));
            };
            const Vector4 between = pivotVelocity(a, socket.armA) - pivotVelocity(b, socket.armB);
            for (int i = 0; i < 3; ++i)
                put((&between.x)[i]);
            break;
        }
        case SchemaType::Contact:
        case SchemaType::ContactEndOfGroup:
        case SchemaType::ContactMaxImpulse:
        case SchemaType::ContactMaxImpulseEndOfGroup:
            room = put(std::min(velocityAlong(reader.take<LinearJacobian>(), p), 0.0f));
            break;
        case SchemaType::ContactPair:
        case SchemaType::ContactPairEndOfGroup: {
            const auto pair = reader.take<ContactPairRecord>();
            if (count + 2 > maxRows)
                return count;
            put(std::min(velocityAlong(pair.first, p), 0.0f));
            put(std::min(velocityAlong(pair.second, p), 0.0f));
            break;
        }
        case SchemaType::MatrixPair:
            shift(reader.take<MatrixPairRecord>(), p);
            break;
        // The other rows do not hold the bodies together or apart.
        case SchemaType::Skip:
            reader.take<SkipRecord>();
            break;
        case SchemaType::LinearLimit1D:
            reader.take<LinearLimitRecord>();
            break;
        case SchemaType::LinearFriction1D:
            reader.take<LinearFrictionRecord>();
            break;
        case SchemaType::LinearMotor1D:
            reader.take<LinearMotorRecord>();
            break;
        case SchemaType::Pulley:
            reader.take<PulleyRecord>();
            break;
        case SchemaType::Angular1D:
            reader.take<AngularJacobian>();
            break;
        case SchemaType::AngularLimit1D:
            reader.take<AngularLimitRecord>();
            break;
        case SchemaType::AngularFriction1D:
            reader.take<AngularFrictionRecord>();
            break;
        case SchemaType::AngularMotor1D:
            reader.take<AngularMotorRecord>();
            break;
        case SchemaType::VectorPair:
            reader.take<VectorPairRecord>();
            break;
        case SchemaType::VectorAndIndex:
            reader.take<VectorAndIndexRecord>();
            break;
        default:
            // Friction, chains and the next constraint end the rows that count.
            return count;
        }
        if (!room)
            return count;
    }
    return count;
}

} // namespace hk::solver

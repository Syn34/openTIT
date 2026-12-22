// Constraint chain matrices; see hkConstraintChains.h.
#include "middleware/havok/hkConstraintChains.h"

#include <algorithm>
#include <cmath>

namespace hk::solver {

namespace {

// Keeps the diagonals invertible (2^-23).
constexpr float kDiagEpsilon = 1.1920929e-7f;

float sum3(const Vector4& v) { return v.x + v.y + v.z; }
Vector4 mul(const Vector4& a, const Vector4& b) { return {a.x * b.x, a.y * b.y, a.z * b.z, a.w * b.w}; }

// a . M^-1 . b for one body's angular parts.
float angularTerm(const Vector4& a, const Vector4& b, const ChainBody& body)
{
    return sum3(mul(mul(a, b), body.invInertiaAndMass));
}
float linearTerm(const Vector4& a, const Vector4& b, const ChainBody& body)
{
    return a.dot3(b) * body.invInertiaAndMass.w;
}

float& element(Matrix3& m, int row, int column) { return (&m.col[column].x)[row]; }

Vector4 multiply(const Matrix3& m, const Vector4& v) { return rotatedDir(m, v); }

} // namespace

// --- 6x6 matrices -----------------------------------------------------------------------------

void Matrix6::setIdentity()
{
    *this = Matrix6{};
    block[0][0] = block[1][1] = Matrix3::identity();
}

// @func 0x00ABC8D8 hkMatrix6::setTranspose
void Matrix6::setTranspose(const Matrix6& m)
{
    block[0][0].setTranspose(m.block[0][0]);
    block[0][1].setTranspose(m.block[1][0]);
    block[1][0].setTranspose(m.block[0][1]);
    block[1][1].setTranspose(m.block[1][1]);
}

// @func 0x00ABC964 hkVector6::setMul(hkMatrix6, hkVector6)
Vector6 operator*(const Matrix6& m, const Vector6& v)
{
    return {multiply(m.block[0][0], v.linear) + multiply(m.block[1][0], v.angular),
            multiply(m.block[0][1], v.linear) + multiply(m.block[1][1], v.angular)};
}

// @func 0x00ABCBBC hkMatrix6::setMul
void Matrix6::setMul(const Matrix6& a, const Matrix6& b)
{
    for (int column = 0; column < 2; ++column) {
        for (int row = 0; row < 2; ++row) {
            Matrix3 fromAngular;
            block[column][row].setMul(a.block[0][row], b.block[column][0]);
            fromAngular.setMul(a.block[1][row], b.block[column][1]);
            block[column][row].add(fromAngular);
        }
    }
}

// @func 0x00ABCA54 hkMatrix6::sub
void Matrix6::sub(const Matrix6& m)
{
    for (int column = 0; column < 2; ++column)
        for (int row = 0; row < 2; ++row)
            block[column][row].sub(m.block[column][row]);
}

// @func 0x00ABCFC0 hkMatrix6::setInverse
void Matrix6::setInverse(const Matrix6& m)
{
    Matrix6 rest = m;
    setIdentity();
    for (int pivot = 0; pivot < 6; ++pivot) {
        const float scale = 1.0f / rest.at(pivot, pivot);
        for (int column = 0; column < 6; ++column) {
            rest.at(pivot, column) *= scale;
            at(pivot, column) *= scale;
        }
        for (int row = 0; row < 6; ++row) {
            if (row == pivot)
                continue;
            const float factor = rest.at(row, pivot);
            for (int column = 0; column < 6; ++column) {
                rest.at(row, column) -= factor * rest.at(pivot, column);
                at(row, column) -= factor * at(pivot, column);
            }
        }
    }
}

void Matrix6::clearRow(int row, float diagonal)
{
    for (int column = 0; column < 6; ++column)
        at(row, column) = 0.0f;
    at(row, row) = diagonal;
}

// @func 0x00AA5B40 hkpSolver linear row impulse (NOTE: name not recovered)
void applyLinearImpulse(float impulse, const LinearJacobian& jacobian, ChainBody& bodyA, ChainBody& bodyB,
                        float& sumImpulse)
{
    bodyA.angularVelocity = bodyA.angularVelocity + mul(jacobian.angularA, bodyA.invInertiaAndMass) * impulse;
    bodyB.angularVelocity = bodyB.angularVelocity + mul(jacobian.angularB, bodyB.invInertiaAndMass) * impulse;
    bodyA.linearVelocity = bodyA.linearVelocity + jacobian.linear * (bodyA.invInertiaAndMass.w * impulse);
    bodyB.linearVelocity = bodyB.linearVelocity - jacobian.linear * (bodyB.invInertiaAndMass.w * impulse);
    sumImpulse += impulse;
}

// --- ball sockets -----------------------------------------------------------------------------

// @func 0x00A8FED0 hkpJacobianSchemaBuilder::buildBallSocketChain
void BallSocketChain::build(const ChainSolverParams& params, const std::vector<Link>& links,
                            const std::vector<int>& bodyIndices, const ChainBody* bodies)
{
    m_params = params;
    m_links = links;
    m_bodyIndices = bodyIndices;
    m_blocks.assign(links.size(), {});

    Matrix3 couplingToPrevious{};   // of the current link: (link - 1, link)
    for (std::size_t i = 0; i < links.size(); ++i) {
        const Link& link = links[i];
        const ChainBody& a = bodies[bodyIndices[i]];
        const ChainBody& b = bodies[bodyIndices[i + 1]];
        Block& block = m_blocks[i];

        Matrix3 diagonal{};
        for (int row = 0; row < 3; ++row) {
            for (int column = row; column < 3; ++column) {
                const LinearJacobian& r = link.rows[row];
                const LinearJacobian& c = link.rows[column];
                const float value = linearTerm(r.linear, c.linear, a) + angularTerm(r.angularA, c.angularA, a) +
                                    linearTerm(r.linear, c.linear, b) + angularTerm(r.angularB, c.angularB, b);
                element(diagonal, row, column) = element(diagonal, column, row) = value;
            }
            element(diagonal, row, row) += params.cfm;
        }

        // The shared body is this link's B and the next one's A, so the linear parts have
        // opposite signs.
        Matrix3 couplingToNext{};
        if (i + 1 < links.size())
            for (int row = 0; row < 3; ++row)
                for (int column = 0; column < 3; ++column) {
                    const LinearJacobian& next = links[i + 1].rows[column];
                    element(couplingToNext, row, column) = angularTerm(link.rows[row].angularB, next.angularA, b) -
                                                           linearTerm(link.rows[row].linear, next.linear, b);
                }

        block.lower.setTranspose(couplingToPrevious);
        if (i > 0) {
            Matrix3 eliminated;
            eliminated.setMul(block.lower, m_blocks[i - 1].upper);
            diagonal.sub(eliminated);
        }
        for (int k = 0; k < 3; ++k)
            element(diagonal, k, k) = std::max(element(diagonal, k, k), kDiagEpsilon);
        diagonal.invertSymmetric();
        block.inverseDiagonal = diagonal;
        block.upper.setMul(block.inverseDiagonal, couplingToNext);
        couplingToPrevious = couplingToNext;
    }
}

std::vector<Vector4> BallSocketChain::solve(const std::vector<Vector4>& rhs) const
{
    std::vector<Vector4> x(rhs.size());
    for (std::size_t i = 0; i < x.size(); ++i) {
        const Vector4 known = i > 0 ? multiply(m_blocks[i].lower, x[i - 1]) : Vector4{};
        x[i] = multiply(m_blocks[i].inverseDiagonal, rhs[i] - known);
    }
    for (std::size_t i = x.size(); i-- > 1;)
        x[i - 1] = x[i - 1] - multiply(m_blocks[i - 1].upper, x[i]);
    return x;
}

// --- stiff springs ----------------------------------------------------------------------------

// @func 0x00A90720 hkpJacobianSchemaBuilder::buildStiffSpringChain
void StiffSpringChain::build(const ChainSolverParams& params, const std::vector<LinearJacobian>& links,
                             const std::vector<int>& bodyIndices, const ChainBody* bodies)
{
    m_params = params;
    m_links = links;
    m_bodyIndices = bodyIndices;
    m_blocks.assign(links.size(), {});

    float coupling = 0.0f;        // to the previous link
    float previousUpper = 0.0f;
    for (std::size_t i = 0; i < links.size(); ++i) {
        const LinearJacobian& link = links[i];
        const ChainBody& a = bodies[bodyIndices[i]];
        const ChainBody& b = bodies[bodyIndices[i + 1]];
        const float diagonal = linearTerm(link.linear, link.linear, a) + angularTerm(link.angularA, link.angularA, a) +
                               linearTerm(link.linear, link.linear, b) + angularTerm(link.angularB, link.angularB, b);
        Block& block = m_blocks[i];
        block.lower = coupling;
        block.diagonal =
            std::max(diagonal + kDiagEpsilon + params.cfm - previousUpper * coupling, kDiagEpsilon);
        coupling = 0.0f;
        if (i + 1 < links.size())
            coupling = angularTerm(link.angularB, links[i + 1].angularA, b) -
                       linearTerm(link.linear, links[i + 1].linear, b);
        block.upper = previousUpper = coupling / block.diagonal;
    }
}

std::vector<float> StiffSpringChain::solve(const std::vector<float>& rhs) const
{
    std::vector<float> x(rhs.size());
    for (std::size_t i = 0; i < x.size(); ++i)
        x[i] = (rhs[i] - (i > 0 ? m_blocks[i].lower * x[i - 1] : 0.0f)) / m_blocks[i].diagonal;
    for (std::size_t i = x.size(); i-- > 1;)
        x[i - 1] -= m_blocks[i - 1].upper * x[i];
    return x;
}

// --- powered chains ---------------------------------------------------------------------------

// @func 0x00A928B0 hkpJacobianSchemaBuilder::buildPoweredChain
void PoweredChain::build(const Params& params, const std::vector<Link>& links, const std::vector<LinkMotors>& motors,
                         const std::vector<int>& bodyIndices, const ChainBody* bodies)
{
    m_params = params;
    m_links = links;
    m_motors = motors;
    m_bodyIndices = bodyIndices;
    const std::size_t numLinks = links.size();
    m_blocks.assign(numLinks, {});
    m_rhs.assign(numLinks, {});
    m_eliminated.assign(numLinks, {});
    m_impulses.assign(numLinks, {});

    // A row seen from one body: its linear and angular part.
    struct Half {
        Vector4 linear, angular;
    };
    const auto halfA = [](const Link& link, int row) {
        return row < 3 ? Half{link.linear[row].linear, link.linear[row].angularA}
                       : Half{Vector4{}, link.angular[row - 3].angularA};
    };
    const auto halfB = [](const Link& link, int row) {
        return row < 3 ? Half{link.linear[row].linear * -1.0f, link.linear[row].angularB}
                       : Half{Vector4{}, link.angular[row - 3].angularB};
    };
    const auto couple = [](const Half& p, const Half& q, const ChainBody& body) {
        return linearTerm(p.linear, q.linear, body) + angularTerm(p.angular, q.angular, body);
    };

    for (std::size_t i = 0; i < numLinks; ++i) {
        const ChainBody& a = bodies[bodyIndices[i]];
        const ChainBody& b = bodies[bodyIndices[i + 1]];
        Block& block = m_blocks[i];
        for (int row = 0; row < 6; ++row) {
            for (int column = 0; column < 6; ++column) {
                block.diagonal.at(row, column) = couple(halfA(links[i], row), halfA(links[i], column), a) +
                                                 couple(halfB(links[i], row), halfB(links[i], column), b);
                if (i + 1 < numLinks)
                    block.couplingToNext.at(row, column) =
                        couple(halfB(links[i], row), halfA(links[i + 1], column), b);
            }
            float& diagonal = block.diagonal.at(row, row);
            diagonal = row < 3 ? diagonal * params.linearCfmMul + params.linearCfmAdd
                               : diagonal * params.angularCfmMul + params.angularCfmAdd;
        }
    }
    factorize(0);
}

// A held row reads "this impulse = its limit": identity on the diagonal, nothing else.
// @func 0x00A91F68 hkpPoweredChain factorisation (NOTE: name not recovered)
void PoweredChain::factorize(int firstChanged)
{
    for (std::size_t i = std::size_t(std::max(firstChanged, 0)); i < m_blocks.size(); ++i) {
        Block& block = m_blocks[i];
        Matrix6 diagonal = block.diagonal;
        Matrix6 couplingToNext = block.couplingToNext;
        block.lower = {};
        if (i > 0)
            block.lower.setTranspose(m_blocks[i - 1].couplingToNext);
        for (int motor = 0; motor < 3; ++motor) {
            if (m_motors[i].motors[motor].limit == Limit::Free)
                continue;
            diagonal.clearRow(3 + motor, 1.0f);
            couplingToNext.clearRow(3 + motor, 0.0f);
            block.lower.clearRow(3 + motor, 0.0f);
        }
        if (i > 0) {
            Matrix6 eliminated;
            eliminated.setMul(block.lower, m_blocks[i - 1].upper);
            diagonal.sub(eliminated);
        }
        for (int row = 0; row < 6; ++row)
            diagonal.at(row, row) = std::max(diagonal.at(row, row), kDiagEpsilon);
        block.inverseDiagonal.setInverse(diagonal);
        block.upper.setMul(block.inverseDiagonal, couplingToNext);
    }
}

float PoweredChain::relativeMotion(int link, int motor, const Vector4 ChainBody::*angular,
                                   const ChainBody* bodies) const
{
    const AngularJacobian& row = m_links[std::size_t(link)].angular[motor];
    return row.angularA.dot3(bodies[m_bodyIndices[std::size_t(link)]].*angular) +
           row.angularB.dot3(bodies[m_bodyIndices[std::size_t(link) + 1]].*angular);
}

// @func 0x00A917D8 hkpPoweredChain motor right-hand side (NOTE: name not recovered)
void PoweredChain::computeMotorRhs(MotorRow row, const ChainBody* bodies, float inverseSubSteps, float deltaTime)
{
    // NOTE: the console leaves the target velocity out when it puts a single row back (it is
    // only part of the full computation, 0x00A9192C); here both agree.
    const Motor& motor = m_motors[std::size_t(row.link)].motors[row.motor];
    const float corrected = relativeMotion(row.link, row.motor, &ChainBody::sumAngularVelocity, bodies);
    const float moving = relativeMotion(row.link, row.motor, &ChainBody::angularVelocity, bodies) - corrected;
    const float wanted =
        m_links[std::size_t(row.link)].angular[row.motor].angularB.w + motor.targetVelocity * deltaTime;
    m_rhs[std::size_t(row.link)].at(3 + row.motor) =
        wanted * motor.tau - (corrected * inverseSubSteps * motor.tau + moving * motor.damping);
}

// @func 0x00A9192C hkpPoweredChain right-hand sides (NOTE: name not recovered)
void PoweredChain::computeRhs(const ChainBody* bodies, float inverseSubSteps, float deltaTime)
{
    for (int i = 0; i < int(m_links.size()); ++i) {
        const ChainBody& a = bodies[m_bodyIndices[std::size_t(i)]];
        const ChainBody& b = bodies[m_bodyIndices[std::size_t(i) + 1]];
        for (int k = 0; k < 3; ++k) {
            const LinearJacobian& row = m_links[std::size_t(i)].linear[k];
            const float corrected = row.linear.dot3(a.sumLinearVelocity - b.sumLinearVelocity) +
                                    row.angularA.dot3(a.sumAngularVelocity) + row.angularB.dot3(b.sumAngularVelocity);
            const float velocity = row.linear.dot3(a.linearVelocity - b.linearVelocity) +
                                   row.angularA.dot3(a.angularVelocity) + row.angularB.dot3(b.angularVelocity);
            m_rhs[std::size_t(i)].at(k) =
                row.rhs() * m_params.tau -
                (corrected * inverseSubSteps * m_params.tau + (velocity - corrected) * m_params.damping);
            computeMotorRhs({i, k}, bodies, inverseSubSteps, deltaTime);
        }
    }
}

// @func 0x00A90B10 hkpPoweredChain held motor right-hand side (NOTE: name not recovered)
void PoweredChain::holdMotorRow(MotorRow row)
{
    const Motor& motor = m_motors[std::size_t(row.link)].motors[row.motor];
    m_rhs[std::size_t(row.link)].at(3 + row.motor) =
        motor.limit == Limit::AtMaximum ? motor.maxImpulse : motor.minImpulse;
}

// @func 0x00A909D8 hkpPoweredChain forward substitution (NOTE: name not recovered)
void PoweredChain::solveForward()
{
    for (std::size_t i = 0; i < m_blocks.size(); ++i) {
        Vector6 rest = m_rhs[i];
        if (i > 0)
            rest = rest - m_blocks[i].lower * m_eliminated[i - 1];
        m_eliminated[i] = m_blocks[i].inverseDiagonal * rest;
    }
}

void PoweredChain::solveBackward()
{
    for (std::size_t i = m_blocks.size(); i-- > 0;) {
        m_impulses[i] = m_eliminated[i];
        if (i + 1 < m_blocks.size())
            m_impulses[i] = m_impulses[i] - m_blocks[i].upper * m_impulses[i + 1];
    }
}

// @func 0x00A90B98 hkpPoweredChain back substitution, worst motor (NOTE: name not recovered)
PoweredChain::MotorRow PoweredChain::solveBackwardAndHoldWorst()
{
    constexpr float kTolerance = 1.05f;
    MotorRow worst;
    float worstExcess = 0.0f;
    solveBackward();
    for (int i = int(m_blocks.size()) - 1; i >= 0; --i) {
        Vector6& impulse = m_impulses[std::size_t(i)];
        for (int k = 0; k < 3; ++k) {
            const Motor& motor = m_motors[std::size_t(i)].motors[k];
            if (motor.limit != Limit::Free)
                continue;
            const float value = impulse.at(3 + k);
            const float excess =
                std::max(value - kTolerance * motor.maxImpulse, kTolerance * motor.minImpulse - value);
            if (excess > worstExcess) {
                worstExcess = excess;
                worst = {i, k};
            }
        }
    }
    if (worst) {
        Motor& motor = m_motors[std::size_t(worst.link)].motors[worst.motor];
        const float value = m_impulses[std::size_t(worst.link)].at(3 + worst.motor);
        motor.limit = motor.maxImpulse < value ? Limit::AtMaximum : Limit::AtMinimum;
    }
    return worst;
}

// NOTE: like computeMotorRhs, this compares with the motor's full target; the console leaves
// the target velocity out here too.
// @func 0x00A90E90 hkpPoweredChain motor release (NOTE: name not recovered)
PoweredChain::MotorRow PoweredChain::releaseMostOverdriven(const ChainBody* bodies, float inverseSubSteps,
                                                           float deltaTime)
{
    MotorRow best;
    float bestExcess = 0.0f;
    const int numLinks = int(m_blocks.size());
    for (int i = numLinks - 1; i >= 0; --i) {
        bool anyHeld = false;
        for (const Motor& motor : m_motors[std::size_t(i)].motors)
            anyHeld |= motor.limit != Limit::Free;
        if (!anyHeld)
            continue;
        // The velocities the present impulses give this link's rows.
        Vector6 given = m_blocks[std::size_t(i)].diagonal * m_impulses[std::size_t(i)];
        if (i + 1 < numLinks)
            given = given + m_blocks[std::size_t(i)].couplingToNext * m_impulses[std::size_t(i) + 1];
        if (i > 0) {
            Matrix6 couplingToPrevious;
            couplingToPrevious.setTranspose(m_blocks[std::size_t(i) - 1].couplingToNext);
            given = given + couplingToPrevious * m_impulses[std::size_t(i) - 1];
        }
        for (int k = 0; k < 3; ++k) {
            const Limit limit = m_motors[std::size_t(i)].motors[k].limit;
            if (limit == Limit::Free)
                continue;
            float& slot = m_rhs[std::size_t(i)].at(3 + k);
            const float held = slot;
            computeMotorRhs({i, k}, bodies, inverseSubSteps, deltaTime);
            const float wanted = slot;
            slot = held;
            // At its maximum the motor falls short of its target; when it goes past it, less
            // impulse would do (and the other way round at the minimum).
            const float excess =
                limit == Limit::AtMaximum ? given.at(3 + k) - wanted : wanted - given.at(3 + k);
            if (excess > bestExcess) {
                bestExcess = excess;
                best = {i, k};
            }
        }
    }
    if (best)
        m_motors[std::size_t(best.link)].motors[best.motor].limit = Limit::Free;
    return best;
}

const std::vector<Vector6>& PoweredChain::solve(const ChainBody* bodies, float inverseSubSteps, float deltaTime,
                                                int maxIterations)
{
    computeRhs(bodies, inverseSubSteps, deltaTime);
    for (int i = 0; i < int(m_links.size()); ++i)
        for (int k = 0; k < 3; ++k)
            if (m_motors[std::size_t(i)].motors[k].limit != Limit::Free)
                holdMotorRow({i, k});
    // First the motors that were held before and need not be now, then the ones that reach a limit.
    int changesLeft = maxIterations;
    for (;;) {
        solveForward();
        solveBackward();
        const MotorRow freed = releaseMostOverdriven(bodies, inverseSubSteps, deltaTime);
        if (!freed)
            break;
        factorize(freed.link);
        computeMotorRhs(freed, bodies, inverseSubSteps, deltaTime);
        if (--changesLeft < 0)
            break;
    }
    for (;;) {
        solveForward();
        const MotorRow held = solveBackwardAndHoldWorst();
        if (!held)
            break;
        factorize(held.link);
        holdMotorRow(held);
        if (--changesLeft < 0) {
            solveForward();
            solveBackward();
            break;
        }
    }
    return m_impulses;
}

// --- from the constraint data --------------------------------------------------------------------

namespace {

std::vector<ChainBody> accumulatorsOf(const ChainBodies& bodies)
{
    std::vector<ChainBody> out(bodies.motions.size());
    for (std::size_t i = 0; i < out.size(); ++i)
        out[i].invInertiaAndMass = bodies.motions[i].invInertiaAndMass;
    return out;
}

// 0, 1, 2 ...: the chain's bodies in order.
std::vector<int> bodyOrder(const ChainBodies& bodies)
{
    std::vector<int> order(bodies.motions.size());
    for (std::size_t i = 0; i < order.size(); ++i)
        order[i] = int(i);
    return order;
}

// The step values for link i. Chains are not softened by the virtual mass factor.
SchemaBuildInfo infoOfLink(const SchemaBuildInfo& info, const ChainBodies& bodies, std::size_t i)
{
    SchemaBuildInfo out = info;
    out.virtMassFactor = 1.0f;
    out.bodyA = &bodies.motions[i];
    out.bodyB = &bodies.motions[i + 1];
    return out;
}

constexpr std::uint8_t kChainResultStride = 8;

Quaternion times(const Quaternion& a, const Quaternion& b)
{
    Quaternion product;
    product.vec = a.vec.cross(b.vec) + b.vec * a.vec.w + a.vec * b.vec.w;
    product.vec.w = a.vec.w * b.vec.w - a.vec.dot3(b.vec);
    return product;
}

// How far `frame` is turned from `target`, the short way round: twice the imaginary part of
// the difference, about the axes of the target (for small angles those of the frame too).
Vector4 rotationError(const Quaternion& target, const Quaternion& frame)
{
    Vector4 v = (frame.vec.cross(target.vec) + frame.vec * target.vec.w - target.vec * frame.vec.w) * 2.0f;
    v.w = 0.0f;
    return frame.vec.dot4(target.vec) < 0.0f ? v * -1.0f : v;
}

} // namespace

// @func 0x00911728 hkpBallSocketChainData::buildJacobian
void buildBallSocketChain(const std::vector<BallSocketChainLink>& links, const ChainSolverParams& params,
                          const ChainBodies& bodies, const SchemaBuildInfo& info, SchemaStream& stream,
                          BallSocketChain& chain)
{
    writeHeaderSchema(info, nullptr, kChainResultStride, stream);
    std::vector<BallSocketChain::Link> rows(links.size());
    for (std::size_t i = 0; i < links.size(); ++i)
        buildBallSocketJacobian(transformedPos(bodies.transforms[i], links[i].pivotInA),
                                transformedPos(bodies.transforms[i + 1], links[i].pivotInB),
                                infoOfLink(info, bodies, i), rows[i].rows);
    chain.build(params, rows, bodyOrder(bodies), accumulatorsOf(bodies).data());
    chain.m_solverSlots = bodies.solverSlots;
    stream.append(SchemaType::BallSocketChain, ChainRecord<BallSocketChain>{&chain});
}

// @func 0x00913684 hkpStiffSpringChainData::buildJacobian
void buildStiffSpringChain(const std::vector<StiffSpringChainLink>& links, const ChainSolverParams& params,
                           const ChainBodies& bodies, const SchemaBuildInfo& info, SchemaStream& stream,
                           StiffSpringChain& chain)
{
    writeHeaderSchema(info, nullptr, kChainResultStride, stream);
    std::vector<LinearJacobian> rows(links.size());
    for (std::size_t i = 0; i < links.size(); ++i) {
        const Vector4 pivotA = transformedPos(bodies.transforms[i], links[i].pivotInA);
        const Vector4 between = pivotA - transformedPos(bodies.transforms[i + 1], links[i].pivotInB);
        const float length = std::sqrt(between.lengthSquared3());
        // Pivots on top of each other are pushed apart along x.
        const Vector4 direction = length > 0.0f ? between * (1.0f / length) : Vector4{1.0f, 0.0f, 0.0f, 0.0f};
        buildLinearJacobian(pivotA, direction, links[i].springLength - length, infoOfLink(info, bodies, i), rows[i]);
    }
    chain.build(params, rows, bodyOrder(bodies), accumulatorsOf(bodies).data());
    chain.m_solverSlots = bodies.solverSlots;
    stream.append(SchemaType::StiffSpringChain, ChainRecord<StiffSpringChain>{&chain});
}

// @func 0x00912498 hkpPoweredChainData::buildJacobian
void buildPoweredChain(const std::vector<PoweredChainLink>& links, const PoweredChain::Params& params,
                       float maxErrorDistance, const ChainBodies& bodies, const SchemaBuildInfo& info,
                       PoweredChainRuntime& runtime, SchemaStream& stream, PoweredChain& chain)
{
    writeHeaderSchema(info, nullptr, kChainResultStride, stream);
    runtime.limits.resize(links.size() * 3, PoweredChain::Limit::Free);
    runtime.previousTargets.resize(links.size(), Quaternion{Vector4{}});
    runtime.previousErrors.resize(links.size() * 3, 0.0f);

    std::vector<PoweredChain::Link> rows(links.size());
    std::vector<PoweredChain::LinkMotors> motors(links.size());
    for (std::size_t i = 0; i < links.size(); ++i) {
        const PoweredChainLink& link = links[i];
        const Transform& bodyA = bodies.transforms[i];
        const Transform& bodyB = bodies.transforms[i + 1];
        const SchemaBuildInfo linkInfo = infoOfLink(info, bodies, i);
        buildLimitedBallSocketJacobian(transformedPos(bodyA, link.pivotInA), transformedPos(bodyB, link.pivotInB),
                                       maxErrorDistance, linkInfo, rows[i].linear);

        // How far the joint frame is from the target now, and how far the target moved since
        // the last step.
        Quaternion follower = quaternionFromRotation(bodyB.rotation);
        Quaternion leader = quaternionFromRotation(bodyA.rotation);
        if (link.switchBodies)
            std::swap(follower, leader);
        const Quaternion frame = times(follower, link.bTc);
        Quaternion previousTarget = runtime.previousTargets[i];
        if (previousTarget.vec.dot4(previousTarget.vec) == 0.0f)
            previousTarget = link.aTc;
        runtime.previousTargets[i] = link.aTc;
        Vector4 error = rotationError(times(leader, link.aTc), frame);
        Vector4 deltaTarget = rotationError(times(leader, previousTarget), frame) - error;
        if (link.switchBodies) {
            error = error * -1.0f;
            deltaTarget = deltaTarget * -1.0f;
        }

        Rotation axes;
        axes.set(frame);
        for (int k = 0; k < 3; ++k) {
            MotorSolverInput input;
            input.effectiveMass = buildAngularJacobian(axes.col[k], linkInfo, rows[i].angular[k]);
            input.subStepDeltaTime = info.subStepDeltaTime;
            input.frameDeltaTime = info.frameDeltaTime;
            input.frameInvDeltaTime = info.frameInvDeltaTime;
            input.previousError = runtime.previousErrors[i * 3 + std::size_t(k)];
            input.deltaTarget = (&deltaTarget.x)[k];
            input.positionError = (&error.x)[k];
            MotorSolverParams out;
            convertMotorToSolverParams(*link.motors[k], input, out);

            PoweredChain::Motor& motor = motors[i].motors[k];
            motor.maxImpulse = out.maxForce * info.deltaTime;
            motor.minImpulse = out.minForce * info.deltaTime;
            motor.targetVelocity = out.targetVelocity;
            motor.tau = out.tau;
            motor.damping = out.damping;
            motor.limit = runtime.limits[i * 3 + std::size_t(k)];
            rows[i].angular[k].angularB.w = out.error * info.errorFactor;
        }
    }
    chain.build(params, rows, motors, bodyOrder(bodies), accumulatorsOf(bodies).data());
    chain.m_solverSlots = bodies.solverSlots;
    stream.append(SchemaType::PoweredChain, ChainRecord<PoweredChain>{&chain});
}

} // namespace hk::solver

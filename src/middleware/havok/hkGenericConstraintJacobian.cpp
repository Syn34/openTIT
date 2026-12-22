// hkpGenericConstraintData: a constraint put together at run time as a list of commands. The
// commands run on a small workspace - a pivot and a basis per body and three directions - and
// each one that constrains something writes its solver rows.
#include <cmath>

#include "middleware/havok/hkConstraintJacobians.h"
#include "middleware/havok/hkConstraintMotors.h"
#include "middleware/havok/hkFastMath.h"

namespace hk::solver {

using constraint::GenericConstraintData;
using constraint::GenericConstraintScheme;
using Command = GenericConstraintScheme::Command;

namespace {

constexpr float kTwoPi = 6.28318531f;
constexpr float kPi = constraint::kPi;
constexpr float kLimitTau = 0.5f;

Vector4 negated(const Vector4& v) { return {-v.x, -v.y, -v.z, 0.0f}; }

class SchemeRunner {
public:
    SchemeRunner(GenericConstraintScheme& scheme, const SchemaBuildInfo& info, SolverResult* results,
                 SchemaStream& stream)
        : m_scheme(scheme), m_originalInfo(info), m_info(info), m_results(results), m_stream(stream)
    {
        m_work.transformA = info.transformA;
        m_work.transformB = info.transformB;
    }

    void run()
    {
        for (;;) {
            const auto command = Command(nextWord());
            if (command == Command::End)
                return;
            execute(command);
        }
    }

private:
    int nextWord() { return m_scheme.commands[m_nextCommand++]; }
    Vector4& nextData() { return m_scheme.data[m_nextData++]; }
    void nextBasis(const Transform& body, Matrix3& basis)
    {
        for (Vector4& column : basis.col)
            column = body.rotation.multiply(nextData());
    }

    // The angle of B's basis about the common axis, against A's.
    float angleAbout(int axis, float sign) const
    {
        const Vector4& zeroA = m_work.basisA.col[(axis + 1) % 3];
        return fastAtan2(sign * m_work.basisB.col[(axis + 2) % 3].dot3(zeroA),
                         sign * m_work.basisB.col[(axis + 1) % 3].dot3(zeroA));
    }

    MotorSolverParams askMotor(const ConstraintMotor& motor, float effectiveMass, float positionError) const
    {
        MotorSolverInput input;
        input.effectiveMass = effectiveMass;
        input.subStepDeltaTime = m_info.subStepDeltaTime;
        input.frameDeltaTime = m_info.frameDeltaTime;
        input.frameInvDeltaTime = m_info.frameInvDeltaTime;
        input.previousError = m_results[m_work.numResults].internalSolverData;
        input.positionError = positionError;
        MotorSolverParams params;
        convertMotorToSolverParams(motor, input, params);
        return params;
    }

    void execute(Command command);
    void angularMotor();
    void linearMotor();
    void angularLimit();

    GenericConstraintScheme& m_scheme;
    const SchemaBuildInfo& m_originalInfo;
    SchemaBuildInfo m_info;      // with the strength the scheme asks for
    SolverResult* m_results;
    SchemaStream& m_stream;
    GenericConstraintWorkspace m_work;
    std::size_t m_nextCommand = 0;
    std::size_t m_nextData = 0;
    std::size_t m_nextModifier = 0;
};

// Turns about an axis towards the angle zero, counting whole turns. Data: motor index, the
// last angle, the turns so far.
void SchemeRunner::angularMotor()
{
    const int axis = nextWord();
    Vector4& state = nextData();
    const float angle = angleAbout(axis, -1.0f) + kPi;   // 0 .. 2 pi, pi when the bases agree
    if (angle - state.y < -kPi)
        state.z += 1.0f;
    else if (angle - state.y > kPi)
        state.z -= 1.0f;
    state.y = angle;
    state.w = 0.0f;
    if (const ConstraintMotor* motor = m_scheme.motor(int(state.x))) {
        AngularJacobian row;
        const float mass = buildAngularJacobian(m_work.basisA.col[axis], m_info, row);
        writeAngularMotorSchema(askMotor(*motor, mass, -(state.z * kTwoPi + angle)), m_info, row, m_stream);
    }
    ++m_work.numResults;
}

// Pulls the pivots together along a direction. Data: motor index.
void SchemeRunner::linearMotor()
{
    const Vector4& direction = m_work.linearDofs[nextWord()];
    const Vector4& data = nextData();
    if (const ConstraintMotor* motor = m_scheme.motor(int(data.x))) {
        LinearJacobian row;
        const float mass = buildLinearJacobianWithEffectiveMass(direction, m_work.pivotB, m_info, row);
        const float separation = direction.dot3(m_work.pivotA - m_work.pivotB);
        writeLinearMotorSchema(askMotor(*motor, mass, -separation), m_info, row, m_stream);
    }
    ++m_work.numResults;
}

// Data: smallest and greatest angle, the last angle. An angle that crosses half a turn goes on
// from the last one instead of changing sign.
void SchemeRunner::angularLimit()
{
    const int axis = nextWord();
    Vector4& limit = nextData();
    float angle = angleAbout(axis, 1.0f);
    const float last = limit.z;
    if (angle < 0.0f && last > 0.0f && last - angle > kPi)
        angle += kTwoPi;
    else if (angle > 0.0f && last < 0.0f && angle - last > kPi)
        angle -= kTwoPi;
    limit.z = angle;
    writeAngularLimitSchema(m_work.basisA.col[axis], limit.x, limit.y, angle, kLimitTau, m_info, m_stream);
    ++m_work.numResults;
}

void SchemeRunner::execute(Command command)
{
    GenericConstraintWorkspace& w = m_work;
    const Vector4* a = w.basisA.col;
    const Vector4* b = w.basisB.col;
    const auto toWorld = [](const Transform& body, const Vector4& local) {
        return body.rotation.multiply(local) + body.translation;
    };
    switch (command) {
    case Command::End:
        return;
    case Command::SetPivotA: w.pivotA = toWorld(*w.transformA, nextData()); return;
    case Command::SetPivotB: w.pivotB = toWorld(*w.transformB, nextData()); return;
    case Command::SetLinearDofA: w.linearDofs[nextWord()] = w.transformA->rotation.multiply(nextData()); return;
    case Command::SetLinearDofB: w.linearDofs[nextWord()] = w.transformB->rotation.multiply(nextData()); return;
    case Command::SetLinearDofWorld: w.linearDofs[nextWord()] = nextData(); return;
    case Command::ConstrainLinearDof:
        writeLinearSchema(w.pivotA, w.pivotB, w.linearDofs[nextWord()], m_info, m_stream);
        ++w.numResults;
        return;
    case Command::ConstrainAllLinear: {
        static const Vector4 kAxes[3] = {{1.0f, 0.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 1.0f, 0.0f}};
        for (const Vector4& axis : kAxes)
            writeLinearSchema(w.pivotA, w.pivotB, axis, m_info, m_stream);
        w.numResults += 3;
        return;
    }
    case Command::SetAngularBasisA: nextBasis(*w.transformA, w.basisA); return;
    case Command::SetAngularBasisB: nextBasis(*w.transformB, w.basisB); return;
    case Command::SetAngularBasisABodyFrame: w.basisA = w.transformA->rotation; return;
    case Command::SetAngularBasisBBodyFrame: w.basisB = w.transformB->rotation; return;
    case Command::ConstrainToAngularDof: {
        const int freeAxis = nextWord();
        const Vector4& side1 = a[(freeAxis + 1) % 3];
        const Vector4& side2 = a[(freeAxis + 2) % 3];
        writeAngularSchema(side2, side1, b[freeAxis], m_info, m_stream);
        writeAngularSchema(negated(side1), side2, b[freeAxis], m_info, m_stream);
        w.numResults += 2;
        return;
    }
    case Command::ConstrainAllAngular:
        writeAngularSchema(a[0], a[2], b[1], m_info, m_stream);
        writeAngularSchema(a[1], a[0], b[2], m_info, m_stream);
        writeAngularSchema(a[2], a[1], b[0], m_info, m_stream);
        w.numResults += 3;
        return;
    case Command::AngularMotor: return angularMotor();
    case Command::LinearMotor: return linearMotor();
    case Command::LinearLimit: {
        const Vector4& direction = w.linearDofs[nextWord()];
        const Vector4& limit = nextData();
        writeLinearLimitSchema(w.pivotA, w.pivotB, direction, limit.x, limit.y, m_info, m_stream);
        ++w.numResults;
        return;
    }
    case Command::AngularLimit: return angularLimit();
    case Command::ConeLimit: {
        // The limits are for the cosine of the angle between the two axes.
        const int axis = nextWord();
        const Vector4& limit = nextData();
        const Vector4 normal = a[axis].cross(b[axis]);
        const float lengthSquared = normal.lengthSquared3();
        if (lengthSquared <= 1.1920929e-7f)
            return;   // NOTE: leaves the solver result out as well
        writeAngularLimitSchema(normal * (1.0f / std::sqrt(lengthSquared)), limit.x, limit.y, a[axis].dot3(b[axis]),
                                kLimitTau, m_info, m_stream);
        ++w.numResults;
        return;
    }
    case Command::TwistLimit: {
        const int twist = nextWord();
        const int plane = nextWord();
        const Vector4& limit = nextData();
        Vector4 axis;
        const float angle = calcRelativeAngle(a[twist], b[twist], a[plane], b[plane], axis);
        writeAngularLimitSchema(axis, limit.x, limit.y, angle, kLimitTau, m_info, m_stream);
        ++w.numResults;
        return;
    }
    case Command::AngularFriction: {
        const int axis = nextWord();
        const float target = m_results[w.numResults].internalSolverData;
        writeAngularFrictionSchemas(&a[axis], &target, 1, nextData().x, m_info, m_stream);
        ++w.numResults;
        return;
    }
    case Command::LinearFriction: {
        const Vector4& direction = w.linearDofs[nextWord()];
        // NOTE: the console passes the difference of the pivots where the pivot belongs.
        writeLinearFrictionSchema(w.pivotA - w.pivotB, direction, m_results[w.numResults].internalSolverData,
                                  nextData().x, m_info, m_stream);
        ++w.numResults;
        return;
    }
    case Command::SetStrength: m_info.virtMassFactor *= nextData().x; return;
    case Command::RestoreStrength: m_info.virtMassFactor = m_originalInfo.virtMassFactor; return;
    case Command::RunModifier:
        m_scheme.modifiers[m_nextModifier++]->modify(w, nextWord());
        return;
    }
}

} // namespace

// @func 0x009144E0 hkpGenericConstraintData::buildJacobian
void buildGenericJacobian(GenericConstraintData& data, const SchemaBuildInfo& info, void* runtime,
                          SchemaStream& stream)
{
    writeHeaderSchema(info, runtime, sizeof(SolverResult), stream);
    SchemeRunner(data.m_scheme, info, static_cast<SolverResult*>(runtime), stream).run();
}

} // namespace hk::solver

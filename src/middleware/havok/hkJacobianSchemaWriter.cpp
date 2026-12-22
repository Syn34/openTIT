// hkpJacobianSchema writers; see hkJacobianSchemaWriter.h.
#include "middleware/havok/hkJacobianSchemaWriter.h"

#include <cmath>

#include "middleware/havok/hkConstraintMotors.h"
#include "middleware/havok/hkFastMath.h"

namespace hk::solver {

namespace {

// Keeps the effective-mass division finite for two immovable bodies (2^-23).
constexpr float kDiagEpsilon = 1.1920929e-7f;

// The vector in the frame whose columns are `m` (x * col0 + y * col1 + z * col2).
Vector4 applyColumns(const Matrix3& m, const Vector4& v)
{
    return m.col[0] * v.x + m.col[1] * v.y + m.col[2] * v.z;
}

float angularMass(const Vector4& angular, const Vector4& invInertia)
{
    return angular.x * angular.x * invInertia.x + angular.y * angular.y * invInertia.y +
           angular.z * angular.z * invInertia.z;
}

// The row for a velocity along `direction` between a point of A at `pivotA` and one of B at
// `pivotB`, without its rhs. Returns the inverse of the effective mass.
float fillLinearJacobian(const Vector4& pivotA, const Vector4& pivotB, const Vector4& direction,
                         const SchemaBuildInfo& info, float virtMassFactor, LinearJacobian& jacobian)
{
    const SchemaMotion& a = *info.bodyA;
    const SchemaMotion& b = *info.bodyB;
    jacobian.linear = direction;
    jacobian.angularA = applyColumns(a.rotation, (pivotA - a.centerOfMass).cross(direction));
    jacobian.angularB = applyColumns(b.rotation, direction.cross(pivotB - b.centerOfMass));
    const float diag = angularMass(jacobian.angularA, a.invInertiaAndMass) +
                       angularMass(jacobian.angularB, b.invInertiaAndMass) + a.invInertiaAndMass.w +
                       b.invInertiaAndMass.w + kDiagEpsilon;
    jacobian.angularB.w = diag;
    jacobian.angularA.w = virtMassFactor / diag;
    return diag;
}

const Vector4 kWorldAxes[3] = {{1.0f, 0.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 1.0f, 0.0f}};

} // namespace

// @func 0x00A8EA74 hkp1Lin2AngJacobian::setLinearJacobian (with an rhs)
void buildLinearJacobian(const Vector4& pivot, const Vector4& direction, float rhs, const SchemaBuildInfo& info,
                         LinearJacobian& jacobian)
{
    fillLinearJacobian(pivot, pivot, direction, info, info.virtMassFactor, jacobian);
    jacobian.linear.w = rhs * info.rhsFactor;
}

// @func 0x00A94CC4 hkp1Lin2AngJacobian with its effective mass (NOTE: name not recovered)
float buildLinearJacobianWithEffectiveMass(const Vector4& direction, const Vector4& pivot, const SchemaBuildInfo& info,
                                           LinearJacobian& jacobian)
{
    fillLinearJacobian(pivot, pivot, direction, info, 1.0f, jacobian);
    return jacobian.invJacDiag();
}

// @func 0x00A8900C hkpJacobianSchemaBuilder::build3dLinear (ball socket jacobians)
void buildBallSocketJacobian(const Vector4& pivotA, const Vector4& pivotB, const SchemaBuildInfo& info,
                             LinearJacobian (&jacobians)[3])
{
    for (int axis = 0; axis < 3; ++axis) {
        fillLinearJacobian(pivotA, pivotB, kWorldAxes[axis], info, info.virtMassFactor, jacobians[axis]);
        jacobians[axis].linear.w = kWorldAxes[axis].dot3(pivotB - pivotA) * info.rhsFactor;
    }
}

// @func 0x00A8F198 hkpJacobianSchemaBuilder ball socket jacobians with a limited error
void buildLimitedBallSocketJacobian(const Vector4& pivotA, const Vector4& pivotB, float maxErrorDistance,
                                    const SchemaBuildInfo& info, LinearJacobian (&jacobians)[3])
{
    buildBallSocketJacobian(pivotA, pivotB, info, jacobians);
    const Vector4 rhs{jacobians[0].rhs(), jacobians[1].rhs(), jacobians[2].rhs(), 0.0f};
    const float error = std::sqrt(rhs.lengthSquared3());
    const float maxError = maxErrorDistance * info.rhsFactor;
    if (error <= maxError)
        return;
    const float factor = std::sqrt(std::sqrt(maxError / error));
    const Vector4& comA = info.bodyA->centerOfMass;
    const Vector4& comB = info.bodyB->centerOfMass;
    buildBallSocketJacobian(comA + (pivotA - comA) * factor, comB + (pivotB - comB) * factor, info, jacobians);
    jacobians[0].linear.w = factor * rhs.x;
    jacobians[1].linear.w = factor * rhs.y;
    jacobians[2].linear.w = factor * rhs.z;
}

// @func 0x00A8FA84 hkpJacobianSchemaBuilder::build1dLinearSoft
void writeLinearSoftSchema(const LinearSoftParams& params, const SchemaBuildInfo& info, SchemaStream& stream)
{
    LinearSoftRecord record;
    fillLinearJacobian(params.pivotA, params.pivotB, params.direction, info, 1.0f, record.jacobian);
    record.jacobian.linear.w = params.direction.dot3(params.pivotB - params.pivotA) * info.rhsFactor;
    record.tau = params.tau;
    record.damping = params.damping;
    stream.append(SchemaType::LinearSoft1D, record);
}

// @func 0x00A8FCA0 hkInternalConstraintUtils::calcRelativeAngle
float calcRelativeAngle(const Vector4& twistAxisA, const Vector4& twistAxisB, const Vector4& planeAxisA,
                        const Vector4& planeAxisB, Vector4& axisOut)
{
    const Vector4 sum = twistAxisA + twistAxisB;
    const float length = std::sqrt(sum.lengthSquared3());
    axisOut = length > 1.42109e-14f ? sum * (1.0f / length) : twistAxisB;
    const Vector4 side = axisOut.cross(planeAxisA);      // a quarter turn from A's plane axis
    const Vector4 zero = side.cross(axisOut);            // A's plane axis, square to the twist
    return fastAtan2(side.dot3(planeAxisB), zero.dot3(planeAxisB));
}

// @func 0x00A8EBF8 hkpJacobianSchemaBuilder::build1dLinear (pivots)
void writeLinearSchema(const Vector4& pivotA, const Vector4& pivotB, const Vector4& direction,
                       const SchemaBuildInfo& info, SchemaStream& stream)
{
    LinearJacobian jacobian;
    buildLinearJacobian(pivotA, direction, 0.0f, info, jacobian);
    jacobian.linear.w = direction.dot3(pivotB - pivotA) * info.rhsFactor;
    stream.append(SchemaType::Linear1D, jacobian);
}

// @func 0x00A8EE3C hkpJacobianSchemaBuilder::build1dLinear (explicit rhs)
void writeLinearSchemaWithRhs(const Vector4& pivot, const Vector4& direction, float rhs,
                              const SchemaBuildInfo& info, SchemaStream& stream)
{
    LinearJacobian jacobian;
    buildLinearJacobian(pivot, direction, rhs, info, jacobian);
    stream.append(SchemaType::Linear1D, jacobian);
}

// @func 0x00A8F850 hkpJacobianSchemaBuilder::build1dLinearLimit
void writeLinearLimitSchema(const Vector4& pivotA, const Vector4& pivotB, const Vector4& direction, float minLimit,
                            float maxLimit, const SchemaBuildInfo& info, SchemaStream& stream)
{
    LinearLimitRecord record;
    buildLinearJacobian(pivotA, direction, 0.0f, info, record.jacobian);
    record.jacobian.linear.w = direction.dot3(pivotB - pivotA) * info.rhsFactor;
    record.minRhs = -info.rhsFactor * minLimit;
    record.maxRhs = -info.rhsFactor * maxLimit;
    stream.append(SchemaType::LinearLimit1D, record);
}

// @func 0x00A8EFDC hkpJacobianSchemaBuilder::build1dLinearFriction
void writeLinearFrictionSchema(const Vector4& pivot, const Vector4& direction, float targetVelocity, float maxForce,
                               const SchemaBuildInfo& info, SchemaStream& stream)
{
    LinearFrictionRecord record;
    buildLinearJacobian(pivot, direction, targetVelocity, info, record.jacobian);
    record.maxImpulse = maxForce * info.deltaTime;
    stream.append(SchemaType::LinearFriction1D, record);
}

// @func 0x00A8E8CC hkpJacobianSchemaBuilder::build1dAngular
void writeAngularSchema(const Vector4& errorA, const Vector4& axis, const Vector4& errorB,
                        const SchemaBuildInfo& info, SchemaStream& stream)
{
    const SchemaMotion& a = *info.bodyA;
    const SchemaMotion& b = *info.bodyB;
    AngularJacobian jacobian;
    jacobian.angularA = applyColumns(a.rotation, axis);
    jacobian.angularB = applyColumns(b.rotation, Vector4{-axis.x, -axis.y, -axis.z, 0.0f});
    const float diag = angularMass(jacobian.angularA, a.invInertiaAndMass) +
                       angularMass(jacobian.angularB, b.invInertiaAndMass) + kDiagEpsilon;
    jacobian.angularA.w = info.virtMassFactor / diag;
    jacobian.angularB.w = -errorA.dot3(errorB) * info.rhsFactor;
    stream.append(SchemaType::Angular1D, jacobian);
}

// @func 0x00A88DB8 hkp2AngJacobian::setAngularRhs (angular jacobian about an axis)
float buildAngularJacobian(const Vector4& axis, const SchemaBuildInfo& info, AngularJacobian& jacobian)
{
    const SchemaMotion& a = *info.bodyA;
    const SchemaMotion& b = *info.bodyB;
    jacobian.angularA = applyColumns(a.rotation, axis);
    jacobian.angularB = applyColumns(b.rotation, Vector4{-axis.x, -axis.y, -axis.z, 0.0f});
    const float invMass = 1.0f / (angularMass(jacobian.angularA, a.invInertiaAndMass) +
                                  angularMass(jacobian.angularB, b.invInertiaAndMass) + kDiagEpsilon);
    jacobian.angularA.w = invMass;
    jacobian.angularB.w = 0.0f;
    return invMass;
}

// @func 0x00A88B30 hkpJacobianSchemaBuilder::build1dAngularMotor
void writeAngularMotorSchema(const MotorSolverParams& params, const SchemaBuildInfo& info,
                             const AngularJacobian& jacobian, SchemaStream& stream)
{
    AngularMotorRecord record;
    record.jacobian = jacobian;
    record.jacobian.angularB.w = params.error * info.errorFactor;
    record.maxImpulse = params.maxForce * info.deltaTime;
    record.minImpulse = params.minForce * info.deltaTime;
    record.targetVelocity = params.targetVelocity;
    record.tau = params.tau;
    record.damping = params.damping;
    stream.append(SchemaType::AngularMotor1D, record);
}

// @func 0x00A94C58 hkpJacobianSchemaBuilder::build1dLinearMotor
void writeLinearMotorSchema(const MotorSolverParams& params, const SchemaBuildInfo& info,
                            const LinearJacobian& jacobian, SchemaStream& stream)
{
    LinearMotorRecord record;
    record.jacobian = jacobian;
    record.jacobian.linear.w = params.error * info.errorFactor;
    record.maxImpulse = params.maxForce * info.deltaTime;
    record.minImpulse = params.minForce * info.deltaTime;
    record.targetVelocity = params.targetVelocity;
    record.tau = params.tau;
    record.damping = params.damping;
    stream.append(SchemaType::LinearMotor1D, record);
}

// @func 0x00A94E50 hkpConstraintMotor to solver parameters (NOTE: name not recovered)
void convertMotorToSolverParams(const ConstraintMotor& motor, const MotorSolverInput& input, MotorSolverParams& out)
{
    motor.toSolverParams(input, out);
}

// NOTE: the console reads each axis' value from the second float of an 8-byte
// solver-result pair; here the caller passes the values directly.
// @func 0x00A88BD8 hkpJacobianSchemaBuilder::build1dAngularFriction
void writeAngularFrictionSchemas(const Vector4* axes, const float* targetVelocities, int numAxes,
                                 float maxFrictionTorque, const SchemaBuildInfo& info, SchemaStream& stream)
{
    for (int i = 0; i < numAxes; ++i) {
        AngularFrictionRecord record;
        buildAngularJacobian(axes[i], info, record.jacobian);
        record.jacobian.angularB.w = targetVelocities[i] * info.rhsFactor;
        record.maxImpulse = maxFrictionTorque * info.deltaTime;
        record.axisIndex = i;
        stream.append(SchemaType::AngularFriction1D, record);
    }
}

// @func 0x00A88EBC hkpJacobianSchemaBuilder::build1dAngularLimit
void writeAngularLimitSchema(const Vector4& axis, float minAngle, float maxAngle, float currentAngle, float tauFactor,
                             const SchemaBuildInfo& info, SchemaStream& stream)
{
    AngularLimitRecord record;
    const float invMass = buildAngularJacobian(axis, info, record.jacobian);
    record.jacobian.angularA.w = tauFactor * invMass;
    const float toVelocity = -info.errorFactor;
    record.jacobian.angularB.w = toVelocity * currentAngle;
    record.minimum = tauFactor * (toVelocity * minAngle);
    record.maximum = tauFactor * (toVelocity * maxAngle);
    record.tauFactor = tauFactor;
    stream.append(SchemaType::AngularLimit1D, record);
}

// @func 0x00A88B9C hkpJacobianSchemaBuilder::writeHeader
void writeHeaderSchema(const SchemaBuildInfo& info, void* solverResults, std::uint8_t numSolverResults,
                       SchemaStream& stream)
{
    HeaderRecord record;
    record.numSolverResults = numSolverResults;
    record.bodyAOffset = info.bodyAOffset;
    record.bodyBOffset = info.bodyBOffset;
    record.solverResults = solverResults;
    record.constraintInstance = info.constraintInstance;
    stream.append(SchemaType::Header, record);
}

// @func 0x00A8EA1C hkpJacobianSchemaBuilder::writeVectorPair
void writeVectorPairSchema(const Vector4& a, const Vector4& b, SchemaStream& stream)
{
    struct Record {
        Vector4 a, b;
    };
    stream.append(SchemaType::VectorPair, Record{a, b});
}

// @func 0x00A8EA4C hkpJacobianSchemaBuilder::writeVectorAndIndex
void writeVectorAndIndexSchema(const Vector4& v, std::int32_t index, SchemaStream& stream)
{
    struct Record {
        Vector4 v;
        std::int32_t index;
    };
    stream.append(SchemaType::VectorAndIndex, Record{v, index});
}

// @func 0x00A8E870 hkpJacobianSchemaBuilder::writeMatrixPair
void writeMatrixPairSchema(const Matrix3& a, const Matrix3& b, SchemaStream& stream)
{
    struct Record {
        Matrix3 a, b;
    };
    stream.append(SchemaType::MatrixPair, Record{a, b});
}

} // namespace hk::solver

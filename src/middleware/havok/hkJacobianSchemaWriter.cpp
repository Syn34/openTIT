// hkpJacobianSchema writers; see hkJacobianSchemaWriter.h.
#include "middleware/havok/hkJacobianSchemaWriter.h"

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

} // namespace

// @func 0x00A8EA74 hkp1Lin2AngJacobian::setLinearJacobian (with an rhs)
void buildLinearJacobian(const Vector4& pivot, const Vector4& direction, float rhs, const SchemaBuildInfo& info,
                         LinearJacobian& jacobian)
{
    const SchemaMotion& a = *info.bodyA;
    const SchemaMotion& b = *info.bodyB;
    const Vector4 armA = pivot - a.centerOfMass;
    const Vector4 armB = pivot - b.centerOfMass;

    jacobian.linear = direction;
    jacobian.angularA = applyColumns(a.rotation, armA.cross(direction));
    jacobian.angularB = applyColumns(b.rotation, direction.cross(armB));

    const float diag = angularMass(jacobian.angularA, a.invInertiaAndMass) +
                       angularMass(jacobian.angularB, b.invInertiaAndMass) + a.invInertiaAndMass.w +
                       b.invInertiaAndMass.w + kDiagEpsilon;
    jacobian.angularB.w = diag;
    jacobian.angularA.w = info.virtMassFactor / diag;
    jacobian.linear.w = rhs * info.rhsFactor;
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

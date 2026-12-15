// Constraint data constructors and pivot set-up; see hkConstraintDataLayouts.h.
#include "middleware/havok/hkConstraintDataLayouts.h"

#include <cmath>

namespace hk::constraint {

namespace {

Vector4 normalized3(const Vector4& v)
{
    const float lenSq = v.lengthSquared3();
    if (lenSq <= 0.0f)
        return {};
    return v * (1.0f / std::sqrt(lenSq));
}

Transform identityTransform()
{
    Transform t;
    static_cast<Matrix3&>(t.rotation) = Matrix3::identity();
    t.translation = {};
    return t;
}

Rotation fromColumns(const Vector4& c0, const Vector4& c1, const Vector4& c2)
{
    Rotation r;
    r.col[0] = c0;
    r.col[1] = c1;
    r.col[2] = c2;
    return r;
}

// Expresses a world-space frame and pivot in one body's local space.
void toBodySpace(Transform& out, const Transform& body, const Vector4& pivot,
                 const Rotation& worldFrame)
{
    for (int i = 0; i < 3; ++i)
        out.rotation.col[i] = rotatedInverseDir(body.rotation, worldFrame.col[i]);
    out.translation = transformedInversePos(body, pivot);
}

// Frame with the given axis first and the perpendicular second (A or B side of a hinge).
void setHingeFrame(Transform& out, const Vector4& pivot, const Vector4& axis, const Vector4& perp)
{
    const Vector4 a = normalized3(axis);
    const Vector4 p = normalized3(perp);
    out.rotation = fromColumns(a, p, a.cross(p));
    out.translation = pivot;
}

} // namespace

Rotation frameAroundAxis(const Vector4& axisIn)
{
    const Vector4 axis = normalized3(axisIn);
    // Of axis x (1,1,1) and axis x (1,0,0) take the longer one as the perpendicular.
    const Vector4 c0 = axis.cross({1.0f, 1.0f, 1.0f, 1.0f});
    const Vector4 c1 = axis.cross({1.0f, 0.0f, 0.0f, 0.0f});
    const Vector4 perp = normalized3(c1.lengthSquared3() > c0.lengthSquared3() ? c1 : c0);
    return fromColumns(axis, perp, axis.cross(perp));
}

void setPivotFramesFromWorld(SetLocalTransformsAtom& atom, const Transform& bodyA,
                             const Transform& bodyB, const Vector4& pivot,
                             const Rotation& worldFrame)
{
    toBodySpace(atom.transformA, bodyA, pivot, worldFrame);
    toBodySpace(atom.transformB, bodyB, pivot, worldFrame);
}

// --- ball and socket -----------------------------------------------------------------

// @func 0x0090C2C0 hkpBallAndSocketConstraintData::hkpBallAndSocketConstraintData
BallAndSocketData::BallAndSocketData() = default;

void BallAndSocketData::setInWorldSpace(const Transform& bodyA, const Transform& bodyB,
                                        const Vector4& pivot)
{
    m_atoms.pivots.translationA = transformedInversePos(bodyA, pivot);
    m_atoms.pivots.translationB = transformedInversePos(bodyB, pivot);
}

void BallAndSocketData::setInBodySpace(const Vector4& pivotA, const Vector4& pivotB)
{
    m_atoms.pivots.translationA = pivotA;
    m_atoms.pivots.translationB = pivotB;
}

// --- hinge ---------------------------------------------------------------------------

// @func 0x0090C7C4 hkpHingeConstraintData::hkpHingeConstraintData
HingeData::HingeData()
{
    m_atoms.transforms.transformA = identityTransform();
    m_atoms.transforms.transformB = identityTransform();
}

void HingeData::setInWorldSpace(const Transform& bodyA, const Transform& bodyB,
                                const Vector4& pivot, const Vector4& axis)
{
    setPivotFramesFromWorld(m_atoms.transforms, bodyA, bodyB, pivot, frameAroundAxis(axis));
}

void HingeData::setInBodySpace(const Vector4& pivotA, const Vector4& pivotB,
                               const Vector4& axisA, const Vector4& axisB)
{
    const Rotation frameA = frameAroundAxis(axisA);
    const Rotation frameB = frameAroundAxis(axisB);
    setHingeFrame(m_atoms.transforms.transformA, pivotA, frameA.col[0], frameA.col[1]);
    setHingeFrame(m_atoms.transforms.transformB, pivotB, frameB.col[0], frameB.col[1]);
}

// --- limited hinge -------------------------------------------------------------------

// @func 0x0090CE9C hkpLimitedHingeConstraintData::hkpLimitedHingeConstraintData
LimitedHingeData::LimitedHingeData()
{
    m_atoms.transforms.transformA = identityTransform();
    m_atoms.transforms.transformB = identityTransform();
    // The motor writes its state into the runtime after the solver results.
    m_atoms.angMotor.initializedOffset = 0x40;
    m_atoms.angMotor.previousTargetAngleOffset = 0x44;
    m_atoms.angMotor.correspondingAngLimitSolverResultOffset = 0x10;
    m_atoms.angFriction.isEnabled = 1;
    m_atoms.angFriction.numFrictionAxes = 1;
}

// @func 0x0090CC18 hkpLimitedHingeConstraintData::setInWorldSpace
void LimitedHingeData::setInWorldSpace(const Transform& bodyA, const Transform& bodyB,
                                       const Vector4& pivot, const Vector4& axis)
{
    setPivotFramesFromWorld(m_atoms.transforms, bodyA, bodyB, pivot, frameAroundAxis(axis));
}

void LimitedHingeData::setInBodySpace(const Vector4& pivotA, const Vector4& pivotB,
                                      const Vector4& axisA, const Vector4& axisB,
                                      const Vector4& perpA, const Vector4& perpB)
{
    setHingeFrame(m_atoms.transforms.transformA, pivotA, axisA, perpA);
    setHingeFrame(m_atoms.transforms.transformB, pivotB, axisB, perpB);
}

// --- point to plane, prismatic, stiff spring -------------------------------------------

// @func 0x0090F498 hkpPointToPlaneConstraintData::hkpPointToPlaneConstraintData
PointToPlaneData::PointToPlaneData()
{
    m_atoms.transforms.transformA = identityTransform();
    m_atoms.transforms.transformB = identityTransform();
}

// @func 0x0090F6F4 hkpPrismaticConstraintData::hkpPrismaticConstraintData
PrismaticData::PrismaticData()
{
    m_atoms.transforms.transformA = identityTransform();
    m_atoms.transforms.transformB = identityTransform();
    m_atoms.motor.initializedOffset = 0x40;
    m_atoms.motor.previousTargetPositionOffset = 0x44;
    m_atoms.lin0.axisIndex = 1;
    m_atoms.lin1.axisIndex = 2;
}

// @func 0x00910380 hkpStiffSpringConstraintData::hkpStiffSpringConstraintData
StiffSpringData::StiffSpringData() = default;

// --- ragdoll -------------------------------------------------------------------------

// @func 0x0090FD60 hkpRagdollConstraintData::hkpRagdollConstraintData
RagdollData::RagdollData()
{
    m_atoms.transforms.transformA = identityTransform();
    m_atoms.transforms.transformB = identityTransform();
    m_atoms.ragdollMotors.initializedOffset = 0x60;
    m_atoms.ragdollMotors.previousTargetAnglesOffset = 0x64;
    m_atoms.angFriction.numFrictionAxes = 3;

    // Cone around the twist axis (stabilised: the angle offset lives in the runtime).
    m_atoms.coneLimit.memOffsetToAngleOffset = 0x60;
    m_atoms.coneLimit.minAngle = -100.0f;
    m_atoms.coneLimit.maxAngle = 1.0f;

    // The plane limits measure from the plane axis of B.
    m_atoms.planesLimit.refAxisInB = 1;
    m_atoms.planesLimit.angleMeasurementMode = 1;
    m_atoms.planesLimit.minAngle = -0.1f;
    m_atoms.planesLimit.maxAngle = 0.1f;
}

// --- wheel ---------------------------------------------------------------------------

// @func 0x00910638 hkpWheelConstraintData::hkpWheelConstraintData
WheelData::WheelData()
{
    m_atoms.suspensionBase.transformA = identityTransform();
    m_atoms.suspensionBase.transformB = identityTransform();
    m_atoms.lin0Limit.min = -0.5f;
    m_atoms.lin0Limit.max = 0.5f;
    m_atoms.lin1.axisIndex = 1;
    m_atoms.lin2.axisIndex = 2;
    static_cast<Matrix3&>(m_atoms.steeringBase.rotationA) = Matrix3::identity();
    static_cast<Matrix3&>(m_atoms.steeringBase.rotationB) = Matrix3::identity();
}

// --- bridge atom and point to path -------------------------------------------------------

// @func 0x0090B730 hkpConstraintData::buildJacobianCallback
void buildJacobianCallback(ConstraintDataBase* data, const void* params, void* out)
{
    data->buildJacobian(params, out);
}

// @func 0x0090B770 hkpBridgeConstraintAtom::init
void BridgeAtom::init(ConstraintDataBase* data)
{
    buildJacobianFunc = &buildJacobianCallback;
    constraintData = data;
}

// @func 0x0090EBDC hkpPointToPathConstraintData::hkpPointToPathConstraintData
PointToPathData::PointToPathData()
{
    m_transformOSA = identityTransform();
    m_transformB = identityTransform();
    m_atoms.init(this);
}

// @func 0x0090EA98 hkpPointToPathConstraintData::setInBodySpace
void PointToPathData::setInBodySpace(const Vector4& pivotA, const Vector4& pivotB,
                                     ReferencedObject* path)
{
    if (path)
        path->addReference();
    if (m_path)
        m_path->removeReference();
    m_path = path;
    m_transformOSA = identityTransform();
    m_transformB = identityTransform();
    m_transformOSA.translation = pivotA;
    m_transformB.translation = pivotB;
}

} // namespace hk::constraint

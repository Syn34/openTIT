#include "middleware/havok/hkConstraintData.h"

namespace hk {

// NOTE: virtual slot -> method names follow the Havok 2011 hkpConstraintData interface
// order; the binary only gives the class names (RTTI) and the slot numbers.

// @func 0x0090C168 hkpBallAndSocketConstraintData::setMaximumLinearImpulse
// @func 0x0090C5E4 hkpHingeConstraintData::setMaximumLinearImpulse
// @func 0x0090C984 hkpLimitedHingeConstraintData::setMaximumLinearImpulse
// @func 0x0090FB30 hkpRagdollConstraintData::setMaximumLinearImpulse
void BallSocketConstraintBase::setMaximumLinearImpulse(float maxImpulse) { m_settings.maxImpulse = maxImpulse; }

// @func 0x0090C170 hkpBallAndSocketConstraintData::getMaximumLinearImpulse
// @func 0x0090C5EC hkpHingeConstraintData::getMaximumLinearImpulse
// @func 0x0090C98C hkpLimitedHingeConstraintData::getMaximumLinearImpulse
// @func 0x0090FB38 hkpRagdollConstraintData::getMaximumLinearImpulse
float BallSocketConstraintBase::getMaximumLinearImpulse() const { return m_settings.maxImpulse; }

// @func 0x0090C1D8 hkpBallAndSocketConstraintData::getInertiaStabilizationFactor
// @func 0x0090C644 hkpHingeConstraintData::getInertiaStabilizationFactor
// @func 0x0090C9CC hkpLimitedHingeConstraintData::getInertiaStabilizationFactor
// @func 0x0090FBB0 hkpRagdollConstraintData::getInertiaStabilizationFactor
Result BallSocketConstraintBase::getInertiaStabilizationFactor(float& factorOut) const
{
    factorOut = m_settings.inertiaStabilizationFactor;
    return Result::Success;
}

// @func 0x0090C178 hkpBallAndSocketConstraintData::setBodyToNotify
// @func 0x0090C5F4 hkpHingeConstraintData::setBodyToNotify
// @func 0x0090C994 hkpLimitedHingeConstraintData::setBodyToNotify
// @func 0x0090FB40 hkpRagdollConstraintData::setBodyToNotify
void BallSocketConstraintBase::setBodyToNotify(int bodyIndex)
{
    m_settings.bodiesToNotify = static_cast<std::uint8_t>(1u << bodyIndex);
}

// @func 0x0090C188 hkpBallAndSocketConstraintData::getNotifiedBodyIndex
// @func 0x0090C604 hkpHingeConstraintData::getNotifiedBodyIndex
// @func 0x0090C9A4 hkpLimitedHingeConstraintData::getNotifiedBodyIndex
// @func 0x0090FB50 hkpRagdollConstraintData::getNotifiedBodyIndex
std::uint8_t BallSocketConstraintBase::getNotifiedBodyIndex() const
{
    // Bit 0 = body A, bit 1 = body B: the index of the notified body is the mask >> 1.
    return static_cast<std::uint8_t>(m_settings.bodiesToNotify >> 1);
}

namespace {
void setInfo(ConstraintRuntimeInfo& out, int runtimeBytes, int solverResults)
{
    out.sizeOfExternalRuntime = runtimeBytes;
    out.numSolverResults = solverResults;
}
} // namespace

// @func 0x0090C9B0 hkpLimitedHingeConstraintData::getRuntimeInfo
void LimitedHingeConstraintData::getRuntimeInfo(bool, ConstraintRuntimeInfo& out) const { setInfo(out, 0x50, 8); }
// @func 0x0090FB5C hkpRagdollConstraintData::getRuntimeInfo
void RagdollConstraintData::getRuntimeInfo(bool, ConstraintRuntimeInfo& out) const { setInfo(out, 0x80, 12); }
// @func 0x0090C404 hkpCogWheelConstraintData::getRuntimeInfo
void CogWheelConstraintData::getRuntimeInfo(bool, ConstraintRuntimeInfo& out) const { setInfo(out, 0x20, 1); }
// @func 0x0090E9E0 hkpPointToPathConstraintData::getRuntimeInfo
void PointToPathConstraintData::getRuntimeInfo(bool, ConstraintRuntimeInfo& out) const { setInfo(out, 0x3C, 7); }
// @func 0x0090F5F4 hkpPrismaticConstraintData::getRuntimeInfo
void PrismaticConstraintData::getRuntimeInfo(bool, ConstraintRuntimeInfo& out) const { setInfo(out, 0x48, 8); }
// @func 0x0090F964 hkpRackAndPinionConstraintData::getRuntimeInfo
void RackAndPinionConstraintData::getRuntimeInfo(bool, ConstraintRuntimeInfo& out) const { setInfo(out, 0x14, 1); }
// @func 0x00911E00 hkpHingeLimitsData::getRuntimeInfo
void HingeLimitsData::getRuntimeInfo(bool, ConstraintRuntimeInfo& out) const { setInfo(out, 0x1C, 3); }
// @func 0x009132A8 hkpRagdollLimitsData::getRuntimeInfo
void RagdollLimitsData::getRuntimeInfo(bool, ConstraintRuntimeInfo& out) const { setInfo(out, 0x1C, 3); }
// Contacts keep their solver results in the contact manager, so nothing is needed here.
// @func 0x0097EBA8 hkpSimpleContactConstraintData::getRuntimeInfo
void SimpleContactConstraintData::getRuntimeInfo(bool, ConstraintRuntimeInfo& out) const { setInfo(out, 0, 0); }

// @func 0x00913F58 hkpGenericConstraintData::getRuntimeInfo
void GenericConstraintData::getRuntimeInfo(bool, ConstraintRuntimeInfo& out) const
{
    setInfo(out, numSolverResults * kSolverResultsSize, numSolverResults);
}

// @func 0x00910874 hkpBreakableConstraintData::getRuntimeInfo
void BreakableConstraintData::getRuntimeInfo(bool, ConstraintRuntimeInfo& out) const
{
    setInfo(out, childRuntimeSize + kOwnRuntimeSize, childNumSolverResults);
}

// @func 0x009797B0 hkpSimpleConstraintContactMgr::getConstraintInstance
ConstraintInstance* SimpleConstraintContactMgr::getConstraintInstance()
{
    return reinterpret_cast<ConstraintInstance*>(m_constraint);
}

// @func 0x009797BC hkpSimpleConstraintContactMgr::getConstraintInstance_const
const ConstraintInstance* SimpleConstraintContactMgr::getConstraintInstance() const
{
    return reinterpret_cast<const ConstraintInstance*>(m_constraint);
}

} // namespace hk

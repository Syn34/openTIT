#include "middleware/havok/hkConstraintData.h"

#include <cstring>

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
namespace {
void setAtoms(ConstraintInfo& info, const BridgeAtomsBlock& atoms)
{
    info.atoms = &atoms;
    info.sizeOfAllAtoms = int(sizeof(BridgeAtomsBlock));
}
} // namespace

// @func 0x0090EA60 hkpPointToPathConstraintData::getConstraintInfo
void PointToPathConstraintAtoms::getConstraintInfo(ConstraintInfo& info) const
{
    setAtoms(info, atoms);
    info.maxSizeOfSchema = 0;
    info.sizeOfSchemas = 0x180;
    info.numSolverResults = 7;
    info.numSolverElemTemps = 8;
}

// Each link needs a 0x50-byte schema, plus one for the chain header.
// @func 0x00913620 hkpStiffSpringChainData::getConstraintInfo
void StiffSpringChainAtoms::getConstraintInfo(ConstraintInfo& info) const
{
    setAtoms(info, atoms);
    const int n = numConstraintInfos;
    info.maxSizeOfSchema = 0;
    info.sizeOfSchemas = n * 0x50 + 0x50;
    info.numSolverResults = n;
    info.numSolverElemTemps = n;
}

namespace {
int alignedSchema(int bytes) { return ((bytes + 0x43) & ~0xF) + 0x10; }
} // namespace

// @func 0x00911664 hkpBallSocketChainData::getConstraintInfo
void BallSocketChainAtoms::getConstraintInfo(ConstraintInfo& info) const
{
    setAtoms(info, atoms);
    const int n = numConstraintInfos;
    info.maxSizeOfSchema = 0;
    info.sizeOfSchemas = alignedSchema(n * 308);
    info.numSolverResults = 3 * n;
    info.numSolverElemTemps = 3 * n;
}

// @func 0x009120A0 hkpPoweredChainData::getConstraintInfo
void PoweredChainAtoms::getConstraintInfo(ConstraintInfo& info) const
{
    setAtoms(info, atoms);
    const int n = numConstraintInfos;
    info.maxSizeOfSchema = 0;
    info.sizeOfSchemas = alignedSchema(n * 1332 + 0x10);
    info.numSolverResults = 6 * n;
    info.numSolverElemTemps = 6 * n;
}

// @func 0x00914170 hkpGenericConstraintData::getConstraintInfo
void GenericConstraintAtoms::getConstraintInfo(ConstraintInfo& info) const
{
    setAtoms(info, atoms);
    info.maxSizeOfSchema = schemeInfo.maxSizeOfSchema;
    info.sizeOfSchemas = schemeInfo.sizeOfSchemas;
    info.numSolverResults = schemeInfo.numSolverResults;
    info.numSolverElemTemps = schemeInfo.numSolverElemTemps;
}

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


// @func 0x0090C1E8 hkpBallAndSocketConstraintData::setInertiaStabilizationFactor
// @func 0x0090C654 hkpHingeConstraintData::setInertiaStabilizationFactor
// @func 0x0090C9DC hkpLimitedHingeConstraintData::setInertiaStabilizationFactor
// @func 0x0090FBC0 hkpRagdollConstraintData::setInertiaStabilizationFactor
Result BallSocketConstraintBase::setInertiaStabilizationFactor(float factor)
{
    if (factor < 0.0f)
        factor = 0.0f;
    m_settings.inertiaStabilizationFactor = factor > 1.0f ? 1.0f : factor;
    return Result::Success;
}

// Other method values are ignored.
// @func 0x0090C290 hkpBallAndSocketConstraintData::setSolvingMethod
// @func 0x0090C794 hkpHingeConstraintData::setSolvingMethod
// @func 0x0090CB90 hkpLimitedHingeConstraintData::setSolvingMethod
// @func 0x0090FD30 hkpRagdollConstraintData::setSolvingMethod
void BallSocketConstraintBase::setSolvingMethod(SolvingMethod method)
{
    if (method != SolvingMethod::Stabilized && method != SolvingMethod::Old)
        return;
    m_settings.solvingMethod = static_cast<std::uint8_t>(method);
    m_settings.stabilizationEnabled = method == SolvingMethod::Stabilized ? 1 : 0;
}

namespace {
constexpr float kRealMax = 3.40282e38f;

void setInfoWhenWanted(bool wantRuntime, ConstraintRuntimeInfo& out, int numResults)
{
    setInfo(out, wantRuntime ? numResults * kSolverResultsSize : 0, wantRuntime ? numResults : 0);
}
} // namespace

// @func 0x0090C194 hkpBallAndSocketConstraintData::getRuntimeInfo
void BallAndSocketConstraintData::getRuntimeInfo(bool wantRuntime, ConstraintRuntimeInfo& out) const
{
    const bool needed = wantRuntime || m_settings.maxImpulse != kRealMax;
    setInfoWhenWanted(needed, out, 3);
}

// @func 0x0090C610 hkpHingeConstraintData::getRuntimeInfo
void HingeConstraintData::getRuntimeInfo(bool wantRuntime, ConstraintRuntimeInfo& out) const { setInfoWhenWanted(wantRuntime, out, 5); }
// @func 0x0090F3A4 hkpPointToPlaneConstraintData::getRuntimeInfo
void PointToPlaneConstraintData::getRuntimeInfo(bool wantRuntime, ConstraintRuntimeInfo& out) const { setInfoWhenWanted(wantRuntime, out, 1); }
// @func 0x009102D0 hkpStiffSpringConstraintData::getRuntimeInfo
void StiffSpringConstraintData::getRuntimeInfo(bool wantRuntime, ConstraintRuntimeInfo& out) const { setInfoWhenWanted(wantRuntime, out, 1); }
// @func 0x00916090 hkpPulleyConstraintData::getRuntimeInfo
void PulleyConstraintData::getRuntimeInfo(bool wantRuntime, ConstraintRuntimeInfo& out) const { setInfoWhenWanted(wantRuntime, out, 1); }
// @func 0x0091014C hkpRotationalConstraintData::getRuntimeInfo
void RotationalConstraintData::getRuntimeInfo(bool wantRuntime, ConstraintRuntimeInfo& out) const { setInfoWhenWanted(wantRuntime, out, 3); }
// @func 0x00910450 hkpWheelConstraintData::getRuntimeInfo
void WheelConstraintData::getRuntimeInfo(bool wantRuntime, ConstraintRuntimeInfo& out) const { setInfoWhenWanted(wantRuntime, out, 6); }

// @func 0x009116E0 hkpBallSocketChainData::getRuntimeInfo
void BallSocketChainData::getRuntimeInfo(bool wantRuntime, ConstraintRuntimeInfo& out) const
{
    setInfoWhenWanted(wantRuntime, out, 3 * numConstraintInfos);
}

// @func 0x009135F4 hkpStiffSpringChainData::getRuntimeInfo
void StiffSpringChainData::getRuntimeInfo(bool wantRuntime, ConstraintRuntimeInfo& out) const
{
    setInfoWhenWanted(wantRuntime, out, numConstraintInfos);
}

// @func 0x00912070 hkpPoweredChainData::getRuntimeInfo
void PoweredChainData::getRuntimeInfo(bool, ConstraintRuntimeInfo& out) const
{
    const int n = numConstraintInfos;
    const int numResults = 6 * n;
    const int flagBytes = (n + 3) & ~3;
    setInfo(out, (numResults + 2 * n) * kSolverResultsSize + flagBytes, numResults);
}

// @func 0x0090A920 hkpConstraintData::addInstance
void clearConstraintRuntime(void* runtime, int sizeOfRuntime)
{
    if (runtime)
        std::memset(runtime, 0, std::size_t(sizeOfRuntime));
}

} // namespace hk

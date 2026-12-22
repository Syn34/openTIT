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

void release(const ReferencedObject* object)
{
    if (object)
        object->removeReference();
}

void addReferenceIfAny(const ReferencedObject* object)
{
    if (object)
        object->addReference();
}

// A new data object with the settings of `source`; the motor pointers come along
// unreferenced.
template <class Data>
Data* copyOf(const ConstraintDataBase& source)
{
    const auto& from = static_cast<const Data&>(source);
    Data* copy = new Data();
    copy->m_atoms = from.m_atoms;
    copy->m_userData = from.m_userData;
    return copy;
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

// --- what the datas release ----------------------------------------------------------------------------

LimitedHingeData::~LimitedHingeData() { release(m_atoms.angMotor.motor); }
PrismaticData::~PrismaticData() { release(m_atoms.motor.motor); }
RagdollData::~RagdollData()
{
    for (ConstraintMotor* motor : m_atoms.ragdollMotors.motors)
        release(motor);
}
PointToPathData::~PointToPathData() { release(m_path); }
BreakableData::~BreakableData() { release(m_constraintData); }
MalleableData::~MalleableData() { release(m_constraintData); }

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

    // Cone around the twist axis (stabilised: the angle offset lives in the runtime, counted from the limit's
    // own solver results).
    atoms::ragdollSetConeLimitStabilization(m_atoms.coneLimit.memOffsetToAngleOffset, true);
    m_atoms.coneLimit.minAngle = -100.0f;
    m_atoms.coneLimit.maxAngle = 1.0f;

    // The plane limits measure from the plane axis of B.
    m_atoms.planesLimit.refAxisInB = 1;
    m_atoms.planesLimit.angleMeasurementMode = 1;
    m_atoms.planesLimit.minAngle = -0.1f;
    m_atoms.planesLimit.maxAngle = 0.1f;
}

RotationalData::RotationalData()
{
    static_cast<Matrix3&>(m_atoms.rotations.rotationA) = Matrix3::identity();
    static_cast<Matrix3&>(m_atoms.rotations.rotationB) = Matrix3::identity();
}

RackAndPinionData::RackAndPinionData()
{
    m_atoms.transforms.transformA = identityTransform();
    m_atoms.transforms.transformB = identityTransform();
}

CogWheelData::CogWheelData()
{
    m_atoms.transforms.transformA = identityTransform();
    m_atoms.transforms.transformB = identityTransform();
}

// @func 0x00916158 hkpPulleyConstraintData::hkpPulleyConstraintData
PulleyData::PulleyData() = default;

// @func 0x00911F4C hkpHingeLimitsData::hkpHingeLimitsData
HingeLimitsData::HingeLimitsData()
{
    static_cast<Matrix3&>(m_atoms.rotations.rotationA) = Matrix3::identity();
    static_cast<Matrix3&>(m_atoms.rotations.rotationB) = Matrix3::identity();
}

// @func 0x00913424 hkpRagdollLimitsData::hkpRagdollLimitsData
RagdollLimitsData::RagdollLimitsData()
{
    static_cast<Matrix3&>(m_atoms.rotations.rotationA) = Matrix3::identity();
    static_cast<Matrix3&>(m_atoms.rotations.rotationB) = Matrix3::identity();
    m_atoms.coneLimit.memOffsetToAngleOffset = 0x10;
    m_atoms.coneLimit.minAngle = -100.0f;
    m_atoms.coneLimit.maxAngle = 1.0f;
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

// @func 0x00910908 hkpBreakableConstraintData::hkpBreakableConstraintData
BreakableData::BreakableData(ConstraintDataBase* constraintData) : m_constraintData(constraintData)
{
    m_constraintData->addReference();
    RuntimeInfo child;
    m_constraintData->getRuntimeInfo(true, child);
    m_childRuntimeSize = std::uint16_t(child.sizeOfExternalRuntime);
    m_childNumSolverResults = std::uint16_t(child.numSolverResults);
    m_atoms.init(this);
}

// @func 0x009109E4 hkpBreakableConstraintData::hkpBreakableConstraintData(hkFinishLoadedObjectFlag)
BreakableData::BreakableData(FinishLoading, bool finishing)
{
    if (finishing)
        m_atoms.init(this);
}

// @func 0x00910804 hkpBreakableConstraintData::getConstraintInfo
void BreakableData::getConstraintInfo(atoms::ConstraintInfo& info) const
{
    m_constraintData->getConstraintInfo(info);
    info.atoms = &m_atoms;
    info.sizeOfAllAtoms = 0xC;   // the bridge atom
}

// @func 0x009158D4 hkpMalleableConstraintData::hkpMalleableConstraintData
MalleableData::MalleableData(ConstraintDataBase* constraintData) : m_constraintData(constraintData)
{
    m_constraintData->addReference();
    m_atoms.init(this);
}

// @func 0x009156B8 hkpMalleableConstraintData::getConstraintInfo
void MalleableData::getConstraintInfo(atoms::ConstraintInfo& info) const
{
    m_constraintData->getConstraintInfo(info);
    info.atoms = &m_atoms;
    info.sizeOfAllAtoms = 0xC;
}

// @func 0x00915964 hkpMalleableConstraintData::hkpMalleableConstraintData(hkFinishLoadedObjectFlag)
// @func 0x00911B40 hkpBallSocketChainData::hkpBallSocketChainData(hkFinishLoadedObjectFlag)
// @func 0x009007E8 hkpBallSocketChainData::finishLoadedObject (calls the finish constructor)
// @func 0x00912120 hkpPoweredChainData::hkpPoweredChainData(hkFinishLoadedObjectFlag)
// @func 0x00913B18 hkpStiffSpringChainData::hkpStiffSpringChainData(hkFinishLoadedObjectFlag)
// @func 0x008FEDE8 hkpBridgeConstraintAtom::finishLoadedObject (same: re-init with the stored data)
// @func 0x008FEE30 hkpBridgeAtoms::finishLoadedObject (same)
// @func 0x00904BD0 hkpPointToPathConstraintData::finishLoadedObject (re-inits its bridge atom with the
// data pointer the atom already holds, which is the object itself)
void finishLoadedBridgeData(BridgeAtom& atom, ConstraintDataBase* self, bool finishing)
{
    if (finishing)
        atom.init(self);
}

// @func 0x00913D60 hkpGenericConstraintDataScheme::getInfo (command stream walk)
void GenericConstraintScheme::addCommandsInfo(const std::vector<int>& commands,
                                             atoms::ConstraintInfo& info)
{
    struct Cost { int schema, results, temps, operands; };
    // Per command: schema bytes, solver results, element temps and operand words.
    static const Cost kCosts[25] = {
        {0, 0, 0, 0},                                   // 0: end of scheme
        {0, 0, 0, 0}, {0, 0, 0, 0},                     // 1-2: pivots
        {0, 0, 0, 1}, {0, 0, 0, 1}, {0, 0, 0, 1},       // 3-5: set linear dof / basis
        {0x30, 1, 1, 1},                                // 6: constrain linear
        {0x90, 3, 3, 0},                                // 7: constrain all linear
        {0, 0, 0, 0}, {0, 0, 0, 0}, {0, 0, 0, 0}, {0, 0, 0, 0}, // 8-11: angular bases
        {0x60, 2, 2, 1},                                // 12: constrain to angular
        {0x90, 3, 3, 0},                                // 13: constrain all angular
        {0x40, 1, 3, 1},                                // 14: angular motor
        {0x50, 1, 3, 1},                                // 15: linear motor
        {0x40, 1, 1, 1},                                // 16: linear limit
        {0x30, 1, 1, 1}, {0x30, 1, 1, 1},               // 17-18: angular limit, cone limit
        {0x30, 1, 1, 2},                                // 19: twist limit
        {0x30, 1, 2, 1},                                // 20: angular friction
        {0x40, 1, 2, 1},                                // 21: linear friction
        {0, 0, 0, 0}, {0, 0, 0, 0},                     // 22-23: set, restore strength
        {0, 0, 0, 1},                                   // 24: modifier
    };
    for (std::size_t i = 0; i < commands.size(); ++i) {
        const int command = commands[i];
        if (command == 0)
            return;
        if (command < 0 || command > 24)
            continue;
        const Cost& c = kCosts[command];
        info.sizeOfSchemas += c.schema;
        info.numSolverResults += c.results;
        info.numSolverElemTemps += c.temps;
        i += c.operands;
    }
}

bool GenericConstraintScheme::isComplete() const
{
    // Per command: operand words and vectors of data.
    struct Needs { int operands, data; };
    static constexpr Needs kNeeds[] = {
        {0, 0}, {0, 1}, {0, 1}, {1, 1}, {1, 1}, {1, 1}, {1, 0}, {0, 0}, {0, 3}, {0, 3}, {0, 0}, {0, 0}, {1, 0},
        {0, 0}, {1, 1}, {1, 1}, {1, 1}, {1, 1}, {1, 1}, {2, 1}, {1, 1}, {1, 1}, {0, 1}, {0, 0}, {1, 0},
    };
    std::size_t nextData = 0, nextModifier = 0;
    for (std::size_t i = 0; i < commands.size(); ++i) {
        const int word = commands[i];
        if (word < 0 || word > int(Command::RunModifier))
            return false;
        const auto command = Command(word);
        if (command == Command::End)
            return true;
        const Needs& needs = kNeeds[word];
        if (i + std::size_t(needs.operands) >= commands.size() || nextData + std::size_t(needs.data) > data.size())
            return false;
        if (command == Command::RunModifier) {
            if (nextModifier++ >= modifiers.size())
                return false;
        } else {
            for (int k = 1; k <= needs.operands; ++k)
                if (commands[i + std::size_t(k)] < 0 || commands[i + std::size_t(k)] > 2)
                    return false;
        }
        if (command == Command::AngularMotor || command == Command::LinearMotor) {
            const float index = data[nextData].x;
            if (!(index >= 0.0f) || !(index < float(motors.size())))
                return false;
        }
        i += std::size_t(needs.operands);
        nextData += std::size_t(needs.data);
    }
    return false;   // no end
}

// @func 0x00915598 hkpGenericConstraintDataScheme::hkpGenericConstraintDataScheme(hkFinishLoadedObjectFlag)
// @func 0x00903424 hkpGenericConstraintDataScheme::finishLoadedObject (calls the finish constructor)
GenericConstraintScheme::GenericConstraintScheme(bool finishing)
{
    if (!finishing)
        return;
    info.maxSizeOfSchema = 0;
    info.sizeOfSchemas = 0x10;
    info.numSolverResults = 0;
    info.numSolverElemTemps = 0;
    addCommandsInfo(commands, info);
    info.maxSizeOfSchema = info.sizeOfSchemas;
}

// @func 0x009141D0 hkpGenericConstraintData::hkpGenericConstraintData(hkFinishLoadedObjectFlag)
GenericConstraintData::GenericConstraintData(FinishLoading, bool finishing) : m_scheme(finishing)
{
    if (finishing)
        m_atoms.init(this);
}

// @func 0x00913F78 hkpGenericConstraintData::~hkpGenericConstraintData
// @func 0x009142B0 hkpGenericConstraintData::~hkpGenericConstraintData (deleting)
GenericConstraintData::~GenericConstraintData()
{
    for (ReferencedObject* motor : m_scheme.motors)
        motor->removeReference();
}

// @func 0x009121B0 hkpPoweredChainData::~hkpPoweredChainData
// @func 0x00912308 hkpPoweredChainData::~hkpPoweredChainData (deleting)
PoweredChainData::~PoweredChainData()
{
    for (ConstraintInfo& info : m_infos)
        for (ReferencedObject* motor : info.motors)
            if (motor)
                motor->removeReference();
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

// NOTE: a copied point-to-path data takes over all the settings here; the console's copy
// keeps the constructor's frames, friction and orientation mode, and it clones the path only
// to drop the clone again, so both share the path there as well.
// @func 0x009169E8 hkpConstraintDataUtil::deepClone
ConstraintDataBase* deepClone(const ConstraintDataBase& data)
{
    using Type = ConstraintDataBase::Type;
    switch (data.getType()) {
    case Type::BallAndSocket: return copyOf<BallAndSocketData>(data);
    case Type::Hinge: return copyOf<HingeData>(data);
    case Type::StiffSpring: return copyOf<StiffSpringData>(data);
    case Type::Wheel: return copyOf<WheelData>(data);
    case Type::PointToPlane: return copyOf<PointToPlaneData>(data);
    case Type::Pulley: return copyOf<PulleyData>(data);
    case Type::HingeLimits: return copyOf<HingeLimitsData>(data);
    case Type::RagdollLimits: return copyOf<RagdollLimitsData>(data);
    case Type::LimitedHinge: {
        auto* copy = copyOf<LimitedHingeData>(data);
        addReferenceIfAny(copy->m_atoms.angMotor.motor);
        return copy;
    }
    case Type::Prismatic: {
        auto* copy = copyOf<PrismaticData>(data);
        addReferenceIfAny(copy->m_atoms.motor.motor);
        return copy;
    }
    case Type::Ragdoll: {
        auto* copy = copyOf<RagdollData>(data);
        for (ConstraintMotor* motor : copy->m_atoms.ragdollMotors.motors)
            addReferenceIfAny(motor);
        return copy;
    }
    case Type::PointToPath: {
        const auto& source = static_cast<const PointToPathData&>(data);
        auto* copy = new PointToPathData();
        copy->m_userData = source.m_userData;
        copy->m_path = source.m_path;
        addReferenceIfAny(copy->m_path);
        copy->m_maxFrictionForce = source.m_maxFrictionForce;
        copy->m_angularConstrainedDOF = source.m_angularConstrainedDOF;
        copy->m_transformOSA = source.m_transformOSA;
        copy->m_transformB = source.m_transformB;
        return copy;
    }
    case Type::Breakable: {
        const auto& source = static_cast<const BreakableData&>(data);
        ConstraintDataBase* child = deepClone(*source.m_constraintData);
        if (!child)
            return nullptr;
        auto* copy = new BreakableData(child);
        child->removeReference();   // the wrapper holds it now
        copy->m_userData = source.m_userData;
        copy->m_solverResultLimit = source.m_solverResultLimit;
        copy->m_removeWhenBroken = source.m_removeWhenBroken;
        copy->m_revertBackVelocityOnBreak = source.m_revertBackVelocityOnBreak;
        return copy;
    }
    case Type::Malleable: {
        const auto& source = static_cast<const MalleableData&>(data);
        ConstraintDataBase* child = deepClone(*source.getWrappedConstraintData());
        if (!child)
            return nullptr;
        auto* copy = new MalleableData(child);
        child->removeReference();
        copy->m_userData = source.m_userData;
        copy->m_strength = source.m_strength;
        return copy;
    }
    default:
        return nullptr;
    }
}

// @func 0x009172B4 hkpConstraintDataUtil::cloneIfHasMotors
ConstraintDataBase* cloneIfHasMotors(const ConstraintDataBase& data)
{
    const auto cloneMotor = [](ConstraintMotor*& motor) {
        if (motor)
            motor = motor->clone();
    };
    switch (data.getType()) {
    case ConstraintDataBase::Type::LimitedHinge: {
        auto* copy = copyOf<LimitedHingeData>(data);
        cloneMotor(copy->m_atoms.angMotor.motor);
        return copy;
    }
    case ConstraintDataBase::Type::Prismatic: {
        auto* copy = copyOf<PrismaticData>(data);
        cloneMotor(copy->m_atoms.motor.motor);
        return copy;
    }
    case ConstraintDataBase::Type::Ragdoll: {
        auto* copy = copyOf<RagdollData>(data);
        for (ConstraintMotor*& motor : copy->m_atoms.ragdollMotors.motors)
            cloneMotor(motor);
        return copy;
    }
    default:
        return nullptr;
    }
}

} // namespace hk::constraint

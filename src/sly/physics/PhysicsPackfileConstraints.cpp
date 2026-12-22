// openTIT - joints between bodies from packfiles (see PhysicsPackfile.h): hkpConstraintInstance with its data and
// motors, as the middleware's constraint datas; and the actions that push bodies every step.
#include "sly/physics/PhysicsPackfile.h"

#include "middleware/havok/hkActions.h"
#include "middleware/havok/hkConstraintAtoms.h"
#include "middleware/havok/hkConstraintDataLayouts.h"
#include "middleware/havok/hkConstraintJacobians.h"
#include "middleware/havok/hkConstraintMotors.h"
#include "middleware/havok/hkMemory.h"
#include "middleware/havok/hkParametricCurve.h"
#include "sly/physics/PhysicsConstraints.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <new>

namespace sly {
namespace physics {

namespace {

using anim::HkObjectView;
namespace joint = hk::constraint;

// The middleware's objects live on the Havok heap of the thread that makes them. A level may be loaded by another
// thread than the one that frees it, so these stay on the common heap.
template <class T>
class OnCommonHeap final : public T {
public:
    using T::T;
    static void* operator new(std::size_t size) { return ::operator new(size); }
    static void operator delete(void* p) { ::operator delete(p); }
};

template <class T, class... Args>
T* Make(Args&&... args)
{
    return new OnCommonHeap<T>(std::forward<Args>(args)...);
}

hk::Vector4 ReadVector4(const HkObjectView& at, uint32_t field)
{
    return { at.F32(field), at.F32(field + 4), at.F32(field + 8), 0.0f };
}

template <class Matrix>
void ReadColumns(const HkObjectView& at, uint32_t field, Matrix& out)
{
    for (uint32_t c = 0; c < 3; ++c)
        out.col[c] = ReadVector4(at, field + c * 0x10);
}

void Read(const HkObjectView& at, joint::SetLocalTransformsAtom& atom)
{
    ReadColumns(at, 0x10, atom.transformA.rotation);
    atom.transformA.translation = ReadVector4(at, 0x40);
    ReadColumns(at, 0x50, atom.transformB.rotation);
    atom.transformB.translation = ReadVector4(at, 0x80);
}

void Read(const HkObjectView& at, joint::SetLocalTranslationsAtom& atom)
{
    atom.translationA = ReadVector4(at, 0x10);
    atom.translationB = ReadVector4(at, 0x20);
}

void Read(const HkObjectView& at, joint::SetLocalRotationsAtom& atom)
{
    ReadColumns(at, 0x10, atom.rotationA);
    ReadColumns(at, 0x40, atom.rotationB);
}

void Read(const HkObjectView& at, joint::SetupStabilizationAtom& atom)
{
    atom.enabled = at.U8(0x02);
    atom.maxAngle = at.F32(0x0C);
}

void Read(const HkObjectView& at, joint::BallSocketAtom& atom)
{
    atom.solvingMethod = at.U8(0x02);
    atom.bodiesToNotify = at.U8(0x03);
    atom.velocityStabilizationFactor.value = at.U8(0x04);
    atom.maxImpulse = at.F32(0x08);
    atom.inertiaStabilizationFactor = at.F32(0x0C);
}

// An axis number of 0 to 2; anything else would lead out of the frames.
uint8_t Axis(uint8_t stored) { return uint8_t(stored % 3); }

void Read(const HkObjectView& at, joint::LinAtom& atom) { atom.axisIndex = Axis(at.U8(0x02)); }

void Read(const HkObjectView& at, joint::LinSoftAtom& atom)
{
    atom.axisIndex = Axis(at.U8(0x02));
    atom.tau = at.F32(0x04);
    atom.damping = at.F32(0x08);
}

void Read(const HkObjectView& at, joint::LinLimitAtom& atom)
{
    atom.axisIndex = Axis(at.U8(0x02));
    atom.min = at.F32(0x04);
    atom.max = at.F32(0x08);
}

void Read(const HkObjectView& at, joint::LinFrictionAtom& atom)
{
    atom.isEnabled = at.U8(0x02);
    atom.frictionAxis = Axis(at.U8(0x03));
    atom.maxFrictionForce = at.F32(0x04);
}

void Read(const HkObjectView& at, joint::Ang2dAtom& atom) { atom.freeRotationAxis = Axis(at.U8(0x02)); }

void Read(const HkObjectView& at, joint::AngAtom& atom)
{
    atom.firstConstrainedAxis = Axis(at.U8(0x02));
    atom.numConstrainedAxes = std::min<uint8_t>(at.U8(0x03), 3);
}

void Read(const HkObjectView& at, joint::AngLimitAtom& atom)
{
    atom.isEnabled = at.U8(0x02);
    atom.limitAxis = Axis(at.U8(0x03));
    atom.minAngle = at.F32(0x04);
    atom.maxAngle = at.F32(0x08);
    atom.angularLimitsTauFactor = at.F32(0x0C);
}

void Read(const HkObjectView& at, joint::TwistLimitAtom& atom)
{
    atom.isEnabled = at.U8(0x02);
    atom.twistAxis = Axis(at.U8(0x03));
    atom.refAxis = Axis(at.U8(0x04));
    atom.minAngle = at.F32(0x08);
    atom.maxAngle = at.F32(0x0C);
    atom.angularLimitsTauFactor = at.F32(0x10);
}

// The place of the angle offset in the runtime is the caller's to set; 0 says that there is none.
void Read(const HkObjectView& at, joint::ConeLimitAtom& atom)
{
    atom.isEnabled = at.U8(0x02);
    atom.twistAxisInA = Axis(at.U8(0x03));
    atom.refAxisInB = Axis(at.U8(0x04));
    atom.angleMeasurementMode = at.U8(0x05);
    atom.memOffsetToAngleOffset = at.U8(0x06);
    atom.minAngle = at.F32(0x08);
    atom.maxAngle = at.F32(0x0C);
    atom.angularLimitsTauFactor = at.F32(0x10);
}

void Read(const HkObjectView& at, joint::AngFrictionAtom& atom)
{
    atom.isEnabled = at.U8(0x02);
    atom.firstFrictionAxis = Axis(at.U8(0x03));
    atom.numFrictionAxes = std::min<uint8_t>(at.U8(0x04), 3);
    atom.maxFrictionTorque = at.F32(0x08);
}

template <class... Atoms>
void ReadAll(const HkObjectView& data, std::initializer_list<uint32_t> fields, Atoms&... atoms)
{
    const uint32_t* field = fields.begin();
    (Read(data.At(*field++), atoms), ...);
}

} // namespace

// The motor of a joint, with one reference for it; null for joints without one.
hk::ConstraintMotor* PackfileReader::ReadMotor(const View& source)
{
    if (!source.Valid())
        return nullptr;
    const char* const cls = source.ClassName();
    const float minForce = source.F32(0x0C), maxForce = source.F32(0x10);
    if (!std::strcmp(cls, "hkpPositionConstraintMotor"))
        return Make<hk::PositionConstraintMotor>(hk::PositionConstraintMotor::Settings{
            minForce, maxForce, source.F32(0x14), source.F32(0x18), source.F32(0x1C), source.F32(0x20) });
    if (!std::strcmp(cls, "hkpVelocityConstraintMotor"))
        return Make<hk::VelocityConstraintMotor>(hk::VelocityConstraintMotor::Settings{
            minForce, maxForce, source.F32(0x14), source.F32(0x18), source.U8(0x1C) != 0 });
    if (!std::strcmp(cls, "hkpSpringDamperConstraintMotor"))
        return Make<hk::SpringDamperConstraintMotor>(source.F32(0x14), source.F32(0x18), maxForce);
    Complain("no motor of class \"%s\" can be made", cls);
    return nullptr;
}

// The hkpConstraintData kinds. The places a motor keeps its state at in the runtime are the constructors' own.
PackfileReader::JointData PackfileReader::BuildJointData(const View& source)
{
    JointData out;
    if (!source.Valid()) {
        Complain("a constraint without data");
        return out;
    }
    const char* const cls = source.ClassName();
    const auto is = [cls](const char* name) { return !std::strcmp(cls, name); };
    constexpr int kDeepest = 8;
    if (m_depth >= kDeepest) {
        Complain("constraints inside each other without an end");
        return out;
    }

    if (is("hkpBallAndSocketConstraintData")) {
        auto* const data = Make<joint::BallAndSocketData>();
        auto& a = data->m_atoms;
        ReadAll(source, { 0x10, 0x40, 0x50 }, a.pivots, a.setupStabilization, a.ballSocket);
        out.data = data;
    } else if (is("hkpHingeConstraintData")) {
        auto* const data = Make<joint::HingeData>();
        auto& a = data->m_atoms;
        ReadAll(source, { 0x10, 0xA0, 0xB0, 0xB4 }, a.transforms, a.setupStabilization, a.twoDofAngular, a.ballSocket);
        out.data = data;
    } else if (is("hkpLimitedHingeConstraintData")) {
        auto* const data = Make<joint::LimitedHingeData>();
        auto& a = data->m_atoms;
        ReadAll(source, { 0x10, 0xA0, 0xC4, 0xD0, 0xE0, 0xE4 }, a.transforms, a.setupStabilization, a.angFriction,
                a.angLimit, a.twoDofAngular, a.ballSocket);
        const View motor = source.At(0xB0);
        a.angMotor.motor = ReadMotor(motor.Pointer(0x10));
        a.angMotor.isEnabled = a.angMotor.motor && motor.U8(0x02);
        a.angMotor.motorAxis = Axis(motor.U8(0x03));
        a.angMotor.targetAngle = motor.F32(0x0C);
        out.data = data;
    } else if (is("hkpPointToPlaneConstraintData")) {
        auto* const data = Make<joint::PointToPlaneData>();
        ReadAll(source, { 0x10, 0xA0 }, data->m_atoms.transforms, data->m_atoms.lin);
        out.data = data;
    } else if (is("hkpPrismaticConstraintData")) {
        auto* const data = Make<joint::PrismaticData>();
        auto& a = data->m_atoms;
        ReadAll(source, { 0x10, 0xB0, 0xB8, 0xBC, 0xC0, 0xC4 }, a.transforms, a.friction, a.ang, a.lin0, a.lin1,
                a.linLimit);
        const View motor = source.At(0xA0);
        a.motor.motor = ReadMotor(motor.Pointer(0x0C));
        a.motor.isEnabled = a.motor.motor && motor.U8(0x02);
        a.motor.motorAxis = Axis(motor.U8(0x03));
        a.motor.targetPosition = motor.F32(0x08);
        out.data = data;
    } else if (is("hkpRagdollConstraintData")) {
        auto* const data = Make<joint::RagdollData>();
        auto& a = data->m_atoms;
        ReadAll(source, { 0x10, 0xA0, 0x100, 0x10C, 0x120, 0x134, 0x148 }, a.transforms, a.setupStabilization,
                a.angFriction, a.twistLimit, a.coneLimit, a.planesLimit, a.ballSocket);
        hk::atoms::finishRagdollConeLimit(a.coneLimit.memOffsetToAngleOffset, 1);
        a.planesLimit.memOffsetToAngleOffset = 0;
        const View motors = source.At(0xB0);
        bool hasAll = true;
        for (uint32_t i = 0; i < 3; ++i) {
            a.ragdollMotors.motors[i] = ReadMotor(motors.Pointer(0x40 + i * 4));
            hasAll = hasAll && a.ragdollMotors.motors[i];
        }
        a.ragdollMotors.isEnabled = hasAll && motors.U8(0x02);
        ReadColumns(motors, 0x10, a.ragdollMotors.targetBRca);
        out.data = data;
    } else if (is("hkpStiffSpringConstraintData")) {
        auto* const data = Make<joint::StiffSpringData>();
        Read(source.At(0x10), data->m_atoms.pivots);
        data->m_atoms.spring.length = source.F32(0x44);
        out.data = data;
    } else if (is("hkpWheelConstraintData")) {
        auto* const data = Make<joint::WheelData>();
        auto& a = data->m_atoms;
        ReadAll(source, { 0x10, 0xA0, 0xAC, 0xB8, 0xBC, 0xC0, 0x130 }, a.suspensionBase, a.lin0Limit, a.lin0Soft, a.lin1,
                a.lin2, a.steeringBase, a.twoDofAngular);
        out.data = data;
    } else if (is("hkpPulleyConstraintData")) {
        auto* const data = Make<joint::PulleyData>();
        Read(source.At(0x10), data->m_atoms.translations);
        const View pulley = source.At(0x40);
        data->m_atoms.pulley.fixedPivotAinWorld = ReadVector4(pulley, 0x10);
        data->m_atoms.pulley.fixedPivotBinWorld = ReadVector4(pulley, 0x20);
        data->m_atoms.pulley.ropeLength = pulley.F32(0x30);
        data->m_atoms.pulley.leverageOnBodyB = pulley.F32(0x34);
        out.data = data;
    } else if (is("hkpRotationalConstraintData")) {
        auto* const data = Make<joint::RotationalData>();
        ReadAll(source, { 0x10, 0x80 }, data->m_atoms.rotations, data->m_atoms.ang);
        out.data = data;
    } else if (is("hkpHingeLimitsData")) {
        auto* const data = Make<joint::HingeLimitsData>();
        auto& a = data->m_atoms;
        ReadAll(source, { 0x10, 0x80, 0x90 }, a.rotations, a.angLimit, a.twoDofAngular);
        out.data = data;
    } else if (is("hkpRagdollLimitsData")) {
        auto* const data = Make<joint::RagdollLimitsData>();
        auto& a = data->m_atoms;
        ReadAll(source, { 0x10, 0x80, 0x94, 0xA8 }, a.rotations, a.twistLimit, a.coneLimit, a.planesLimit);
        hk::atoms::finishRagdollLimitsConeLimit(a.coneLimit.memOffsetToAngleOffset, 1);
        a.planesLimit.memOffsetToAngleOffset = 0;
        out.data = data;
    } else if (is("hkpRackAndPinionConstraintData") || is("hkpCogWheelConstraintData")) {
        // Their angles lie in the runtime after the atom's one solver result.
        const auto offset = [this](uint8_t stored, uint32_t size) {
            constexpr uint32_t kFirst = 8, kEnd = 0x20;
            if (stored >= kFirst && stored + size <= kEnd)
                return int8_t(stored);
            Complain("a gear constraint with its angles outside of its runtime");
            return int8_t(kFirst);
        };
        const View gear = source.At(0xA0);
        if (is("hkpRackAndPinionConstraintData")) {
            auto* const data = Make<joint::RackAndPinionData>();
            Read(source.At(0x10), data->m_atoms.transforms);
            auto& a = data->m_atoms.rackAndPinion;
            a.pinionRadiusOrScrewPitch = gear.F32(0x04);
            a.isScrew = gear.U8(0x08) != 0;
            a.initialAngleOffset = offset(gear.U8(0x09), 4);
            a.previousAngleOffset = offset(gear.U8(0x0A), 4);
            a.revolutionCounterOffset = offset(gear.U8(0x0B), 4);
            out.data = data;
        } else {
            auto* const data = Make<joint::CogWheelData>();
            Read(source.At(0x10), data->m_atoms.transforms);
            auto& a = data->m_atoms.cogWheels;
            a.cogWheelRadiusA = gear.F32(0x04);
            a.cogWheelRadiusB = gear.F32(0x08);
            a.isScrew = gear.U8(0x0C) != 0;
            a.initialAnglesOffset = offset(gear.U8(0x0D), 8);
            a.previousAnglesOffset = offset(gear.U8(0x0E), 8);
            a.revolutionCountersOffset = offset(gear.U8(0x0F), 8);
            out.data = data;
        }
    } else if (is("hkpPointToPathConstraintData")) {
        const View curve = source.Pointer(0x18);
        if (!hk::MemoryRouter::getInstancePtr()) {   // the curve keeps its points on the Havok heap
            Complain("a path constraint needs the Havok memory system");
            return out;
        }
        if (std::strcmp(curve.ClassName(), "hkpLinearParametricCurve")) {
            Complain("no path of class \"%s\" can be made", curve.ClassName());
            return out;
        }
        out.path = std::make_unique<hk::LinearParametricCurve>();
        for (const ape::Vec3& p : ReadPoints(curve, 0x20, "path points"))
            out.path->addPoint({ p.x, p.y, p.z, 0.0f });
        if (out.path->numPoints() < 2) {
            Complain("a path of %d points", out.path->numPoints());
            out.path.reset();
            return out;
        }
        out.path->setSmoothing(curve.F32(0x08), ReadVector4(curve, 0x10));
        out.path->setClosedLoop(curve.U8(0x0C) != 0);
        auto* const data = Make<joint::PointToPathData>();
        data->m_maxFrictionForce = source.F32(0x1C);
        data->m_angularConstrainedDOF = joint::PointToPathData::OrientationType(std::min<uint8_t>(source.U8(0x20), 3));
        for (hk::Transform* frame : { &data->m_transformOSA, &data->m_transformB }) {
            const uint32_t field = frame == &data->m_transformOSA ? 0x30 : 0x70;
            ReadColumns(source, field, frame->rotation);
            frame->translation = ReadVector4(source, field + 0x30);
        }
        out.data = data;
    } else if (is("hkpGenericConstraintData")) {
        const View scheme = source.At(0x18);
        auto* const data = Make<joint::GenericConstraintData>(joint::GenericConstraintData::FinishLoading{}, false);
        joint::GenericConstraintScheme& s = data->m_scheme;
        const Quantity vectors = ReadArray(scheme, 0x10, 0x10, "generic constraint data");
        for (int32_t i = 0; i < vectors.count; ++i)
            s.data.push_back({ vectors.data.F32(uint32_t(i) * 0x10), vectors.data.F32(uint32_t(i) * 0x10 + 4),
                               vectors.data.F32(uint32_t(i) * 0x10 + 8), vectors.data.F32(uint32_t(i) * 0x10 + 12) });
        const Quantity commands = ReadArray(scheme, 0x1C, 4, "generic constraint commands");
        for (int32_t i = 0; i < commands.count; ++i)
            s.commands.push_back(commands.data.I32(uint32_t(i) * 4));
        const Quantity motors = ReadArray(scheme, 0x34, 4, "generic constraint motors");
        bool hasMotors = true;
        for (int32_t i = 0; i < motors.count; ++i) {
            hk::ConstraintMotor* const motor = ReadMotor(motors.data.Pointer(uint32_t(i) * 4));
            if (motor)
                s.motors.push_back(motor);
            hasMotors = hasMotors && motor;
        }
        joint::GenericConstraintScheme::addCommandsInfo(s.commands, s.info);
        constexpr int kMostResults = Constraint::kSolverRuntimeSize / 8;
        if (!hasMotors || !s.isComplete() || s.info.numSolverResults > kMostResults) {
            Complain("hkpGenericConstraintData: commands that do not work out");
            data->removeReference();
            return out;
        }
        out.data = data;
    } else if (is("hkpMalleableConstraintData") || is("hkpBreakableConstraintData")) {
        const bool isMalleable = is("hkpMalleableConstraintData");
        ++m_depth;
        out = BuildJointData(source.Pointer(isMalleable ? 0x0C : 0x18));
        --m_depth;
        if (isMalleable) {
            out.strength *= std::clamp(source.F32(0x1C), 0.0f, 1.0f);
        } else if (out.data) {
            if (out.path || out.data->getType() == joint::ConstraintDataBase::Type::Generic
                || out.data->getType() == joint::ConstraintDataBase::Type::Breakable) {
                Complain("a \"%s\" around another constraint that cannot break", cls);
                return out;
            }
            auto* const data = Make<joint::BreakableData>(const_cast<joint::ConstraintDataBase*>(out.data));
            out.data->removeReference();   // the wrapper has its own
            constexpr uint16_t kLargestRuntime = 0x80;
            data->m_childRuntimeSize = kLargestRuntime;
            data->m_childNumSolverResults = std::min<uint16_t>(source.U16(0x1E), kLargestRuntime / 8);
            data->m_solverResultLimit = source.F32(0x20);
            data->m_removeWhenBroken = source.U8(0x24) != 0;
            data->m_revertBackVelocityOnBreak = source.U8(0x25) != 0;
            out.data = data;
        }
    } else {
        Complain("no constraint of class \"%s\" can be made", *cls ? cls : "(none)");
    }
    return out;
}

// Null stands for the world.
Body* PackfileReader::ConstrainedBody(const View& entity)
{
    Body* const body = ReadBody(entity);
    if (body)
        body->RemoveReference();   // the reader keeps one
    return body;
}

Constraint* PackfileReader::MakeJoint(Body* a, Body* b, JointData made)
{
    if (!made.data)
        return nullptr;
    auto* const constraint = new DataConstraint(a, b, made.data, std::move(made.path));
    constraint->SetStrength(made.strength);
    return constraint;
}

// The chains (hkpBallSocketChainData, hkpStiffSpringChainData, hkpPoweredChainData) join each entity of a list to the
// next one.
// NOTE: the console solves all links of a chain at once; here each link is a joint of its own, which gives in a little
// more under load. The motors of a powered chain become those of a ragdoll joint without limits.
std::vector<Constraint*> PackfileReader::ReadChain(const View& instance, const View& data)
{
    const char* const cls = data.ClassName();
    const bool isSpring = !std::strcmp(cls, "hkpStiffSpringChainData"), isPowered = !std::strcmp(cls, "hkpPoweredChainData");
    const uint32_t linkSize = isPowered ? 0x50 : isSpring ? 0x30 : 0x20;
    const Quantity links = ReadArray(data, 0x18, linkSize, "chain links");
    const Quantity entities = ReadArray(instance, 0x38, 4, "chained bodies");
    if (entities.count != links.count + 1)
        Complain("%s: %d links for %d bodies", cls, int(links.count), int(entities.count));
    std::vector<Constraint*> joints;
    for (int32_t i = 0; i < std::min(links.count, entities.count - 1); ++i) {
        const View link = links.data.At(uint32_t(i) * linkSize);
        Body* const a = ConstrainedBody(entities.data.Pointer(uint32_t(i) * 4));
        Body* const b = ConstrainedBody(entities.data.Pointer(uint32_t(i) * 4 + 4));
        if (!a && !b)
            continue;
        const hk::Vector4 pivotA = ReadVector4(link, 0x00), pivotB = ReadVector4(link, 0x10);
        JointData made;
        if (isSpring) {
            auto* const spring = Make<joint::StiffSpringData>();
            spring->m_atoms.pivots.translationA = pivotA;
            spring->m_atoms.pivots.translationB = pivotB;
            spring->m_atoms.spring.length = link.F32(0x20);
            made.data = spring;
        } else if (isPowered) {
            auto* const powered = Make<joint::RagdollData>();
            auto& atoms = powered->m_atoms;
            const auto readRotation = [&](uint32_t field, hk::Transform& frame) {
                hk::Quaternion q;
                q.vec = { link.F32(field), link.F32(field + 4), link.F32(field + 8), link.F32(field + 12) };
                frame.rotation.set(q);
            };
            // With the joint's frames as the bodies' the motors aim for no turn between them.
            readRotation(0x20, atoms.transforms.transformA);
            readRotation(0x30, atoms.transforms.transformB);
            atoms.transforms.transformA.translation = pivotA;
            atoms.transforms.transformB.translation = pivotB;
            atoms.angFriction.isEnabled = atoms.twistLimit.isEnabled = atoms.coneLimit.isEnabled = atoms.planesLimit.isEnabled = 0;
            bool hasAll = true;
            for (uint32_t k = 0; k < 3; ++k) {
                atoms.ragdollMotors.motors[k] = ReadMotor(link.Pointer(0x40 + k * 4));
                hasAll = hasAll && atoms.ragdollMotors.motors[k];
            }
            atoms.ragdollMotors.isEnabled = hasAll;
            made.data = powered;
        } else {
            auto* const socket = Make<joint::BallAndSocketData>();
            socket->setInBodySpace(pivotA, pivotB);
            made.data = socket;
        }
        joints.push_back(MakeJoint(a, b, std::move(made)));
    }
    return joints;
}

// Modifier atoms, each of which leads to the next; the last one leads to the constraint's own atoms.
std::vector<hk::solver::ConstraintModifier> PackfileReader::ReadModifiers(View modifier)
{
    constexpr uint16_t kFirst = hk::atoms::kModifierSoftContact, kLast = hk::atoms::kModifierCenterOfMassChanger;
    constexpr size_t kMost = 16;
    std::vector<hk::solver::ConstraintModifier> out;
    for (; modifier.Valid() && out.size() < kMost; modifier = modifier.Pointer(0x14)) {
        const uint16_t type = modifier.U16(0x00);
        if (type < kFirst || type > kLast)
            break;
        // These two are about the surfaces of contacts.
        if (type == hk::atoms::kModifierViscousSurface || type == hk::atoms::kModifierMovingSurface)
            continue;
        hk::solver::ConstraintModifier copy{};
        copy.type = type;
        copy.first = ReadVector4(modifier, 0x20);
        if (type == hk::atoms::kModifierMassChanger || type == hk::atoms::kModifierCenterOfMassChanger)
            copy.second = ReadVector4(modifier, 0x30);
        const auto isFinite = [](const hk::Vector4& v) {
            return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z) && std::isfinite(v.w);
        };
        if (isFinite(copy.first) && isFinite(copy.second))
            out.push_back(copy);
        else
            Complain("a constraint modifier with values that are no numbers");
    }
    return out;
}

std::vector<Constraint*> PackfileReader::ReadConstraint(const View& instance)
{
    if (!instance.Valid())
        return {};
    const char* const cls = instance.ClassName();
    const View data = instance.Pointer(0x0C);
    if (!std::strcmp(cls, "hkpConstraintChainInstance"))
        return ReadChain(instance, data);
    if (std::strcmp(cls, "hkpConstraintInstance")) {
        Complain("\"%s\" found in the place of a constraint", cls);
        return {};
    }
    Body* const a = ConstrainedBody(instance.Pointer(0x14));
    Body* const b = ConstrainedBody(instance.Pointer(0x18));
    if (!a && !b) {
        Complain("a constraint without bodies");
        return {};
    }
    Constraint* const joint = MakeJoint(a, b, BuildJointData(data));
    if (!joint)
        return {};
    static_cast<DataConstraint*>(joint)->SetModifiers(ReadModifiers(instance.Pointer(0x10)));
    const uint8_t priority = instance.U8(0x1C);
    if (priority > uint8_t(Constraint::Priority::Psi) && priority <= uint8_t(Constraint::Priority::ToiForced))
        joint->SetPriority(Constraint::Priority(priority));
    return { joint };
}

namespace {

// The middleware's actions in a world of the port. They keep their bodies and rest while one of them is out of the
// world.
template <class HavokAction>
class PairAction final : public Action {
public:
    PairAction(Body* a, Body* b) : m_bodies{ a, b }
    {
        a->AddReference();
        b->AddReference();
        m_action.setBodies(a, b);
    }
    ~PairAction() override
    {
        for (Body* body : m_bodies)
            body->RemoveReference();
    }
    HavokAction& Settings() { return m_action; }
    void Apply(World& world, float dt) override
    {
        if (dt > 0.0f && m_bodies[0]->GetWorld() == &world && m_bodies[1]->GetWorld() == &world)
            m_action.applyAction(dt);
    }

private:
    HavokAction m_action;
    Body* m_bodies[2];
};

class MotorStep final : public Action {
public:
    MotorStep(Body* body, const hk::Vector4& axis, float spinRate, float gain, bool isActive)
        : m_action(body, axis, spinRate, gain), m_body(body)
    {
        m_action.m_active = isActive;
    }
    void Apply(World& world, float dt) override
    {
        if (dt > 0.0f && m_body->GetWorld() == &world)
            m_action.applyAction(dt);
    }

private:
    hk::MotorAction m_action;   // holds the reference on the body
    Body* m_body;
};

class ReorientStep final : public Action {
public:
    ReorientStep(Body* body, const hk::Vector4& rotationAxis, const hk::Vector4& upAxis, float strength, float damping)
        : m_action(body, rotationAxis, upAxis, strength, damping)
    {
    }
    void Apply(World& world, float dt) override
    {
        if (dt > 0.0f && m_action.body()->GetWorld() == &world)
            m_action.applyAction(1.0f / dt);
    }

private:
    hk::ReorientAction m_action;
};

} // namespace

std::unique_ptr<Action> PackfileReader::ReadAction(const View& source)
{
    if (!source.Valid())
        return nullptr;
    const char* const cls = source.ClassName();
    const auto is = [cls](const char* name) { return !std::strcmp(cls, name); };
    Body* const a = ConstrainedBody(source.Pointer(0x18));
    if (is("hkpSpringAction") || is("hkpDashpotAction") || is("hkpAngularDashpotAction")) {
        Body* const b = ConstrainedBody(source.Pointer(0x1C));
        if (!a || !b) {
            Complain("%s: a body is missing", cls);
            return nullptr;
        }
        if (is("hkpSpringAction")) {
            auto made = std::make_unique<PairAction<hk::SpringAction>>(a, b);
            hk::SpringAction& spring = made->Settings();
            spring.m_positionAinA = ReadVector4(source, 0x30);
            spring.m_positionBinB = ReadVector4(source, 0x40);
            spring.m_restLength = source.F32(0x50);
            spring.m_strength = source.F32(0x54);
            spring.m_damping = source.F32(0x58);
            spring.m_onCompression = source.U8(0x5C) != 0;
            spring.m_onExtension = source.U8(0x5D) != 0;
            return made;
        }
        if (is("hkpDashpotAction")) {
            auto made = std::make_unique<PairAction<hk::DashpotAction>>(a, b);
            hk::DashpotAction& dashpot = made->Settings();
            dashpot.m_point[0] = ReadVector4(source, 0x20);
            dashpot.m_point[1] = ReadVector4(source, 0x30);
            dashpot.m_strength = source.F32(0x40);
            dashpot.m_damping = source.F32(0x44);
            return made;
        }
        auto made = std::make_unique<PairAction<hk::AngularDashpotAction>>(a, b);
        hk::AngularDashpotAction& dashpot = made->Settings();
        dashpot.m_rotation.vec = { source.F32(0x20), source.F32(0x24), source.F32(0x28), source.F32(0x2C) };
        dashpot.m_strength = source.F32(0x30);
        dashpot.m_damping = source.F32(0x34);
        return made;
    }
    if (is("hkpMotorAction") || is("hkpReorientAction")) {
        if (!a) {
            Complain("%s: the body is missing", cls);
            return nullptr;
        }
        if (is("hkpMotorAction"))
            return std::make_unique<MotorStep>(a, ReadVector4(source, 0x20), source.F32(0x30), source.F32(0x34),
                                               source.U8(0x38) != 0);
        return std::make_unique<ReorientStep>(a, ReadVector4(source, 0x20), ReadVector4(source, 0x30), source.F32(0x40),
                                              source.F32(0x44));
    }
    Complain("no action of class \"%s\" can be made", cls);
    return nullptr;
}

} // namespace physics
} // namespace sly

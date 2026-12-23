// openTIT - physics objects from packfiles: the data, its systems and bodies (see PhysicsPackfile.h).
#include "sly/physics/PhysicsPackfile.h"

#include "middleware/havok/hkConstraintDataLayouts.h"
#include "middleware/havok/hkParametricCurve.h"
#include "middleware/havok/hkUFloat8.h"
#include "platform/Platform.h"
#include "sly/physics/PhysicsConstraints.h"
#include "sly/physics/PhysicsResources.h"

#include <cctype>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstring>

namespace sly {
namespace physics {

namespace {

// hkpMotion::MotionType
enum HavokMotion : uint8_t {
    kMotion_Keyframed = 4,
    kMotion_Fixed = 5,
};

MotionType ToMotionType(uint8_t havokType)
{
    switch (havokType) {
    case kMotion_Keyframed: return MotionType::Keyframed;
    case kMotion_Fixed: return MotionType::Fixed;
    default: return MotionType::Dynamic;
    }
}

bool IsFinite(const ape::Vec3& v) { return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z); }

bool IsFinite(const ape::Matrix34& m)
{
    return IsFinite(m.xAxis) && IsFinite(m.yAxis) && IsFinite(m.zAxis) && IsFinite(m.translation);
}

} // namespace

PackfileReader::PackfileReader(const char* name, uint32_t size) : m_name(name && *name ? name : "(unnamed)"), m_size(size)
{
    constexpr uint32_t kLargestFile = 256u << 20;
    if (m_size == 0)
        m_size = kLargestFile;
}

PackfileReader::~PackfileReader()
{
    for (const auto& [place, body] : m_bodies)
        if (body)
            body->RemoveReference();
}

void PackfileReader::Complain(const char* format, ...)
{
    char text[256];
    va_list args;
    va_start(args, format);
    std::vsnprintf(text, sizeof text, format, args);
    va_end(args);
    for (char& c : text)   // names from a damaged file
        if (c && !std::isprint(static_cast<unsigned char>(c)))
            c = '?';
    ++m_numProblems;
    if (m_seenProblems.insert(text).second)
        plat::Log(plat::LogLevel::Warning, "Physics data \"%s\": %s\n", m_name.c_str(), text);
}

PackfileReader::Quantity PackfileReader::ReadArray(const View& at, uint32_t field, uint32_t elementSize, const char* what)
{
    const int32_t count = at.ArraySize(field);
    if (count == 0)
        return {};
    const View data = at.ArrayData(field);
    if (!data.Valid()) {
        Complain("%s: %d entries, but no data", what, int(count));
        return {};
    }
    if (count < 0 || uint64_t(count) * elementSize > m_size) {
        Complain("%s: %d entries do not fit into the file", what, int(count));
        return {};
    }
    return { data, count };
}

ape::Vec3 PackfileReader::ReadVec3(const View& at, uint32_t field)
{
    return { at.F32(field), at.F32(field + 4), at.F32(field + 8), 0.0f };
}

ape::Matrix34 PackfileReader::ReadTransform(const View& at, uint32_t field)
{
    ape::Matrix34 m;
    m.xAxis = ReadVec3(at, field);
    m.yAxis = ReadVec3(at, field + 0x10);
    m.zAxis = ReadVec3(at, field + 0x20);
    m.translation = ReadVec3(at, field + 0x30);
    return m;
}

// The upper 16 bits of a float.
float PackfileReader::ReadHalf(const View& at, uint32_t field)
{
    const uint32_t bits = uint32_t(at.U16(field)) << 16;
    float value;
    std::memcpy(&value, &bits, sizeof value);
    return value;
}

std::vector<ape::Vec3> PackfileReader::ReadPoints(const View& at, uint32_t field, const char* what)
{
    const Quantity points = ReadArray(at, field, 0x10, what);
    std::vector<ape::Vec3> out;
    out.reserve(size_t(points.count));
    for (int32_t i = 0; i < points.count; ++i) {
        out.push_back(ReadVec3(points.data, uint32_t(i) * 0x10));
        if (!IsFinite(out.back())) {
            Complain("%s: a vertex that is no number", what);
            return {};
        }
    }
    return out;
}

std::vector<uint16_t> PackfileReader::ReadWords(const View& at, uint32_t field, const char* what)
{
    const Quantity words = ReadArray(at, field, 2, what);
    std::vector<uint16_t> out(static_cast<size_t>(words.count));
    for (int32_t i = 0; i < words.count; ++i)
        out[size_t(i)] = words.data.U16(uint32_t(i) * 2);
    return out;
}

// hkpRigidBody. A keyframed body keeps the motion it has once it is let go in another object (savedMotion), which is
// where its mass comes from.
// NOTE: the deactivation state, the time factor and the callbacks' bookkeeping start afresh; the response modifier flags
// belong to agents the port has none of.
Body* PackfileReader::ReadBody(const View& source)
{
    if (!source.Valid())
        return nullptr;
    const auto known = m_bodies.find({ source.section, source.offset });
    if (known != m_bodies.end()) {
        if (known->second)
            known->second->AddReference();
        return known->second;
    }
    Body*& entry = m_bodies[{ source.section, source.offset }];
    entry = nullptr;
    if (std::strcmp(source.ClassName(), "hkpRigidBody")) {
        Complain("\"%s\" found in the place of a rigid body", source.ClassName());
        return nullptr;
    }

    constexpr uint32_t kMotion = 0xE0, kMotionState = kMotion + 0x10;
    const uint8_t havokMotion = source.U8(kMotion + 0x08);
    BodyInfo info;
    info.transform = ReadTransform(source, kMotionState);
    if (!IsFinite(info.transform)) {
        Complain("a body whose place is no number");
        return nullptr;
    }
    // With a response type of its own a body only reports its contacts (2) or has none at all (3).
    constexpr uint8_t kResponseNone = 3;
    if (source.U8(0x88) != kResponseNone)
        info.shape = ReadShape(source.Pointer(0x10));
    info.motionType = ToMotionType(havokMotion);
    info.friction = source.F32(0x8C);
    info.restitution = source.F32(0x90);
    info.linearDamping = ReadHalf(source, kMotionState + 0xA4);
    info.angularDamping = ReadHalf(source, kMotionState + 0xA6);
    info.gravityFactor = ReadHalf(source, kMotion + 0x11E);
    info.filterInfo = source.U32(0x2C);
    info.qualityType = source.U8(0x2A);

    View massOwner = source.At(kMotion);
    if (const View saved = source.Pointer(kMotion + 0x118); saved.Valid()) {
        massOwner = saved;
        info.linearDamping = ReadHalf(saved, 0x10 + 0xA4);
        info.angularDamping = ReadHalf(saved, 0x10 + 0xA6);
        info.gravityFactor = ReadHalf(saved, 0x11E);
    }
    const float inverseMass = massOwner.F32(0xCC);
    info.mass = inverseMass > 0.0f ? 1.0f / inverseMass : 1.0f;

    auto* const body = new Body(info);
    if (inverseMass > 0.0f) {
        const ape::Vec3 inverseInertia = ReadVec3(massOwner, 0xC0);
        ape::Matrix34 inverse = IdentityFrame();
        inverse.xAxis.x = inverseInertia.x;
        inverse.yAxis.y = inverseInertia.y;
        inverse.zAxis.z = inverseInertia.z;
        body->SetInertiaInvLocal(inverse);
    }
    body->SetLocalCenterOfMass(ReadVec3(source, kMotionState + 0x40 + 0x40));
    if (!body->IsStatic())
        body->SetSolvedVelocities(ReadVec3(source, kMotion + 0xD0), ReadVec3(source, kMotion + 0xE0));
    if (const uint8_t limit = source.U8(kMotionState + 0xAA))
        body->SetMaxLinearVelocity(hk::UFloat8::tableValue(limit));
    if (const uint8_t limit = source.U8(kMotionState + 0xAB))
        body->SetMaxAngularVelocity(hk::UFloat8::tableValue(limit));
    if (const float depth = source.F32(0x5C); depth > 0.0f && std::isfinite(depth))
        body->SetAllowedPenetrationDepth(depth);
    body->SetName(source.String(0x78));
    body->field_A6 = source.U16(0xA6);
    body->autoRemoveLevel = int8_t(source.U8(0xCC));

    const Quantity properties = ReadArray(source, 0x7C, 0x10, "body properties");
    for (int32_t i = 0; i < properties.count; ++i) {
        const View property = properties.data.At(uint32_t(i) * 0x10);
        body->SetProperty(property.U32(0), uint64_t(property.U32(8)) << 32 | property.U32(12));
    }
    entry = body;   // keeps the first reference
    body->AddReference();
    return body;
}

// hkpWorldCinfo. Its filters, watchdog and the sizes of the console's job lists are not taken over: the game puts its
// own filter in their place.
void PackfileReader::ReadWorldInfo(const View& source, PhysicsData& out)
{
    if (!source.Valid())
        return;
    out.hasWorldInfo = true;
    out.gravity = ReadVec3(source, 0x10);
    out.worldBox = { ReadVec3(source, 0x30), ReadVec3(source, 0x40) };

    hk::WorldCinfo& info = out.worldInfo;
    const auto toHk = [](const ape::Vec3& v) { return hk::Vector4{ v.x, v.y, v.z, 0.0f }; };
    // Settings that make no sense stay at Havok's defaults.
    const auto readPositive = [&](uint32_t field, float& value) {
        const float stored = source.F32(field);
        if (stored > 0.0f && std::isfinite(stored))
            value = stored;
        else
            Complain("world description: a setting (+0x%X) of %g", unsigned(field), double(stored));
    };
    const auto readCount = [&](uint32_t field, int32_t& value) {
        constexpr int32_t kMost = 256;
        const int32_t stored = source.I32(field);
        if (stored > 0 && stored <= kMost)
            value = stored;
        else
            Complain("world description: a count (+0x%X) of %d", unsigned(field), int(stored));
    };
    info.m_gravity = toHk(out.gravity);
    info.m_broadPhaseWorldAabbMin = toHk(out.worldBox.min);
    info.m_broadPhaseWorldAabbMax = toHk(out.worldBox.max);
    readPositive(0x24, info.m_contactRestingVelocity);
    readPositive(0x50, info.m_collisionTolerance);
    readPositive(0x5C, info.m_expectedMaxLinearVelocity);
    readPositive(0x64, info.m_expectedMinPsiDeltaTime);
    readPositive(0x74, info.m_solverTau);
    readPositive(0x78, info.m_solverDamp);
    readCount(0x7C, info.m_solverIterations);
    readCount(0x80, info.m_solverMicrosteps);
    readPositive(0x84, info.m_maxConstraintViolation);
    info.m_snapCollisionToConvexEdgeThreshold = source.F32(0x8C);
    info.m_snapCollisionToConcaveEdgeThreshold = source.F32(0x90);
    info.m_enableToiWeldRejection = source.U8(0x94) != 0;
    info.m_shouldActivateOnRigidBodyTransformChange = source.U8(0xA3) != 0;
    readPositive(0xA4, info.m_deactivationReferenceDistance);
    info.m_toiCollisionResponseRotateNormal = source.F32(0xA8);
    readPositive(0xC8, info.m_numToisTillAllowedPenetrationSimplifiedToi);
    readPositive(0xCC, info.m_numToisTillAllowedPenetrationToi);
    readPositive(0xD0, info.m_numToisTillAllowedPenetrationToiHigher);
    readPositive(0xD4, info.m_numToisTillAllowedPenetrationToiForced);
    info.m_enableDeactivation = source.U8(0xD8) != 0;
}

// hkpAabbPhantom, hkpSimpleShapePhantom and hkpCachingShapePhantom.
void PackfileReader::ReadPhantoms(const View& system, PhysicsSystem& out)
{
    const Quantity phantoms = ReadArray(system, 0x2C, 4, "phantoms");
    for (int32_t i = 0; i < phantoms.count; ++i) {
        const View source = phantoms.data.Pointer(uint32_t(i) * 4);
        if (!source.Valid())
            continue;
        const char* const cls = source.ClassName();
        Phantom* phantom = nullptr;
        if (!std::strcmp(cls, "hkpAabbPhantom")) {
            phantom = new Phantom(ape::Aabb{ ReadVec3(source, 0xA0), ReadVec3(source, 0xB0) });
        } else if (!std::strcmp(cls, "hkpSimpleShapePhantom") || !std::strcmp(cls, "hkpCachingShapePhantom")) {
            phantom = new Phantom(ReadShape(source.Pointer(0x10)), ReadTransform(source, 0xA0));
        } else {
            Complain("no phantom of class \"%s\" can be made", cls);
            continue;
        }
        phantom->SetFilterInfo(source.U32(0x2C));
        phantom->SetName(source.String(0x78));
        const Quantity properties = ReadArray(source, 0x7C, 0x10, "phantom properties");
        for (int32_t k = 0; k < properties.count; ++k) {
            const View property = properties.data.At(uint32_t(k) * 0x10);
            phantom->SetProperty(property.U32(0), uint64_t(property.U32(8)) << 32 | property.U32(12));
        }
        out.phantoms.push_back(phantom);
    }
}

// hkpPhysicsData: the world description and the systems, each with its bodies, constraints, actions and phantoms.
std::unique_ptr<PhysicsData> PackfileReader::ReadData(const View& source)
{
    if (!source.Valid())
        return nullptr;
    auto data = std::make_unique<PhysicsData>();
    ReadWorldInfo(source.Pointer(0x08), *data);
    const Quantity systems = ReadArray(source, 0x0C, 4, "physics systems");
    for (int32_t s = 0; s < systems.count; ++s) {
        const View system = systems.data.Pointer(uint32_t(s) * 4);
        if (!system.Valid())
            continue;
        const char* const cls = system.ClassName();
        if (std::strcmp(cls, "hkpPhysicsSystem") && std::strcmp(cls, "hkpPhysicsSystemWithContacts")) {
            Complain("\"%s\" found in the place of a physics system", cls);
            continue;
        }
        PhysicsSystem& out = data->systems.emplace_back();
        if (const char* name = system.String(0x38))
            out.name = name;
        out.isActive = system.U8(0x40) != 0;
        const Quantity bodies = ReadArray(system, 0x08, 4, "rigid bodies");
        for (int32_t b = 0; b < bodies.count; ++b) {
            const View body = bodies.data.Pointer(uint32_t(b) * 4);
            if (Body* const made = ReadBody(body)) {
                out.bodies.push_back(made);
                const View shape = body.Pointer(0x10);
                out.havokShapeTypes.push_back(shape.Valid() ? shape.U8(0x08) : uint8_t(0xFF));
            }
        }
        const Quantity constraints = ReadArray(system, 0x14, 4, "constraints");
        for (int32_t c = 0; c < constraints.count; ++c) {
            const std::vector<Constraint*> joints = ReadConstraint(constraints.data.Pointer(uint32_t(c) * 4));
            out.constraints.insert(out.constraints.end(), joints.begin(), joints.end());
        }
        const Quantity actions = ReadArray(system, 0x20, 4, "actions");
        for (int32_t a = 0; a < actions.count; ++a)
            if (std::unique_ptr<Action> action = ReadAction(actions.data.Pointer(uint32_t(a) * 4)))
                out.actions.push_back(std::move(action));
        ReadPhantoms(system, out);
    }
    return data;
}

} // namespace physics
} // namespace sly

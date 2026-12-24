// openTIT - Wheeled vehicle definition parts (see WheeledVehicleParts.h).
#include "sly/objects/WheeledVehicleParts.h"

#include "ape/memory/ApeAllocator.h"
#include "ape/core/ApeString.h"
#include "ape/xml/ApeXml.h"

#include <cstring>

namespace sly {
namespace objects {

// @func 0x0022CDE4 WheeledVehicleEngineDesc::Parse
void WheeledVehicleEngineDesc::Parse(ape::xml::XmlElement* root, ape::xml::XmlElement* elem)
{
    (void)root;
    if (!elem)
        return;
    // True when the attribute was given.
    auto read = [elem](uint32_t attr, float& value) {
        return elem->GetFloat(attr, &value, value) == ape::xml::kQuery_Ok;
    };

    read(ape::NameHash("minRPM"), minRPM);
    read(ape::NameHash("OptimalRPM"), optimalRPM);
    read(ape::NameHash("maxRPM"), maxRPM);
    read(ape::NameHash("maxTorque"), maxTorque);
    if (read(0xB9929A14u, field_10))
        field_10 -= maxTorque;
    read(ape::NameHash("MaxPitchAngle"), maxPitchAngle);
    if (read(0xFE6B4E76u, field_18))
        field_18 -= maxTorque;
    read(ape::NameHash("torqueFactorAtMinRPM"), torqueFactorAtMinRPM);
    read(ape::NameHash("torqueFactorAtMaxRPM"), torqueFactorAtMaxRPM);
    read(ape::NameHash("resistanceFactorAtMinRPM"), resistanceFactorAtMinRPM);
    read(ape::NameHash("ResistanceFactorAtOptimalRPM"), resistanceFactorAtOptimalRPM);
    read(ape::NameHash("resistanceFactorAtMaxRPM"), resistanceFactorAtMaxRPM);
    read(ape::NameHash("clutchSlipRPM"), clutchSlipRPM);
    constexpr uint32_t kAttrs34[9] = {ape::NameHash("vehicleTopSpeed"), 0x199012B5u, 0x3C62C907u, 0x5497B0D4u, 0xA2F8435Au,
                                      0x41DDD71Au, ape::NameHash("turboMinTime"), ape::NameHash("turboMaxTime"), 0x4B4910D7u};
    for (int i = 0; i < 9; ++i)
        read(kAttrs34[i], field_34[i]);
    elem->GetBool(ape::NameHash("SetMaxLinearVelocity"), &setMaxLinearVelocity, setMaxLinearVelocity);
    read(0x87B7924Cu, field_5C);
    read(0xDD3EA7BAu, field_60);
    read(0xCA98C11Eu, field_64);
}

// @func 0x0022D1E0 WheeledVehicleTransmissionDesc::Parse
void WheeledVehicleTransmissionDesc::Parse(ape::xml::XmlElement* root, ape::xml::XmlElement* elem)
{
    constexpr uint32_t kElem_Gear = ape::NameHash("Gear");
    constexpr uint32_t kAttr_Ratio = ape::NameHash("Ratio");
    (void)root;
    if (!elem)
        return;
    elem->GetFloat(ape::NameHash("downshiftRPM"), &downshiftRPM, downshiftRPM);
    elem->GetFloat(ape::NameHash("upshiftRPM"), &upshiftRPM, upshiftRPM);
    elem->GetFloat(ape::NameHash("clutchDelayTime"), &clutchDelayTime, clutchDelayTime);
    elem->GetFloat(ape::NameHash("reverseGearRatio"), &reverseGearRatio, reverseGearRatio);
    for (ape::xml::XmlElement* child = elem->FirstChildElement(); child; child = child->NextSiblingElement()) {
        if (!child->IsValid() || child->GetNameHash() != kElem_Gear)
            continue;
        float ratio = 2.0f;
        child->GetFloat(kAttr_Ratio, &ratio, 2.0f);
        gearRatios.PushBack(ratio);
    }
}

// @func 0x0022A7B0 WheeledVehicleControlsDesc::Parse
void WheeledVehicleControlsDesc::Parse(ape::xml::XmlElement* root, ape::xml::XmlElement* elem)
{
    constexpr uint32_t kValueAttrs[13] = {0x073FDA26u, 0x828A472Cu, 0x830581A9u, 0x656C2768u, 0x8CAF155Eu,
                                          0xB12704BBu, 0x20541870u, 0x800468F9u, 0xE71A7685u, 0xC5998708u,
                                          0x6F1FE90Fu, 0x78B2E37Fu, 0xE627F803u};
    constexpr uint32_t kFlagAttrs[4] = {ape::NameHash("AllowHandbrake"), 0xAF71B899u, 0xE36D9B92u, 0xCBEB973Fu};
    constexpr uint32_t kValue38Attrs[3] = {0x2F0F9838u, 0x1C738971u, 0x5D88B981u};
    (void)root;
    if (!elem)
        return;
    for (int i = 0; i < 13; ++i) {
        // The two values after +0x0C fall back to it.
        const float fallback = (i == 4 || i == 5) ? values[3] : values[i];
        elem->GetFloat(kValueAttrs[i], &values[i], fallback);
    }
    for (int i = 0; i < 4; ++i)
        elem->GetBool(kFlagAttrs[i], &flags[i], flags[i]);
    for (int i = 0; i < 3; ++i)
        elem->GetFloat(kValue38Attrs[i], &values38[i], values38[i]);
    elem->GetBool(0x4587F608u, &flag44, flag44);
    if (values[2] > 1.0f)
        values[2] = 1.0f;
    if (values[2] < 0.0f)
        values[2] = 0.0f;
}

// @func 0x00229F70 WheeledVehicleEffectDesc::Parse
void WheeledVehicleEffectDesc::Parse(ape::xml::XmlElement* elem)
{
    constexpr uint32_t kAttr_Offset = ape::NameHash("Offset");
    constexpr uint32_t kAttr_Rot = ape::NameHash("Rot");
    if (!elem)
        return;
    elem->GetHash(ape::NameHash("EmitterDef"), &emitterDef, emitterDef);
    float o[3] = {offset.x, offset.y, offset.z};
    elem->GetVec3(kAttr_Offset, o, o);
    offset = {o[0], o[1], o[2], offset.pad};
    elem->GetFloat(0x08DD8365u, &field_24, field_24);
    elem->GetFloat(0x12E79A42u, &field_28, field_28);
    elem->GetBool(0x5312BD7Bu, &field_34, field_34);
    elem->GetBool(0x0F59A2ECu, &field_35, field_35);
    elem->GetBool(0x8B8C3D4Bu, &field_36, field_36);
    elem->GetFloat(0x9526986Bu, &field_38, field_38);
    elem->GetFloat(0x0FC125FCu, &field_3C, field_3C);

    // Euler angles (degrees when given) to a quaternion.
    constexpr float kZero[3] = {0.0f, 0.0f, 0.0f};
    float angles[3];
    if (elem->GetVec3(kAttr_Rot, angles, kZero) == ape::xml::kQuery_Ok) {
        for (float& a : angles)
            a *= 0.0174532925f;
    }
    const float hx = angles[0] * 0.5f, hy = angles[1] * 0.5f, hz = angles[2] * 0.5f;
    const float cy = ape::FastCos(hy), cz = ape::FastCos(hz), cx = ape::FastCos(hx);
    const float sy = ape::FastSin(hy), sz = ape::FastSin(hz), sx = ape::FastSin(hx);
    rotation.x = sy * sz * cx + cy * cz * sx;
    rotation.y = cz * sy * cx + cy * sz * sx;
    rotation.z = cy * sz * cx - cz * sy * sx;
    rotation.w = cy * cz * cx - sy * sz * sx;

    elem->GetFloat(0xF7654CCAu, &field_2C, field_2C);
    elem->GetFloat(0xF7654BDCu, &field_30, field_30);
    auto unit = [](float v) {
        const float upper = v < 1.0f ? v : 1.0f;
        return upper > 0.0f ? upper : 0.0f;
    };
    field_2C = unit(field_2C);
    field_30 = unit(field_30);
}

// @func 0x0022A310 WheeledVehicleEffectsDesc::Parse
void WheeledVehicleEffectsDesc::Parse(ape::xml::XmlElement* root, ape::xml::XmlElement* elem)
{
    constexpr uint32_t kHashAttrs[6] = {0x1B080CD1u, 0x29B8712Au, 0xAEFB8B49u,
                                        ape::NameHash("TurboScript"), ape::NameHash("HornScript"), 0x6350BDB4u};
    constexpr uint32_t kElem_Effect = 0xEDA93D29u;
    (void)root;
    if (!elem)
        return;
    for (int i = 0; i < 6; ++i)
        elem->GetHash(kHashAttrs[i], &hashes[i], hashes[i]);
    elem->GetFloat(0xC4EC7385u, &field_2C, field_2C);
    for (ape::xml::XmlElement* child = elem->FirstChildElement(); child; child = child->NextSiblingElement()) {
        if (!child->IsValid() || child->GetNameHash() != kElem_Effect)
            continue;
        WheeledVehicleEffectDesc effect;
        effect.Parse(child);
        effects.PushBack(effect);
    }
}

// @func 0x0022A610 WheeledVehicleEffectsDesc::AppendEffects
void WheeledVehicleEffectsDesc::AppendEffects(ape::ApeTArray<WheeledVehicleEffectDesc>& to,
                                              const ape::ApeTArray<WheeledVehicleEffectDesc>& from,
                                              bool onlyField36)
{
    for (size_t i = 0; i < from.Count(); ++i) {
        const WheeledVehicleEffectDesc& effect = from[i];
        if (onlyField36 && !effect.field_36)
            continue;
        to.PushBack(effect);
    }
}

// @func 0x00229CC4 WheeledVehicleSoundsDesc::Parse
void WheeledVehicleSoundsDesc::Parse(ape::xml::XmlElement* root, ape::xml::XmlElement* elem)
{
    constexpr uint32_t kHash24Attrs[5] = {0x79930AF1u, 0x6E695AF2u, 0xA26189D4u, 0x2289ADF9u, 0x228D0181u};
    (void)root;
    if (!elem)
        return;
    elem->GetFloat(0x37D348F8u, &field_38, field_38);
    elem->GetFloat(0x45C73F02u, &impactSoundSpeed, impactSoundSpeed);
    elem->GetFloat(0x85FDED67u, &impactSoundInterval, impactSoundInterval);
    elem->GetFloat(0x459F3B32u, &field_44, field_44);
    elem->GetFloat(0x012409E4u, &field_48, field_48);
    elem->GetFloat(0x7F549444u, &field_10, field_10);
    elem->GetFloat(0x52CCA2BCu, &field_18, field_18);
    elem->GetFloat(0x9CD41A9Eu, &field_20, field_20);
    elem->GetHash(ape::NameHash("SoundBank"), &soundBank, 0);
    for (int i = 0; i < 5; ++i)
        elem->GetHash(kHash24Attrs[i], &hashes24[i], hashes24[i]);
    elem->GetHash(0x736363FDu, &field_04, field_04);
    elem->GetHash(0x35453DCFu, &field_0C, field_0C);
    elem->GetHash(0x35454047u, &field_14, field_14);
    elem->GetHash(0x73609267u, &field_1C, field_1C);
}

// @func 0x0022AB00 WheeledVehicleWheelDesc::WheeledVehicleWheelDesc
WheeledVehicleWheelDesc::WheeledVehicleWheelDesc() = default;

namespace {

constexpr float kDegToRad = 0.0174532925f;

void ReadFloat(ape::xml::XmlElement* elem, uint32_t attr, float& value)
{
    elem->GetFloat(attr, &value, value);
}

// True when the attribute was given.
bool ReadVec3(ape::xml::XmlElement* elem, uint32_t attr, ape::Vec3& value)
{
    float v[3] = {value.x, value.y, value.z};
    const bool given = elem->GetVec3(attr, v, v) == ape::xml::kQuery_Ok;
    value = {v[0], v[1], v[2], value.pad};
    return given;
}

void CopyXYZ(ape::Vec3& to, const ape::Vec3& from)
{
    to.x = from.x;
    to.y = from.y;
    to.z = from.z;
}

} // namespace

void WheeledVehicleWheelDesc::CopySettings(const WheeledVehicleWheelDesc& other, bool onlyField36)
{
    CopyXYZ(rotation, other.rotation);
    CopyXYZ(visualOffset, other.visualOffset);
    field_20 = other.field_20;
    field_24 = other.field_24;
    mirror = other.mirror;
    std::memcpy(rbDefName, other.rbDefName, sizeof(rbDefName));
    geomName = other.geomName;
    physicsObject = other.physicsObject;
    geomDef = other.geomDef;
    radius = other.radius;
    mass = other.mass;
    width = other.width;
    friction = other.friction;
    field_70 = other.field_70;
    viscosityFriction = other.viscosityFriction;
    maxFriction = other.maxFriction;
    slipAngle = other.slipAngle;
    forceFeedbackMultiplier = other.forceFeedbackMultiplier;
    steers = other.steers;
    torqueRatio = other.torqueRatio;
    maxBreakingTorque = other.maxBreakingTorque;
    minPedalInputToBlock = other.minPedalInputToBlock;
    isConnectedToHandbrake = other.isConnectedToHandbrake;
    CopyXYZ(hardpointChassisSpace, other.hardpointChassisSpace);
    CopyXYZ(directionChassisSpace, other.directionChassisSpace);
    springLength = other.springLength;
    springStrength = other.springStrength;
    dampingCompression = other.dampingCompression;
    dampingRelaxation = other.dampingRelaxation;
    if (this == &other)
        return;
    for (int i = 0; i < 5; ++i)
        WheeledVehicleEffectsDesc::AppendEffects(effects[i], other.effects[i], onlyField36);
}

// @func 0x0022C01C WheeledVehicleWheelDesc::CopyFrom
void WheeledVehicleWheelDesc::CopyFrom(const WheeledVehicleWheelDesc& other)
{
    if (this == &other)
        return;
    CopySettings(other, false);
}

// @func 0x0022AD08 WheeledVehicleWheelDesc::Parse
void WheeledVehicleWheelDesc::Parse(ape::xml::XmlElement* root, ape::xml::XmlElement* elem)
{
    // Child blocks. NOTE: their element names are not in the executable.
    constexpr uint32_t kElem_Brake = ape::NameHash("WheelBrake");        // maxBreakingTorque, minPedalInputToBlock, ...
    constexpr uint32_t kElem_Chassis = ape::NameHash("WheelChassis");        // Radius, Mass, Width, Friction, ...
    constexpr uint32_t kElem_Transmission = ape::NameHash("WheelTransmission");           // torqueRatio
    constexpr uint32_t kElem_Effects = ape::NameHash("WheelEffects");      // the five effect lists
    constexpr uint32_t kElem_Suspension = ape::NameHash("WheelSuspension");   // hardpoint, direction, spring, damping
    constexpr uint32_t kElem_Steering = ape::NameHash("WheelSteering");           // steers
    constexpr uint32_t kElem_Visual = ape::NameHash("WheelVisual");         // placement, rigid body and geometry names
    constexpr uint32_t kElem_Friction = ape::NameHash("Friction");  // "Friction" (child of kElem_Chassis)
    constexpr uint32_t kEffectLists[5] = {0x5B4BB0FFu, 0xDE9690C9u, 0x488150E6u, 0x3DE7EC56u, 0xB8B2C293u};
    constexpr uint32_t kAttr_Inherit = ape::NameHash("inherit");
    constexpr uint32_t kAttr_Name = ape::NameHash("name");
    (void)root;
    if (!elem)
        return;

    uint32_t inherit = 0;
    if (elem->GetHash(kAttr_Inherit, &inherit, 0) == ape::xml::kQuery_Ok) {
        if (WheeledVehicleWheelDesc* base = *WheelDescRegistry().Find(inherit))
            CopySettings(*base, true);
    }

    for (ape::xml::XmlElement* child = elem->FirstChildElement(); child; child = child->NextSiblingElement()) {
        switch (child->IsValid() ? child->GetNameHash() : 0) {
        case kElem_Brake:
            ReadFloat(child, ape::NameHash("maxBreakingTorque"), maxBreakingTorque);
            ReadFloat(child, ape::NameHash("minPedalInputToBlock"), minPedalInputToBlock);
            child->GetBool(ape::NameHash("isConnectedToHandbrake"), &isConnectedToHandbrake, isConnectedToHandbrake);
            break;
        case kElem_Chassis: {
            ReadFloat(child, ape::NameHash("Radius"), radius);
            ReadFloat(child, ape::NameHash("Mass"), mass);
            ReadFloat(child, ape::NameHash("width"), width);
            ReadFloat(child, ape::NameHash("friction"), friction);
            ReadFloat(child, 0xB41852CCu, field_70);
            ReadFloat(child, 0x0BAD15C7u, viscosityFriction);
            ReadFloat(child, ape::NameHash("maxFriction"), maxFriction);
            ReadFloat(child, ape::NameHash("forceFeedbackMultiplier"), forceFeedbackMultiplier);
            ReadFloat(child, ape::NameHash("maxContactBodyAcceleration"), maxContactBodyAcceleration);
            ReadFloat(child, 0x5B1809E3u, field_88);
            if (child->GetFloat(ape::NameHash("slipAngle"), &slipAngle, slipAngle) == ape::xml::kQuery_Ok)
                slipAngle *= kDegToRad;
            for (ape::xml::XmlElement* point = child->FirstChildElement(); point;
                 point = point->NextSiblingElement()) {
                if (!point->IsValid() || point->GetNameHash() != kElem_Friction)
                    continue;
                // NOTE: both angles fall back to lowAngle on the console.
                float angle = -1.0f;
                if (point->GetFloat(ape::NameHash("lowAngle"), &angle, lowAngle) == ape::xml::kQuery_Ok)
                    lowAngle = angle * kDegToRad;
                point->GetFloat(ape::NameHash("lowAngleFriction"), &lowFriction, friction);
                point->GetFloat(0xEF327CDFu, &lowMaxFriction, maxFriction);
                if (point->GetFloat(ape::NameHash("highAngle"), &angle, lowAngle) == ape::xml::kQuery_Ok)
                    highAngle = angle * kDegToRad;
                point->GetFloat(ape::NameHash("highAngleFriction"), &highFriction, friction);
                point->GetFloat(0xCD348F4Du, &highMaxFriction, maxFriction);
            }
            break;
        }
        case kElem_Transmission:
            ReadFloat(child, ape::NameHash("torqueRatio"), torqueRatio);
            break;
        case kElem_Effects:
            for (ape::xml::XmlElement* item = child->FirstChildElement(); item; item = item->NextSiblingElement()) {
                if (!item->IsValid())
                    continue;
                for (int list = 0; list < 5; ++list) {
                    if (item->GetNameHash() != kEffectLists[list])
                        continue;
                    WheeledVehicleEffectDesc effect;
                    effect.Parse(item);
                    effects[list].PushBack(effect);
                    break;
                }
            }
            break;
        case kElem_Suspension:
            ReadVec3(child, ape::NameHash("hardpointChassisSpace"), hardpointChassisSpace);
            ReadVec3(child, ape::NameHash("directionChassisSpace"), directionChassisSpace);
            ReadFloat(child, ape::NameHash("springLength"), springLength);
            ReadFloat(child, ape::NameHash("springStrength"), springStrength);
            ReadFloat(child, ape::NameHash("dampingCompression"), dampingCompression);
            ReadFloat(child, ape::NameHash("dampingRelaxation"), dampingRelaxation);
            break;
        case kElem_Steering:
            child->GetBool(0x049A10B7u, &steers, steers);
            break;
        case kElem_Visual: {
            child->GetBool(ape::NameHash("Mirror"), &mirror, mirror);
            ReadVec3(child, ape::NameHash("VisualOffset"), visualOffset);
            if (ReadVec3(child, ape::NameHash("VisualRot"), rotation)) {
                rotation.x *= kDegToRad;
                rotation.y *= kDegToRad;
                rotation.z *= kDegToRad;
            }
            if (const char* name = child->GetString("rbDefName"))
                ape::StrNCopy(rbDefName, name, 0x20);
            child->GetHash(ape::NameHash("geomDefName"), &geomName, geomName);
            child->GetHash(0xDA62FB8Au, &field_20, field_20);
            child->GetHash(0x6EBA722Cu, &field_24, field_24);
            break;
        }
        default:
            break;
        }
    }

    // A named wheel is registered (as a copy) for later "inherit"s.
    uint32_t name = 0;
    if (elem->GetHash(kAttr_Name, &name, 0) == ape::xml::kQuery_Ok) {
        auto* copy = new WheeledVehicleWheelDesc();
        copy->CopySettings(*this, false);
        WheelDescRegistry().Add(name, copy);
    }
}

// @func 0x0022C2B0 WheeledVehicleAxleDesc::Parse
void WheeledVehicleAxleDesc::Parse(ape::xml::XmlElement* root, ape::xml::XmlElement* elem, float* radiusSum)
{
    constexpr uint32_t kElem_Chassis = ape::NameHash("Wheel");
    if (!elem)
        return;
    elem->GetHash(ape::NameHash("geomDefName"), &geomName, geomName);
    elem->GetBool(ape::NameHash("Mirror"), &mirror, mirror);
    for (ape::xml::XmlElement* child = elem->FirstChildElement(); child; child = child->NextSiblingElement()) {
        if (!child->IsValid() || child->GetNameHash() != kElem_Chassis)
            continue;
        wheels.emplace_back();
        WheeledVehicleWheelDesc& wheel = wheels.back();
        wheel.Parse(root, child);
        *radiusSum += wheel.radius;
    }
}

// @func 0x0022C840 WheeledVehicleChassisDesc::Parse
void WheeledVehicleChassisDesc::Parse(ape::xml::XmlElement* root, ape::xml::XmlElement* elem)
{
    constexpr uint32_t kElem_Axle = ape::NameHash("Axle");
    if (!elem)
        return;
    ReadVec3(elem, 0xB5DC4B5Du, axisX);
    ReadVec3(elem, 0xB5DC4B5Eu, axisY);
    ReadVec3(elem, 0xB5DC4B5Fu, axisZ);
    ReadFloat(elem, ape::NameHash("torqueRollFactor"), torqueRollFactor);
    ReadFloat(elem, ape::NameHash("torquePitchFactor"), torquePitchFactor);
    ReadFloat(elem, ape::NameHash("torqueYawFactor"), torqueYawFactor);
    ReadFloat(elem, 0x2DD35596u, field_3C);
    ReadFloat(elem, 0x167F1025u, field_40);
    ReadFloat(elem, ape::NameHash("extraTorqueFactor"), extraTorqueFactor);
    ReadFloat(elem, ape::NameHash("maxVelocityForPositionalFriction"), maxVelocityForPositionalFriction);
    ReadFloat(elem, ape::NameHash("chassisUnitInertiaYaw"), chassisUnitInertiaYaw);
    ReadFloat(elem, ape::NameHash("chassisUnitInertiaRoll"), chassisUnitInertiaRoll);
    ReadFloat(elem, ape::NameHash("chassisUnitInertiaPitch"), chassisUnitInertiaPitch);
    ReadFloat(elem, ape::NameHash("frictionEqualizer"), frictionEqualizer);
    ReadFloat(elem, ape::NameHash("normalClippingAngleCos"), normalClippingAngleCos);
    ReadFloat(elem, ape::NameHash("maxFrictionSolverMassRatio"), maxFrictionSolverMassRatio);
    ReadFloat(elem, ape::NameHash("chassisMass"), chassisMass);
    ReadFloat(elem, ape::NameHash("ChassisFriction"), chassisFriction);
    ReadVec3(elem, ape::NameHash("chassisCenterOfMass"), chassisCenterOfMass);
    ReadFloat(elem, ape::NameHash("ChassisRestitution"), chassisRestitution);

    wheelCount = 0;
    averageRadius = 0.0f;
    field_A0 = 0.0f;
    // Hardpoint z sums of the wheels with and without steers.
    float flaggedZ = 0.0f, otherZ = 0.0f;
    uint32_t flaggedCount = 0, otherCount = 0;
    for (ape::xml::XmlElement* child = elem->FirstChildElement(); child; child = child->NextSiblingElement()) {
        if (!child->IsValid() || child->GetNameHash() != kElem_Axle || axles.size() >= 2)
            continue;
        axles.emplace_back();
        WheeledVehicleAxleDesc& axle = axles.back();
        axle.Parse(root, child, &averageRadius);
        wheelCount += uint32_t(axle.wheels.size());
        for (const WheeledVehicleWheelDesc& wheel : axle.wheels) {
            if (wheel.steers) {
                ++flaggedCount;
                flaggedZ += wheel.hardpointChassisSpace.z;
            } else {
                ++otherCount;
                otherZ += wheel.hardpointChassisSpace.z;
            }
        }
    }
    averageRadius = averageRadius > 0.0f ? averageRadius / float(int32_t(wheelCount)) : 0.4f;
    // NOTE: no guard against a side without wheels, like the console.
    field_A0 = flaggedZ / float(flaggedCount) - otherZ / float(otherCount);
}

// @func 0x0022C4A8 WheeledVehicleChassisDesc::CopyFrom
void WheeledVehicleChassisDesc::CopyFrom(const WheeledVehicleChassisDesc& other)
{
    if (this == &other)
        return;
    CopyXYZ(axisX, other.axisX);
    CopyXYZ(axisY, other.axisY);
    CopyXYZ(axisZ, other.axisZ);
    torqueRollFactor = other.torqueRollFactor;
    torquePitchFactor = other.torquePitchFactor;
    torqueYawFactor = other.torqueYawFactor;
    field_3C = other.field_3C;
    field_40 = other.field_40;
    extraTorqueFactor = other.extraTorqueFactor;
    maxVelocityForPositionalFriction = other.maxVelocityForPositionalFriction;
    chassisUnitInertiaYaw = other.chassisUnitInertiaYaw;
    chassisUnitInertiaRoll = other.chassisUnitInertiaRoll;
    chassisUnitInertiaPitch = other.chassisUnitInertiaPitch;
    frictionEqualizer = other.frictionEqualizer;
    normalClippingAngleCos = other.normalClippingAngleCos;
    maxFrictionSolverMassRatio = other.maxFrictionSolverMassRatio;
    chassisMass = other.chassisMass;
    chassisFriction = other.chassisFriction;
    CopyXYZ(chassisCenterOfMass, other.chassisCenterOfMass);
    chassisRestitution = other.chassisRestitution;
    wheelCount = other.wheelCount;
    averageRadius = other.averageRadius;
    field_A0 = other.field_A0;
    for (const WheeledVehicleAxleDesc& from : other.axles) {
        axles.emplace_back();
        WheeledVehicleAxleDesc& axle = axles.back();
        axle.geomName = from.geomName;
        axle.geomDef = from.geomDef;
        axle.mirror = from.mirror;
        for (const WheeledVehicleWheelDesc& wheel : from.wheels) {
            axle.wheels.emplace_back();
            axle.wheels.back().CopyFrom(wheel);
        }
    }
}

ape::ApeTSortedMap<WheeledVehicleWheelDesc*>& WheelDescRegistry()
{
    static ape::ApeTSortedMap<WheeledVehicleWheelDesc*> registry(4, ape::GetBucketAllocator());
    return registry;
}

// @func 0x00234558 ClearWheelDescRegistry
void ClearWheelDescRegistry()
{
    ape::ApeTSortedMap<WheeledVehicleWheelDesc*>& registry = WheelDescRegistry();
    auto* entries = registry.Data();
    for (uint16_t i = 0; i < registry.Count(); ++i) {
        delete entries[i].value;
        entries[i].value = nullptr;
    }
    registry.Clear();
}

} // namespace objects
} // namespace sly

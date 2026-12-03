// openTIT - "WheeledVehicle" (0x00229CC4-0x0023E0F0), see WheeledVehicle.h.
#include "sly/objects/WheeledVehicle.h"

#include "ape/anim/ApeAnimScript.h"
#include "ape/memory/ApeMem.h"
#include "sly/entity/EntityHooks.h"
#include "sly/entity/GameEntityHooks.h"
#include "sly/game/AudioSystem.h"
#include "sly/objects/VehicleHooks.h"
#include "sly/objects/VehiclePhysics.h"

#include "agl/AglResources.h"
#include "agl/AglTexture.h"
#include "ape/core/ApeString.h"
#include "ape/world/ApeDef.h"
#include "ape/xml/ApeXml.h"

#include <cstring>

namespace sly {
namespace objects {

using entity::Entity;

namespace {

const ape::Vec3 kZero{0.0f, 0.0f, 0.0f, 0.0f};

// A vehicle destroyed by water freezes where it sank.
constexpr uint32_t kDamage_Water = 0x04E8CCF7u;
// Script state of a hit that did not destroy the vehicle.
constexpr uint32_t kScript_Hit = 0x707A34ABu;
// Game event sent to a character the vehicle runs into.
constexpr uint32_t kEvent_RunOver = 0xCABD90E7u;   // NOTE: name unknown
// Collision layers the contact code tells apart. NOTE: names from use.
constexpr uint32_t kLayer_Static = 1;
constexpr uint32_t kLayer_3 = 3;
constexpr uint32_t kCharacterTypeBit = 3;

bool IsZero(const ape::Vec3& v)
{
    return v.x == 0.0f && v.y == 0.0f && v.z == 0.0f;
}

ape::Vec3 Negated(const ape::Vec3& v)
{
    return {-v.x, -v.y, -v.z, 0.0f};
}

} // namespace

PhysicsBody* WheeledVehicle::Chassis() const
{
    return vehicle ? VehicleChassis(vehicle) : nullptr;
}

// @func 0x00235D48 WheeledVehicle::IsAirborne
bool WheeledVehicle::IsAirborne() const
{
    const int wheels = vehicle ? VehicleWheelCount(vehicle) : -1;
    if (wheels < 0)
        return false;
    for (int i = 0; i < wheels; ++i) {
        if (VehicleWheelInContact(vehicle, i))
            return false;
    }
    return true;
}

// @func 0x002346A4 WheeledVehicle::~WheeledVehicle
// @func 0x002348B0 WheeledVehicle::~WheeledVehicle (deleting)
// @func 0x002348F8 WheeledVehicle::~WheeledVehicle (entity listener thunk, deleting)
// @func 0x00234944 WheeledVehicle::~WheeledVehicle (contact listener thunk, deleting)
// @func 0x00234990 WheeledVehicle::~WheeledVehicle (entity listener thunk)
// @func 0x002349B8 WheeledVehicle::~WheeledVehicle (contact listener thunk)
WheeledVehicle::~WheeledVehicle()
{
    for (audio::VoiceId voice : voices)
        audio::StopVoice(voice, true);
    audio::SoundNameRelease(engineSound);
    audio::SoundNameRelease(sound394);
    audio::SoundNameRelease(impactSound);
    for (audio::SoundName* sound : sounds39C)
        audio::SoundNameRelease(sound);
    for (audio::SoundName* sound : sounds384)
        audio::SoundNameRelease(sound);
}

void WheeledVehicle::StopSounds()
{
    for (audio::VoiceId& voice : voices) {
        audio::StopVoice(voice, true);
        voice = 0;
    }
    field_36C = 0;
    field_370 = 0;
    impactSoundTimer = 0.0f;
    field_378 = 0;
    field_37C = false;
}

void WheeledVehicle::StopDriving()
{
    if (vehicle)
        VehicleClearDriverInput(vehicle);
    if (skin)
        SkinSetFiring(skin, false);
    throttle = 0.0f;
    steering = 0.0f;
    SetVelocity(kZero);
    SetAngularVelocity(kZero);
}

// @func 0x002349E0 WheeledVehicle::ReleaseParts
void WheeledVehicle::ReleaseParts()
{
    for (Part& part : parts) {
        if (part.field_64) {
            part.field_64->Release();
            part.field_64 = nullptr;
        }
        for (std::vector<PartEffect>& list : part.effects) {
            for (PartEffect& effect : list) {
                if (effect.object) {
                    effect.object->Release();
                    effect.object = nullptr;
                }
            }
            list.clear();
        }
        if (part.constraint)
            ReleaseConstraint(part.constraint);
        part.constraint = nullptr;
        if (part.body)
            ReleaseBody(part.body);
        part.body = nullptr;
        ape::MemFree(part.buffer, 0);
        part.buffer = nullptr;
    }
    parts.clear();
    for (ape::ApeRefCounted*& object : ownedObjects) {
        if (object) {
            object->Release();
            object = nullptr;
        }
    }
    ownedObjects.Clear();
}

// @func 0x00234DD8 WheeledVehicle::Release
bool WheeledVehicle::Release(bool kill)
{
    if (kill) {
        PlayerResetPower(PlayerSlot());
        StopSounds();
        if (rider) {
            rider->Release(false);
            rider = nullptr;
        }
        // The pad controller is the vehicle's own unless it is driving.
        if (padController && padController != controller)
            delete padController;
        padController = nullptr;
        if (extraBody) {
            ReleaseBody(extraBody);
            extraBody = nullptr;
        }
        if (vehicle) {
            PhysicsRemoveReference(field_26C);
            field_26C = nullptr;
            PhysicsRemoveReference(field_270);
            field_270 = nullptr;
            ReleaseVehicle(vehicle);
            vehicle = nullptr;
        }
        for (PartEffect& effect : effects) {
            if (effect.object) {
                effect.object->Release();
                effect.object = nullptr;
            }
        }
        effects.Clear();
        // The scripts finish on their own once the vehicle is gone.
        if (script2EC) {
            script2EC->SetRemoveWhenFinished(true);
            script2EC = nullptr;
            field_2F0 = 0;
            field_2F4 = 0;
        }
        if (script300) {
            script300->SetRemoveWhenFinished(true);
            script300 = nullptr;
        }
        if (script308) {
            script308->SetRemoveWhenFinished(true);
            script308 = nullptr;
        }
        ReleaseParts();
        field_2E8 = 0;
        skin = nullptr;
    }
    return VehicleEntity::Release(kill);
}

// TODO(0x002300D0 WheeledVehicle::ResetTransforms): the chassis, wheels and
// parts go back to the entity's transform (vector code).
void WheeledVehicle::ResetTransforms() {}

// @func 0x002307C8 WheeledVehicle::ResetState
void WheeledVehicle::ResetState()
{
    StopSounds();
    if (vehicle)
        VehicleClearDriverInput(vehicle);
    if (skin)
        SkinSetFiring(skin, false);
    throttle = 0.0f;
    steering = 0.0f;
    field_3C4 = 0;
    field_370 = 0;
    voices[0] = entity::PlayEntitySound(engineSound, nullptr, nullptr);
    ResetTransforms();
    SetVelocity(kZero);
    SetAngularVelocity(kZero);
}

// @func 0x0023C440 WheeledVehicle::SetTransform
void WheeledVehicle::SetTransform(const ape::Matrix34& m)
{
    transform = m;
    if (PhysicsBody* chassis = Chassis())
        BodySetTransform(chassis, m);
}

// @func 0x0023C614 WheeledVehicle::GetAimPoint
ape::Vec3 WheeledVehicle::GetAimPoint()
{
    const ape::Vec3& offset = wheeledDef->settings.aimOffset;
    return {transform.translation.x + offset.x, transform.translation.y + offset.y,
            transform.translation.z + offset.z, 0.0f};
}

// @func 0x0075D72C WheeledVehicle::GetUpVector
ape::Vec3 WheeledVehicle::GetUpVector() { return upVector; }

// @func 0x0023C65C WheeledVehicle::GetCenterOfMass
ape::Vec3 WheeledVehicle::GetCenterOfMass()
{
    PhysicsBody* chassis = Chassis();
    return chassis ? BodyCenterOfMass(chassis) : kZero;
}

// @func 0x0023C710 WheeledVehicle::SetVelocity
void WheeledVehicle::SetVelocity(const ape::Vec3& v)
{
    if (PhysicsBody* chassis = Chassis())
        BodySetLinearVelocity(chassis, {v.x, v.y, v.z, 0.0f});
}

// @func 0x0023C7E8 WheeledVehicle::GetVelocity
ape::Vec3 WheeledVehicle::GetVelocity() { return velocity; }

// @func 0x0023C804 WheeledVehicle::GetAngularVelocity
ape::Vec3 WheeledVehicle::GetAngularVelocity() { return angularVelocity; }

// @func 0x0023C850 WheeledVehicle::SetAngularVelocity
void WheeledVehicle::SetAngularVelocity(const ape::Vec3& v)
{
    if (PhysicsBody* chassis = Chassis())
        BodySetAngularVelocity(chassis, {v.x, v.y, v.z, 0.0f});
}

// @func 0x0023C960 WheeledVehicle::ApplyPointImpulse
void WheeledVehicle::ApplyPointImpulse(const ape::Vec3& impulse, const ape::Vec3& point)
{
    PhysicsBody* chassis = Chassis();
    if (chassis && BodyIsDynamic(chassis) && BodyInWorld(chassis))
        BodyApplyPointImpulse(chassis, {impulse.x, impulse.y, impulse.z, 0.0f}, {point.x, point.y, point.z, 0.0f});
}

// @func 0x0023CAA8 WheeledVehicle::GetMass
float WheeledVehicle::GetMass()
{
    PhysicsBody* chassis = Chassis();
    return (chassis && BodyInWorld(chassis)) ? BodyMass(chassis) : 0.0f;
}

// @func 0x0023CB04 WheeledVehicle::SetEnabled
void WheeledVehicle::SetEnabled(bool on)
{
    if (on != ((vehicleFlags & kVehicle_Enabled) != 0))
        StopDriving();
    VehicleEntity::SetEnabled(on);
}

// @func 0x0023CC10 WheeledVehicle::GetRenderObject
ape::world::ApeObj* WheeledVehicle::GetRenderObject()
{
    return reinterpret_cast<ape::world::ApeObj*>(Chassis());
}

// @func 0x0023CC2C WheeledVehicle::OnDestroyed
void WheeledVehicle::OnDestroyed()
{
    StopDriving();
    // The destroyed state records the damage type that caused it.
    const uint8_t* data = entity::EntityStateData(this, 0);
    if (data && *reinterpret_cast<const uint32_t*>(data) == kDamage_Water) {
        PhysicsBody* body = reinterpret_cast<PhysicsBody*>(GetRenderObject());
        if (body && BodyInWorld(body))
            BodySetFixed(body);
    }
    StopSounds();
    VehicleEntity::OnDestroyed();
}

// @func 0x0023CE5C WheeledVehicle::OnHitReaction
void WheeledVehicle::OnHitReaction()
{
    StopDriving();
    // The hit pushes the vehicle along the definition's direction (in the
    // vehicle's frame), scaled by its mass.
    const ape::Vec3& push = wheeledDef->settings.hitImpulse;
    if (!IsZero(push)) {
        const ape::Matrix34& m = transform;
        const ape::Vec3 dir{m.xAxis.x * push.x + m.yAxis.x * push.y + m.zAxis.x * push.z,
                            m.xAxis.y * push.x + m.yAxis.y * push.y + m.zAxis.y * push.z,
                            m.xAxis.z * push.x + m.yAxis.z * push.y + m.zAxis.z * push.z, 0.0f};
        const float mass = GetMass();
        const ape::Vec3 impulse{dir.x * mass, dir.y * mass, dir.z * mass, 0.0f};
        const ape::Vec3 point = GetCenterOfMass();
        ApplyPointImpulse(impulse, point);
    }
    if (animScript)
        animScript->SetStateAndUpdate(kScript_Hit);
}

// @func 0x0023D0C0 WheeledVehicle::OnContact
// @func 0x0023D668 WheeledVehicle::OnContact (contact listener thunk)
void WheeledVehicle::OnContact(const void* event)
{
    if (!vehicle) {
        AddedContactReject(event);
        return;
    }
    // Which side is the chassis; the normal is turned to point away from it.
    PhysicsBody* chassis = Chassis();
    const int self = AddedContactBody(event, 0) == chassis ? 0 : 1;
    const int other = 1 - self;
    ape::Vec3 normal = AddedContactNormal(event);
    if (self != 0)
        normal = Negated(normal);
    const float speed = -AddedContactProjectedVelocity(event);
    const uint32_t layer = AddedContactLayer(event, other);
    PhysicsBody* otherBody = AddedContactBody(event, other);
    Entity* otherEntity = BodyOwnerEntity(otherBody);

    // Hitting the static world: the impact sound and the contact effect,
    // each limited by its own interval.
    if (layer == kLayer_Static && !otherEntity) {
        if (impactSoundTimer >= wheeledDef->settings.sounds.impactSoundInterval && speed > wheeledDef->settings.sounds.impactSoundSpeed) {
            impactSoundTimer = 0.0f;
            entity::PlayEntitySound(impactSound, nullptr, nullptr);
        }
        if (contactEffectTimer >= wheeledDef->settings.contactEffectInterval && speed >= wheeledDef->settings.contactEffectSpeed) {
            contactEffectPoint = AddedContactPosition(event);
            contactEffectNormal = AddedContactNormal(event);
            wheeledFlags |= kWheeled_ContactEffect;
            contactEffectTimer = 0.0f;
        }
    }
    // Characters run into are told.
    if (otherEntity && otherEntity->HasTypeBit(kCharacterTypeBit))
        entity::EntitySendGameEvent(this, otherEntity, kEvent_RunOver, 0, true);

    // Driving fast, contacts with anything but the static layers can be
    // dropped so the vehicle ploughs through.
    if (wheeledDef->settings.limitContacts) {
        const float dropSpeedSq = wheeledDef->settings.contactDropSpeedSq;
        const ape::Vec3 v = GetVelocity();
        if (dropSpeedSq >= 0.0f && v.z * v.z + v.x * v.x + v.y * v.y > dropSpeedSq &&
            contactDropTimer >= wheeledDef->settings.contactDropInterval &&
            (wheeledDef->settings.contactDropAlways || !VehicleFlagB0(vehicle)) && layer != kLayer_Static &&
            layer != kLayer_3) {
            AddedContactReject(event);
            return;
        }
    }
    if (AddedContactWord08(event)) {
        ++contactCount;
        contactNormalSum.x += normal.x;
        contactNormalSum.y += normal.y;
        contactNormalSum.z += normal.z;
    }
}

// @func 0x0023D690 WheeledVehicle::OnContactRemoved
// @func 0x0023D7B0 WheeledVehicle::OnContactRemoved (contact listener thunk)
void WheeledVehicle::OnContactRemoved(const void* event)
{
    ape::Vec3 normal;
    if (!ContactRemovedNormal(event, Chassis(), normal))
        return;
    --contactCount;
    contactNormalSum.x -= normal.x;
    contactNormalSum.y -= normal.y;
    contactNormalSum.z -= normal.z;
    if (contactCount == 0)
        contactNormalSum = kZero;
}

// @func 0x0075D754 WheeledVehicle::StopContactListening
// @func 0x0075D784 WheeledVehicle::StopContactListening (entity listener thunk)
void WheeledVehicle::StopContactListening(PhysicsBody* other)
{
    BodyRemoveContactListener(other, static_cast<entity::EntityInterface17C*>(this));
}

namespace {

// Driving states of the vehicle's and the rider's scripts: three on the
// ground, three in the air, the rider's "out" state, and the exit states some
// of them pass through when left. NOTE: only "Idle" is a known name.
constexpr uint32_t kDrive_Ground = ape::AnimHash("Idle");
constexpr uint32_t kDrive_Ground3D4 = 0x594B024Bu;
constexpr uint32_t kDrive_Ground3CC = 0xCE2E6B3Du;
constexpr uint32_t kDrive_Air = 0x0D94B291u;
constexpr uint32_t kDrive_Air3D4 = 0xAB6ADA7Au;
constexpr uint32_t kDrive_Air3CC = 0xE15D38C8u;
constexpr uint32_t kDrive_RiderOut = 0x7D22E5CDu;

struct DriveExit {
    uint32_t state;
    uint32_t exit;
};
constexpr DriveExit kDriveExits[5] = {
    {kDrive_Ground3CC, 0x9B04BE36u}, {kDrive_Ground3D4, 0x273F0E72u}, {kDrive_Air3CC, 0x4090D96Fu},
    {kDrive_Air3D4, 0x32AB4EB3u},    {kDrive_RiderOut, 0x7A29A6B4u},
};

uint32_t DriveState(bool airborne, float field3CC, float field3D4)
{
    if (field3CC != 0.0f)
        return airborne ? kDrive_Air3CC : kDrive_Ground3CC;
    if (field3D4 != 0.0f)
        return airborne ? kDrive_Air3D4 : kDrive_Ground3D4;
    return airborne ? kDrive_Air : kDrive_Ground;
}

// Moves `state` to `target`, through the exit state of the state left (the
// first `exits` entries of kDriveExits apply); `apply` sets each new state.
template <class Apply>
void ChangeDriveState(uint32_t& state, uint32_t target, int exits, Apply apply)
{
    if (target != state) {
        for (int i = 0; i < exits; ++i) {
            if (state == kDriveExits[i].state) {
                state = kDriveExits[i].exit;
                apply(state);
                break;
            }
        }
    }
    if (state != target) {
        state = target;
        apply(state);
    }
}

} // namespace

// @func 0x002360A8 WheeledVehicle::UpdateScriptState
void WheeledVehicle::UpdateScriptState()
{
    const uint32_t target = DriveState(IsAirborne(), field_3CC, field_3D4);
    ChangeDriveState(scriptState, target, 4, [this](uint32_t state) { SetTimeScale(state, true); });
}

// @func 0x00235DC0 WheeledVehicle::UpdateRiderScriptState
void WheeledVehicle::UpdateRiderScriptState()
{
    const uint32_t target =
        contactDropTimer == 0.0f ? kDrive_RiderOut : DriveState(IsAirborne(), field_3CC, field_3D4);
    ChangeDriveState(riderScriptState, target, 5, [this](uint32_t state) {
        if (script300)
            script300->SetStateAndUpdate(state);
    });
}

// @func 0x0022D3B4 ResolveWheeledVehicleDefLinks
void ResolveWheeledVehicleDefLinks(WheeledVehicleDefLink* link)
{
    while (link && !link->def && link->name) {
        entity::EntityDef* def = entity::FindEntityDef(link->name);
        auto* vehicleDef = (def && (def->registryFlags & WheeledVehicleDef::kTypeBit))
                               ? static_cast<WheeledVehicleDef*>(def)
                               : nullptr;
        link->def = vehicleDef;
        if (!vehicleDef)
            return;   // (the console warns with the name)
        link = &vehicleDef->settings.linkedDef;
    }
}

// ===========================================================================
// Definition

namespace {

// Child elements of a wheeled vehicle definition.
constexpr uint32_t kElem_Sounds = 0x92234D44u;
constexpr uint32_t kElem_Controls = 0x0CDB36B6u;
constexpr uint32_t kElem_Effects = 0xBD7C04E2u;
constexpr uint32_t kElem_Chassis = 0x56D96206u;          // "Chassis"
constexpr uint32_t kElem_Engine = 0x7A2AEE42u;
constexpr uint32_t kElem_Transmission = 0x8396A9E4u;
constexpr uint32_t kElem_Body = 0xC539E29Cu;             // NOTE: name unknown (chassisColDefName, hit reactions)
constexpr uint32_t kElem_DriverInput = 0xCB932C82u;      // "driverInput"
constexpr uint32_t kElem_Steering = 0x833E1871u;         // "Steering"
constexpr uint32_t kElem_Brake = 0x03C8530Bu;            // "brake"
constexpr uint32_t kElem_Aerodynamics = 0x9B104075u;     // "Aerodynamics"
constexpr uint32_t kElem_VelocityDamper = 0x8D8E0AAAu;   // "VelocityDamper"
constexpr uint32_t kElem_TyreMarks = 0x2F963EAEu;        // "TyreMarks"
constexpr uint32_t kElem_Disguise = 0x3F2950FFu;         // "Disguise"
constexpr uint32_t kElem_Collision = 0x169B5712u;        // "Collision"
constexpr uint32_t kElem_5F0 = 0x27AFC5F7u;              // NOTE: name unknown
constexpr uint32_t kElem_Reorient = 0x13A2F438u;         // "Reorient"
constexpr uint32_t kElem_Combat = 0x76D1F2F4u;           // "Combat"
constexpr uint32_t kAttr_Script = 0x9178C4CBu;           // "script"

constexpr float kDegToRad = 0.0174532925f;
constexpr float kMphToMetresPerSecond = 0.44704f;

void ReadFloat(ape::xml::XmlElement* elem, uint32_t attr, float& value)
{
    elem->GetFloat(attr, &value, value);
}

void ReadVec3(ape::xml::XmlElement* elem, uint32_t attr, ape::Vec3& value)
{
    float v[3] = {value.x, value.y, value.z};
    elem->GetVec3(attr, v, v);
    value = {v[0], v[1], v[2], value.pad};
}

// The effects of `from` added to `to` with its hashes and value.
void CopyEffects(WheeledVehicleEffectsDesc& to, const WheeledVehicleEffectsDesc& from)
{
    if (&to == &from)
        return;
    std::memcpy(to.hashes, from.hashes, sizeof(to.hashes));
    to.field_2C = from.field_2C;
    WheeledVehicleEffectsDesc::AppendEffects(to.effects, from.effects, false);
}

// The shift points of `from` with its gears appended to those of `to`.
void CopyTransmission(WheeledVehicleTransmissionDesc& to, const WheeledVehicleTransmissionDesc& from)
{
    if (&to == &from)
        return;
    to.downshiftRPM = from.downshiftRPM;
    to.upshiftRPM = from.upshiftRPM;
    to.clutchDelayTime = from.clutchDelayTime;
    to.reverseGearRatio = from.reverseGearRatio;
    for (float ratio : from.gearRatios)
        to.gearRatios.PushBack(ratio);
}

} // namespace

// @func 0x0075CBEC WheeledVehicleDefDesc::WheeledVehicleDefDesc
WheeledVehicleDefDesc::WheeledVehicleDefDesc(const entity::EntityDefDesc& loader, const char* geom,
                                             const char* tmpl, const VehicleCameraBlock& cameraDefaults)
    : VehicleDefDesc(loader, geom, tmpl, cameraDefaults)
{
    registryFlags |= WheeledVehicleDef::kTypeBit;
}

void WheeledVehicleDefDesc::InheritFrom(const WheeledVehicleDef& parent)
{
    settings = parent.settings;
    CopyEffects(effects, parent.effects);
    chassis.CopyFrom(parent.chassis);
    CopyTransmission(transmission, parent.transmission);
}

// @func 0x0022DFD8 WheeledVehicleDefDesc::Parse
void WheeledVehicleDefDesc::Parse(ape::xml::XmlElement* root, ape::xml::XmlElement* elem,
                                  const entity::EntityDefDesc& loader, const entity::EntityDef* parent)
{
    VehicleDefDesc::Parse(root, elem, loader, parent);

    // What the element leaves out: a wheeled parent's settings, else the
    // defaults. A parent of another class only earns a warning.
    WheeledVehicleDefDesc defaults(loader, loader.geomName, loader.templateName, VehicleCameraBlock());
    if (parent && (parent->registryFlags & WheeledVehicleDef::kTypeBit))
        defaults.InheritFrom(static_cast<const WheeledVehicleDef&>(*parent));
    settings = defaults.settings;
    CopyEffects(effects, defaults.effects);
    chassis.CopyFrom(defaults.chassis);
    CopyTransmission(transmission, defaults.transmission);

    WheeledVehicleSettings& s = settings;
    for (ape::xml::XmlElement* child = elem->FirstChildElement(); child; child = child->NextSiblingElement()) {
        if (!child->IsValid())
            continue;
        switch (child->GetNameHash()) {
        case kElem_Sounds:
            s.sounds.Parse(root, child);
            break;
        case kElem_Controls:
            s.controls.Parse(root, child);
            break;
        case kElem_Effects:
            effects.Parse(root, child);
            break;
        case kElem_Chassis:
            chassis.Parse(root, child);
            break;
        case kElem_Engine:
            s.engine.Parse(root, child);
            break;
        case kElem_Transmission:
            transmission.Parse(root, child);
            break;
        case kElem_Body:
            if (const char* name = child->GetString("chassisColDefName"))
                ape::StrNCopy(s.chassisColDefName, name, 0x20);
            ReadVec3(child, 0x9D34EB3Bu, s.field_3A0);
            child->GetHash(0x60A7CE08u, &s.field_3B0, s.field_3B0);
            ReadFloat(child, 0x88D30792u, s.field_3B4);
            ReadVec3(child, 0xCC0D6864u, s.aimOffset);
            ReadVec3(child, 0x118A5989u, s.hitImpulse);
            child->GetBool(0x87D992E4u, &s.limitContacts, s.limitContacts);
            break;
        case kElem_DriverInput:
            ReadFloat(child, 0x6D8739A3u, s.slopeChangePointX);
            ReadFloat(child, 0x72CCD0E7u, s.initialSlope);
            ReadFloat(child, 0x4CB13E10u, s.deadzone);
            child->GetBool(0x0BBF1633u, &s.autoReverse, s.autoReverse);
            break;
        case kElem_Steering:
            ReadFloat(child, 0x8A11092Eu, s.field_4B4);
            if (child->GetFloat(0xDA300C1Eu, &s.maxSteeringAngle, s.maxSteeringAngle) == ape::xml::kQuery_Ok)
                s.maxSteeringAngle *= kDegToRad;
            break;
        case kElem_Brake:
            ReadFloat(child, 0xB00CD06Bu, s.wheelsMinTimeToBlock);
            break;
        case kElem_Aerodynamics:
            ReadFloat(child, 0x1BA1E05Eu, s.airDensity);
            ReadFloat(child, 0x2C8D3E81u, s.frontalArea);
            ReadFloat(child, 0x98BD8F61u, s.dragCoefficient);
            ReadFloat(child, 0x8361512Au, s.liftCoefficient);
            ReadVec3(child, 0x54BE2A18u, s.field_560);
            ReadVec3(child, 0x5196205Bu, s.field_570);
            ReadFloat(child, 0x90C9F34Eu, s.field_580);
            if (s.field_580 > 0.0f)
                s.field_584 = ape::FastCos(s.field_580 * kDegToRad);
            break;
        case kElem_VelocityDamper:
            ReadFloat(child, 0xCB727319u, s.normalSpinDamping);
            ReadFloat(child, 0x3FE3D40Eu, s.collisionSpinDamping);
            ReadFloat(child, 0x945A7179u, s.collisionThreshold);
            break;
        case kElem_TyreMarks:
            ReadFloat(child, 0xF69E13BFu, s.minTyremarkEnergy);
            ReadFloat(child, 0x6CA14B51u, s.maxTyremarkEnergy);
            child->GetInt(0x9318184Eu, &s.field_5A4, s.field_5A4);
            ReadFloat(child, 0xE65EDF26u, s.field_5AC);
            ReadFloat(child, 0xE8727A38u, s.field_5B0);
            child->GetHash(0xA3E926E0u, &s.tyremarkTexture, s.tyremarkTexture);
            break;
        case kElem_Disguise:
            child->GetHash(0x000107E5u, &s.linkedDef.name, s.linkedDef.name);   // "def"
            ReadFloat(child, 0x00573D73u, s.field_5BC);
            ReadFloat(child, 0x5EEC96C0u, s.field_5C0);
            ReadFloat(child, 0x1D6C16D5u, s.jumpHeight);
            child->GetBool(0x6AC01BD5u, &s.field_5C8, s.field_5C8);
            break;
        case kElem_Collision:
            child->GetHash(kAttr_Script, &s.collisionScript, s.collisionScript);
            ReadFloat(child, 0xD7D971C4u, s.contactEffectInterval);
            ReadFloat(child, 0x5C5F952Fu, s.contactEffectSpeed);
            ReadFloat(child, 0x2AA46FC8u, s.field_5DC);
            ReadVec3(child, 0x25CD67C9u, s.field_5E0);
            break;
        case kElem_5F0:
            child->GetHash(kAttr_Script, &s.script5F0, s.script5F0);
            ReadFloat(child, 0xD7D971C4u, s.field_5F4);
            break;
        case kElem_Reorient:
            child->GetBool(0x8DC875B2u, &s.reorient, s.reorient);
            break;
        case kElem_Combat:
            ReadFloat(child, 0xDE42FB0Cu, s.contactDropInterval);
            ReadFloat(child, 0xDE326D35u, s.contactDropSpeedSq);   // "MinSpeed"
            if (s.contactDropSpeedSq >= 0.0f) {
                const float speed = s.contactDropSpeedSq * kMphToMetresPerSecond;
                s.contactDropSpeedSq = speed * speed;
            }
            child->GetBool(0x28CC0379u, &s.contactDropAlways, s.contactDropAlways);
            break;
        default:
            break;
        }
    }
}

// @func 0x0022D44C WheeledVehicleDef::WheeledVehicleDef
WheeledVehicleDef::WheeledVehicleDef(const WheeledVehicleDefDesc& desc)
    : VehicleDef(desc)
{
    settings = desc.settings;
    CopyEffects(effects, desc.effects);
    chassis.CopyFrom(desc.chassis);
    CopyTransmission(transmission, desc.transmission);

    // The geometry of each axle and wheel.
    auto findGeom = [](uint32_t name) -> ape::world::ApeDef* {
        return name ? *ape::world::GetDefMap(ape::world::kObjType_GeomDef).Find(name) : nullptr;
    };
    for (WheeledVehicleAxleDesc& axle : chassis.axles) {
        axle.geomDef = findGeom(axle.geomName);
        for (WheeledVehicleWheelDesc& wheel : axle.wheels) {
            wheel.geomDef = findGeom(wheel.geomName);
            wheel.physicsObject = nullptr;
        }
    }

    // Tyre marks: an alpha blended, double sided sprite material of the
    // texture (the default texture when it is missing, with a warning).
    agl::AglTexture* texture = settings.tyremarkTexture ? agl::FindTexture(settings.tyremarkTexture) : nullptr;
    if (!texture)
        texture = agl::GetDefaultTexture(0);
    tyremarkMaterial = agl::CreateSpriteMaterial(texture);
    if (!tyremarkMaterial)
        return;
    tyremarkMaterial->blendEnable = true;
    tyremarkMaterial->blendSrc = agl::gpu::BlendFactor::SrcAlpha;
    tyremarkMaterial->blendEquation = agl::gpu::BlendEquation::Add;
    tyremarkMaterial->blendDst = agl::gpu::BlendFactor::OneMinusSrcAlpha;
    tyremarkMaterial->depthTest = true;
    tyremarkMaterial->cullFrontFace = 0;
    tyremarkMaterial->depthFunc = agl::gpu::CompareFunc::LEqual;
}

// @func 0x0022DD9C WheeledVehicleDef::~WheeledVehicleDef
// @func 0x0022DF78 WheeledVehicleDef::~WheeledVehicleDef (deleting)
WheeledVehicleDef::~WheeledVehicleDef()
{
    BodyRemoveReference(settings.bodyTemplate);
    settings.bodyTemplate = nullptr;
    for (WheeledVehicleAxleDesc& axle : chassis.axles) {
        for (WheeledVehicleWheelDesc& wheel : axle.wheels) {
            if (wheel.physicsObject) {
                PhysicsRemoveReference(wheel.physicsObject);
                wheel.physicsObject = nullptr;
            }
        }
    }
    if (tyremarkMaterial) {
        tyremarkMaterial->Release();
        tyremarkMaterial = nullptr;
    }
}

// @func 0x0022F630 CreateWheeledVehicleDef
entity::EntityDef* CreateWheeledVehicleDef(ape::xml::XmlElement* root, ape::xml::XmlElement* elem,
                                           const entity::EntityDefDesc& loader, const entity::EntityDef* parent)
{
    WheeledVehicleDefDesc desc(loader, loader.geomName, loader.templateName, VehicleCameraBlock());
    desc.Parse(root, elem, loader, parent);
    return new WheeledVehicleDef(desc);
}

} // namespace objects
} // namespace sly

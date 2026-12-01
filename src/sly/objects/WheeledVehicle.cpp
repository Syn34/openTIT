// openTIT - "WheeledVehicle" (0x00229CC4-0x0023E0F0), see WheeledVehicle.h.
#include "sly/objects/WheeledVehicle.h"

#include "ape/anim/ApeAnimScript.h"
#include "ape/memory/ApeMem.h"
#include "sly/entity/EntityHooks.h"
#include "sly/entity/GameEntityHooks.h"
#include "sly/game/AudioSystem.h"
#include "sly/objects/VehicleHooks.h"
#include "sly/objects/VehiclePhysics.h"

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
    const ape::Vec3& offset = wheeledDef->aimOffset;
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
    const ape::Vec3& push = wheeledDef->hitImpulse;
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
        if (impactSoundTimer >= wheeledDef->impactSoundInterval && speed > wheeledDef->impactSoundSpeed) {
            impactSoundTimer = 0.0f;
            entity::PlayEntitySound(impactSound, nullptr, nullptr);
        }
        if (contactEffectTimer >= wheeledDef->contactEffectInterval && speed >= wheeledDef->contactEffectSpeed) {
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
    if (wheeledDef->limitContacts) {
        const float dropSpeedSq = wheeledDef->contactDropSpeedSq;
        const ape::Vec3 v = GetVelocity();
        if (dropSpeedSq >= 0.0f && v.z * v.z + v.x * v.x + v.y * v.y > dropSpeedSq &&
            contactDropTimer >= wheeledDef->contactDropInterval &&
            (wheeledDef->contactDropAlways || !VehicleFlagB0(vehicle)) && layer != kLayer_Static &&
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

} // namespace objects
} // namespace sly

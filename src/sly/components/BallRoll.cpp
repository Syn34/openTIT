// openTIT - <BallRoll> component (vtable 0x00B1D1E0, interface 0x00B1D230).
#include "sly/components/BallRoll.h"

#include "sly/anim/AnimController.h"
#include "sly/anim/AnimLayer.h"
#include "sly/components/AnimComponent.h"
#include "sly/components/ComponentHooks.h"
#include "sly/components/ComponentTuning.h"
#include "sly/components/Components.h"
#include "sly/entity/Character.h"
#include "sly/components/PhysicsComponent.h"
#include "sly/entity/EntityDef.h"
#include "sly/entity/EntityHits.h"
#include "sly/entity/PhysicsHooks.h"
#include "sly/entity/ScriptedEntity.h"
#include "sly/game/AudioSystem.h"
#include "sly/game/AudioVoices.h"
#include "sly/game/GameMath.h"
#include "sly/objects/VehiclePhysics.h"

#include "ape/core/ApeString.h"
#include "ape/math/ApeMatrixOps.h"
#include "ape/world/ApeObj.h"
#include "ape/world/ApeSkeleton.h"

#include <cmath>

namespace sly {
namespace components {

namespace {

using objects::PhysicsBody;

constexpr float kPi = 3.14159265f;
constexpr float kTwoPi = 6.28318531f;
constexpr float kDegToRad = 0.0174532924f;
constexpr float kMinHorizontalSpeed = 1e-5f;
// Mode 1: the most the rolling speed may change per second, as a multiple
// of the acceleration.
constexpr float kSpeedChangeScale = 10.0f;
// Collision layer of the ball body (the group comes from the character).
constexpr uint32_t kBallLayer = 0x1E;
constexpr float kClipSpeed = 1.0f;
constexpr float kClipBlend = 0.25f;

const ape::Vec3 kZero = {0.0f, 0.0f, 0.0f, 0.0f};   // 0x01164B40
const ape::Vec3 kUp = {0.0f, 1.0f, 0.0f, 0.0f};     // 0x01164B60

// Ball clips by direction (0x00AD56A4).
constexpr uint32_t kBallClips[9] = {
    0xD537DA14u,   // "Ball_Idle"
    0x7E635990u,   // "Ball_Walk_F"
    0x7E63598Cu,   // "Ball_Walk_B"
    0x7E635996u,   // "Ball_Walk_L"
    0x7E63599Cu,   // "Ball_Walk_R"
    0xD24A0132u,   // "Ball_Run_F"
    0xD24A012Eu,   // "Ball_Run_B"
    0xD24A0138u,   // "Ball_Run_L"
    0xD24A013Eu,   // "Ball_Run_R"
};

// Body user property of the impact damage bits.
constexpr uint16_t kImpactDamageBits = 0x10;

ape::Vec3 Cross(const ape::Vec3& a, const ape::Vec3& b)
{
    ape::Vec3 out{};
    ape::Vec3Cross(out, a, b);
    return out;
}

ape::Vec3 Scaled(const ape::Vec3& v, float s) { return {v.x * s, v.y * s, v.z * s, 0.0f}; }
ape::Vec3 Sum(const ape::Vec3& a, const ape::Vec3& b) { return {a.x + b.x, a.y + b.y, a.z + b.z, 0.0f}; }
ape::Vec3 Difference(const ape::Vec3& a, const ape::Vec3& b) { return {a.x - b.x, a.y - b.y, a.z - b.z, 0.0f}; }

// Inverse of a transform with orthonormal axes.
ape::Matrix34 RigidInverse(const ape::Matrix34& m)
{
    ape::Matrix34 inv{};
    inv.xAxis = {m.xAxis.x, m.yAxis.x, m.zAxis.x, 0.0f};
    inv.yAxis = {m.xAxis.y, m.yAxis.y, m.zAxis.y, 0.0f};
    inv.zAxis = {m.xAxis.z, m.yAxis.z, m.zAxis.z, 0.0f};
    const ape::Vec3& t = m.translation;
    inv.translation = {-(t.x * inv.xAxis.x + t.y * inv.yAxis.x + t.z * inv.zAxis.x),
                       -(t.x * inv.xAxis.y + t.y * inv.yAxis.y + t.z * inv.zAxis.y),
                       -(t.x * inv.xAxis.z + t.y * inv.yAxis.z + t.z * inv.zAxis.z), 0.0f};
    return inv;
}

ape::Matrix34 Identity()
{
    ape::Matrix34 m{};   // 0x01164BD0
    m.xAxis.x = m.yAxis.y = m.zAxis.z = 1.0f;
    return m;
}

entity::Entity* BodyOwner(const PhysicsBody* body)
{
    return body ? static_cast<entity::Entity*>(entity::RigidBodyOwner(const_cast<PhysicsBody*>(body))) : nullptr;
}

} // namespace

// @func 0x00252258 BallRollComponent::BallRollComponent
BallRollComponent::BallRollComponent(const BallRollComponentDesc* desc)
    : EntityComponent(desc)
{
    grow = desc->grow;
    radius = desc->radius;
    refRadius = desc->field20;
    animTimer = g_characterMoveSpecialBallAnimTimeMin;

    const char* bodyName = ape::TempFormat("%s_ball", owner->GetDebugName());
    objects::SphereBodyInfo info;
    info.radius = radius;
    info.mass = g_characterMoveSpecialBallMass;
    info.gravityFactor = g_physicsGravityScalar * g_characterMoveSpecialBallGravity;
    info.friction = g_characterMoveSpecialBallFriction;
    info.restitution = g_characterMoveSpecialBallRestitution;
    info.maxAngularSpeed = g_characterMoveSpecialBallSpeedMax / radius;
    body = objects::CreateSphereBody(bodyName, info);
    objects::BodyAddContactListener(body, static_cast<entity::EntityInterface17C*>(this));

    bone = int16_t(owner->FindBone(desc->boneName));
    if (bone < 0 && desc->boneName != 0)
        ape::TempFormat("BallRoll component bone '%s' not found.", ape::TempHexString(desc->boneName));

    if (entity::EntityDef* def = entity::FindEntityDef(desc->entityName)) {
        // The ball entity starts on the ground under the owner, scaled to
        // the ball's radius.
        ape::Matrix34 placementTransform{};
        ape::Matrix34FromRotationTranslation(placementTransform, Identity(),
                                             Sum(owner->Position(), Scaled(kUp, radius)));
        const float scale = radius / refRadius;
        const ape::Vec3 scale3 = {scale, scale, scale, 0.0f};
        entity::EntityPlacement placement(bodyName, def, nullptr, placementTransform, scale3, false, true, 0);
        ball = entity::SpawnFromDef(def, placement);
        if (ball)
            ball->AddRef();
    } else if (desc->entityName != 0) {
        ape::TempFormat("BallRoll component entity def '%s' not found.", ape::TempHexString(desc->entityName));
    }

    impactSound = audio::CreateSoundName(desc->hash28, 0);
    rollSound = audio::CreateSoundName(desc->hash2C, 0);
}

// @func 0x002D1034 BallRollComponent::~BallRollComponent
// @func 0x002D127C BallRollComponent::~BallRollComponent (deleting)
// @func 0x002D1310 BallRollComponent::~BallRollComponent (thunk, +0x18)
// @func 0x002D12C4 BallRollComponent::~BallRollComponent (deleting thunk, +0x18)
BallRollComponent::~BallRollComponent()
{
    DequeueWorldCallback(0, reinterpret_cast<void*>(&PoseCallback), this, owner);
    SetActive(false);
    if (ball) {
        ball->Release(false);
        if (ball->flags & entity::kEnt_Alive)
            ball->Release(true);
    }
    objects::BodyRemoveContactListener(body, static_cast<entity::EntityInterface17C*>(this));
    objects::BodyReleaseAttached(body);
    objects::BodyRemoveReference(body);
    audio::SoundNameRelease(rollSound);
    audio::SoundNameRelease(impactSound);
}

void BallRollComponent::StopRollSound()
{
    if (rollVoice != 0) {
        audio::StopVoice(rollVoice, true);
        rollVoice = 0;
    }
}

// @func 0x002D0BA0 BallRollComponent::SetActive
void BallRollComponent::SetActive(bool on)
{
    if (on != active) {
        if (on) {
            animDirection = kDir_Idle;
            // The body starts under the character, turned like it.
            const ape::Matrix34& m = owner->transform;
            heading = smoothedHeading = std::atan2(m.zAxis.x, m.zAxis.z);
            ape::Matrix34 start{};
            start.xAxis = {m.xAxis.x, m.xAxis.y, m.xAxis.z, 0.0f};
            start.yAxis = {m.yAxis.x, m.yAxis.y, m.yAxis.z, 0.0f};
            start.zAxis = {m.zAxis.x, m.zAxis.y, m.zAxis.z, 0.0f};
            start.translation = {m.translation.x, m.translation.y + radius, m.translation.z, 0.0f};
            objects::BodySetTransform(body, start);
            objects::BodySetLinearVelocity(body, kZero);
            objects::BodySetAngularVelocity(body, kZero);
            // Same collision group as the character's own body.
            const uint32_t group = PhysicsComponentFilterInfo(owner->GetComponent00()) & 0xFFFF0000u;
            objects::BodySetCollisionFilterInfo(body, group | kBallLayer);
            if (body)
                entity::RigidBodyAddToWorld(body, ~0u);
        } else {
            objects::RemoveBodyFromWorld(body);
            StopRollSound();
        }
        if (ball)
            ball->SetVisible(on, true, true, true);
    }
    active = on;
}

// @func 0x002D263C BallRollComponent::ResetState
void BallRollComponent::ResetState()
{
    SetActive(false);
}

// @func 0x002D13B0 BallRollComponent::Update
void BallRollComponent::Update(float dt)
{
    if (!active)
        return;
    auto* character = static_cast<entity::Character*>(owner);
    auto* input = static_cast<const ControlComponent::Input*>(character->field_17C->DataBlockB());

    // Speed of the ball's surface over the ground.
    const ape::Vec3 angular = objects::BodyAngularVelocity(body);
    const ape::Vec3 rollVelocity = Cross(angular, Scaled(kUp, radius));
    const float rollSpeed = ape::Vec3Length(rollVelocity);

    if (input->magnitude >= g_characterMoveSpecialBallJoyMin) {
        objects::BodySetAngularDamping(body, 0.0f);
        if (g_characterMoveSpecialBallMode == 0) {
            // Mode 0: the stick spins the ball with a torque.
            const ape::Vec3 push = Scaled(input->move, input->magnitude * g_characterMoveSpecialBallAccel);
            const ape::Vec3 torque = Scaled(Cross(kUp, push), objects::BodyMass(body));
            objects::BodyApplyTorque(body, dt, torque);
        } else {
            // Mode 1: the rolling speed moves towards the stick's speed, by
            // at most a few times the acceleration per second.
            const float target = input->magnitude * input->magnitude * g_characterMoveSpecialBallSpeedMax;
            ape::Vec3 change = Difference(Scaled(input->move, target), rollVelocity);
            const float maxChange = g_characterMoveSpecialBallAccel * dt * kSpeedChangeScale;
            const float length = ape::Vec3Length(change);
            if (length > maxChange)
                change = Scaled(change, maxChange / length);
            const ape::Vec3 wanted = Sum(rollVelocity, change);
            objects::BodySetAngularVelocity(body, Cross(Scaled(kUp, 1.0f / radius), wanted));
        }
    } else {
        // Without input the ball slows down by itself.
        objects::BodySetAngularDamping(body, g_characterMoveSpecialBallDampingA);
    }
    // The speed limit only holds on the ground.
    objects::BodySetMaxLinearSpeed(body, contactCount != 0 ? float(g_characterMoveSpecialBallSpeedMax)
                                                           : 3.40282347e+38f);

    // Heading of the motion, followed by a smoothed one.
    const ape::Vec3 velocity = objects::BodyLinearVelocity(body);
    if (std::sqrt(velocity.x * velocity.x + velocity.z * velocity.z) >= kMinHorizontalSpeed)
        heading = std::atan2(velocity.x, velocity.z);
    const float diff = heading - smoothedHeading;
    if (std::fabs(diff) >= kPi)
        smoothedHeading += diff >= 0.0f ? kTwoPi : -kTwoPi;
    const float* turn = g_characterMoveSpecialBallTurnParams.Get();
    ApproachProfile profile;
    profile.maxSpeed = turn[0] * kDegToRad;
    profile.arrivalSpeed = turn[1];
    profile.rampTime = turn[2];
    smoothedHeading = ApproachWithProfile(smoothedHeading, heading, dt, profile, nullptr);
    animTimer += dt;

    // Clip: which way the ball rolls seen from the character, walking or
    // running by speed.
    auto* anim = static_cast<AnimComponent*>(owner->GetCharacterComponent());
    uint8_t direction = kDir_Idle;
    if (rollSpeed >= g_characterMoveSpecialBallWalkSpeedMin) {
        ape::Matrix34 facing{};
        ape::Matrix34FromRotationTranslation(facing, owner->transform, kZero);
        ape::Vec3 local{};
        ape::Matrix34InvTransformPoint(local, rollVelocity, facing);
        const float angle = std::atan2(local.x, local.z);
        const uint8_t base = rollSpeed >= g_characterMoveSpecialBallRunSpeedMin ? kDir_Run : kDir_Walk;
        const int quadrant = int((angle + kTwoPi + kPi * 0.25f) / (kPi * 0.5f)) & 3;
        direction = uint8_t(base + quadrant);
    }
    anim::AnimLayer* layer = anim->controller ? anim->controller->FindLayer(0) : nullptr;
    if ((direction != animDirection && animTimer >= g_characterMoveSpecialBallAnimTimeMin) ||
        layer == nullptr || layer->IsDone(false)) {
        anim->PlayAnim(kClipSpeed, kClipBlend, 0.0f, 0.0f, kBallClips[direction], 0, true, 0);
        animTimer = 0.0f;
        animDirection = direction;
    }
    const float clipSpeed = direction < kDir_Run ? float(g_characterMoveSpecialBallWalkAnimSpeed)
                                                 : float(g_characterMoveSpecialBallRunAnimSpeed);
    const float playback = direction != kDir_Idle ? rollSpeed / clipSpeed : 1.0f;
    if (anim->controller) {
        if (anim::AnimLayer* current = anim->controller->FindLayer(0))
            current->SetPlaybackSpeed(playback);
    }

    // Rolling sound: pitched by speed while the ball touches something.
    if (audio::SoundNameHasDef(rollSound)) {
        if (contactCount == 0 || rollSpeed < g_characterMoveSpecialBallSFXRollSpeedMin) {
            StopRollSound();
        } else {
            const int32_t pitch = int32_t((rollSpeed - g_characterMoveSpecialBallSFXRollSpeedMin) *
                                              g_characterMoveSpecialBallSFXRollPFactor +
                                          g_characterMoveSpecialBallSFXRollPOffset);
            const ape::Vec3 position = objects::BodyTransform(body).translation;
            const float where[3] = {position.x, position.y, position.z};
            if (rollVoice == 0) {
                rollVoice = audio::PlaySound(rollSound, where, nullptr, 0, false, pitch, nullptr, nullptr, nullptr,
                                             nullptr);
            } else {
                audio::SoundParams params;
                params.position[0] = position.x;
                params.position[1] = position.y;
                params.position[2] = position.z;
                audio::UpdateVoiceParams(rollVoice, &params);
                audio::SetVoicePitch(rollVoice, pitch);
                audio::SetVoiceRegister(rollVoice, 0, int8_t(surfaceMaterial));
            }
        }
    }
}

// @func 0x002D1F0C BallRollComponent::PostUpdate
void BallRollComponent::PostUpdate(float dt)
{
    (void)dt;
    if (!active)
        return;
    const ape::Matrix34 bodyTransform = objects::BodyTransform(body);

    // Where the character's feet are over the ball.
    entity::EntityComponent* physics = owner->GetComponent00();
    ape::Vec3 feet = PhysicsComponentPosition(physics);
    if (PhysicsComponentHasSupport(physics)) {
        const ape::Vec3 up = PhysicsComponentUp(physics);
        const ape::Vec3 offset = PhysicsComponentSupportOffset(physics);
        feet.x += offset.x * up.y;
        feet.z += offset.z * up.y;
    }
    const float dx = feet.x - bodyTransform.translation.x;
    const float dz = feet.z - bodyTransform.translation.z;
    if (std::sqrt(dx * dx + dz * dz) >= g_characterMoveSpecialBallColOffsetMax) {
        // The character came off the ball.
        SetActive(false);
        return;
    }
    if (ball)
        ball->SetTransform(bodyTransform);
    if (bone >= 0)
        QueueWorldCallback(0, reinterpret_cast<void*>(&PoseCallback), this, owner);
}

// @func 0x002D2660 BallRollComponent::RiderFrame
ape::Matrix34 BallRollComponent::RiderFrame() const
{
    ape::Matrix34 frame;
    ape::Matrix34RotationY(smoothedHeading, frame);
    const ape::Vec3 bodyPosition = objects::BodyTransform(body).translation;
    const ape::Vec3 bodyOffset = static_cast<const PhysicsComponent*>(owner->GetComponent00())->CollisionOffset();
    const float* charOffset = g_characterMoveSpecialBallCharOffset.Get();
    ape::Vec3 offsetWorld;
    ape::Matrix34TransformPoint(offsetWorld, bodyOffset, frame);
    ape::Vec3 charWorld;
    ape::Matrix34TransformPoint(charWorld, {charOffset[0], charOffset[1], charOffset[2], 0.0f}, frame);
    frame.translation = Difference(Sum(Sum(bodyPosition, Scaled(kUp, radius)), charWorld), offsetWorld);
    return frame;
}

// @func 0x002D2900 BallRollComponent::PoseCallback
void BallRollComponent::PoseCallback(void* unused, BallRollComponent* component)
{
    (void)unused;
    component->PoseBone();
}

// @func 0x002D2190 BallRollComponent::PoseBone
// The ball bone gets the local transform that puts it where the body is,
// scaled from the geometry's reference radius to the ball's.
void BallRollComponent::PoseBone()
{
    if (!active || bone < 0)
        return;
    ape::world::ApeObj* object = owner->object;
    ape::world::ApeSkeleton* skeleton = object->GetSkeleton();
    object->UpdateWorld(false, false);

    const ape::Matrix34 bodyTransform = objects::BodyTransform(body);
    const int16_t parent = skeleton->bones[bone].def->parent;
    const ape::Matrix34 parentModel = parent >= 0 ? *skeleton->bones[parent].model : Identity();
    ape::Matrix34 parentWorld{};
    ape::world::Matrix34Mul(parentWorld, parentModel, object->GetWorld());

    ape::Matrix34 local{};
    ape::world::Matrix34Mul(local, bodyTransform, RigidInverse(parentWorld));
    const float scale = radius / refRadius;
    const ape::Vec3 scale3 = {scale, scale, scale, 0.0f};
    ape::Matrix34ScaleAxes(local, scale3);

    *skeleton->bones[bone].local = local;
    skeleton->scales[bone] = scale3;
    skeleton->flags |= ape::world::kSkelFlag_Dirty;
    skeleton->UpdateModel();
    object->MarkDirty();
}

// @func 0x002D2924 BallRollComponent::OnContactPointAdded
// @func 0x002D2E9C BallRollComponent::OnContactPointAdded (thunk, +0x18)
void BallRollComponent::OnContactPointAdded(const void* event)
{
    // The other side of the contact; the normal points from the ball to it.
    const bool ballIsFirst = objects::AddedContactBody(event, 0) == body;
    PhysicsBody* other = objects::AddedContactBody(event, ballIsFirst ? 1 : 0);
    const ape::Vec3 position = objects::AddedContactPosition(event);
    ape::Vec3 normal = objects::AddedContactNormal(event);
    if (!ballIsFirst)
        normal = Scaled(normal, -1.0f);

    // Entities that take impacts are hit by the ball.
    entity::Entity* target = BodyOwner(other);
    if (target && (target->typeBits[0] & 2u) != 0 && ((target->flags >> 22) & 3u) != 0) {
        entity::EntityHitRecord hit;
        hit.source = owner;
        hit.reaction = 0;
        hit.damageBits = kImpactDamageBits;
        uint16_t flags = uint16_t(1u << 13) | entity::EntityHitRecord::kHit_Deferrable;
        if (owner && (owner->classBits & 1u) != 0)
            flags |= entity::EntityHitRecord::kHit_FromPlayer;
        hit.flags = flags;
        hit.vec10 = position;
        hit.data.impact.direction = normal;
        hit.data.impact.direction2 = objects::BodyLinearVelocity(body);
        hit.data.impact.damage = g_characterMoveSpecialBallImpactDamage;
        hit.data.impact.push = g_characterMoveSpecialBallImpactImpulse;
        hit.data.impact.flags_48 = 0x80000000u;
        hit.data.impact.linked = nullptr;
        // NOTE: entity type bit 1 is taken to mean a scripted entity
        // (virtual slot 84 is its category 1 hit).
        static_cast<entity::ScriptedEntity*>(target)->OnHitCategory1(hit);
        if (hit.flags & entity::EntityHitRecord::kHit_Fatal)
            objects::AddedContactReject(event);
    }

    // NOTE: the console reads the reject status back from the event; the
    // port asks the hook whether the point was rejected by the hit above.
    if (objects::AddedContactRejected(event))
        return;
    if (audio::SoundNameHasDef(impactSound) &&
        -objects::AddedContactProjectedVelocity(event) >= g_characterMoveSpecialBallSFXImpactSpeedMin) {
        const int8_t material = int8_t(objects::BodySurfaceMaterial(other));
        const float where[3] = {position.x, position.y, position.z};
        audio::PlaySound(impactSound, where, nullptr, 0, false, 0, nullptr, nullptr, &material, nullptr);
    }
    contactBody = other;
    ++contactCount;
    surfaceMaterial = objects::BodySurfaceMaterial(other);
}

// @func 0x002D2EC4 BallRollComponent::OnContactPointRemoved
// @func 0x002D2EFC BallRollComponent::OnContactPointRemoved (interface slot 6)
void BallRollComponent::OnContactPointRemoved(const void* event)
{
    (void)event;
    if (contactCount == 0)
        return;
    if (--contactCount == 0) {
        contactBody = nullptr;
        surfaceMaterial = 0;
    }
}

} // namespace components
} // namespace sly

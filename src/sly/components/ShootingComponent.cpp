// openTIT - <Shooting> component (0x00253390, 0x002C2378-0x002CB8A0).
#include "sly/components/ShootingComponent.h"

#include "sly/anim/AnimController.h"
#include "sly/anim/AnimLayer.h"
#include "sly/camera/CameraModes.h"
#include "sly/components/AnimComponent.h"
#include "sly/components/CombatComponent.h"
#include "sly/components/CombatDefs.h"
#include "sly/components/ComponentHooks.h"
#include "sly/components/ComponentTuning.h"
#include "sly/components/TargetingComponent.h"
#include "sly/entity/Awards.h"
#include "sly/entity/Character.h"
#include "sly/entity/CharacterHooks.h"
#include "sly/entity/EntityDef.h"
#include "sly/entity/EntityHits.h"
#include "sly/entity/GameCamera.h"
#include "sly/entity/PhysicalEntity.h"
#include "sly/entity/ScriptedEntity.h"
#include "sly/game/AppRuntime.h"
#include "sly/game/GameMath.h"
#include "sly/game/GamePlayer.h"
#include "sly/game/GameScripts.h"
#include "sly/game/SlyGame.h"
#include "sly/game/hud/HudManager.h"
#include "sly/objects/CharacterMoveTuning.h"
#include "sly/physics/PhysicsQuery.h"
#include "sly/save/GameSettings.h"

#include "agl/AglRenderTarget.h"
#include "ape/anim/ApeAnimScript.h"
#include "ape/anim/ApeAnimScriptVars.h"
#include "ape/world/ApeProcAnim.h"
#include "ape/core/ApeString.h"
#include "ape/math/ApeMath.h"
#include "ape/math/ApeMatrixOps.h"
#include "ape/sys/ApeGeometry.h"
#include "ape/world/ApeDef.h"
#include "ape/world/ApeInstances.h"
#include "ape/world/ApeObj.h"
#include "ape/world/ApeSkeleton.h"

#include "crt/libc/Libc.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace sly {
namespace components {

namespace {

using ape::Vec3;
using ape::Matrix34;

constexpr float kDegToRad = 0.017453292f;
constexpr float kRadToDeg = 57.29578f;
constexpr float kPi = 3.14159265f;

// Entity type bits the component looks at.
constexpr uint32_t kTypeBit_Scripted = 1;    // scripted entities (health, hit slots)
constexpr uint32_t kTypeBit_Target = 2;      // NOTE: name assumed (shootable props)
constexpr uint32_t kTypeBit_Character = 3;
constexpr uint32_t kTypeBit_5 = 5;           // NOTE: meaning unknown, see EntityShootingIgnored
constexpr uint32_t kTypeBit_Physical = 13;
// Collision filter of the lines of fire (layer 6): the shooter himself is not in the way.
constexpr uint32_t kShotRayFilter = 6;
constexpr uint64_t kClass_Player = 0x01;
constexpr uint64_t kClass_Aiming = 0x80;     // set on the character while it aims

// Abilities (index into the ability table).
constexpr int kAbility_ShootAim = 0x42;
constexpr int kAbility_ShootingAutoFire = 0x56;
constexpr int kAbility_ShootingChargeShot = 0x57;
constexpr int kAbility_ShootingTripleShot = 0x58;
constexpr int kAbility_ShootingUpgrade1 = 0x59;
constexpr int kAbility_ShootingUpgrade2 = 0x5A;

// Script states and variables.
constexpr uint32_t kState_End = ape::NameHash("End");
constexpr uint32_t kState_ChargeStart = ape::NameHash("Spawn");
constexpr uint32_t kState_ChargeOn = ape::NameHash("ChargeStart");
constexpr uint32_t kState_ReticleOnTarget = ape::NameHash("onTargetStart");
constexpr uint32_t kState_ReticleFree = ape::NameHash("onTargetEnd");
constexpr uint32_t kVar_CollisionGroup = ape::NameHash("SystemGroup");  // NOTE: variable name not known
constexpr uint32_t kVar_HitFrame = ape::NameHash("Ac9C");  // NOTE: variable name not known
constexpr uint32_t kVar_Owner = 0x0027469Eu;              // NOTE: variable name not known
constexpr uint32_t kClip_AimDodge = ape::NameHash("Aim_HitReact");  // NOTE: clip name not known
constexpr uint32_t kAward_CrackShot = ape::NameHash("SuperShot");  // NOTE: award name not known
constexpr uint32_t kHit_SuperShot = ape::NameHash("Strong");  // reaction of the super shot hit. NOTE: name unknown
constexpr int kHitCategory_Projectile = 4;

constexpr uint8_t kNoTint[4] = {0, 0, 0, 0};   // console colour 0x01164CA4

Vec3 Add(const Vec3& a, const Vec3& b) { return {a.x + b.x, a.y + b.y, a.z + b.z, 0.0f}; }
Vec3 Sub(const Vec3& a, const Vec3& b) { return {a.x - b.x, a.y - b.y, a.z - b.z, 0.0f}; }
Vec3 Scale(const Vec3& v, float s) { return {v.x * s, v.y * s, v.z * s, 0.0f}; }
float Dot(const Vec3& a, const Vec3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
float LengthSq(const Vec3& v) { return Dot(v, v); }
Vec3 Cross(const Vec3& a, const Vec3& b)
{
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x, 0.0f};
}
Vec3 Normalized(const Vec3& v) { return Scale(v, 1.0f / std::sqrt(LengthSq(v))); }
const Vec3 kForward = {0.0f, 0.0f, 1.0f, 0.0f};   // 0x01164B70
// Unit vector, or the world's forward axis for a (nearly) zero one.
Vec3 NormalizedOrForward(const Vec3& v)
{
    const float lengthSq = LengthSq(v);
    if (std::fabs(lengthSq) < 1e-5f)
        return kForward;
    return Scale(v, 1.0f / std::sqrt(lengthSq));
}
Vec3 Flattened(const Vec3& v) { return {v.x, 0.0f, v.z, 0.0f}; }
float AngleBetween(const Vec3& a, const Vec3& b) { return crt::ACosF(ape::Clamp(Dot(a, b), -1.0f, 1.0f)); }

const Vec3 kUp = {0.0f, 1.0f, 0.0f, 0.0f};
const Vec3 kDown = {0.0f, -1.0f, 0.0f, 0.0f};     // 0x01164B90
const ape::Quat kIdentityQuat = {0.0f, 0.0f, 0.0f, 1.0f};

entity::GameCamera* Camera() { return g_game ? g_game->camera : nullptr; }

// World position of a character locator (on its bone when it has one).
Vec3 LocatorPosition(const entity::Entity* entity, const ape::world::ApeLocator* locator)
{
    const Matrix34 bone = entity->BoneTransform(locator->bone, true, false);
    Vec3 position;
    ape::Matrix34TransformPoint(position, locator->transform.translation, bone);
    return position;
}

// World frame of a character locator.
Matrix34 LocatorFrame(const entity::Entity* entity, const ape::world::ApeLocator* locator)
{
    Matrix34 frame = entity->BoneTransform(locator->bone, true, false);
    ape::Matrix34PreMultiply(frame, locator->transform);
    return frame;
}

// Animation helpers of the attack phases: plays `clip` of `attack` on the
// character, additively when the attack says so, and returns how long it
// lasts when `length` asked for the clip's own length (< 0).
void PlayAttackClip(entity::Entity* character, const ShootingAttack* attack, uint32_t clip, float speed,
                    float& length)
{
    auto* anim = static_cast<AnimComponent*>(character->GetCharacterComponent());
    if (!anim)
        return;
    anim::AnimLayer* layer = nullptr;
    auto findLayer = [&]() {
        layer = anim->controller ? anim->controller->FindLayer(attack->layer) : nullptr;
        return layer;
    };
    if (attack->additive) {
        if (findLayer())
            layer->StopSecondary();
        if (!anim->PlayAdditiveAnim(clip, attack->layer, false))
            return;
        if (findLayer())
            layer->SetSecondarySpeed(speed);
        if (length < 0.0f)
            length = findLayer() ? layer->SecondaryDuration() : 0.0f;
        return;
    }
    if (!anim->PlayAnim(speed, 0.0f, 0.0f, length, clip, attack->layer, false, -1))
        return;
    if (length < 0.0f) {
        const float duration = findLayer() ? layer->Duration() : 0.0f;
        const float playback = findLayer() ? layer->PlaybackSpeed() : 0.0f;
        length = duration * (1.0f / playback);
    }
}

} // namespace

// -- construction -----------------------------------------------------------------

// @func 0x00253390 ShootingComponent::ShootingComponent
// Copies the description (angles already in radians), finds the HUD
// elements, the aim locator and spine bones of the character, adds the
// private targeting component to the owner, works out the heading reference
// and starts the description's owner script.
ShootingComponent::ShootingComponent(const ShootingComponentDesc* desc)
    : EntityComponent(desc)
    , aim(this)
    , yawRate(desc->angle38)
    , pitchRate(desc->angle3C)
    , targetSlowdown(desc->aimSticky)
    , pitchRange{desc->pitchRange[0], desc->pitchRange[1]}
    , field_84(desc->value4C)
    , field_88(desc->value50)
    , cameraBlendIn(desc->value54)
    , cameraBlendOut(desc->value58)
    , autoTargetAngle(desc->angle5C)
    , targetingAngle(desc->angle60)
    , lockAssistRate(desc->angle68)
    , lockAssistAngle(desc->angle6C)
    , climbTurnRate(desc->angle74)
    , facingTolerance(desc->angle7C)
    , field_B4(desc->value80)
    , field_B8(desc->flag84)
    , field_BC(desc->value88)
    , cooldownLength(desc->value8C)
    , headingEntity(desc->hash90)
    , maxHeading(desc->angle98)
    , lockOnAlways(desc->flag9D)
    , field_14C(desc->value130)
    , field_15C(desc->angleA0)
    , maxMarkers(desc->countA4)
    , field_178(desc->valueA8)
    , field_17C(desc->valueAC)
    , slowMotionScale(desc->valueB0)
    , superShotTimeScale(desc->valueB4)
    , field_18C(desc->valueB8)
    , field_1A0(desc->angleBC)
    , field_1A4(desc->valueC0)
    , field_1BC(desc->valueD0)
    , field_1C0(desc->valueD4)
    , superShotDamage(desc->valueD8)
    , field_1C8(desc->angleDC)
    , field_1CC(desc->angleE0)
    , field_200(desc->angleE4)
    , field_204(desc->hashE8)
    , field_208(desc->hashEC)
    , field_20C(desc->valueF0)
    , field_210(desc->valueF4)
    , firing(this)
{
    const uint32_t descAttacks[9] = {desc->attackGround, desc->hash18, desc->hash1C, desc->attackAir, desc->hash24,
                                     desc->hash28, desc->attackClimb, desc->hash30, desc->hash34};
    std::copy(descAttacks, descAttacks + 9, attacks);
    std::fill(killTimes, killTimes + kKillSlots, -1.0f);

    if (owner && owner->HasTypeBit(kTypeBit_Character))
        character = owner;

    // NOTE: the console reads the locator set through the character without
    // checking that there is one.
    if (desc->hash78 && character && character->object && character->object->GetDef()) {
        if (ape::world::ApeLocatorSet* locators = character->object->GetDef()->m_locators)
            aimLocator = locators->Find(desc->hash78);
    }

    firing.spread = desc->angle12C;
    firing.autoFireRate = ape::Clamp(desc->valueF8, 0.001f, 1000.0f);
    for (int i = 0; i < 4; ++i)
        firing.kinds[i] = {desc->anims[i].projDefName, desc->anims[i].hash04, desc->anims[i].value08};

    if (desc->hash64)
        reticle = hud::Find(desc->hash64);
    if (desc->hashC8)
        lockHud = hud::Find(desc->hashC8);
    if (desc->hashC4)
        markerCounter = hud::Find(desc->hashC4);
    if (desc->hashCC) {
        ape::world::ApeDef** def = ape::world::GetDefMap(ape::world::kObjType_GeomDef).Find(desc->hashCC);
        markerGeometry = def ? *def : nullptr;
    }

    // The spine chain: the aim bone and its two ancestors (a bone index of 0
    // counts as none, like on the console).
    if (desc->aimBone && character && character->object && character->object->GetSkeleton()) {
        spineBones[2] = character->FindBone(desc->aimBone);
        if (spineBones[2] > 0) {
            spineBones[1] = character->GetBone(spineBones[2])->def->parent;
            if (spineBones[1] > 0)
                spineBones[0] = character->GetBone(spineBones[1])->def->parent;
        }
    }

    // The private targeting component: one range of ten targets within
    // 100 m and the targeting cone.
    TargetingComponentDesc targetingDesc(ape::HashNameNoCase("CompTargeting_Shooting"));
    targetingDesc.owner = character;
    targetingDesc.ranges[0].maxTargets = 10;
    targetingDesc.ranges[0].radius = 100.0f;
    targetingDesc.ranges[0].angle = targetingAngle * kRadToDeg * 2.0f;
    targetingDesc.ranges[0].value14 = 0.9f;
    if (character)
        targeting = static_cast<TargetingComponent*>(character->AddComponent(&targetingDesc, true));

    // The heading reference: the named entity's facing, else the
    // description's heading angle, else the owner's facing.
    if (maxHeading >= 0.0f) {
        if (headingEntity) {
            if (entity::Entity* reference = entity::FindEntity(headingEntity))
                headingReference = NormalizedOrForward(Flattened(reference->transform.zAxis));
        } else if (std::fabs(desc->angle94) < 1e8f) {
            Matrix34 rotation;
            ape::Matrix34RotationY(-desc->angle94, rotation);
            headingReference = rotation.zAxis;
        } else if (owner) {
            headingReference = NormalizedOrForward(Flattened(owner->transform.zAxis));
        }
    }

    if (desc->hash134 && owner) {
        ownerScript = StartObjectScript(desc->hash134, WorldObjectScriptRef(owner->object), 0, true);
        if (ownerScript)
            ownerScript->SetRemoveWhenFinished(false);
    }
}

// @func 0x002C9910 ShootingComponent::~ShootingComponent
// @func 0x002C9C50 ShootingComponent::~ShootingComponent (deleting)
// @func 0x002C9CE4 ShootingComponent::~ShootingComponent (state machine base thunk)
// @func 0x002C9C98 ShootingComponent::~ShootingComponent (deleting, state machine base thunk)
ShootingComponent::~ShootingComponent()
{
    entity::UnregisterObject(entity::kList_C, this);
    if (chargeScript) {
        chargeScript->SetState(kState_End);
        chargeScript->SetRemoveWhenFinished(true);
        chargeScript = nullptr;
    }
    if (ownerScript) {
        ape::ApeAnimScriptInstance::DestroyInstance(ownerScript);
        ownerScript = nullptr;
    }
    if (aiming) {
        EndAim();
        UpdateReticle(0.0f);
    }
    SetTarget(nullptr);
    if (targeting) {
        if (character)
            character->RemoveComponent(targeting);
        targeting = nullptr;
    }
    if (cameraMode) {
        if (entity::GameCamera* camera = Camera())
            camera->RemoveMode(-1.0f, cameraMode);
        delete cameraMode;
        cameraMode = nullptr;
    }
    markerGeometry = nullptr;
    if (lockHud)
        lockHud->Show(true, true, false);
    lockHud = nullptr;
    if (markerCounter)
        markerCounter->Show(true, true, false);
    markerCounter = nullptr;
    character = nullptr;
}

// @func 0x002C9E28 ShootingComponent::ResetState
void ShootingComponent::ResetState()
{
    if (aiming) {
        EndAim();
        UpdateReticle(0.0f);
    }
    cooldownRunning = false;
    canAim = true;
    canAttack = true;
    hasTarget = false;
    attackStarted = attackFired = attackDone = attackRequested = false;
    reticleShown = reticleAllowed = targetInSight = false;
    aiming = false;
    aimChanged = false;
    aimTime = 0.0f;
    charging = false;
    chargeTime = 0.0f;
    SetChargeEffect(false);

    field_1B0 = 0;
    ClearMarkers();
    if (markerCounter)
        markerCounter->Show(true, true, false);
    field_26C = 0.0f;
    SetTarget(nullptr);
    previousInput = Input{};
    input = Input{};
    CancelAttack();
    aim.SetState(0, 0);
    UpdateReticle(0.0f);
}

// -- per frame ------------------------------------------------------------------

// @func 0x002CAA90 ShootingComponent::Update
void ShootingComponent::Update(float dt)
{
    // NOTE: entity flags bits 5/6 (SetFlag20 / SetActiveVisual); the console
    // does not check for a missing character.
    if (!character || (character->flags & 0x60u))
        return;
    aimChanged = false;
    aim.Update(dt);
    UpdateReticle(dt);
    AimSpine(dt);
    UpdateAttack(dt);
    firing.Update(dt);
    if (cooldownRunning)
        cooldownTimer += dt;
    previousInput = input;

    // Crack-shot award: enough kills within the time window.
    const float window = g_shootingCrackShotAwardTime.Get();
    int recent = 0;
    for (float& age : killTimes) {
        if (age < 0.0f)
            continue;
        if (age < window)
            ++recent;
        age += dt;
    }
    if (recent >= g_shootingCrackShotAwardNumKills.Get())
        AwardTrophyByName(kAward_CrackShot);
}

// @func 0x002CAC48 ShootingComponent::RenderInstance
void ShootingComponent::RenderInstance()
{
    entity::GameCamera* camera = character ? Camera() : nullptr;
    if (!camera)
        return;
    const Matrix34& view = camera->transform;
    const Vec3 cameraPosition = view.translation;
    for (Marker& marker : markers) {
        if (!marker.effect)
            continue;
        // Billboard: the camera's frame (x and z flipped) at the aim point.
        Matrix34 frame = view;
        frame.xAxis = Scale(view.xAxis, -1.0f);
        frame.zAxis = Scale(view.zAxis, -1.0f);
        frame.translation = marker.entity->GetAimPoint();
        marker.effect->SetVisible(true, true);
        // An animated effect's render node supplies a local frame.
        Matrix34 local = {{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}, {0, 0, 0, 0}};
        if (ape::world::ApeRenderNode* node = marker.effect->GetRenderNode())
            ape::world::AnimateProcAnim(*node, g_game->FrameTime(), local);
        ape::Matrix34PreMultiply(frame, local);
        marker.effect->SetLocalTransform(frame);

        // Scale grows with the distance between the two distance bounds.
        const float distance = std::sqrt(LengthSq(Sub(frame.translation, cameraPosition)));
        const float scaleMin = g_shootingCrackShotMarkerScaleMin.Get();
        const float scaleMax = g_shootingCrackShotMarkerScaleMax.Get();
        const float distMin = g_shootingCrackShotMarkerScaleDistMin.Get();
        float scale = scaleMin;
        if (distance > distMin) {
            const float distMax = g_shootingCrackShotMarkerScaleDistMax.Get();
            scale = scaleMin + (scaleMax - scaleMin) * (distance - distMin) / (distMax - distMin);
        }
        scale = std::min(scale, scaleMax);
        const Vec3& current = marker.effect->GetScale();
        if (std::fabs(current.x - scale) >= 1e-5f || std::fabs(current.y - scale) >= 1e-5f ||
            std::fabs(current.z - scale) >= 1e-5f)
            marker.effect->SetScale({scale, scale, scale, 0.0f}, false);
        marker.effect->UpdateWorld(false, false);
    }
}

// -- target ----------------------------------------------------------------------

// @func 0x002C2378 ShootingComponent::SetTarget
void ShootingComponent::SetTarget(entity::Entity* newTarget)
{
    if (target != newTarget) {
        if (target)
            target->Release(false);
        target = newTarget;
        if (target)
            target->AddRef();
    }
    hasTarget = target != nullptr;
}

// @func 0x002C53E0 ShootingComponent::FindAutoTarget
entity::Entity* ShootingComponent::FindAutoTarget(float maxAngle) const
{
    entity::GameCamera* camera = Camera();
    if (!camera || !targeting || !targeting->lists[0])
        return nullptr;
    const Vec3 look = Normalized(camera->transform.zAxis);
    const Vec3 cameraPosition = camera->transform.translation;
    const TargetList& list = *targeting->lists[0];
    for (uint32_t i = 0; i < list.count; ++i) {
        entity::Entity* candidate = list.entries[i].entity;
        if (!candidate)
            continue;
        const bool character = candidate->HasTypeBit(kTypeBit_Character);
        const bool shootable = candidate->HasTypeBit(kTypeBit_Target);
        const bool bit5 = candidate->HasTypeBit(kTypeBit_5);
        const bool physical = candidate->HasTypeBit(kTypeBit_Physical);
        if (!character && !shootable)
            continue;
        if (bit5 && EntityShootingIgnored(candidate))
            continue;
        if (physical && static_cast<const entity::PhysicalEntity*>(candidate)->InteractionDisabled())
            continue;
        const Vec3 toTarget = Sub(candidate->GetAimPoint(), cameraPosition);
        const float distanceSq = LengthSq(toTarget);
        if (std::fabs(distanceSq) < 1e-5f)
            continue;
        if (!HasClearShot(candidate, kFrom_Camera, kTo_AimPoint, -1.0f))
            continue;
        if (maxAngle <= 0.0f)
            return candidate;
        const Vec3 direction = Scale(toTarget, 1.0f / std::sqrt(distanceSq));
        if (maxAngle > AngleBetween(direction, look))
            return candidate;
    }
    return nullptr;
}

// @func 0x002C2780 ShootingComponent::HasClearShot
bool ShootingComponent::HasClearShot(entity::Entity* shotTarget, int from, int to, float radius) const
{
    if (!shotTarget)
        return false;
    entity::GameCamera* camera = Camera();
    Vec3 start;
    switch (from) {
    case kFrom_Center:
        start = character->GetCenter();
        break;
    case kFrom_AimPoint:
        start = character->GetAimPoint();
        break;
    case kFrom_AimLocator:
        start = aimLocator ? LocatorPosition(character, aimLocator) : character->GetAimPoint();
        break;
    case kFrom_Camera:
        start = camera ? camera->transform.translation : character->GetAimPoint();
        break;
    default:
        start = character->transform.translation;
        break;
    }
    Vec3 end;
    switch (to) {
    case kTo_Center:
        end = shotTarget->GetCenter();
        break;
    case kTo_AimPoint:
        end = shotTarget->GetAimPoint();
        break;
    default:
        end = shotTarget->transform.translation;
        break;
    }

    Vec3 points[4] = {end};
    int pointCount = 1;
    if (radius > 0.0f) {
        const Vec3 line = Sub(end, start);
        if (LengthSq(line) <= 0.01f)
            return false;
        const Vec3 forward = Normalized(line);
        const Vec3 side = Normalized(Cross(kUp, forward));
        const Vec3 up = Cross(forward, side);
        points[0] = Add(end, Scale(Add(side, up), radius));
        points[1] = Add(end, Scale(Sub(side, up), radius));
        points[2] = Add(end, Scale(Sub(Scale(side, -1.0f), up), radius));
        points[3] = Add(end, Scale(Sub(up, side), radius));
        pointCount = 4;
    }

    // Every ray's nearest hit must belong to the target.
    for (int i = 0; i < pointCount; ++i) {
        physics::RayHit hits[8];
        const int count = physics::CastRayAll(start, points[i], hits, 8, kShotRayFilter);
        if (count <= 0)
            return false;
        std::sort(hits, hits + count,
                  [](const physics::RayHit& a, const physics::RayHit& b) { return a.fraction < b.fraction; });
        if (hits[0].entity != shotTarget)
            return false;
    }
    return true;
}

// -- aiming ------------------------------------------------------------------------

// @func 0x002C5780 ShootingComponent::BeginAim
void ShootingComponent::BeginAim(bool autoTarget)
{
    if (aiming)
        return;
    aimDirection = kForward;
    SetTarget(nullptr);
    entity::GameCamera* camera = Camera();
    if (camera && character && (character->classBits & kClass_Player)) {
        SetAimDirection(NormalizedOrForward(Flattened(camera->transform.zAxis)));
        if (!cameraMode)
            cameraMode = new camera::ShoulderCameraMode(camera, character);
        if (const camera::ShoulderSettings* settings = CharacterShoulderSettings(character)) {
            cameraMode->settings.offset = settings->offset;
            cameraMode->settings.colOffset = settings->colOffset;
            cameraMode->settings.fov = settings->fov;
        }
        camera->PushMode(cameraBlendIn, cameraMode, true);
        if (autoTarget) {
            SetTarget(FindAutoTarget(-1.0f));
            if (target) {
                // Run the new camera mode twice so the aim starts from where
                // the camera will be.
                for (int pass = 0; pass < 2; ++pass) {
                    camera::CameraViewState view;
                    cameraMode->Tick(0.0f, view);
                    const Vec3 toTarget = Sub(target->GetAimPoint(), view.transform.translation);
                    if (std::fabs(LengthSq(toTarget)) >= 1e-5f)
                        SetAimDirection(toTarget);
                }
            }
        }
    }
    CancelAttack();
    aiming = true;
    aimChanged = true;
}

// @func 0x002C5C34 ShootingComponent::EndAim
void ShootingComponent::EndAim()
{
    if (!aiming)
        return;
    character->SetClassBit(kClass_Aiming, false);
    entity::GameCamera* camera = Camera();
    if (camera && character && (character->classBits & kClass_Player) && cameraMode) {
        // NOTE: the console only reactivates the mode below when byte +0x44 of
        // the shoulder mode (its `blocked` flag in the port) is not 2, which a
        // flag never is.
        const bool reactivate = true;
        camera->RemoveMode(cameraBlendOut, cameraMode);
        if (camera::CameraMode* below = camera->TopMode()) {
            if (below->GetType() == camera::kCamMode_Default && reactivate)
                below->Activate();
        }
    }
    aiming = false;
    aimChanged = true;
    aimTime = 0.0f;
    SetTarget(nullptr);
    attackRequested = false;
    charging = false;
    chargeTime = 0.0f;
    SetChargeEffect(false);
}

// @func 0x002C5140 ShootingComponent::SetAimDirection
void ShootingComponent::SetAimDirection(const Vec3& direction)
{
    aimDirection = direction;
    entity::EntityComponent* physics = character->GetComponent00();
    constexpr int kMovement_Climb = 3;
    if (physics && entity::PhysicsCompMovementMode(physics) == kMovement_Climb) {
        Vec3 turned;
        camera::RotateTowards(climbTurnRate, turned, character->transform.zAxis, aimDirection);
        aimDirection = turned;
    }
    if (maxHeading >= 0.0f) {
        if (headingEntity) {
            if (entity::Entity* reference = entity::FindEntity(headingEntity)) {
                headingReference = NormalizedOrForward(Flattened(reference->transform.zAxis));
            }
        }
        aimDirection = ClampHeadingToward(maxHeading, headingReference, aimDirection);
    }
    Vec3 clamped;
    camera::ClampDirectionPitch(pitchRange[0], pitchRange[1], clamped, aimDirection);
    aimDirection = clamped;
}

// @func 0x002C5E30 ShootingComponent::UpdateAimInput
bool ShootingComponent::UpdateAimInput(float dt)
{
    if (!aiming)
        return true;

    // Lock-on: with the aim ability the best target is picked every frame
    // (always, or while the lock-on input is held).
    const bool lockOn = static_cast<entity::Character*>(character)->AbilityUsable(kAbility_ShootAim) &&
                        (lockOnAlways || (input.flags & Input::kInput_LockOn));
    SetTarget(lockOn ? FindAutoTarget(autoTargetAngle) : nullptr);

    entity::GameCamera* camera = Camera();
    float targetAngle = 3.4028235e38f;
    if (target && camera) {
        const Vec3 toTarget = Sub(target->GetAimPoint(), camera->transform.translation);
        if (std::fabs(LengthSq(toTarget)) >= 1e-5f)
            targetAngle = AngleBetween(Normalized(toTarget), aimDirection);
    }

    float yaw = yawRate;
    float pitch = pitchRate;
    if (target && targetSlowdown > 0.0f) {
        yaw *= targetSlowdown;
        pitch *= targetSlowdown;
    }
    yaw *= input.stick[0] * dt;
    pitch *= input.stick[1] * dt;
    if (g_game->settings.flags & GameSettings::kFlag_InvertCameraX)
        yaw = -yaw;
    if (g_game->settings.flags & GameSettings::kFlag_InvertCameraY)
        pitch = -pitch;

    // Pitch about the side axis, then yaw about the vertical: both turn about
    // the world's down axis, so the stick's right and up are positive.
    Matrix34 rotation;
    ape::MatrixAxisAngle(pitch, rotation, Normalized(Cross(aimDirection, kDown)));
    Vec3 direction = aimDirection;
    ape::Matrix34RotateVectorInPlace(direction, rotation);
    ape::MatrixAxisAngle(yaw, rotation, kDown);
    ape::Matrix34RotateVectorInPlace(direction, rotation);

    // Lock-on assist: near the target the aim is pulled onto it as seen
    // from where the shoulder camera will be.
    if (target && lockAssistRate > 0.0f && targetAngle < lockAssistAngle * 0.5f && cameraMode) {
        camera::CameraViewState view;
        cameraMode->Tick(0.0f, view);
        const Vec3 toTarget = Sub(target->GetAimPoint(), view.transform.translation);
        if (std::fabs(LengthSq(toTarget)) >= 1e-5f) {
            Vec3 pulled;
            camera::RotateTowards(lockAssistRate * dt, pulled, direction, toTarget);
            direction = pulled;
        }
    }
    SetAimDirection(direction);
    aimTime += dt;
    return true;
}

// @func 0x002C6F78 ShootingComponent::SteerAimToLockPoint
float ShootingComponent::SteerAimToLockPoint(float dt)
{
    entity::GameCamera* camera = Camera();
    if (!camera)
        return 0.0f;
    Vec3 wanted = camera->transform.zAxis;
    const Vec3 toPoint = Sub(lockPoint, camera->transform.translation);
    const float distanceSq = LengthSq(toPoint);
    if (distanceSq > 0.001f)
        wanted = Scale(toPoint, 1.0f / std::sqrt(distanceSq));
    const float angle = AngleBetween(wanted, aimDirection);

    // Smooth (cosine) ease over steerLength seconds of real time.
    steerTime += dt / timeScale;
    steerLength = ape::Clamp(steerLength, 0.1f, 2.0f);
    const float progress = std::max(std::min(steerTime / steerLength, 1.0f), 0.0f);
    const float weight = std::max(std::min((ape::FastCos(kPi - progress * kPi) + 1.0f) * 0.5f, 1.0f), 0.0f);
    SetAimDirection(Add(aimDirection, Scale(Sub(wanted, aimDirection), weight)));
    return angle;
}

// @func 0x002C71F0 ShootingComponent::AngleToPoint
float ShootingComponent::AngleToPoint(const Vec3& point) const
{
    entity::GameCamera* camera = Camera();
    if (!camera)
        return 0.0f;
    const Vec3 toPoint = Sub(point, camera->transform.translation);
    const float distanceSq = LengthSq(toPoint);
    if (distanceSq <= 0.001f)
        return 0.0f;
    return AngleBetween(Scale(toPoint, 1.0f / std::sqrt(distanceSq)), aimDirection);
}

// @func 0x002CA150 ShootingComponent::AimSpine
// The aim is split into a yaw (about the character's up axis) and a pitch;
// the middle and upper spine bones each take half of both, written as
// rotation overrides into the animation controller's pose.
void ShootingComponent::AimSpine(float dt)
{
    (void)dt;
    if (!aiming || !spineBones[0] || !spineBones[1] || !spineBones[2])
        return;
    auto* controller = static_cast<anim::AnimController*>(character->animController);
    if (!controller)
        return;
    const Matrix34& frame = character->transform;
    Vec3 wanted;
    camera::RotateTowards(kPi * 0.5f, wanted, frame.zAxis, aimDirection);

    // Yaw: from the facing to the wanted direction flattened onto the
    // character's horizontal plane; pitch: from there to the wanted one.
    const Vec3 horizontal = Normalized(Sub(wanted, Scale(frame.yAxis, Dot(wanted, frame.yAxis))));
    ape::Quat yaw;
    ape::QuatRotationArc(yaw, frame.zAxis, horizontal);
    ape::Quat halfYaw;
    ape::QuatSlerp(halfYaw, kIdentityQuat, yaw, 0.5f);
    ape::Quat pitch;
    ape::QuatRotationArc(pitch, horizontal, wanted);
    ape::Quat halfPitch;
    ape::QuatSlerp(halfPitch, kIdentityQuat, pitch, 0.5f);

    ape::Quat lower;
    ape::QuatFromMatrix34(lower, character->BoneTransform(spineBones[0], true, false));
    ape::Quat middle;
    ape::QuatFromMatrix34(middle, character->BoneTransform(spineBones[1], true, false));

    // Pushes `rotation` (local to the bone) as an override of `bone`.
    auto pushOverride = [controller](int32_t bone, const ape::Quat& rotation) {
        if (!controller->boneOverrides)
            controller->boneOverrides = new ape::ApeTArray<anim::AnimBoneOverride>();
        anim::AnimBoneOverride entry;
        entry.bone = bone;
        entry.rotation = rotation;
        controller->boneOverrides->PushBack(entry);
    };

    // Middle bone: half the turn applied in the frame of the lower bone.
    ape::Quat lowerInverse;
    ape::QuatInverse(lowerInverse, lower);
    ape::Quat middleLocal;
    ape::QuatMul(middleLocal, lowerInverse, middle);
    ape::Quat turned;
    ape::QuatMul(turned, halfYaw, lower);
    ape::Quat turnedPitched;
    ape::QuatMul(turnedPitched, halfPitch, turned);
    ape::Quat middleOverride;
    ape::QuatMul(middleOverride, lowerInverse, turnedPitched);
    pushOverride(spineBones[1], middleOverride);

    // Upper bone: the other half, relative to the turned middle bone.
    ape::Quat newMiddleLocal;
    ape::QuatMul(newMiddleLocal, middleOverride, middleLocal);
    ape::Quat newMiddle;
    ape::QuatMul(newMiddle, lower, newMiddleLocal);
    ape::QuatMul(turned, halfYaw, newMiddle);
    ape::QuatMul(turnedPitched, halfPitch, turned);
    ape::Quat middleInverse;
    ape::QuatInverse(middleInverse, newMiddle);
    ape::Quat upperOverride;
    ape::QuatMul(upperOverride, middleInverse, turnedPitched);
    pushOverride(spineBones[2], upperOverride);
}

// -- attacks -------------------------------------------------------------------------

// @func 0x002C39A0 ShootingComponent::CurrentAttackSlot
uint32_t ShootingComponent::CurrentAttackSlot() const
{
    entity::EntityComponent* physics = character->GetComponent00();
    if (!physics)
        return 0;
    uint32_t base;
    switch (entity::PhysicsCompMovementMode(physics)) {
    case 1: base = ShootingAttack::kStance_Ground; break;
    case 2: base = ShootingAttack::kStance_Air; break;
    case 3: base = ShootingAttack::kStance_Climb; break;
    default: return 0;
    }
    if (aim.GetState(0) == 2)
        return base + 2;
    return aiming ? base + 1 : base;
}

// @func 0x002C3B20 ShootingComponent::CurrentAttack
ShootingAttack* ShootingComponent::CurrentAttack() const
{
    const uint32_t slot = CurrentAttackSlot();
    if (slot >= 9)
        return nullptr;
    ShootingAttack** found = ShootingAttacks().Find(attacks[slot]);
    return found ? *found : nullptr;
}

// @func 0x002C26CC ShootingComponent::CancelAttack
void ShootingComponent::CancelAttack()
{
    phase = kPhase_Idle;
    phaseTime = 0.0f;
    phaseLength = 0.0f;
    attackRequested = false;
    attackStarted = false;
    attackDone = false;
    if (charging) {
        charging = false;
        chargeTime = 0.0f;
        SetChargeEffect(false);
    }
}

// @func 0x002C2420 ShootingComponent::SetChargeEffect
void ShootingComponent::SetChargeEffect(bool on)
{
    if (!on) {
        if (chargeScript)
            chargeScript->SetState(kState_End);
        return;
    }
    if (!chargeScript) {
        if (ape::ApeAnimScriptLibrary* library = ape::ApeAnimScriptLibrary::Get(0)) {
            const auto* def = static_cast<const entity::CharacterDef*>(character->def);
            const uint32_t name = ape::HashNameNoCase(ape::TempFormat("%s_ChargeShotLifetime", def->animPrefix));
            ape::ApeAnimScript* script = library->FindScript(name);
            if (script)
                chargeScript = character->StartScript(script, 0, true);
            if (chargeScript) {
                chargeScript->SetRemoveWhenFinished(false);
                ape::ApeAnimScriptVar* var = chargeScript->FindVar(kVar_CollisionGroup);
                if (var && var->GetType() == ape::AnimScriptVarType::Int) {
                    if (entity::EntityComponent* physics = character->GetComponent00())
                        static_cast<ape::ApeAnimScriptIntVar*>(var)->SetInt(
                            int32_t(PhysicsComponentFilterInfo(physics) >> 16));
                }
                chargeScript->SetStateAndUpdate(kState_ChargeStart);
            }
        }
    }
    if (chargeScript)
        chargeScript->SetState(kState_ChargeOn);
}

// @func 0x002C3CD0 ShootingComponent::UpdateAttack
// The phases follow the attack's times; a phase of length 0 is skipped, a
// negative one lasts as long as its animation. In the super shot state the
// phases run slower (superShotTimeScale / timeScale) like the rest of the
// slowed game.
void ShootingComponent::UpdateAttack(float dt)
{
    attackStarted = attackFired = attackDone = false;
    const bool superShot = aim.GetState(0) == 2;
    float speed = 1.0f;
    if (superShot) {
        const float slowdown = ape::Clamp(timeScale / superShotTimeScale, 0.001f, 1000.0f);
        speed = 1.0f / slowdown;
        dt *= speed;
    }
    auto reset = [this]() {
        phase = kPhase_Idle;
        phaseTime = 0.0f;
        phaseLength = 0.0f;
        attackRequested = false;
        attackStarted = false;
        attackDone = false;
        if (charging) {
            charging = false;
            chargeTime = 0.0f;
            SetChargeEffect(false);
        }
    };
    // Enters `next` with the attack's time and animation for it.
    auto enter = [&](AttackPhase next, float length, uint32_t clip) {
        phase = next;
        phaseTime = 0.0f;
        phaseLength = length;
        if (phaseLength != 0.0f && clip)
            PlayAttackClip(character, attack, clip, speed, phaseLength);
    };

    for (bool again = true; again;) {
        again = false;
        switch (phase) {
        case kPhase_Idle:
            if (!attackRequested || !canAttack || firing.GetState(0) != 0)
                break;
            attackRequested = false;
            attackStarted = true;
            if (!attack)
                attack = CurrentAttack();
            if (!attack)
                break;
            enter(kPhase_Windup, attack->timeWindup, attack->animW);
            again = true;
            break;

        case kPhase_Windup: {
            if (!canAttack) {
                reset();
                break;
            }
            if (phaseTime < phaseLength)
                break;
            if (aiming && aim.GetState(0) == 1 && aimTime < 0.2f)
                break;
            if (aiming && aim.GetState(0) != 2) {
                // Wait (at most a second) until the facing agrees with the aim.
                Vec3 facing = aimLocator ? LocatorFrame(character, aimLocator).zAxis : character->transform.zAxis;
                const Vec3 aimFlat = Normalized(Flattened(aimDirection));
                facing = Normalized(Flattened(facing));
                if (Dot(aimFlat, facing) < ape::FastCos(facingTolerance) && phaseTime < 1.0f)
                    break;
            }
            phase = kPhase_Active;
            phaseTime = 0.0f;
            phaseLength = attack->timeActive;
            if (aim.GetState(0) == 2) {
                FireSuperShot(target);
            } else {
                // The shot kind comes from the charge and the upgrades.
                auto* shooter = static_cast<entity::Character*>(character);
                if (charging && shooter->AbilityUsable(kAbility_ShootingChargeShot))
                    firing.kind = 1;
                else if (shooter->AbilityUsable(kAbility_ShootingUpgrade2))
                    firing.kind = 3;
                else if (shooter->AbilityUsable(kAbility_ShootingUpgrade1))
                    firing.kind = 2;
                else
                    firing.kind = 0;
                firing.pending = true;
                if (firing.target != target) {
                    if (firing.target)
                        firing.target->Release(false);
                    firing.target = target;
                    if (firing.target)
                        firing.target->AddRef();
                }
                attackFired = true;
                if (charging) {
                    charging = false;
                    chargeTime = 0.0f;
                }
                const auto* def = static_cast<const entity::CharacterDef*>(character->def);
                character->StartScriptByName(ape::TempFormat("%s_OnFireWeapon", def->animPrefix), 0, true);
            }
            if (phaseLength != 0.0f && attack->animA)
                PlayAttackClip(character, attack, attack->animA, speed, phaseLength);
            again = true;
            break;
        }

        case kPhase_Active:
            if (!canAttack) {
                reset();
                break;
            }
            if (phaseTime < phaseLength)
                break;
            enter(kPhase_FollowThrough, attack->field_48, attack->animF);
            again = true;
            break;

        case kPhase_FollowThrough:
            if (canAttack && phaseTime < phaseLength)
                break;
            reset();
            if (attack && attack->attackNext) {
                ShootingAttack** next = ShootingAttacks().Find(attack->attackNext);
                attack = next ? *next : nullptr;
            }
            attackDone = true;
            break;

        default:
            break;
        }
    }
    phaseTime += dt;
}

// @func 0x002C3098 ShootingComponent::FireSuperShot
bool ShootingComponent::FireSuperShot(entity::Entity* shotTarget)
{
    if (!shotTarget || !shotTarget->HasTypeBit(kTypeBit_Scripted))
        return false;
    entity::GameCamera* camera = Camera();
    if (!camera)
        return false;
    auto* victim = static_cast<entity::ScriptedEntity*>(shotTarget);
    const auto* def = static_cast<const entity::CharacterDef*>(character->def);

    Vec3 muzzle = aimLocator ? LocatorPosition(character, aimLocator) : character->GetAimPoint();
    const Vec3 hitPoint = shotTarget->GetAimPoint();
    const Vec3 line = Sub(hitPoint, muzzle);
    Vec3 direction = aimDirection;
    if (LengthSq(line) > 0.01f)
        direction = Normalized(line);

    character->StartScriptByName(ape::TempFormat("%s_OnSuperShotFireWeapon", def->animPrefix), 0, true);
    if (!HasClearShot(shotTarget, kFrom_Camera, kTo_AimPoint, -1.0f))
        return false;

    // A projectile hit with the super shot damage.
    entity::EntityHitRecord hit;
    hit.source = character;
    hit.reaction = kHit_SuperShot;
    hit.damageBits = 0x20;
    hit.flags = uint16_t(kHitCategory_Projectile << 13);
    if (character->classBits & kClass_Player)
        hit.flags |= entity::EntityHitRecord::kHit_FromPlayer;
    hit.vec10 = hitPoint;
    const float force = 1000.0f;   // NOTE: role of the word at +0x30 assumed
    std::memcpy(&hit.data.raw[0], &direction.x, sizeof(float) * 3);
    std::memcpy(&hit.data.raw[4], &force, sizeof(float));
    hit.data.projectile.damage = superShotDamage;
    victim->OnHitCategory4(hit);

    // A kill counts for the crack-shot award.
    if (victim->health <= 0.0f && CountsAsCrackShotKill(victim)) {
        killTimes[killIndex] = 0.0f;
        killIndex = (killIndex + 1) % kKillSlots;
    }

    ape::ApeAnimScriptInstance* effect =
        victim->StartScriptByName(ape::TempFormat("%s_OnSuperShotHitEffect", def->animPrefix), 0, true);
    if (!effect)
        return true;
    // The effect sits where the line of fire enters the target (pulled back
    // a little towards the shooter), facing the camera.
    Vec3 effectPoint = hitPoint;
    physics::RayHit hits[8];
    const int count = physics::CastRayAll(muzzle, hitPoint, hits, 8, kShotRayFilter);
    std::sort(hits, hits + count,
              [](const physics::RayHit& a, const physics::RayHit& b) { return a.fraction < b.fraction; });
    for (int i = 0; i < count; ++i) {
        if (hits[i].entity != shotTarget)
            continue;
        effectPoint = Add(muzzle, Scale(line, hits[i].fraction));
        if (std::sqrt(LengthSq(Sub(effectPoint, muzzle))) > 0.2f)
            effectPoint = Sub(effectPoint, Scale(direction, 0.2f));
        break;
    }
    ape::ApeAnimScriptVar* var = effect->FindVar(kVar_HitFrame);
    if (var && var->GetType() == ape::AnimScriptVarType::Matrix) {
        const Matrix34& view = camera->transform;
        const Matrix34 frame = {Scale(view.xAxis, -1.0f), view.yAxis, Scale(view.zAxis, -1.0f), effectPoint};
        static_cast<ape::ApeAnimScriptMatrixVar*>(var)->SetMatrix(frame);
    }
    return true;
}

// @func 0x002C4E9C ShootingComponent::TryAimDodge
bool ShootingComponent::TryAimDodge()
{
    const uint8_t state = aim.GetState(0);
    if (state != 1 && state != 2)
        return false;
    auto* anim = static_cast<AnimComponent*>(character->GetCharacterComponent());
    if (!anim || !anim->HasClip(kClip_AimDodge))
        return false;
    CancelAttack();
    aim.SetState(0, 3);
    return true;
}

// @func 0x002C5078 ShootingComponent::Rumble
void ShootingComponent::Rumble(float intensity, float duration) const
{
    if (!owner || !owner->HasTypeBit(kTypeBit_Character) || !(owner->classBits & kClass_Player))
        return;
    const uint8_t pad = g_game->players[owner->PlayerSlot()].padIndex;
    if (pad < kLocalPlayerCount)   // NOTE: the console indexes the pad table unchecked
        GetAppRuntime().players[pad].Rumble(intensity, duration);
}

// -- slow motion -------------------------------------------------------------------

// @func 0x002C65E0 ShootingComponent::EnterSlowMotion
void ShootingComponent::EnterSlowMotion(float scale)
{
    if (scale <= 0.0f)
        scale = 1.0f;
    timeScale = ape::Clamp(scale, 0.001f, 1000.0f);
    g_game->timeScaleA = timeScale;
    g_game->timeScaleATarget = -1.0f;
    g_game->field_128590 = 1;
    g_game->audioRamp.Start(1.0f, timeScale, -1.0f, 0.0f);
    // NOTE: entity +0xD4 (named the cull distance in the port) is the
    // entity's own time scale here: the character keeps real time and the
    // player's camera runs against the slowed game.
    character->SetCullDistance(1.0f, false);
    if ((character->classBits & kClass_Player) && Camera())
        Camera()->SetCullDistance(1.0f / timeScale, false);
}

// @func 0x002C6740 ShootingComponent::ExitSlowMotion
void ShootingComponent::ExitSlowMotion()
{
    timeScale = 1.0f;
    g_game->timeScaleA = 1.0f;
    g_game->timeScaleATarget = -1.0f;
    g_game->field_128590 = 1;
    g_game->audioRamp.Start(1.0f, 1.0f, -1.0f, 0.0f);
    g_game->ClearFlag1282D8();
    character->SetCullDistance(timeScale, false);
    if ((character->classBits & kClass_Player) && Camera())
        Camera()->SetCullDistance(timeScale, false);
}

// -- crack-shot markers ------------------------------------------------------------

// @func 0x002C6B24 ShootingComponent::AddMarker
bool ShootingComponent::AddMarker(entity::Entity* marked)
{
    if (!marked)
        return false;
    for (const Marker& marker : markers) {
        if (marker.entity == marked)
            return false;
    }
    Marker marker;
    marker.entity = marked;
    if (markerGeometry) {
        marker.effect = ape::world::CreateGeomInstance(markerGeometry, false);
        if (marker.effect)
            marker.effect->SetVisible(true, true);
    }
    // The marked entity's type 4 component is switched off meanwhile.
    if (entity::EntityComponent* component = entity::EntityComponent04(marked)) {
        if (component->enabled) {
            marker.restoreComponent = true;
            component->SetOption(false);
        }
    }
    markers.PushBack(marker);
    marked->AddRef();
    return true;
}

// @func 0x002C6848 ShootingComponent::ClearMarkers
void ShootingComponent::ClearMarkers()
{
    for (Marker& marker : markers) {
        if (marker.entity) {
            entity::EntityComponent* component = entity::EntityComponent04(marker.entity);
            if (component && marker.restoreComponent)
                component->SetOption(true);
            marker.entity->Release(false);
            marker.entity = nullptr;
        }
        if (marker.effect) {
            marker.effect->Release();
            marker.effect = nullptr;
        }
    }
    markers.Clear();
}

// @func 0x002C6980 ShootingComponent::FirstMarked
entity::Entity* ShootingComponent::FirstMarked() const
{
    return markers.Count() ? markers[0].entity : nullptr;
}

// @func 0x002C69A0 ShootingComponent::PopMarker
// NOTE: the console returns the (released) entity slot, always null.
void ShootingComponent::PopMarker()
{
    if (!markers.Count())
        return;
    const Marker first = markers[0];
    if (first.entity) {
        entity::EntityComponent* component = entity::EntityComponent04(first.entity);
        if (component && first.restoreComponent)
            component->SetOption(true);
    }
    markers.RemoveAt(0);
    if (first.entity)
        first.entity->Release(false);
    if (first.effect)
        first.effect->Release();
}

// -- HUD ----------------------------------------------------------------------------

// @func 0x002C96A8 ShootingComponent::UpdateReticle
void ShootingComponent::UpdateReticle(float dt)
{
    (void)dt;
    if (!reticle)
        return;
    if (!aiming || !reticleAllowed) {
        if (reticleShown) {
            reticle->Show(true, true, false);
            reticleShown = false;
        }
        return;
    }
    auto* script = static_cast<ape::ApeAnimScriptInstance*>(reticle->animScript);
    if (!reticleShown) {
        reticle->ShowText(-1.0f, nullptr, true, false, nullptr, kNoTint);
        if (script)
            script->SetStateAndUpdate(hasTarget ? kState_ReticleOnTarget : kState_ReticleFree);
        // The reticle sits at the centre of the 3D HUD view, at its own depth
        // (on the near plane it would be clipped).
        float position[3] = {0.0f, 0.0f, 0.0f};
        if (g_game->hud3dView)
            g_game->hud3dView->ScreenToWorld(position, 0.5f, 0.5f);
        if (reticle->object)
            reticle->object->SetPosition({position[0], position[1], reticle->object->LocalPosition().z, 0.0f});
        reticleShown = true;
        return;
    }
    // While shown: the target state follows the line of fire.
    const bool inSight = HasClearShot(target, kFrom_AimLocator, kTo_AimPoint, 0.2f);
    if (!targetInSight && hasTarget && inSight) {
        if (script)
            script->SetStateAndUpdate(kState_ReticleOnTarget);
        targetInSight = true;
    } else if (targetInSight && (!hasTarget || !inSight)) {
        if (script)
            script->SetStateAndUpdate(kState_ReticleFree);
        targetInSight = false;
    }
}

// @func 0x002C6D00 ShootingComponent::ShowMarkerCounter
void ShootingComponent::ShowMarkerCounter(bool show)
{
    if (!markerCounter)
        return;
    if (show)
        markerCounter->ShowText(-1.0f, nullptr, true, false, nullptr, kNoTint);
    else
        markerCounter->Show(true, true, false);
}

// @func 0x002C6E30 ShootingComponent::ShowLockHud
void ShootingComponent::ShowLockHud(bool show)
{
    if (!lockHud)
        return;
    if (!show) {
        lockHud->Show(true, true, false);
        return;
    }
    lockHud->ShowText(-1.0f, nullptr, true, false, nullptr, kNoTint);
    lockHudIndex = -1;
    if (!(lockHud->stateFlags & hud::HudObject::kState_Shown))
        return;
    lockHudIndex = 0;
    if (auto* script = static_cast<ape::ApeAnimScriptInstance*>(lockHud->animScript))
        script->SetStateAndUpdate(ape::HashNameNoCase(ape::TempFormat("%s%d", "Locked", 0)));
}

// @func 0x002C6D78 ShootingComponent::SetLockHudState
void ShootingComponent::SetLockHudState(int index, bool shot)
{
    if (!lockHud || !(lockHud->stateFlags & hud::HudObject::kState_Shown) || index == lockHudIndex)
        return;
    lockHudIndex = index;
    if (auto* script = static_cast<ape::ApeAnimScriptInstance*>(lockHud->animScript))
        script->SetStateAndUpdate(ape::HashNameNoCase(ape::TempFormat("%s%d", shot ? "Shot" : "Locked", index)));
}

// -- aim state machine ------------------------------------------------------------------

// @func 0x002C9660 ShootingComponent::AimMachine::OnMessage
bool ShootingComponent::AimMachine::OnMessage(const Message& message)
{
    return component->OnAimMessage(message);
}

namespace {

// Aim states (layer 0 of the aim machine).
enum AimState : int { kAim_Idle = 0, kAim_Aiming = 1, kAim_SuperShot = 2, kAim_Dodge = 3 };
// Steps of the super shot (layer 1).
enum SuperShotStep : int {
    kShot_Start = 0,        // slow motion, camera zoom
    kShot_Mark = 1,         // marking targets while the aim input is held
    kShot_Release = 2,      // marking over: release slow motion and zoom
    kShot_ReleaseClip = 3,  // optional release animation
    kShot_NextTarget = 4,   // pick the next marked target
    kShot_Steer = 5,        // turning onto it
    kShot_Fire = 6,         // requesting the shot
    kShot_Fired = 7,        // waiting for the shot to leave
    kShot_Finish = 8,       // normal speed again, optional end animation
    kShot_Recover = 9,      // free aim until the state may be left
};

constexpr int kAbility_SuperShot = 0x43;
// Character movement states (its layer 0) aiming may start in (names as in
// CharacterMethods.cpp).
constexpr uint32_t kMove_Idle = 0;
constexpr uint32_t kMove_Rail = 3;
constexpr uint32_t kMove_2 = 2;                         // NOTE: holds the cooldown, meaning unknown
// Combat state word (CombatComponent::field_28).
constexpr uint32_t kCombat_Attacking = 0x80000000u;
constexpr uint32_t kCombat_Bit30 = 0x40000000u;          // NOTE: holds the cooldown, meaning unknown
// Owner script states when the aim / super shot states are left.
constexpr uint32_t kState_AimLeft = ape::NameHash("OnExitAim");
constexpr uint32_t kState_SuperShotLeft = ape::NameHash("OnExitSuperShot");
constexpr float kOnTargetAngle = 3.0f * kDegToRad;

// The clip name prefix of a character (its definition's animPrefix).
// NOTE: an out-of-line inline helper on the console.
// @func 0x0074C5D4 CharacterAnimPrefix
const char* CharacterAnimPrefix(const entity::Entity* character)
{
    return static_cast<const entity::CharacterDef*>(character->def)->animPrefix;
}

void StartCharacterScript(entity::Entity* character, const char* name)
{
    character->StartScriptByName(name, 0, true);
}

// The power meter set to `value` without regenerating this frame.
void SetMeterHeld(GamePlayer& player, float value)
{
    player.meter = value;
    player.flags |= GamePlayer::kFlag_MeterHold;
}

bool MovementAllowsAim(const entity::Entity* character)
{
    const uint8_t move = character->GetState(0);
    return move == kMove_Idle || move == kMove_Rail;
}

uint32_t CombatWord(const entity::Entity* character)
{
    const auto* combat = static_cast<const CombatComponent*>(entity::EntityComponent03(character));
    return combat ? combat->field_28 : 0u;
}

// The aim turned by `pitch` about its side axis, then by `yaw` about the
// vertical (both about the world's down axis, like UpdateAimInput).
Vec3 TurnAim(const Vec3& aim, float yaw, float pitch)
{
    Matrix34 rotation;
    ape::MatrixAxisAngle(pitch, rotation, Normalized(Cross(aim, kDown)));
    Vec3 direction = aim;
    ape::Matrix34RotateVectorInPlace(direction, rotation);
    ape::MatrixAxisAngle(yaw, rotation, kDown);
    ape::Matrix34RotateVectorInPlace(direction, rotation);
    return direction;
}

} // namespace

// @func 0x002C7340 ShootingComponent::OnAimMessage
bool ShootingComponent::OnAimMessage(const Message& message)
{
    switch (message.type) {
    case gameplay::StateMachine::kMsg_Enter:
        if (message.layer == 0)
            EnterAimState(aim.GetState(0));
        return true;
    case gameplay::StateMachine::kMsg_Exit:
        if (message.layer == 0)
            ExitAimState(aim.GetState(0), message.newState);
        return true;
    case gameplay::StateMachine::kMsg_Update:
        switch (aim.GetState(0)) {
        case kAim_Idle: return UpdateIdle(message.dt);
        case kAim_Aiming: return UpdateAiming(message.dt);
        case kAim_SuperShot: return UpdateSuperShot(message.dt);
        case kAim_Dodge: return UpdateDodge(message.dt);
        default: return true;
        }
    default:
        return true;
    }
}

void ShootingComponent::EnterAimState(int state)
{
    auto* combat = entity::EntityComponent03(character);
    switch (state) {
    case kAim_Idle:
        field_26C = 0.0f;
        targeting->SetUseCamera(false);
        targeting->Update(0.0f);
        attack = CurrentAttack();
        break;
    case kAim_Aiming:
        if (combat)
            combat->ResetState();
        field_26C = 0.0f;
        targeting->SetUseCamera(true);
        targeting->Update(0.0f);
        BeginAim(field_C0);
        StartCharacterScript(character, ape::TempFormat("%s_OnEnterAim", CharacterAnimPrefix(character)));
        attack = CurrentAttack();
        break;
    case kAim_SuperShot:
        if (combat)
            combat->ResetState();
        targeting->SetUseCamera(true);
        targeting->Update(0.0f);
        BeginAim(field_158);
        StartCharacterScript(character, ape::TempFormat("%s_OnEnterSuperShot", CharacterAnimPrefix(character)));
        ExitSlowMotion();
        ShowMarkerCounter(true);
        ClearMarkers();
        ShowLockHud(true);
        attack = CurrentAttack();
        break;
    case kAim_Dodge:
        if (combat)
            combat->ResetState();
        BeginAim(true);
        break;
    default:
        break;
    }
}

void ShootingComponent::ExitAimState(int state, int nextState)
{
    // The aim mode stays on when another aiming state follows.
    const bool keepAim = nextState == kAim_Aiming || nextState == kAim_SuperShot || nextState == kAim_Dodge;
    switch (state) {
    case kAim_Aiming:
        if (ownerScript)
            ownerScript->SetStateAndUpdate(kState_AimLeft);
        if (!keepAim)
            EndAim();
        break;
    case kAim_SuperShot:
        ShowMarkerCounter(false);
        ClearMarkers();
        ShowLockHud(false);
        ExitSlowMotion();
        if (ownerScript)
            ownerScript->SetStateAndUpdate(kState_SuperShotLeft);
        if (!keepAim)
            EndAim();
        SetTarget(nullptr);
        break;
    case kAim_Dodge:
        if (!keepAim)
            EndAim();
        character->SetClassBit(kClass_Aiming, false);
        break;
    default:
        break;
    }
}

bool ShootingComponent::AimAllowed()
{
    return canAim && !cooldownRunning && (character->classBits & kClass_Player) && MovementAllowsAim(character);
}

bool ShootingComponent::SuperShotAllowed()
{
    if (!(input.flags & Input::kInput_Aim) || !canAim || !canAttack || cooldownRunning)
        return false;
    if (!static_cast<entity::Character*>(character)->AbilityUsable(kAbility_SuperShot))
        return false;
    // Enough power: the share field_1A4 of the meter.
    const GamePlayer& player = g_game->players[character->PlayerSlot()];
    if (!(player.meter + 0.001f >= ape::Saturate(field_1A4) * player.meterMax))
        return false;
    return MovementAllowsAim(character);
}

void ShootingComponent::UpdateFireInput(float dt)
{
    auto* shooter = static_cast<entity::Character*>(character);
    if (field_B8 || phase == kPhase_Idle) {
        attackRequested = attackRequested || (input.flags & Input::kInput_Fire) ||
                          ((input.flags & Input::kInput_Bit30) && shooter->AbilityUsable(kAbility_ShootingAutoFire));
    }
    if (!shooter->AbilityUsable(kAbility_ShootingChargeShot))
        return;

    // Holding (bit 30) without pressing charges the shot; letting go of a
    // full charge fires it.
    const bool pressed = (input.flags & Input::kInput_Fire) != 0;
    const bool held = (input.flags & Input::kInput_Bit30) != 0;
    if (pressed && held) {
        chargeTime = 0.0f;
    } else if (held) {
        if (chargeTime < field_14C && chargeTime + dt >= field_14C)
            SetChargeEffect(true);
        chargeTime += dt;
        if (shooter->AbilityUsable(kAbility_ShootingAutoFire) && chargeTime > field_14C)
            attackRequested = false;
    } else if (phase == kPhase_Idle && chargeTime > field_14C) {
        chargeTime = 0.0f;
        SetChargeEffect(false);
        charging = true;
        attackRequested = true;
    }
}

bool ShootingComponent::UpdateIdle(float dt)
{
    auto* shooter = static_cast<entity::Character*>(character);
    // Holding the lock-on input for field_84 seconds starts aiming.
    field_26C = (input.flags & Input::kInput_LockOn) ? field_26C + dt : 0.0f;
    if ((field_26C >= field_84 || lockOnAlways) && AimAllowed() &&
        (lockOnAlways || shooter->AbilityUsable(kAbility_ShootAim))) {
        aim.SetState(0, kAim_Aiming);
        return false;
    }
    if (SuperShotAllowed()) {
        aim.SetState(0, kAim_SuperShot);
        return false;
    }

    // The cooldown after an interrupted super shot ends once the aim input
    // is let go.
    if (cooldownRunning && !(input.flags & Input::kInput_Aim) && character->GetState(0) != kMove_2 &&
        !(CombatWord(character) & kCombat_Bit30) && cooldownTimer >= cooldownLength) {
        cooldownRunning = false;
        cooldownTimer = 0.0f;
    }
    if (canAttack && !(CombatWord(character) & kCombat_Attacking))
        UpdateFireInput(dt);

    // Shots from the hip turn the aim onto the best target.
    if (!attackRequested)
        return true;
    SetTarget(FindAutoTarget(-1.0f));
    if (!target)
        return true;
    const Vec3 toTarget = Sub(target->GetAimPoint(), character->GetAimPoint());
    if (!(LengthSq(toTarget) > 0.01f))
        return true;
    SetAimDirection(toTarget);
    aimChanged = shooter->AbilityUsable(kAbility_ShootingAutoFire) ? (aimChanged || attackStarted) : true;
    return true;
}

bool ShootingComponent::UpdateAiming(float dt)
{
    character->SetClassBit(kClass_Aiming, true);
    // Letting go of the lock-on input for field_88 seconds stops aiming.
    field_26C = (input.flags & Input::kInput_LockOn) ? 0.0f : field_26C + dt;
    if ((!lockOnAlways && field_26C >= field_88) || !canAim || cooldownRunning ||
        (!lockOnAlways && !static_cast<entity::Character*>(character)->AbilityUsable(kAbility_ShootAim))) {
        aim.SetState(0, kAim_Idle);
        return false;
    }
    if (SuperShotAllowed()) {
        aim.SetState(0, kAim_SuperShot);
        return false;
    }
    const bool done = UpdateAimInput(dt);
    if (canAttack && !(CombatWord(character) & kCombat_Attacking))
        UpdateFireInput(dt);
    return done;
}

bool ShootingComponent::UpdateDodge(float dt)
{
    (void)dt;
    character->SetClassBit(kClass_Aiming, true);
    if (aim.TimeInState(0) < objects::g_characterOutlineDamageTime.Get()) {
        const ape::xml::Color8 tint = objects::g_characterOutlineColorDamage.Get();
        const uint8_t color[4] = {tint.r, tint.g, tint.b, tint.a};
        character->SetTint(objects::g_characterOutlineWidthDamage.Get(), color, true);
    }
    auto* anim = static_cast<AnimComponent*>(character->GetCharacterComponent());
    if (aim.FramesInState(0) == 0) {
        CancelAttack();
        anim->StopSecondary(0);
        anim->PlayAdditiveAnim(kClip_AimDodge, 0, false);
        Rumble(1.0f, 0.5f);
        return true;
    }
    if (!anim->IsSecondaryDone(0, false))
        return true;

    // Dodge over: back to aiming, a super shot or idle.
    if (((input.flags & Input::kInput_LockOn) || lockOnAlways) && AimAllowed())
        aim.SetState(0, kAim_Aiming);
    else if (SuperShotAllowed())
        aim.SetState(0, kAim_SuperShot);
    else
        aim.SetState(0, kAim_Idle);
    return false;
}

bool ShootingComponent::UpdateSuperShot(float dt)
{
    if (markers.Count())
        entity::AddToInstanceRenderList(this);
    character->SetClassBit(kClass_Aiming, true);
    if (!canAim || cooldownRunning || !canAttack) {
        aim.SetState(0, kAim_Idle);
        return false;
    }

    GamePlayer& player = g_game->players[character->PlayerSlot()];
    switch (aim.GetState(1)) {
    case kShot_Start:
        EnterSlowMotion(field_178);
        field_190 = aimDirection;
        if (cameraMode && field_1BC > 0.0f)
            cameraMode->SetFov(field_1BC);
        field_1B0 = 0;
        field_214 = -1.0f;
        aim.SetState(1, kShot_Mark);
        return false;

    case kShot_Mark: {
        // The meter drains over field_18C seconds of real time.
        SetMeterHeld(player, ape::Clamp(player.meter - player.meterMax * dt / (field_18C * timeScale), 0.0f,
                                        player.meterMax));
        if (!(input.flags & Input::kInput_Aim)) {
            StartCharacterScript(character,
                                 ape::TempFormat("%s_OnSuperShotReleaseFire", CharacterAnimPrefix(character)));
            aim.SetState(1, kShot_Release);
            return false;
        }
        if (markers.Count() >= maxMarkers || player.meter <= 0.0f) {
            StartCharacterScript(character, ape::TempFormat("%s_OnSuperShotAutoFire", CharacterAnimPrefix(character)));
            aim.SetState(1, kShot_Release);
            return false;
        }
        if (!MovementAllowsAim(character)) {
            cooldownTimer = 0.0f;
            cooldownRunning = true;
            aim.SetState(0, kAim_Idle);
            return true;
        }

        // Aim at real-time speed (field_1C8 / field_1CC), within field_1A0
        // of the direction the super shot started in.
        float yaw = field_1C8;
        float pitch = field_1CC;
        if (g_game->settings.flags & GameSettings::kFlag_InvertCameraX)
            yaw = -yaw;
        if (g_game->settings.flags & GameSettings::kFlag_InvertCameraY)
            pitch = -pitch;
        if (target && targetSlowdown > 0.0f) {
            yaw *= targetSlowdown;
            pitch *= targetSlowdown;
        }
        const float realDt = dt * (1.0f / timeScale);
        Vec3 direction = TurnAim(aimDirection, input.stick[0] * realDt * yaw, input.stick[1] * realDt * pitch);
        if (field_1A0 > 0.0f) {
            Vec3 limited;
            camera::RotateTowards(field_1A0, limited, field_190, direction);
            direction = limited;
        }
        SetAimDirection(direction);

        // Targets under the aim are marked once the camera has blended in.
        SetTarget(FindAutoTarget(field_15C));
        if (target && aim.TimeInState(1) > cameraBlendIn && AddMarker(target)) {
            SetLockHudState(markers.Count(), false);
            StartCharacterScript(character, ape::TempFormat("%s_OnSuperShotTargetLocked%d",
                                                            CharacterAnimPrefix(character), markers.Count()));
        }
        if (aim.TimeInState(1) >= field_20C && !ape::NearlyEqual(timeScale, field_17C, 1e-5f))
            EnterSlowMotion(field_17C);
        return true;
    }

    case kShot_Release:
        hasTarget = false;
        SetMeterHeld(player, 0.0f);
        EnterSlowMotion(slowMotionScale);
        if (cameraMode && field_1C0 > 0.0f)
            cameraMode->SetFov(field_1C0);
        aim.SetState(1, kShot_ReleaseClip);
        return false;

    case kShot_ReleaseClip:
        if (field_204 && markers.Count()) {
            auto* anim = static_cast<AnimComponent*>(character->GetCharacterComponent());
            // The steering waits for the clip (field_214, in game time).
            if (anim->PlayAnim(1.0f / slowMotionScale, 0.0f, 0.0f, 0.0f, field_204, 0, false, -1))
                field_214 = anim->LayerDuration(0) * (1.0f / anim->LayerSpeed(0));
        }
        aim.SetState(1, kShot_NextTarget);
        return false;

    case kShot_NextTarget:
        if (!markers.Count()) {
            EnterSlowMotion(1.0f);
            aim.SetState(1, kShot_Finish);
            return false;
        }
        SetTarget(FirstMarked());
        lockPoint = target->GetAimPoint();
        steerTime = 0.0f;
        steerLength = AngleToPoint(lockPoint) / field_200;
        field_1F0 = aimDirection;
        aim.SetState(1, kShot_Steer);
        return false;

    case kShot_Steer: {
        SetTarget(FirstMarked());
        lockPoint = target->GetAimPoint();
        const float angle = SteerAimToLockPoint(dt);
        if (field_214 > 0.0f && aim.TimeInState(1) < field_214)
            return true;
        field_214 = -1.0f;
        if (angle <= kOnTargetAngle) {
            aim.SetState(1, kShot_Fire);
            return false;
        }

        // Targets that take too long to reach are given up, and so are
        // those a climbing character cannot turn to.
        bool giveUp = false;
        entity::GameCamera* camera = Camera();
        // NOTE: the camera's +0xD4 (cullDistance) is its time scale.
        if (camera && aim.TimeInState(1) * camera->cullDistance > steerLength * 2.0f) {
            giveUp = true;
        } else {
            entity::EntityComponent* physics = character->GetComponent00();
            if (!physics || entity::PhysicsCompMovementMode(physics) != 3)
                return true;
            const Matrix34& frame = character->transform;
            if (AngleBetween(frame.zAxis, aimDirection) >= climbTurnRate) {
                giveUp = true;
            } else {
                const Vec3 toPoint = Sub(lockPoint, frame.translation);
                const float elevation =
                    crt::ATan2F(toPoint.y, std::sqrt(toPoint.x * toPoint.x + toPoint.z * toPoint.z));
                giveUp = elevation < pitchRange[0] || elevation > pitchRange[1];
            }
        }
        if (!giveUp)
            return true;
        PopMarker();
        aim.SetState(1, kShot_NextTarget);
        return false;
    }

    case kShot_Fire:
        SetMeterHeld(player, 0.0f);
        if (!target) {
            aim.SetState(1, kShot_NextTarget);
            return false;
        }
        lockPoint = target->GetAimPoint();
        SteerAimToLockPoint(dt);
        if (attackRequested || phase != kPhase_Idle)
            return true;
        attackRequested = true;
        attackFired = false;
        PopMarker();
        SetLockHudState(markers.Count(), true);
        ++field_1B0;
        StartCharacterScript(character, ape::TempFormat("%s_OnSuperShotTargetShot%d", CharacterAnimPrefix(character),
                                                        field_1B0));
        aim.SetState(1, kShot_Fired);
        return true;

    case kShot_Fired:
        SetMeterHeld(player, 0.0f);
        if (target) {
            SteerAimToLockPoint(dt);
            if (!attackFired && phase != kPhase_Idle)
                return true;
        }
        aim.SetState(1, kShot_NextTarget);
        return false;

    case kShot_Finish:
        SetMeterHeld(player, 0.0f);
        if (field_208 && field_1B0) {
            auto* anim = static_cast<AnimComponent*>(character->GetCharacterComponent());
            anim->PlayAnim(1.0f, 0.25f, 0.0f, 0.0f, field_208, 0, false, -1);
        }
        aim.SetState(1, kShot_Recover);
        return false;

    case kShot_Recover: {
        SetMeterHeld(player, 0.0f);
        float yaw = yawRate;
        float pitch = pitchRate;
        if (target && targetSlowdown > 0.0f) {
            yaw *= targetSlowdown;
            pitch *= targetSlowdown;
        }
        const float realDt = dt * (1.0f / timeScale);
        SetAimDirection(TurnAim(aimDirection, input.stick[0] * realDt * yaw, input.stick[1] * realDt * pitch));
        if (aim.TimeInState(1) < field_210)
            return true;
        if ((input.flags & Input::kInput_LockOn) && canAim && !cooldownRunning)
            aim.SetState(0, kAim_Aiming);
        else
            aim.SetState(0, kAim_Idle);
        return false;
    }

    default:
        return true;
    }
}

// -- firing machine -------------------------------------------------------------------

// @func 0x00761790 ShootingComponent::FireMachine::~FireMachine
// @func 0x0076585C ShootingComponent::FireMachine::~FireMachine (deleting)
// Both original destructors (vtable 0x00B1D040 slots 0/1, and the copy inlined
// in ~ShootingComponent) only tear down the StateMachine base: the shot
// target reference is not dropped here. NOTE: the game therefore keeps one
// reference to the last shot target when the component dies; kept as is.
ShootingComponent::FireMachine::~FireMachine() = default;

// @func 0x002CB8A0 ShootingComponent::FireMachine::OnMessage
bool ShootingComponent::FireMachine::OnMessage(const Message& message)
{
    enum : uint8_t { kIdle = 0, kFire = 1, kPause = 2 };
    if (message.type != kMsg_Update)
        return true;
    switch (GetState(0)) {
    case kIdle:
        if (!pending)
            return true;
        SetState(0, kFire);
        return false;
    case kFire:
        Fire();
        pending = false;
        if (target) {
            target->Release(false);
            target = nullptr;
        }
        SetState(0, kPause);
        return false;
    case kPause: {
        ShotKind& shot = kinds[kind];
        shot.rate = std::max(shot.rate, 1.0f);
        float pause = 60.0f / shot.rate;
        if (static_cast<entity::Character*>(component->character)->AbilityUsable(kAbility_ShootingAutoFire))
            pause /= ape::Clamp(autoFireRate, 0.001f, 1000.0f);
        if (TimeInState(0) > pause)
            SetState(0, pending ? kFire : kIdle);
        return true;
    }
    default:
        return true;
    }
}

// @func 0x002CB098 ShootingComponent::FireMachine::Fire
void ShootingComponent::FireMachine::Fire()
{
    const ShotKind& shot = kinds[kind];
    if (!shot.projDefName)
        return;
    entity::EntityDef* def = entity::FindEntityDef(shot.projDefName);
    constexpr uint32_t kProjectileDefFlag = 0x2000u;
    if (!def || !(def->classBits & kProjectileDefFlag)) {
        ape::TempHexString(shot.projDefName);   // NOTE: the console formats the name for a warning only
        return;
    }
    entity::Entity* shooter = component->character;
    const Matrix34 muzzle =
        component->aimLocator ? LocatorFrame(shooter, component->aimLocator) : shooter->transform;
    const uint32_t group = ShooterCollisionGroup(shooter);

    Vec3 direction = shooter->transform.zAxis;
    if (target) {
        const Vec3 toTarget = Sub(target->GetAimPoint(), muzzle.translation);
        if (LengthSq(toTarget) > 0.1f)
            direction = Normalized(toTarget);
    } else if (component->aiming) {
        direction = component->aimDirection;
    }
    const float speed = static_cast<const entity::PhysicalEntityDef*>(def)->field_DC;
    if (!entity::SpawnProjectile(speed, def, shooter, muzzle, direction, group, target, nullptr, true))
        return;

    // Triple shot: two more, turned left and right by the spread.
    if (static_cast<entity::Character*>(shooter)->AbilityUsable(kAbility_ShootingTripleShot) && spread > 0.0f) {
        const float angles[2] = {-spread, spread};
        for (float angle : angles) {
            Matrix34 turn;
            ape::Matrix34RotationY(angle, turn);
            Vec3 turned = direction;
            ape::Matrix34RotateVectorInPlace(turned, turn);
            entity::SpawnProjectile(speed, def, shooter, muzzle, turned, group, target, nullptr, true);
        }
    }

    if (!shot.script)
        return;
    ape::ApeAnimScriptInstance* script = ape::ApeAnimScriptInstance::Create(shot.script);
    if (!script)
        return;
    script->SetRemoveWhenFinished(true);
    ape::ApeAnimScriptVar* var = script->FindVar(kVar_Owner);
    if (var && var->GetType() == ape::AnimScriptVarType::Object)
        static_cast<ape::ApeAnimScriptObjectVar*>(var)->SetSceneObject(shooter->object);
}

} // namespace components
} // namespace sly

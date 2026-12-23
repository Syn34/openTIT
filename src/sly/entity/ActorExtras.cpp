// openTIT - Further actor class methods (see ActorEntities.h).
#include "sly/entity/ActorEntities.h"
#include "ape/core/ApeString.h"

#include "ape/math/ApeMatrixOps.h"
#include "ape/sys/ApeGeometry.h"
#include "ape/world/ApeObj.h"
#include "ape/world/ApeBase.h"
#include "ape/world/ApeSkeleton.h"
#include "sly/camera/CameraMode.h"
#include "sly/camera/CameraModes.h"
#include "sly/camera/CameraHooks.h"
#include "sly/objects/EntityPlacements.h"
#include "sly/entity/ActorDefs.h"
#include "sly/entity/ActorHooks.h"
#include "sly/entity/CharacterHooks.h"
#include "sly/entity/GameCamera.h"
#include "sly/entity/GameEntityHooks.h"
#include "sly/entity/RopeEntity.h"
#include "sly/game/hud/HudManager.h"
#include "sly/tuning/TargetRangeTuning.h"
#include "sly/game/GameMath.h"
#include "sly/components/TargetingComponent.h"
#include "sly/components/AnimComponent.h"
#include "sly/components/WeaponComponent.h"
#include "sly/game/SlyGame.h"
#include "sly/game/goals/JobManager.h"
#include "sly/save/GameSettings.h"
#include "ape/input/ApeInputDevice.h"
#include "agl/AglRenderTarget.h"
#include "sly/entity/EntityHooks.h"
#include "sly/game/AppRuntime.h"
#include "sly/physics/PhysicsQuery.h"
#include "sly/entity/ScriptedEntity.h"
#include "sly/entity/Character.h"
#include "sly/components/Components.h"
#include "sly/components/ComponentHooks.h"
#include "ape/anim/ApeAnimScript.h"

#include <algorithm>
#include <cmath>

namespace sly {
namespace entity {

// -- InteractivePropC (the player turret) ------------------------------------------

// @func 0x001DEC60 InteractivePropC::ReleaseCamera
void InteractivePropC::ReleaseCamera()
{
    GameCamera* camera = MainGameCamera();
    if (!cameraMode || !camera)
        return;
    camera->RemoveMode(g_playerTurretCameraEaseOutTime, cameraMode);
    delete cameraMode;
    cameraMode = nullptr;
}

// @func 0x001DC988 InteractivePropC::UpdateAimFrame
void InteractivePropC::UpdateAimFrame()
{
    ape::Matrix34 frame = baseFrame;
    ape::Matrix34 rotation;
    ape::Matrix34RotationY(yaw, rotation);
    ape::world::Matrix34Mul(frame, frame, rotation);
    ape::Matrix34RotationX(pitch, rotation);
    ape::Matrix34PreMultiply(frame, rotation);
    aimFrame = ape::Matrix34NormalizeAxes(frame);
}

// -- SoundActorB17270 (the gadget turret) ------------------------------------------

// @func 0x001CAF1C SoundActorB17270::FindAimParts
void SoundActorB17270::FindAimParts()
{
    const auto* turretDef = static_cast<const SoundActorB17270Def*>(def);
    if (turretDef->aimPartName) {
        aimBone = GetBoneByName(turretDef->aimPartName);
        if (!aimBone)
            aimObject = EntityFindObject(this, turretDef->aimPartName);
        else
            aimParentBone = GetBone(aimBone->def->parent);
    }
    if (turretDef->field_194)
        object_344 = EntityFindObject(this, turretDef->field_194);
    if (turretDef->field_198)
        object_348 = EntityFindObject(this, turretDef->field_198);
}

// @func 0x001CAAEC SoundActorB17270::UpdateAimFrames
void SoundActorB17270::UpdateAimFrames()
{
    if (!object_344 && !object_348) {
        if (aimBone)
            ape::world::Matrix34Mul(aimFrame, *aimBone->model, GetLocalTransform());
        else
            aimFrame = aimObject ? aimObject->GetWorld() : GetLocalTransform();
        return;
    }
    baseTransform = object_344 ? object_344->GetWorld() : GetLocalTransform();
    aimFrame = object_348 ? object_348->GetWorld() : GetLocalTransform();
}

// @func 0x001E1EE4 InteractivePropC::DefField140
ape::Vec3 InteractivePropC::DefField140(const Entity* prop)
{
    if (!prop->def)
        return {0.0f, 0.0f, 0.0f, 0.0f};
    const ape::Vec3& v = static_cast<const InteractivePropADef*>(prop->def)->field_140;
    return {v.x, v.y, v.z, 0.0f};
}

// @func 0x001E1090 InteractivePropC::FindTargetAlong
Entity* InteractivePropC::FindTargetAlong(const ape::Matrix34& aim, float near, float far, bool skipBit13)
{
    constexpr uint32_t kType_Damageable = 0x2;      // type bit 1 (scripted entities)
    constexpr uint32_t kType_Bit13 = 0x2000;
    const ape::Vec3& o = aim.translation;
    const ape::Vec3& z = aim.zAxis;
    const ape::Vec3 a = {o.x + z.x * near, o.y + z.y * near, o.z + z.z * near, 0.0f};
    const ape::Vec3 b = {o.x + z.x * far, o.y + z.y * far, o.z + z.z * far, 0.0f};
    // NOTE: the console hands the two points to the broadphase as they are
    // (min = near point, max = far point); the box of both is used here.
    const ape::Vec3 lo = {std::min(a.x, b.x), std::min(a.y, b.y), std::min(a.z, b.z), 0.0f};
    const ape::Vec3 hi = {std::max(a.x, b.x), std::max(a.y, b.y), std::max(a.z, b.z), 0.0f};

    Entity* found[64];
    const int count = physics::QueryAabbEntities(lo, hi, found, 64, true);
    const uint32_t ownId = GetRenderId();
    for (int i = 0; i < count; ++i) {
        Entity* entity = found[i];
        if (!entity || entity == this || !(entity->typeBits[0] & kType_Damageable))
            continue;
        if (skipBit13 && (entity->typeBits[0] & kType_Bit13))
            continue;
        if (ownId && ownId == entity->GetRenderId())
            continue;
        auto* scripted = static_cast<ScriptedEntity*>(entity);
        if (!scripted->IsDead() && scripted->CanBeDamaged())
            return entity;
    }
    return nullptr;
}

// @func 0x001DED18 InteractivePropC::ShowPrompts
void InteractivePropC::ShowPrompts(bool withTexts)
{
    static const uint8_t kNoTint[4] = {0, 0, 0, 0};
    if (!withTexts) {
        for (hud::HudObject* element : {hudPrompt, hudTextA, hudTextB}) {
            if (element)
                element->Show(true, true, false);
        }
        return;
    }
    if (hudPrompt)
        hudPrompt->ShowText(-1.0f, nullptr, true, true, nullptr, kNoTint);
    if (hudTextA)
        hudTextA->ShowText(g_turretPromptTime, g_turretPromptTextA, true, false, nullptr, kNoTint);
    if (hudTextB)
        hudTextB->ShowText(g_turretPromptTime, g_turretPromptTextB, true, false, nullptr, kNoTint);
}

// @func 0x001E1F20 InteractivePropC::EjectUser
void InteractivePropC::EjectUser()
{
    EntityComponent* interaction = EntityInteraction(this);
    if (!(turretFlags & kTurret_EjectUser))
        return;
    Entity* user = InteractionUser(interaction);
    if (user) {
        Entity* player = PlayerEntity(int(int8_t(user->flags >> 24)));
        Entity* character = (player && player->HasTypeBit(3)) ? player : nullptr;
        InteractionWithdraw(interaction);
        if (character) {
            EntitySetState(character, 0, 2);
            EntitySetState(character, 1, 1);
        }
        EntitySetState(this, 0, 12);
    }
    turretFlags &= uint8_t(~kTurret_EjectUser);
}

// @func 0x001DFC58 InteractivePropC::CrosshairPoint
ape::Vec3 InteractivePropC::CrosshairPoint() const
{
    constexpr float kCrosshairDistance = 200.0f;
    EntityComponent* skin = EntitySkin(const_cast<InteractivePropC*>(this));
    if (!skin)
        return {0.0f, 0.0f, 0.0f, 0.0f};
    const auto* weapon = static_cast<const components::WeaponComponent*>(skin);
    const ape::Vec3& offset = weapon->points[weapon->nextWeapon].offset;
    const ape::world::ApeObj* frameOf = gunObject ? gunObject : object;
    const ape::Matrix34& m = frameOf->GetWorld();
    const ape::Vec3 muzzle = {
        m.xAxis.x * offset.x + m.yAxis.x * offset.y + m.zAxis.x * offset.z + m.translation.x,
        m.xAxis.y * offset.x + m.yAxis.y * offset.y + m.zAxis.y * offset.z + m.translation.y,
        m.xAxis.z * offset.x + m.yAxis.z * offset.y + m.zAxis.z * offset.z + m.translation.z, 0.0f};
    return {muzzle.x + m.zAxis.x * kCrosshairDistance, muzzle.y + m.zAxis.y * kCrosshairDistance,
            muzzle.z + m.zAxis.z * kCrosshairDistance, 0.0f};
}

// @func 0x001E1628 InteractivePropC::UpdateTarget
void InteractivePropC::UpdateTarget()
{
    constexpr float kViewRayLength = 200.0f;
    const auto* propDef = static_cast<const InteractivePropADef*>(def);
    ape::Vec3 aimPoint = CrosshairPoint();
    target = nullptr;

    if (phantomB) {
        auto* fixed = static_cast<camera::FixedCameraMode*>(cameraMode);
        const ape::Matrix34& frame = fixed ? fixed->transform : transform;
        target = FindTargetAlong(frame, propDef->floats26C[1], propDef->floats26C[2], false);
        return;
    }

    auto* weapon = static_cast<components::WeaponComponent*>(EntitySkin(this));
    if (!weapon)
        return;
    weapon->flags &= ~components::WeaponComponent::kFlag_FireAlways;
    if (!cameraMode)
        return;

    // The view ray starts where the gun's position projects onto it.
    const ape::Matrix34& view = static_cast<camera::FixedCameraMode*>(cameraMode)->transform;
    const ape::Vec3& eye = view.translation;
    const ape::Vec3& dir = view.zAxis;
    const ape::Vec3& gun = gunObject ? gunObject->GetWorld().translation : transform.translation;
    const float along = dir.x * (gun.x - eye.x) + dir.y * (gun.y - eye.y) + dir.z * (gun.z - eye.z);
    const ape::Vec3 from{eye.x + dir.x * along, eye.y + dir.y * along, eye.z + dir.z * along, 0.0f};
    const ape::Vec3 to{eye.x + dir.x * kViewRayLength, eye.y + dir.y * kViewRayLength,
                       eye.z + dir.z * kViewRayLength, 0.0f};

    // Collision layer 15, the turret's own render id as the group it ignores.
    const uint32_t filter = (GetRenderId() << 16) | 0xFu;
    physics::RayHit hit;
    if (physics::CastRayClosest(from, to, filter, hit)) {
        const float t = hit.fraction;
        aimPoint = {from.x + (to.x - from.x) * t, from.y + (to.y - from.y) * t, from.z + (to.z - from.z) * t, 0.0f};
        Entity* entity = hit.entity;
        if (entity && (entity->typeBits[0] & 0x2u) && static_cast<ScriptedEntity*>(entity)->CanBeDamaged())
            target = entity;
    }
    weapon->flags |= components::WeaponComponent::kFlag_FireAlways;
    weapon->aimPoint = aimPoint;
}

// @func 0x001DFEA0 InteractivePropC::UpdateCrosshair
void InteractivePropC::UpdateCrosshair()
{
    const ape::Vec3 point = CrosshairPoint();
    float screen[4];
    g_game->mainView->WorldToScreen(screen, point);
    float onHud[3];
    g_game->hud3dView->ScreenToWorld(onHud, screen[0], screen[1]);
    if (!hudPrompt || !hudPrompt->object)
        return;
    ape::world::ApeObj* crosshair = hudPrompt->object;
    crosshair->SetPosition({onHud[0], onHud[1], crosshair->GetLocal().translation.z, 0.0f});
}

namespace {
// Clips of the turret modes: on the user, then on the turret. NOTE: the
// clip names are not known.
struct TurretClips {
    uint32_t user;
    uint32_t turret;
};
constexpr TurretClips kTurretMode0Clips = {ape::NameHash("Interact_CannonA_Start"), ape::NameHash("Interact_Start")};
constexpr TurretClips kTurretMode5Clips = {ape::NameHash("Interact_CannonA_Defeat"), ape::NameHash("Interact_Defeat")};
// Modes 1-4 by overheat state 0-2.
constexpr TurretClips kTurretOverheatClips[4][3] = {
    {{0xF020F7B8u, ape::NameHash("Interact_Idle")}, {ape::NameHash("Interact_CannonA_IdleL"), ape::NameHash("Interact_IdleL")}, {ape::NameHash("Interact_CannonA_IdleR"), ape::NameHash("Interact_IdleR")}},  // mode 1
    {{0xF01FAE1Au, ape::NameHash("Interact_Fire")}, {0x13D61572u, ape::NameHash("Interact_FireL")}, {0x13D61578u, ape::NameHash("Interact_FireR")}},  // mode 2
    {{0x9F4C9EA8u, ape::NameHash("Interact_Overheat")}, {ape::NameHash("Interact_CannonA_OverheatL"), ape::NameHash("Interact_OverheatL")}, {ape::NameHash("Interact_CannonA_OverheatR"), 0xC44A5D45u}},  // mode 3
    {{0xEEF8C057u, ape::NameHash("Interact_End")}, {ape::NameHash("Interact_CannonA_EndL"), 0x595F2F5Au}, {ape::NameHash("Interact_CannonA_EndR"), ape::NameHash("Interact_EndR")}},  // mode 4
};

void PlayTurretClip(Entity* entity, uint32_t clip)
{
    auto* anim = static_cast<components::AnimComponent*>(entity->GetCharacterComponent());
    anim->PlayAnim(1.0f, 0.25f, 0.0f, 0.0f, clip, 0, false, -1);
}
} // namespace

// @func 0x001DEE48 InteractivePropC::SetTurretMode
void InteractivePropC::SetTurretMode(int mode)
{
    Entity* user = InteractionUser(EntityInteraction(this));
    if (mode < -1 || mode > 5)
        return;
    turretMode = mode;
    if (mode == -1 || !user)
        return;

    const TurretClips* clips = nullptr;
    if (mode == 0) {
        clips = &kTurretMode0Clips;
    } else if (mode == 5) {
        clips = &kTurretMode5Clips;
    } else {
        if (mode == 4) {
            // The user's component 0x0D is off while the turret is in mode 4.
            if (EntityComponent* comp = user->GetComponent0D()) {
                turretFlags = uint8_t((turretFlags & ~kTurret_Comp0DWasOn) | (comp->enabled ? kTurret_Comp0DWasOn : 0));
                comp->SetOption(false);
            } else {
                turretFlags &= uint8_t(~kTurret_Comp0DWasOn);
            }
        }
        if (overheatState < 0 || overheatState > 2)
            return;
        clips = &kTurretOverheatClips[mode - 1][overheatState];
    }
    PlayTurretClip(user, clips->user);
    PlayTurretClip(this, clips->turret);
}

namespace {
// A stick axis outside the dead zone, rescaled to 0..1 with its sign.
float StickAxis(float value, float deadZone)
{
    const float sign = float(int(value > 1e-05f) - int(value < -1e-05f));
    float magnitude = (std::fabs(value) - deadZone) / (1.0f - deadZone);
    magnitude = std::clamp(magnitude, 0.0f, 1.0f);
    return sign * magnitude;
}
} // namespace

// @func 0x001E1B70 InteractivePropC::SeatFrame
ape::Matrix34 InteractivePropC::SeatFrame(const ape::Matrix34& fallback) const
{
    const auto* propDef = static_cast<const InteractivePropADef*>(def);
    ape::Matrix34 base = fallback;
    if (seatBone != -1)
        base = BoneTransform(seatBone, false, true);
    else if (seatObject)
        base = seatObject->GetWorld();

    ape::Matrix34 turn;
    ape::Matrix34FromQuat(turn, propDef->rotation190, ape::world::kWorldZero);
    const auto inBase = [&base](const ape::Vec3& v) {
        return ape::Vec3{base.xAxis.x * v.x + base.yAxis.x * v.y + base.zAxis.x * v.z,
                         base.xAxis.y * v.x + base.yAxis.y * v.y + base.zAxis.y * v.z,
                         base.xAxis.z * v.x + base.yAxis.z * v.y + base.zAxis.z * v.z, 0.0f};
    };
    ape::Matrix34 seat;
    seat.xAxis = inBase(turn.xAxis);
    seat.yAxis = inBase(turn.yAxis);
    seat.zAxis = inBase(turn.zAxis);
    const ape::Vec3 offset = inBase(propDef->field_180);
    seat.translation = {offset.x + base.translation.x, offset.y + base.translation.y,
                        offset.z + base.translation.z, 1.0f};
    ape::Matrix34NormalizeAxes(seat);
    return seat;
}

// @func 0x001E4EDC InteractivePropC::SyncAimFrame
void InteractivePropC::SyncAimFrame()
{
    if (gunObject) {
        gunObject->SetLocalTransform(aimFrame);
    } else if (object) {
        SetTransform(aimFrame);
    }
    if (object)
        object->UpdateWorld(false, false);
    if (!cameraMode)
        return;

    // NOTE: the turret camera is the fixed mode the update pushes.
    auto* fixed = static_cast<camera::FixedCameraMode*>(cameraMode);
    const ape::Matrix34& frame = gunObject ? gunObject->GetWorld() : transform;
    const ape::Vec3 offset = DefField140(this);
    fixed->transform.xAxis = {frame.xAxis.x, frame.xAxis.y, frame.xAxis.z, fixed->transform.xAxis.pad};
    fixed->transform.yAxis = {frame.yAxis.x, frame.yAxis.y, frame.yAxis.z, fixed->transform.yAxis.pad};
    fixed->transform.zAxis = {frame.zAxis.x, frame.zAxis.y, frame.zAxis.z, fixed->transform.zAxis.pad};
    fixed->transform.translation = {
        frame.xAxis.x * offset.x + frame.yAxis.x * offset.y + frame.zAxis.x * offset.z + frame.translation.x,
        frame.xAxis.y * offset.x + frame.yAxis.y * offset.y + frame.zAxis.y * offset.z + frame.translation.y,
        frame.xAxis.z * offset.x + frame.yAxis.z * offset.y + frame.zAxis.z * offset.z + frame.translation.z,
        fixed->transform.translation.pad};
}

// @func 0x001E514C InteractivePropC::SyncAimFrameCallback
void InteractivePropC::SyncAimFrameCallback(void* /*owner*/, Entity* entity)
{
    static_cast<InteractivePropC*>(entity)->SyncAimFrame();
}

// @func 0x001DFFB8 InteractivePropC::ReadAimInput
void InteractivePropC::ReadAimInput(float out[2]) const
{
    using namespace ape::input;
    const auto* propDef = static_cast<const InteractivePropADef*>(def);
    // Dead zone and scales (definition +0x218..+0x230).
    const float deadZone = propDef->floats204[5];
    const float padYawScale = propDef->floats204[6];
    const float padPitchScale = propDef->floats204[7];
    const float leftYawScale = propDef->floats204[8];
    const float leftPitchScale = propDef->floats204[9];
    const float rightYawScale = propDef->floats204[10];
    const float rightPitchScale = propDef->floats204[11];

    const AppPlayer& player = GetAppRuntime().players[0];
    const uint32_t buttons = player.inputFlags;
    const auto held = [buttons](uint32_t bit) { return (buttons & bit) ? 1.0f : 0.0f; };
    const float leftY = StickAxis(player.GetAnalog(kAnalog_LeftY), deadZone);
    const float leftX = StickAxis(player.GetAnalog(kAnalog_LeftX), deadZone);
    const float rightY = StickAxis(player.GetAnalog(kAnalog_RightY), deadZone);
    const float rightX = StickAxis(player.GetAnalog(kAnalog_RightX), deadZone);

    const float padPitch = (held(kButton_Down) - held(kButton_Up)) * padPitchScale;
    const float padYaw = (held(kButton_Right) - held(kButton_Left)) * padYawScale;
    float leftPitch = leftY * leftPitchScale;
    float leftYaw = leftX * leftYawScale;
    if (padPitch != 0.0f || padYaw != 0.0f) {
        leftPitch = 0.0f;
        leftYaw = 0.0f;
    }
    const float pitch = std::clamp(padPitch + leftPitch + rightY * rightPitchScale, -1.0f, 1.0f);
    const float yaw = std::clamp(padYaw + leftYaw + rightX * rightYawScale, -1.0f, 1.0f);
    out[0] = pitch * std::fabs(pitch);
    out[1] = yaw * std::fabs(yaw);

    const uint32_t options = g_game->settings.flags;
    if (options & GameSettings::kFlag_InvertCameraX)
        out[1] = -out[1];
    if (options & GameSettings::kFlag_InvertCameraY)
        out[0] = -out[0];
}

// @func 0x001E0F4C InteractivePropC::ScriptMount
void InteractivePropC::ScriptMount(Entity* player)
{
    if (!player)
        return;
    const auto* propDef = static_cast<const InteractivePropADef*>(def);
    EntityComponent* interaction = EntityInteraction(this);
    Entity* user = InteractionUser(interaction);
    if (!user || user != player)
        return;
    ShowPrompts(false);
    if (propDef->field_1A0) {
        SetTurretMode(1);
        EntitySetState(this, 0, 8);
    } else {
        InteractionWithdraw(interaction);
    }
}

// @func 0x001E3D40 InteractivePropC::InteractionCancel
void InteractivePropC::InteractionCancel()
{
    const auto* propDef = static_cast<const InteractivePropADef*>(def);
    Entity* user = InteractionUser(EntityInteraction(this));
    constexpr int kStateEjected = 12;
    if (GetState(0) != kStateEjected)
        SetState(0, 1);
    auto* character = (user && user->HasTypeBit(3)) ? static_cast<ScriptedEntity*>(user) : nullptr;

    ReleaseCamera();
    ShowPrompts(false);
    if (!propDef->field_1A1)
        user->SetVisible(true, true, true, true);
    if (propDef->field_1A0) {
        if (GetState(0) != kStateEjected && user->attachParent == this)
            DetachChild(user);
        SetTurretMode(-1);
    } else {
        user->SetFlag80(false, -1);
    }

    g_game->ShowPlayerHudScreen(uint32_t(int8_t(character->flags >> 24)), character->def->name, true);
    SetCollisionFilterLow(savedCollisionFilter);
    // The user gets back the health it had before taking the turret.
    const float restored = std::min(savedUserHealth, character->maxHealth);
    character->health = restored > 0.0f ? restored : 0.0f;
    savedUserHealth = 0.0f;
    if (EntityComponent* comp = character->GetComponent00())
        comp->ResetState();
}

// -- InteractivePropC state machine ------------------------------------------------------

namespace {
// Anim script states of the turret and its HUD elements.
constexpr uint32_t kScriptState_TurretOpen = ape::NameHash("Activate");  // the turret's script when the user sits down
constexpr uint32_t kHudState_TargetAcquired = ape::NameHash("onTargetStart");
constexpr uint32_t kHudState_TargetLost = ape::NameHash("onTargetEnd");
constexpr uint32_t kHudState_Overheated = ape::NameHash("onOverheatStart");
constexpr uint32_t kHudState_Cooled = ape::NameHash("onOverheatEnd");
constexpr uint32_t kAction_Dismount = 9;                     // control action that leaves a script mount
constexpr float kFireReleaseIdleTime = 0.5f;

// 0..1 eased with half a cosine wave (0 at t = 0, 1 at t = 1).
float CosineEase(float t)
{
    constexpr float kPi = 3.14159265f;
    return (ape::FastCos(kPi * (1.0f - t)) + 1.0f) * 0.5f;
}

void PlayHudScriptState(hud::HudObject* element, uint32_t state)
{
    if (element && element->animScript)
        static_cast<ape::ApeAnimScriptInstance*>(element->animScript)->SetStateAndUpdate(state);
}

// `from`'s rotation turned towards `toRotation` by `t`, at `translation`,
// with normalised axes.
ape::Matrix34 BlendRotation(const ape::Matrix34& from, const ape::Matrix34& to, float t, const ape::Vec3& translation)
{
    ape::Quat a, b, q;
    ape::QuatFromMatrix34(a, from);
    ape::QuatFromMatrix34(b, to);
    ape::QuatSlerp(q, a, b, t);
    ape::Matrix34 m;
    ape::Matrix34FromQuat(m, q, translation);
    return ape::Matrix34NormalizeAxes(m);
}
} // namespace

// @func 0x001E4688 InteractivePropC::ScriptSeat
void InteractivePropC::ScriptSeat(Entity* user)
{
    if (!user)
        return;
    static const uint8_t kNoTint[4] = {0, 0, 0, 0};
    const auto* propDef = static_cast<const InteractivePropADef*>(def);
    auto* character = user->HasTypeBit(3) ? static_cast<Character*>(user) : nullptr;

    // The user keeps the lower of the two health limits while seated.
    savedUserHealth = 0.0f;
    if (character) {
        character->BeginInteraction(this);
        savedUserHealth = character->health;
        const float lower = std::min(character->maxHealth, maxHealth);
        character->health = lower > 0.0f ? lower : 0.0f;
        health = std::max(maxHealth, 0.0f);
    }
    if (auto* interaction = static_cast<InteractionComponent*>(EntityInteraction(this)))
        interaction->Start(user);

    // The turret camera, at the definition's offset from the gun.
    GameCamera* camera = g_game->camera;
    ape::Matrix34 view = gunObject ? gunObject->GetWorld() : transform;
    const ape::Vec3 offset = DefField140(this);
    view.translation = {
        view.xAxis.x * offset.x + view.yAxis.x * offset.y + view.zAxis.x * offset.z + view.translation.x,
        view.xAxis.y * offset.x + view.yAxis.y * offset.y + view.zAxis.y * offset.z + view.translation.y,
        view.xAxis.z * offset.x + view.yAxis.z * offset.y + view.zAxis.z * offset.z + view.translation.z,
        view.translation.pad};
    if (!cameraMode) {
        cameraMode = new camera::FixedCameraMode(camera, view, g_playerTurretCameraFOV, nullptr);
        camera->PushMode(-1.0f, cameraMode, false);
    } else {
        static_cast<camera::FixedCameraMode*>(cameraMode)->SetView(view);
    }
    if (keyObject)
        keyObject->SetVisible(true, true, true, true);
    if (animScript)
        animScript->SetStateAndUpdate(kScriptState_TurretOpen);
    // NOTE: with the definition's +0x1E0 the console also asks the user
    // for its character component (slot 15) and drops the answer.
    SetTurretMode(1);

    if (!propDef->field_1A1)
        user->SetVisible(false, true, true, true);
    if (propDef->field_1A0) {
        // The turret takes the collision layer of the user's body and the
        // user sits at the seat offset.
        EntityComponent* physics = user->GetComponent00();
        if (physics && PhysicsCompRigidBody(physics))
            SetCollisionFilterLow(components::PhysicsComponentFilterInfo(physics) & 0x1Fu);
        EntityChildLink link;
        link.offset = propDef->field_1B0;
        link.rotation = propDef->rotation1C0;
        link.partName = propDef->field_1A4;
        link.flags |= kChild_KeepOnDetach;
        link.child = user;
        AttachChild(link);
    } else {
        user->SetFlag80(true, -1);
    }

    if (propDef->bufferSize > 1) {
        const uint32_t player = uint32_t(int8_t(user->flags >> 24));
        g_game->ShowPlayerHudScreen(player, propDef->buffer, true);
        GamePlayer& block = g_game->Player(int(player));
        block.HoldMeter(block.meterMax * (heat / propDef->floats1E4[0]));
    }
    SetState(0, 6);

    if (hudPrompt)
        hudPrompt->ShowText(-1.0f, nullptr, true, false, nullptr, kNoTint);
    if (hudTextA)
        hudTextA->ShowText(g_turretPromptTime, g_turretPromptTextA, true);
    if (hudTextB)
        hudTextB->ShowText(g_turretPromptTime, g_turretPromptTextB, true);
    UpdateAimFrame();
}


// @func 0x001E0468 InteractivePropC::AimStep
void InteractivePropC::AimStep(float dt, Entity* aimTarget)
{
    constexpr float kMinRate = 1e-5f;
    constexpr float kRadToDeg = 57.29578f;
    const auto* propDef = static_cast<const InteractivePropADef*>(def);
    // Definition limits (+0x208..+0x214, degrees) and the auto aim's dead
    // angles and rates (+0x240..+0x24C, radians).
    const float minPitch = propDef->floats204[1];
    const float maxPitch = propDef->floats204[2];
    const float minYaw = propDef->floats204[3];
    const float maxYaw = propDef->floats204[4];
    const float autoYawDeadAngle = propDef->floats204[15];
    const float autoYawRate = propDef->floats204[16];
    const float autoPitchDeadAngle = propDef->floats204[17];
    const float autoPitchRate = propDef->floats204[18];

    float input[2] = {0.0f, 0.0f};
    ReadAimInput(input);
    // NOTE: the console puts the frame's origin at the gun object's (or
    // the turret's) world position, as is.
    const ape::Vec3 origin = gunObject ? gunObject->GetWorld().translation : transform.translation;
    const auto finish = [&]() {
        aimFrame.translation = origin;
        aimFrame = ape::Matrix34NormalizeAxes(aimFrame);
    };
    const auto clampAsin = [](float v) { return std::asin(std::clamp(v, -1.0f, 1.0f)); };

    const bool autoAim = cameraMode && aimTarget && (aimTarget->flags & kEnt_Alive) &&
                         input[0] == 0.0f && input[1] == 0.0f;
    if (autoAim) {
        // Direction from the camera to the target, in the turret's frame.
        const ape::Vec3 eye = static_cast<camera::FixedCameraMode*>(cameraMode)->transform.translation;
        const ape::Vec3 aimAt = aimTarget->GetAimPoint();
        const ape::Vec3 world = {aimAt.x - eye.x, aimAt.y - eye.y, aimAt.z - eye.z, 0.0f};
        const ape::Matrix34& m = transform;
        ape::Vec3 dir = {
            world.x * m.xAxis.x + world.y * m.xAxis.y + world.z * m.xAxis.z,
            world.x * m.yAxis.x + world.y * m.yAxis.y + world.z * m.yAxis.z,
            world.x * m.zAxis.x + world.y * m.zAxis.y + world.z * m.zAxis.z, 0.0f};
        const float lengthSq = dir.x * dir.x + dir.y * dir.y + dir.z * dir.z;
        if (lengthSq >= kMinRate) {
            const float inv = 1.0f / std::sqrt(lengthSq);
            dir.x *= inv;
            dir.y *= inv;
            dir.z *= inv;
        }
        if (dir.x != aimFrame.zAxis.x || dir.y != aimFrame.zAxis.y || dir.z != aimFrame.zAxis.z) {
            ape::Matrix34 wanted = aimFrame;
            OrientAlong(dir, wanted);
            const float yawNow = std::atan2(aimFrame.xAxis.z, aimFrame.xAxis.x);
            const float yawWanted = std::atan2(wanted.xAxis.z, wanted.xAxis.x);
            const float pitchNow = clampAsin(aimFrame.zAxis.y);
            const float pitchWanted = clampAsin(wanted.zAxis.y);

            const float yawError = std::fabs(yawWanted - yawNow);
            if (yawError > autoYawDeadAngle) {
                float step = std::min(autoYawRate * dt, yawError);
                if (step > 0.0f) {
                    if (yawWanted > yawNow)
                        step = -step;
                    ape::Matrix34 rotation;
                    ape::Matrix34RotationY(step, rotation);
                    ape::world::Matrix34Mul(aimFrame, aimFrame, rotation);
                }
            }
            const float pitchError = std::fabs(pitchWanted - pitchNow);
            if (pitchError > autoPitchDeadAngle) {
                float step = std::min(autoPitchRate * dt, pitchError);
                if (step > 0.0f) {
                    if (pitchWanted > pitchNow)
                        step = -step;
                    ape::Matrix34 rotation;
                    ape::Matrix34RotationX(step, rotation);
                    ape::Matrix34PreMultiply(aimFrame, rotation);
                }
            }
            finish();
        }
        pitchSpeed = 0.0f;
        yawSpeed = 0.0f;
        return;
    }

    // Manual aim: the input accelerates the turn rates, which damp towards
    // rest and are capped.
    const float* accel = g_playerTurretRotAccel.Get();
    const float* damping = g_playerTurretRotDamping.Get();
    const float* maxRate = g_playerTurretRotMax.Get();
    const auto cap = [](float rate, float limit) {
        return std::fabs(rate) > limit ? rate * (limit / std::fabs(rate)) : rate;
    };
    pitchSpeed = cap(ApproachExp(pitchSpeed + accel[0] * input[0] * dt, 0.0f, damping[0], dt), maxRate[0]);
    yawSpeed = cap(ApproachExp(yawSpeed - accel[1] * input[1] * dt, 0.0f, damping[1], dt), maxRate[1]);

    // Pitch and yaw of the aim relative to the base frame, in degrees; a
    // rate pushing further past a limit is cut.
    const ape::Matrix34& base = baseFrame;
    const auto relative = [&base](const ape::Vec3& v) {
        return ape::Vec3{v.x * base.xAxis.x + v.y * base.xAxis.y + v.z * base.xAxis.z,
                         v.x * base.yAxis.x + v.y * base.yAxis.y + v.z * base.yAxis.z,
                         v.x * base.zAxis.x + v.y * base.zAxis.y + v.z * base.zAxis.z, 0.0f};
    };
    const ape::Vec3 side = relative(aimFrame.xAxis);
    const ape::Vec3 forward = relative(aimFrame.zAxis);
    const float pitchDeg = clampAsin(forward.y) * kRadToDeg;
    const float yawDeg = std::atan2(side.z, side.x) * kRadToDeg;
    if (pitchDeg < minPitch)
        pitchSpeed = std::min(pitchSpeed, 0.0f);
    else if (pitchDeg > maxPitch)
        pitchSpeed = std::max(pitchSpeed, 0.0f);
    if (yawDeg < minYaw)
        yawSpeed = std::min(yawSpeed, 0.0f);
    else if (yawDeg > maxYaw)
        yawSpeed = std::max(yawSpeed, 0.0f);

    if (std::fabs(yawSpeed) > kMinRate) {
        ape::Matrix34 rotation;
        ape::Matrix34RotationY(yawSpeed * dt, rotation);
        ape::world::Matrix34Mul(aimFrame, aimFrame, rotation);
    }
    if (std::fabs(pitchSpeed) > kMinRate) {
        ape::Matrix34 rotation;
        ape::Matrix34RotationX(pitchSpeed * dt, rotation);
        ape::Matrix34PreMultiply(aimFrame, rotation);
    }
    finish();
}

// @func 0x001E2088 InteractivePropC::OnMessage
bool InteractivePropC::OnMessage(const Message& message)
{
    if (message.type != kMsg_Update)
        return true;
    const float dt = message.dt;
    const auto* propDef = static_cast<const InteractivePropADef*>(def);
    EntityComponent* interaction = EntityInteraction(this);
    Entity* user = InteractionUser(interaction);
    const float timeInState = TimeInState(0);
    const auto weaponOf = [](InteractivePropC* self) {
        return static_cast<components::WeaponComponent*>(EntitySkin(self));
    };
    const auto userPlayer = [user]() { return int(int8_t(user->flags >> 24)); };
    // The heat meter of the user's player HUD follows the barrel's heat.
    const auto showHeat = [&]() {
        GamePlayer& player = g_game->Player(userPlayer());
        player.HoldMeter(player.meterMax * (heat / propDef->floats1E4[0]));
    };
    const auto queueAimSync = [this]() {
        g_game->AddCallback(1, reinterpret_cast<void*>(&InteractivePropC::SyncAimFrameCallback), this, this);
    };
    const auto animDone = [](Entity* entity) {
        auto* anim = static_cast<components::AnimComponent*>(entity->GetCharacterComponent());
        return anim->IsDone(0, false);
    };

    shotTimer += dt;
    EjectUser();

    switch (GetState(0)) {
    case 0:   // setup
        if (propDef->field_178)
            keyObject = FindEntity(propDef->field_178);
        SetState(0, 1);
        return false;

    case 1:   // idle
        if (gunObject)
            gunObject->SetLocalTransform(baseFrame);
        else if (object)
            object->SetLocalTransform(baseFrame);
        if (auto* weapon = static_cast<components::WeaponComponent*>(EntitySkin(this)))
            weapon->SetFireOnce(false);
        aimFrame = baseFrame;
        if ((propFlags & 0x80) && keyObject)
            keyObject->SetTransform(SeatFrame(transform));
        break;

    case 2: {   // the key object slides into the seat
        const ape::Matrix34 seat = SeatFrame(transform);
        const ape::Matrix34 start = keyObject->transform;
        const float w = CosineEase(std::min(timeInState, 1.0f));
        const ape::Vec3& a = start.translation;
        const ape::Vec3& b = seat.translation;
        const ape::Vec3 position{a.x + (b.x - a.x) * w, a.y + (b.y - a.y) * w, a.z + (b.z - a.z) * w, 0.0f};
        keyObject->SetTransform(BlendRotation(start, seat, w, position));
        if (timeInState > 1.0f) {
            keyObject->SetFlag80(true, -1);
            SetState(0, 3);
        }
        return true;
    }

    case 3: {   // the user takes the turret
        GameCamera* camera = g_game->camera;
        ape::Matrix34 view = gunObject ? gunObject->GetWorld() : transform;
        const ape::Vec3 offset = DefField140(this);
        view.translation = {
            view.xAxis.x * offset.x + view.yAxis.x * offset.y + view.zAxis.x * offset.z + view.translation.x,
            view.xAxis.y * offset.x + view.yAxis.y * offset.y + view.zAxis.y * offset.z + view.translation.y,
            view.xAxis.z * offset.x + view.yAxis.z * offset.y + view.zAxis.z * offset.z + view.translation.z,
            view.translation.pad};
        if (!cameraMode) {
            cameraMode = new camera::FixedCameraMode(camera, view, g_playerTurretCameraFOV, nullptr);
            camera->PushMode(g_playerTurretCameraEaseInTime, cameraMode, false);
        }
        static_cast<camera::FixedCameraMode*>(cameraMode)->SetView(view);
        if (!propDef->field_1A1)
            user->SetVisible(false, true, true, true);
        SetTurretMode(0);
        if (keyObject)
            keyObject->SetVisible(true, true, true, true);
        if (animScript)
            animScript->SetState(kScriptState_TurretOpen);
        SetState(0, 4);
        if (propDef->field_1A0)
            userStartFrame = user->transform;
        else
            user->SetFlag80(true, -1);
        return true;
    }

    case 4:   // the seat blend is set up after the definition's delay
        if (!propDef->field_1A0 || turretMode != 0 || !(timeInState > propDef->floats1D0[0]))
            break;
        {
            SetState(0, 5);
            ape::Matrix34 seat;
            ape::Matrix34FromQuat(seat, propDef->rotation1C0, propDef->field_1B0);
            const ape::Matrix34& frame = gunObject ? gunObject->GetWorld() : transform;
            ape::Matrix34PostMultiply(seat, frame);
            ape::QuatFromMatrix34(seatBlend.fromRotation, user->transform);
            ape::QuatFromMatrix34(seatBlend.toRotation, seat);
            seatBlend.fromPosition = user->transform.translation;
            seatBlend.toPosition = seat.translation;
        }
        break;

    case 5:   // the user is blended into the seat, then attached
        if (propDef->field_1A0 && turretMode == 0 && !user->attachParent) {
            const float start = propDef->floats1D0[0];
            const float end = propDef->floats1D0[1];
            const float t = start < end ? std::clamp(timeInState / (end - start), 0.0f, 1.0f) : 1.0f;
            ape::Quat rotation;
            ape::QuatSlerp(rotation, seatBlend.fromRotation, seatBlend.toRotation, t);
            const ape::Vec3& a = seatBlend.fromPosition;
            const ape::Vec3& b = seatBlend.toPosition;
            const ape::Vec3 position{a.x * (1.0f - t) + b.x * t, a.y * (1.0f - t) + b.y * t,
                                     a.z * (1.0f - t) + b.z * t, 0.0f};
            ape::Matrix34 frame;
            ape::Matrix34FromQuat(frame, rotation, position);
            user->SetTransform(frame);
            if (t == 1.0f) {
                // The turret takes the collision layer of the user's body.
                EntityComponent* physics = user->GetComponent00();
                if (physics && PhysicsCompRigidBody(physics))
                    SetCollisionFilterLow(components::PhysicsComponentFilterInfo(physics) & 0x1Fu);
                EntityChildLink link;
                link.offset = propDef->field_1B0;
                link.rotation = propDef->rotation1C0;
                link.partName = propDef->field_1A4;
                link.flags |= kChild_KeepOnDetach;
                link.child = user;
                AttachChild(link);
            }
        }
        if (turretMode == 0 && animDone(this))
            SetTurretMode(1);
        if (g_game->camera->TopMode() != cameraMode || turretMode == 0)
            break;
        SetState(0, 6);
        if (propDef->bufferSize > 1) {
            Entity* character = user && user->HasTypeBit(3) ? user : nullptr;
            const uint32_t player = uint32_t(int8_t(character->flags >> 24));
            g_game->ShowPlayerHudScreen(player, propDef->buffer, true);
            GamePlayer& block = g_game->Player(int(player));
            block.HoldMeter(block.meterMax * (heat / propDef->floats1E4[0]));
        }
        break;

    case 6: {   // operating
        if (keyObject)
            keyObject->SetTransform(SeatFrame(transform));
        queueAimSync();
        const AppPlayer& pad = GetAppRuntime().players[0];
        const uint32_t pressed = pad.inputFlags & pad.inputMask;
        if (pressed & ape::input::kButton_L3) {
            static const uint8_t kNoTint[4] = {0, 0, 0, 0};
            if (hudTextA)
                hudTextA->ShowText(g_playerTurretMsgDisplayTime, nullptr, true, false, nullptr, kNoTint);
            if (hudTextB)
                hudTextB->ShowText(g_playerTurretMsgDisplayTime, nullptr, true, false, nullptr, kNoTint);
        }
        Entity* inRange = nullptr;
        if (phantomA) {
            auto* fixed = static_cast<camera::FixedCameraMode*>(cameraMode);
            const ape::Matrix34 frame = fixed ? fixed->transform : transform;
            inRange = FindTargetAlong(frame, propDef->floats204[13], propDef->floats204[14], false);
        }
        AimStep(dt, inRange);
        UpdateCrosshair();
        Entity* previous = target;
        if (g_playerTurretAlwaysUpdateReticleProbe)
            UpdateTarget();
        if (!previous && target)
            PlayHudScriptState(hudPrompt, kHudState_TargetAcquired);
        else if (previous && !target)
            PlayHudScriptState(hudPrompt, kHudState_TargetLost);

        fireHoldTime += dt;
        components::WeaponComponent* weapon = weaponOf(this);
        if (pad.inputFlags & ape::input::kButton_R1) {
            bool fire = true;
            if (overheatState != 0) {
                // The barrel spins up first (mode 2's clip).
                if (turretMode == 2 && !animDone(this))
                    fire = false;
                else
                    SetTurretMode(2);
            } else if (pad.inputMask & ape::input::kButton_R1) {
                fireHoldTime = 0.0f;
                if (turretMode != 2)
                    SetTurretMode(2);
            }
            if (fire && weapon) {
                if (propDef->bools268[2] && target) {
                    weapon->SetAimPoint(nullptr);
                    weapon->SetTarget(target, false);
                } else if (user) {
                    // Straight down the camera's view, along the muzzle's direction.
                    const ape::Matrix34& view = g_game->camera->transform;
                    const ape::Matrix34 muzzle = weapon->NextMuzzleFrame();
                    const ape::Vec3 point{view.translation.x + muzzle.zAxis.x * 100.0f,
                                          view.translation.y + muzzle.zAxis.y * 100.0f,
                                          view.translation.z + muzzle.zAxis.z * 100.0f, 0.0f};
                    weapon->SetAimPoint(&point);
                    weapon->SetTarget(nullptr, false);
                }
                weapon->SetFireOnce(true);
                const float rate = propDef->floats1E4[6] < shotTimer ? propDef->floats1E4[2] : propDef->floats1E4[3];
                heat += rate * dt;
            }
        } else {
            if (weapon) {
                weapon->SetFireOnce(false);
                weapon->SetTarget(nullptr, false);
            }
            if (pad.released & ape::input::kButton_R1)
                fireHoldTime = 0.0f;
            const float rate = propDef->floats1E4[6] < shotTimer ? propDef->floats1E4[4] : propDef->floats1E4[5];
            heat -= rate * dt;
            if (turretMode == 2) {
                if (overheatState == 0 ? fireHoldTime > kFireReleaseIdleTime : animDone(this))
                    SetTurretMode(1);
            }
        }

        heat = std::clamp(heat, 0.0f, propDef->floats1E4[0]);
        if (heat >= propDef->floats1E4[0]) {
            PlayHudScriptState(hud::Hud().meterB, kHudState_Overheated);
            PlayHudScriptState(hudPrompt, kHudState_Overheated);
            if (auto* skin = weaponOf(this)) {
                skin->SetFireOnce(false);
                skin->SetTarget(nullptr, false);
            }
            hudPrompt->Show(true, true, false);
            SetState(0, 7);
            SetTurretMode(3);
        }
        showHeat();

        // Script-mounted turrets let the user get off with the dismount action.
        if (propDef->mode == 1 && user && user->HasTypeBit(3)) {
            auto* character = static_cast<Character*>(user);
            if (character->field_17C) {
                const auto* input =
                    static_cast<const components::ControlComponent::Input*>(character->field_17C->DataBlockB());
                if (input && input->WentDown(kAction_Dismount))
                    ScriptMount(user);
            }
        }
        break;
    }

    case 7:   // overheated: cools down
        if (propDef->field_200) {
            const float w = CosineEase(std::min(timeInState, 1.0f));
            aimFrame = BlendRotation(aimFrame, ape::world::kWorldIdentity, w, aimFrame.translation);
        } else if (propDef->field_201) {
            AimStep(dt, nullptr);
        }
        queueAimSync();
        UpdateCrosshair();
        showHeat();
        heat -= dt * propDef->floats1E4[4];
        if (heat <= 0.0f) {
            static const uint8_t kNoTint[4] = {0, 0, 0, 0};
            PlayHudScriptState(hud::Hud().meterB, kHudState_Cooled);
            PlayHudScriptState(hudPrompt, kHudState_Cooled);
            hudPrompt->ShowText(-1.0f, nullptr, true, false, nullptr, kNoTint);
            if (target)
                PlayHudScriptState(hudPrompt, kHudState_TargetAcquired);
            SetState(0, 6);
        }
        break;

    case 8: {   // leaving: the gun swings back to rest
        showHeat();
        const float swingTime = propDef->floats204[0];
        if (swingTime > 0.0f) {
            const float w = CosineEase(std::min(timeInState / swingTime, 1.0f));
            aimFrame = BlendRotation(aimFrame, ape::world::kWorldIdentity, w, aimFrame.translation);
            queueAimSync();
            if (timeInState < swingTime)
                break;
        }
        SetTurretMode(4);
        SetState(0, 9);
        break;
    }

    case 9:   // the user is let go
        showHeat();
        if (timeInState > propDef->floats1D0[2] && user->attachParent == this) {
            DetachChild(user);
            ReleaseCamera();
        }
        if (turretMode == 4 && animDone(this)) {
            if (EntityComponent* comp = user->GetComponent0D())
                comp->SetOption((turretFlags & kTurret_Comp0DWasOn) != 0);
            if (user && user->HasTypeBit(3))
                static_cast<Character*>(user)->LeaveInteractState();
            InteractionWithdraw(interaction);
        }
        break;

    case 10:   // the user was hit
        SetState(0, 11);
        SetTurretMode(5);
        ShowPrompts(false);
        [[fallthrough]];
    case 11:
        queueAimSync();
        showHeat();
        if (!(turretFlags & kTurret_KeepCamera) && timeInState > propDef->floats1D0[3])
            ReleaseCamera();
        if (turretMode == 5 && animDone(user))
            turretFlags |= kTurret_EjectUser;
        break;

    case 12:   // ejected
        queueAimSync();
        break;

    default:
        break;
    }
    return true;
}

// -- TweenActor ------------------------------------------------------------------------

namespace {
constexpr uint32_t kHud_TweenTarget = ape::NameHash("RightButtonPrimary");  // console word 0x00F64D0C
constexpr uint32_t kScriptKey_TweenActor = ape::NameHash("TgtRange");  // the tween actor's class hash
constexpr uint32_t kMsg_TweenFail = 0x39F6520Du;
constexpr uint32_t kTargetKind_TweenRange = 3;
} // namespace

// @func 0x001EE990 TweenActor::DropField368
void TweenActor::DropField368()
{
    constexpr uint32_t kHeld = 1u << 29;   // tweenFlags: field_368 is held by range
    if (field_368 && !(field_368->flags & (1u << 18))) {
        tweenFlags &= ~kHeld;
        field_368->Release(false);
        field_368 = nullptr;
        hud::ShowByName(kHud_TweenTarget, false, true, false);
    }
    if (!field_368 || !(tweenFlags & kHeld) || !EntityComponent01(field_368))
        return;
    const auto* targeting = static_cast<const components::TargetingComponent*>(EntityComponent01(field_368));
    const components::TargetingRange* range = targeting->RangeOf(kTargetKind_TweenRange);
    if (!range)
        return;
    const ape::Vec3& a = field_368->Position();
    const ape::Vec3& b = Position();
    const float dx = a.x - b.x, dy = a.y - b.y, dz = a.z - b.z;
    if (range->radius * range->radius < dx * dx + dy * dy + dz * dz) {
        hud::ShowByName(kHud_TweenTarget, false, true, false);
        if (field_368)
            field_368->Release(false);
        field_368 = nullptr;
        tweenFlags &= ~kHeld;
    }
}

// @func 0x001EEB40 TweenActor::CanInteractWith
bool TweenActor::CanInteractWith(Entity* other, int kind, float* priority)
{
    constexpr uint32_t kHeld = 1u << 29;              // tweenFlags: field_368 waits for the costume
    constexpr uint32_t kJob_SlyRobin = ape::NameHash("SlyRobin");  // "SlyRobin" (job value and definition)
    constexpr uint32_t kDef_Sly = ape::NameHash("Sly");
    constexpr uint32_t kType_Character = 0x8;
    constexpr int kKind_Use = 3;
    constexpr uint8_t kTransparentBlack[4] = {0, 0, 0, 0};

    if (!(flags & kEnt_Visible) || !field_1F8 || !field_324)
        return false;
    if (g_game->ReturnTreasureActive())
        return false;

    const bool isCharacter = other && (other->typeBits[0] & kType_Character);
    auto refuse = [&]() {
        if ((tweenFlags & kHeld) && other)
            DropField368();
        return false;
    };
    if (!isCharacter)
        return refuse();
    if (!game::GetJobManager()->IsJobValueFlagged(kJob_SlyRobin))
        return false;
    if (!ActorEntity::CanInteractWith(other, kind, priority) || GetState(0) != 0 || kind != kKind_Use)
        return refuse();

    const uint32_t userDef = other->def ? other->def->nameHash : 0;
    if (userDef == kJob_SlyRobin) {
        // In costume: the prompt goes and the range may be used.
        if (tweenFlags & kHeld) {
            hud::ShowByName(kHud_TweenTarget, false, true, false);
            if (field_368) {
                field_368->Release(false);
                field_368 = nullptr;
            }
            tweenFlags &= ~kHeld;
        }
        return true;
    }
    if (userDef != kDef_Sly || (other->flags & kEnt_Active))
        return refuse();
    if (tweenFlags & kHeld)
        return false;
    // Plain Sly: ask for the costume and remember him.
    hud::ShowTextByName(0.0f, kHud_TweenTarget, "$BUTTON_LTRIG2 $STR_COSTUME", true, false, nullptr,
                        kTransparentBlack);
    if (!field_368) {
        field_368 = other;
        other->AddRef();
    }
    tweenFlags |= kHeld;
    return false;
}

// @func 0x001EFD4C TweenActor::SignalFail
void TweenActor::SignalFail()
{
    if (EntityComponent* interaction = EntityInteraction(this)) {
        const Entity* user = static_cast<InteractionComponent*>(interaction)->user;
        const uint32_t slot = user ? user->PlayerSlot() : 0;
        if (slot < uint32_t(kLocalPlayerCount))
            GetAppRuntime().players[slot].Rumble(g_tgtRangeFailRumbleStrength.Get(), g_tgtRangeFailRumbleTime.Get());
    }
    EntityPostScriptMessage(this, kScriptKey_TweenActor, kMsg_TweenFail, 0);
}

// @func 0x001F01A8 TweenActor::ScaleUserPropTime
void TweenActor::ScaleUserPropTime()
{
    if (!field_358)
        return;
    if (Entity* prop = field_358->FindDescendant(ape::NameHash("SlyRobinArrow_01")))
        prop->SetTimeScale(ape::NameHash("FadeIn"), true);
}

// @func 0x001E4E14 InteractivePropC::OnWeaponShot
// NOTE: the console uses the owner without checking it is a turret (type
// bit 62).
void InteractivePropC::OnWeaponShot(Entity* owner)
{
    if (!owner || !owner->HasTypeBit(62))
        return;
    auto* turret = static_cast<InteractivePropC*>(owner);
    const auto* d = static_cast<const InteractivePropADef*>(turret->def);
    SkinSetTarget(EntitySkin(turret), turret->target);
    turret->heat += d->floats1E4[1];
    if (turret->overheatState != 0 && turret->heat < d->floats1E4[0])
        turret->overheatState = turret->overheatState == 1 ? 2 : 1;
    turret->shotTimer = 0.0f;
}

// @func 0x001EF800 TweenActor::SetInteractionFlag28
void TweenActor::SetInteractionFlag28(bool on)
{
    auto* interaction = static_cast<InteractionComponent*>(EntityInteraction(this));
    if (on && !(tweenFlags & (1u << 24)))
        return;
    interaction->interactFlags = (interaction->interactFlags & ~0x10000000u) | (on ? 0x10000000u : 0u);
}

// @func 0x001F465C TweenActor::RopeShown
bool TweenActor::RopeShown() const
{
    if (!field_334 || !(tweenFlags & (1u << 28)))
        return false;
    return (field_334->flags & kEnt_Visible) && static_cast<const RopeEntity*>(field_334)->IsRopeObjectVisible();
}

// @func 0x001EF878 TweenActor::SetAiming
void TweenActor::SetAiming(bool aiming, bool immediate)
{
    const bool wasAiming = (tweenFlags & 0x00400000u) != 0;
    if ((!wasAiming && aiming) || immediate) {
        if (immediate)
            aimAngles[0] = aimAngles[1] = 0.0f;
        aimSpeed[0] = aimSpeed[1] = 0.0f;
        tween_220.from = immediate ? 1.0f : 0.0f;
        tween_220.to = 1.0f;
        tween_220.elapsed = 0.0f;
        tween_220.SetDuration(immediate ? 0.0f : float(g_tgtRangeAimRotAccelRampTime));
    }
    tweenFlags = aiming ? (tweenFlags | 0x00400000u) : (tweenFlags & ~0x00400000u);
}

// @func 0x001EF728 TweenActor::UserReady
bool TweenActor::UserReady()
{
    if (tweenFlags & 0x00020000u) {
        tweenFlags &= ~0x00020000u;
        return false;
    }
    return field_358 && (field_358->flags & 0x00040000u) && EntityGetState(field_358, 0) == 0 &&
           EntityGetState(field_358, 1) == 6;
}

// @func 0x001F0218 TweenActor::AimPitch
float TweenActor::AimPitch() const
{
    return std::asin(aimFrame.zAxis.y) + float(g_tgtRangeAimOffsetVisual) * 0.01745329238474369f;
}

// @func 0x001EF980 TweenActor::ShowHud
void TweenActor::ShowHud(bool show, bool timedOrHideObject, bool flag)
{
    if ((tweenFlags & 0x04000000u) || !hudElement)
        return;
    if (show) {
        hudElement->ShowText(-1.0f, nullptr, timedOrHideObject, flag);
        return;
    }
    hudElement->Show(true, timedOrHideObject, false);
    if (timedOrHideObject)
        hudElement->object->SetVisible(false, true);
}

} // namespace entity
} // namespace sly

namespace sly {
namespace entity {

// @func 0x001DCBA0 InteractivePropC::InteractivePropC
// A range phantom is a sphere of `radius` around the turret whose
// collision filter carries the turret's render id (so the turret's own
// bodies are skipped); it is only built when the radius is positive and
// the near/far pair of the probe along the aim is a valid range.
InteractivePropC::InteractivePropC(const objects::InteractivePropAInstanceDesc& desc) : ActorEntity(desc)
{
    propFlags &= ~0x80u;
    pitch = desc.field_D0[0];
    yaw = desc.field_D0[1];
    // Seconds since the last shot: starts as a day (no shot yet).
    shotTimer = 86400.0f;
    turretFlags &= ~(kTurret_EjectUser | kTurret_KeepCamera | kTurret_Comp0DWasOn);

    const auto* propDef = static_cast<const InteractivePropADef*>(def);
    if (propDef->frameObjectName)
        gunObject = EntityFindObject(this, propDef->frameObjectName);
    if (propDef->field_17C) {
        seatBone = FindBone(propDef->field_17C);
        if (seatBone == -1)
            seatObject = EntityFindObject(this, propDef->field_17C);
    }
    if (propDef->field_150)
        frameObject = EntityFindObject(this, propDef->field_150);
    baseFrame = gunObject ? gunObject->GetLocal() : transform;
    UpdateAimFrame();

    if (auto* weapon = static_cast<components::WeaponComponent*>(EntitySkin(this))) {
        weapon->ownerGroup = GetRenderId();
        weapon->preShotCallback = &InteractivePropC::OnWeaponShot;
    }

    const auto rangePhantom = [this](float radius, float nearDist, float farDist) -> void* {
        if (!(radius > 0.0f) || !(nearDist >= 0.0f) || !(farDist >= 0.0f) || !(farDist > nearDist))
            return nullptr;
        return camera::CreateSpherePhantom(radius, (GetRenderId() << 16) | 0xFu);
    };
    phantomA = rangePhantom(propDef->floats204[12], propDef->floats204[13], propDef->floats204[14]);
    phantomB = rangePhantom(propDef->floats26C[0], propDef->floats26C[1], propDef->floats26C[2]);

    FirstBodyCollisionLayer(savedCollisionFilter);
    hudPrompt = hud::Find(propDef->hudNames[0]);
    hudTextA = hud::Find(propDef->hudNames[1]);
    hudTextB = hud::Find(propDef->hudNames[2]);
    overheatState = propDef->bools268[0] ? (propDef->bools268[1] ? 2 : 1) : 0;
}

// @func 0x001DD20C InteractivePropADef::Spawn
Entity* InteractivePropADef::Spawn(EntityPlacement* placement)
{
    objects::InteractivePropAInstanceDesc desc(InstanceName(placement), this);
    desc.field_D0[0] = field_278[0];
    desc.field_D0[1] = field_278[1];
    desc.typeBits[1] |= 0x40000000u;
    placement->FillInstanceDesc(desc);
    auto* turret = new InteractivePropC(desc);
    turret->OnSpawn();
    return turret;
}

} // namespace entity
} // namespace sly

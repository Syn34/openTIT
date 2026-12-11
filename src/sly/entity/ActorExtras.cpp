// openTIT - Further actor class methods (see ActorEntities.h).
#include "sly/entity/ActorEntities.h"

#include "ape/math/ApeMatrixOps.h"
#include "ape/sys/ApeGeometry.h"
#include "ape/world/ApeObj.h"
#include "ape/world/ApeBase.h"
#include "ape/world/ApeSkeleton.h"
#include "sly/camera/CameraMode.h"
#include "sly/camera/CameraModes.h"
#include "sly/entity/ActorDefs.h"
#include "sly/entity/ActorHooks.h"
#include "sly/entity/CharacterHooks.h"
#include "sly/entity/GameCamera.h"
#include "sly/entity/GameEntityHooks.h"
#include "sly/entity/RopeEntity.h"
#include "sly/game/hud/HudManager.h"
#include "sly/tuning/TargetRangeTuning.h"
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

// @func 0x001DFEA0 InteractivePropC::UpdateCrosshair
void InteractivePropC::UpdateCrosshair()
{
    const ape::Vec3 point = CrosshairPoint();
    float screen[4];
    g_game->mainView->WorldToScreen(screen, point);
    float onHud[3];
    g_game->hud3dView->ClipToCamera(onHud, ape::Vec4{screen[0], screen[1], 0.0f, 0.0f});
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
constexpr TurretClips kTurretMode0Clips = {0x149208DEu, 0xD34EB4F9u};
constexpr TurretClips kTurretMode5Clips = {0x63451417u, 0x7C1DEB5Cu};
// Modes 1-4 by overheat state 0-2.
constexpr TurretClips kTurretOverheatClips[4][3] = {
    {{0xF020F7B8u, 0x5960DC3Du}, {0x13FDFF94u, 0xD2BAABAFu}, {0x13FDFF9Au, 0xD2BAABB5u}},   // mode 1
    {{0xF01FAE1Au, 0x595F929Fu}, {0x13D61572u, 0xD292C18Du}, {0x13D61578u, 0xD292C193u}},   // mode 2
    {{0x9F4C9EA8u, 0xE54CB8ADu}, {0x4A4736A4u, 0xC44A5D3Fu}, {0x4A4736AAu, 0xC44A5D45u}},   // mode 3
    {{0xEEF8C057u, 0xD997B732u}, {0xF01F4AD5u, 0x595F2F5Au}, {0xF01F4ADBu, 0x595F2F60u}},   // mode 4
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

// -- TweenActor ------------------------------------------------------------------------

namespace {
constexpr uint32_t kHud_TweenTarget = 0x77C531F4u;      // console word 0x00F64D0C
constexpr uint32_t kScriptKey_TweenActor = 0x55B67D7Cu;  // the tween actor's class hash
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
    constexpr uint32_t kJob_SlyRobin = 0xFEE2E46Au;   // "SlyRobin" (job value and definition)
    constexpr uint32_t kDef_Sly = 0x00014120u;        // "Sly"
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
    if (Entity* prop = field_358->FindDescendant(0x366FD481u))
        prop->SetTimeScale(0x7B2728A1u, true);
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

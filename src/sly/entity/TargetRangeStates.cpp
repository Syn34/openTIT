// openTIT - The target range's state machine (TargetRangeActor slot 9, 0x001F08C0).
//
// A user takes the bow (state 1), aims (2), draws it while the fire button
// is held (3; letting go early relaxes the draw: 4), holds the full draw
// (5) and lets the arrow fly when the button comes up (6). Without the
// simple-shot option the arrow is then steered from a chase camera (9) until
// it lands: a hit on the target strings a rope from the range to the arrow
// (10, success), anything else pauses the camera (8) or fails straight away.
// State 10 also ends a session that the user left (0 waits for the next user).
//
// The console keeps the per-state data (an eased aim pitch and the user's
// power meter while drawing) in the state machine's layer-0 data block; the
// port keeps it in TargetRangeActor::stateData.
#include "sly/entity/ActorEntities.h"

#include "ape/core/ApeString.h"
#include "ape/math/ApeMatrixOps.h"
#include "ape/sys/ApeGeometry.h"
#include "ape/world/ApeBase.h"
#include "ape/world/ApeObj.h"
#include "ape/world/ApeDef.h"
#include "ape/math/ApeMath.h"
#include "sly/game/hud/HudManager.h"
#include "ape/anim/ApeAnimScript.h"
#include "ape/anim/ApeAnimScriptVars.h"
#include "sly/camera/CameraModes.h"
#include "sly/components/AnimComponent.h"
#include "sly/components/Components.h"
#include "sly/components/ComponentHooks.h"
#include "sly/entity/ActorDefs.h"
#include "sly/entity/Character.h"
#include "sly/entity/EntityHooks.h"
#include "sly/entity/GameCamera.h"
#include "sly/entity/GameEntityHooks.h"
#include "sly/entity/PhysicalEntity.h"
#include "sly/entity/PhysicsHooks.h"
#include "sly/entity/RopeEntity.h"
#include "sly/game/AppRuntime.h"
#include "sly/game/GameMath.h"
#include "sly/game/GameMessages.h"
#include "sly/game/GameScripts.h"
#include "sly/game/ObjectHelpers.h"
#include "sly/game/SlyGame.h"
#include "sly/gameplay/Lasers.h"
#include "sly/physics/PhysicsQuery.h"
#include "sly/physics/PhysicsWorld.h"
#include "sly/save/GameSettings.h"
#include "sly/tuning/TargetRangeTuning.h"

#include <algorithm>
#include <cmath>

namespace sly {
namespace entity {

namespace {

constexpr float kDegToRad = 0.017453292f;
constexpr float kPi = 3.14159265f;
constexpr float kQuarterPi = 0.78539816f;
constexpr float kBlend = 0.25f;   // blend time of the user's range clips

// The user's clips (anim set names; NOTE: meanings from the states that
// play them).
constexpr uint32_t kClip_Attach = 0xCCF42643u;
constexpr uint32_t kClip_AimIdle = 0x7B653C50u;
constexpr uint32_t kClip_Draw = ape::NameHash("Arrow_Bucket_Charge");
constexpr uint32_t kClip_Hold = ape::NameHash("Arrow_Bucket_Charge_Aim_Up_Down");
constexpr uint32_t kClip_HoldAim = ape::NameHash("Arrow_Bucket_Charge_Idle");  // additive
constexpr uint32_t kClip_Release = ape::NameHash("Arrow_Bucket_Charge_Release");
constexpr uint32_t kClip_Detach = ape::NameHash("Arrow_Bucket_Exit");

// Events sent through slot 32 (Entity::SetTimeScale) to the actor and the
// user. NOTE: what listens is not known.
constexpr uint32_t kEvent_Aim = ape::NameHash("drawBow");
constexpr uint32_t kEvent_UserAim = 0x0000FD25u;
constexpr uint32_t kEvent_Draw = ape::NameHash("Charge");
constexpr uint32_t kEvent_Shot = ape::NameHash("rapidFireShot");
constexpr uint32_t kEvent_Flight = ape::NameHash("ArrowFlight");
constexpr uint32_t kEvent_Finish = ape::NameHash("allOff");
constexpr uint32_t kEvent_ArrowStuck = ape::NameHash("destroyWater");
constexpr uint32_t kEvent_ArrowLanded = ape::NameHash("destroyDefault");

// Reticle HUD script states while the lock-on finds the target.
constexpr uint32_t kReticle_OnTarget = ape::NameHash("onTargetStart");
constexpr uint32_t kReticle_OffTarget = ape::NameHash("onTargetEnd");

// Fire buttons (control actions; Entity.TgtRange.InputR2vsR1 picks).
constexpr uint32_t kAction_FireDefault = 18;
constexpr uint32_t kAction_FireR1 = 13;

// Script message of a target hit (key 0x55B67D7C, as the interaction's
// begin message).
constexpr uint32_t kMsgKey_Tween = ape::NameHash("TgtRange");
constexpr uint32_t kMsg_TargetHit = ape::NameHash("TargetHit");

constexpr uint32_t kDefaultArrowDef = ape::NameHash("CircusArrowEmbedA");  // stuck arrow when names[7] is empty
constexpr uint32_t kBone_RopeEnd = ape::NameHash("Body3");  // bone of the stuck arrow the rope ties to
constexpr uint32_t kVar_HitFrame = ape::NameHash("hitMtx");  // matrix variable of the hit scripts
constexpr uint32_t kScript_PropHit = ape::NameHash("ExplosionsRed_Small1");  // played when a listed prop is hit

// Definitions whose hit plays kScript_PropHit. NOTE: names unknown.
constexpr uint32_t kPropHitDefs[] = {0xF4EA1ABCu, 0x217E9AACu, 0x0E54BB06u,
                                     0x1195F157u, 0xF48705A5u, 0x9C59AF2Du};

// Level whose actors are forced visible at every update. NOTE: name unknown.
constexpr uint32_t kLevel_ForceVisible = 0x85EA7462u;

// tweenFlags bits used here.
constexpr uint32_t kTween_KeepEntity = 0x00010000u;      // 16: a missed flight pauses the camera (state 8)
constexpr uint32_t kTween_Succeeded = 0x00100000u;       // 20: the session ended on the target
constexpr uint32_t kTween_UserLeft = 0x00200000u;        // 21: the user broke off
constexpr uint32_t kTween_Aiming = 0x00400000u;          // 22 (SetAiming)
constexpr uint32_t kTween_AimFov = 0x00800000u;          // 23: the narrow FOV is the resting one
constexpr uint32_t kTween_Dangling = 0x08000000u;        // 27: the arrow trails a dangling rope
constexpr uint32_t kTween_SimpleShot = 0x04000000u;      // 26: no flight; also keeps the HUD away
constexpr uint32_t kTween_RopeShown = 0x10000000u;       // 28
constexpr uint32_t kTween_RopeCuttable = 0x40000000u;    // 30: lasers may cut the shown rope
constexpr uint32_t kTween_ReticleOnTarget = 0x80000000u; // 31

ape::Vec3 Cross(const ape::Vec3& a, const ape::Vec3& b)
{
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x, 0.0f};
}

ape::Vec3 Normalized(const ape::Vec3& v)
{
    const float length = std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z);
    const float inv = length > 0.0f ? 1.0f / length : 0.0f;
    return {v.x * inv, v.y * inv, v.z * inv, 0.0f};
}

float Dot(const ape::Vec3& a, const ape::Vec3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }

// An upright frame looking along `forward` (the up axis is the world's).
ape::Matrix34 UprightFrame(const ape::Vec3& forward, const ape::Vec3& position)
{
    const ape::Vec3 up{0.0f, 1.0f, 0.0f, 0.0f};
    ape::Matrix34 frame = ape::world::kWorldIdentity;
    frame.zAxis = Normalized(forward);
    frame.xAxis = Normalized(Cross(up, frame.zAxis));
    frame.yAxis = up;
    frame.translation = position;
    return frame;
}

// `frame` turned by `pitch` / `yaw` degrees (about its own x / y axes).
ape::Matrix34 Turned(const ape::Matrix34& frame, float pitchDegrees, float yawDegrees)
{
    ape::Quat rotation;
    ape::QuatFromEuler(pitchDegrees * kDegToRad, yawDegrees * kDegToRad, 0.0f, rotation);
    ape::Matrix34 turn;
    ape::Matrix34FromQuat(turn, rotation, ape::world::kWorldZero);
    ape::Matrix34 result = frame;
    ape::Matrix34PreMultiply(result, turn);
    return result;
}

ape::Vec3 TuningPoint(const ape::TuningVec3& tuning)
{
    const float* v = tuning.Get();
    return {v[0], v[1], v[2], 0.0f};
}

// Laser beams that pass the shown rope cut it (LaserManager query callback).
void CutRopeAlongCallback(void* actor, const ape::Vec3& start, const ape::Vec3& end)
{
    static_cast<TargetRangeActor*>(actor)->CutRopeAlong(start, end);
}

} // namespace

components::AnimComponent* TargetRangeActor::UserAnim() const
{
    return field_358 ? static_cast<components::AnimComponent*>(field_358->GetCharacterComponent()) : nullptr;
}

GamePlayer& TargetRangeActor::UserPlayer() const { return g_game->players[field_358->PlayerSlot()]; }

bool TargetRangeActor::FireHeld() const
{
    auto* character = static_cast<Character*>(field_358);
    if (!character || !character->field_17C)
        return false;
    const auto* input = static_cast<const components::ControlComponent::Input*>(character->field_17C->DataBlockB());
    return input && input->IsHeld(bool(g_tgtRangeInputR2vsR1) ? kAction_FireR1 : kAction_FireDefault);
}

void TargetRangeActor::PlayUserClip(uint32_t clip, float speed, float blend, bool loop)
{
    if (components::AnimComponent* anim = UserAnim())
        anim->PlayAnim(speed, blend, 0.0f, 0.0f, clip, 0, loop, -1);
}

bool TargetRangeActor::UserClipDone() const
{
    components::AnimComponent* anim = UserAnim();
    return !anim || anim->IsDone(0, false);
}

float TargetRangeActor::RestingFov() const
{
    return (tweenFlags & kTween_AimFov) ? float(g_tgtRangeCamFOVAim) : float(g_tgtRangeCamFOVDefault);
}

void TargetRangeActor::ResetFov()
{
    cameraFov = RestingFov();
    field_3C4 = cameraFov;
    if (cameraMode)
        static_cast<camera::FixedCameraMode*>(cameraMode)->fov = cameraFov;
}

void TargetRangeActor::FailShot()
{
    SignalFail();
    SetInteractionFlag28(true);
    field_1FC = 0.0f;
    SetState(0, kTween_Rearm);
}

// @func 0x001F08C0 TargetRangeActor::OnMessage
bool TargetRangeActor::OnMessage(const Message& message)
{
    switch (message.type) {
    case kMsg_Enter:
    case kMsg_Exit:
        OnStateChange();
        return true;
    case kMsg_Update:
        return UpdateRangeState(message.dt);
    default:
        return true;
    }
}

// Entering or leaving: drawing (3) gives the user's meter its recharge
// back, and a finished flight (9) shows the user and its prop object again.
// NOTE: the console runs this for both messages, on the state of layer 0 at
// that time.
void TargetRangeActor::OnStateChange()
{
    const int state = GetState(0);
    if (!field_358)
        return;
    if (state == kTween_Draw) {
        UserPlayer().meterRate = stateData.savedMeterRate;
    } else if (state == kTween_Flight) {
        field_358->SetVisible(true, true, true, true);
        SetUserObjectVisible(true);
    }
}

// The work of every update before the state's own: cut rope pieces fade
// out, lasers may cut the shown rope, and owned entities whose object was
// detached, whose holder died or that report themselves gone are let go of.
void TargetRangeActor::UpdateRangeHousekeeping(float dt)
{
    if (g_game->pendingLevelHash == kLevel_ForceVisible)
        SetVisible(true, true, true, true);

    if (tween_36C.IsFinished()) {
        ReleaseEntities33C();
    } else {
        tween_36C.Update(dt);
        for (Entity* piece : field_33C) {
            if (piece)
                static_cast<RopeEntity*>(piece)->SetSegmentsSlot13(uint8_t(tween_36C.value), true);
        }
    }

    if (field_334 && !field_32C && (tweenFlags & kTween_RopeCuttable))
        if (LaserManager* lasers = GetLaserManager())
            lasers->QueueBeamQuery(this, &CutRopeAlongCallback);

    for (uint32_t i = 0; i < field_280.Count(); ++i) {
        const OwnedPair pair = field_280[i];
        bool drop;
        if (!pair.first->object)
            drop = true;
        else if (!pair.second)
            continue;
        else
            drop = !pair.first->object->GetParent() || !pair.second->IsAlive() ||
                   (pair.second->HasTypeBit(1) && static_cast<ScriptedEntity*>(pair.second)->IsDead());
        if (drop) {
            ReleaseOwnedPair(pair);
            field_280.RemoveAt(i);
            --i;
        }
    }
}

bool TargetRangeActor::UpdateRangeState(float dt)
{
    UpdateRangeHousekeeping(dt);

    switch (GetState(0)) {
    case kTween_Idle:
        DropField368();
        break;
    case kTween_Attach:
        if (!UpdateAttach())
            return false;
        break;
    case kTween_Aim:
        if (FramesInState(0) == 0) {
            PlayUserClip(kClip_AimIdle, float(g_tgtRangeAttachSpeed), 0.0f, true);
            SetTimeScale(kEvent_Aim, true);
            SetAiming(true, true);
            SetInteractionFlag28(true);
        }
        if (FireHeld()) {
            SetState(0, kTween_Draw);
            return false;
        }
        break;
    case kTween_Draw:
        if (!UpdateDraw(dt))
            return false;
        break;
    case kTween_Rearm:
        if (!UpdateRearm(dt))
            return false;
        break;
    case kTween_Hold:
        if (!UpdateHold(dt))
            return false;
        break;
    case kTween_Shoot:
        if (!UpdateShoot())
            return false;
        break;
    case kTween_CameraPause:
        if (!UpdateCameraPause(dt))
            return false;
        break;
    case kTween_Flight:
        if (!UpdateFlight(dt))
            return false;
        break;
    case kTween_Finish:
        if (!UpdateFinish())
            return false;
        break;
    default:
        break;
    }
    return UpdateRangeCommon(dt);
}

// Every state's tail: a user who stopped standing at the range ends the
// session (state 10). Otherwise, while aiming (or in states 1-7), the
// sticks turn the aim, the camera and the user follow it and the reticle
// shows whether the lock-on sweep finds the target.
bool TargetRangeActor::UpdateRangeCommon(float dt)
{
    const int state = GetState(0);
    if (state >= kTween_Attach && state <= kTween_Flight && !UserReady()) {
        Reset(false);
        ReleaseEntities334();
        ReleaseEntities33C();
        ReleaseOwned(field_32C);
        tweenFlags |= kTween_UserLeft;
        SetState(0, kTween_Finish);
        return false;
    }
    if (!field_358)
        return true;
    UpdateUserFrame();
    if (!(tweenFlags & kTween_Aiming) && (state < kTween_Attach || state > kTween_Shoot + 1))
        return true;

    // Both sticks steer the aim (the left one mirrored in x).
    AppPlayer& pad = UserPlayer().Pad();
    float stick[2] = {-pad.GetAnalog(0) - pad.GetAnalog(2), pad.GetAnalog(1) + pad.GetAnalog(3)};
    stick[0] = ape::Clamp(stick[0], -1.0f, 1.0f);
    stick[1] = ape::Clamp(stick[1], -1.0f, 1.0f);
    if (g_game->settings.flags & GameSettings::kFlag_InvertCameraX)
        stick[0] = -stick[0];
    if (g_game->settings.flags & GameSettings::kFlag_InvertCameraY)
        stick[1] = -stick[1];

    // The user's frame laid flat.
    ape::Vec3 forward = userFrame.zAxis;
    forward.y = 0.0f;
    const ape::Matrix34 flat = UprightFrame(forward, userFrame.translation);

    if (tweenFlags & kTween_Aiming) {
        tween_220.Update(dt);
        if (field_32C) {
            aimSpeed[0] = aimSpeed[1] = 0.0f;
            aimAngles[0] = aimAngles[1] = 0.0f;
        } else {
            // A narrower view turns slower.
            const float zoomSlow =
                1.0f - ape::Saturate((float(g_tgtRangeCamFOVDefault) - cameraFov) * float(g_tgtRangeAimRotFOVScalar));
            for (int axis = 0; axis < 2; ++axis) {
                aimSpeed[axis] *= DampFactor(1.0f - g_tgtRangeAimRotFriction.At(axis), dt);
                const float accel = g_tgtRangeAimRotAccel.At(axis) * tween_220.value;
                aimSpeed[axis] += stick[axis] * std::fabs(stick[axis]) * accel * zoomSlow * dt;
                const float speedMax = g_tgtRangeAimRotSpeedMax.At(axis);
                aimSpeed[axis] = ape::Clamp(aimSpeed[axis], -speedMax, speedMax);
                const float wanted = aimAngles[axis] + aimSpeed[axis] * dt;
                aimAngles[axis] = ape::Clamp(wanted, aimAngleMin[axis], aimAngleMax[axis]);
                if (aimAngles[axis] != wanted)
                    aimSpeed[axis] = 0.0f;
            }
        }
    }

    // The aim frame, the camera behind it and the user turned along it.
    ape::Matrix34 aim = Turned(flat, aimAngles[1], aimAngles[0]);
    ape::Vec3 cameraPoint;
    ape::Matrix34TransformPoint(cameraPoint, TuningPoint(g_tgtRangeCamOffset), aim);
    aim.translation = cameraPoint;
    aimFrame = aim;
    aimFrame.translation = userFrame.translation;
    ape::Vec3 userForward = aim.zAxis;
    userForward.y = 0.0f;
    field_358->SetTransform(UprightFrame(userForward, userFrame.translation));
    if (cameraMode) {
        auto* fixed = static_cast<camera::FixedCameraMode*>(cameraMode);
        fixed->SetView(aim);
        fixed->fov = cameraFov;
    }

    float distance = float(g_tgtRangeRangeMax);
    bool onTarget = false;
    SweepLockOn(cameraPoint, aim.zAxis, distance, onTarget);
    auto* reticle = reticleHud ? static_cast<ape::ApeAnimScriptInstance*>(reticleHud->animScript) : nullptr;
    if (GetState(0) != kTween_Hold || !reticle || (tweenFlags & kTween_SimpleShot))
        return true;
    if (onTarget && !(tweenFlags & kTween_ReticleOnTarget)) {
        reticle->SetStateAndUpdate(kReticle_OnTarget);
        tweenFlags |= kTween_ReticleOnTarget;
    } else if (!onTarget && (tweenFlags & kTween_ReticleOnTarget)) {
        reticle->SetStateAndUpdate(kReticle_OffTarget);
        tweenFlags &= ~kTween_ReticleOnTarget;
    }
    return true;
}

// State 1: the user steps up to the range (attach clip), the aim starts at
// the placement, the range's fixed camera is pushed behind the user and,
// after Entity.TgtRange.ShowArrowDelay, the arrow prop shows. The aim
// state follows once the clip is done.
bool TargetRangeActor::UpdateAttach()
{
    if (FramesInState(0) == 0) {
        PlayUserClip(kClip_Attach, float(g_tgtRangeAttachSpeed), 0.0f, false);
        aimFrame = homeFrame;
        aimAngles[0] = aimAngles[1] = 0.0f;
        aimSpeed[0] = aimSpeed[1] = 0.0f;
        SetAiming(false, true);
        UpdateUserFrame();
        field_358->SetTransform(userFrame);

        camera = g_game->camera;
        ape::Matrix34 view = Turned(userFrame, aimAngles[1], aimAngles[0]);
        ape::Vec3 cameraPoint;
        ape::Matrix34TransformPoint(cameraPoint, TuningPoint(g_tgtRangeCamOffset), view);
        view.translation = cameraPoint;
        cameraFov = RestingFov();
        cameraMode = new camera::FixedCameraMode(camera, view, cameraFov, nullptr);
        camera->PushMode(-1.0f, cameraMode, false);
        stateData.propShown = false;
        SetInteractionFlag28(false);
    }
    if (TimeInState(0) >= float(g_tgtRangeShowArrowDelay) && !stateData.propShown) {
        StartUserPropScript();
        stateData.propShown = true;
    }
    if (UserClipDone()) {
        SetInteractionFlag28(true);
        SetState(0, kTween_Aim);
        return false;
    }
    return true;
}

// State 3: the user draws the bow while the button is held. The aim pitch
// eases toward the aim, the pad rumbles with the draw, the view narrows
// and the power meter fills from where it was. Let go between
// UnchargeThreshold and ChargePointOfNoReturn and the draw relaxes (4);
// once the draw clip is done the shot is held (5).
bool TargetRangeActor::UpdateDraw(float dt)
{
    GamePlayer& player = UserPlayer();
    if (FramesInState(0) == 0) {
        PlayUserClip(kClip_Draw, chargeTime, kBlend, false);
        SetTimeScale(kEvent_Draw, true);
        ShowReticleHud(true, false);
        ShowHud(true, true, true);
        tweenFlags &= ~kTween_ReticleOnTarget;
        stateData.aimPitch.Set(0.0f, AimPitch(), float(g_tgtRangeAimInterpCharge));
        stateData.savedMeter = player.meter;
        stateData.savedMeterRate = player.meterRate;
        player.meterRate = 0.0f;
    }
    stateData.aimPitch.target = AimPitch();
    stateData.aimPitch.Update(dt);
    field_1FC = stateData.aimPitch.current;

    const float charge = field_358->GetAnimElapsed(false, 0) / field_358->GetAnimDuration(0);
    const float rumble = charge * float(g_tgtRangeChargeRumbleStrength);
    GetAppRuntime().players[field_358->PlayerSlot()].Rumble(rumble, kBlend);

    if (tweenFlags & kTween_AimFov) {
        cameraFov = float(g_tgtRangeCamFOVAim);
    } else {
        const float k = (ape::FastCos(charge * kPi) - 1.0f) * -0.5f;
        cameraFov = (1.0f - k) * float(g_tgtRangeCamFOVDefault) + k * float(g_tgtRangeCamFOVAim);
    }
    if (stateData.savedMeter != player.meterMax)
        player.HoldMeter(stateData.savedMeter + charge * (player.meterMax - stateData.savedMeter));

    if (!FireHeld() && charge >= float(g_tgtRangeUnchargeThreshold) &&
        charge < float(g_tgtRangeChargePointOfNoReturn)) {
        player.meterRate = stateData.savedMeterRate;
        field_3C0 = rumble;
        field_3B8 = TimeInState(0);
        field_3C4 = cameraFov;
        SetState(0, kTween_Rearm);
        return false;
    }
    if (UserClipDone()) {
        player.meterRate = stateData.savedMeterRate;
        field_3C4 = cameraFov;
        SetState(0, kTween_Hold);
        return false;
    }
    return true;
}

// State 4: the draw relaxes back to the aim pose: the pitch eases to 0,
// the rumble and the view (over a quarter second) go back. Holding the
// button again starts a new draw.
bool TargetRangeActor::UpdateRearm(float dt)
{
    if (FramesInState(0) == 0) {
        PlayUserClip(kClip_AimIdle, float(g_tgtRangeAttachSpeed), kBlend, true);
        SetTimeScale(kEvent_Aim, true);
        field_358->SetTimeScale(kEvent_UserAim, false);
        stateData.aimPitch.Set(field_1FC, 0.0f, float(g_tgtRangeAimInterpUncharge));
        SetAiming(true, false);
        ShowReticleHud(false, false);
        ShowHud(false, true, false);
    }
    stateData.aimPitch.target = 0.0f;
    stateData.aimPitch.Update(dt);
    field_1FC = stateData.aimPitch.current;

    const float t = ape::Clamp(TimeInState(0) * 4.0f, 0.0f, 1.0f);
    if (field_3C0 > 0.0f)
        GetAppRuntime().players[field_358->PlayerSlot()].Rumble((1.0f - t) * field_3C0, kBlend);
    if (tweenFlags & kTween_AimFov) {
        cameraFov = float(g_tgtRangeCamFOVAim);
    } else {
        const float k = (ape::FastCos(t * kPi) - 1.0f) * -0.5f;
        cameraFov = (1.0f - k) * field_3C4 + k * float(g_tgtRangeCamFOVDefault);
    }
    if (FireHeld()) {
        field_3C0 = 0.0f;
        SetState(0, kTween_Draw);
        return false;
    }
    return true;
}

// State 5: the full draw is held; the user's aim layer follows the pitch
// (unless Entity.TgtRange.BoneModAimEnabled keeps it centred) and the pad
// rumbles. Letting go shoots (6).
bool TargetRangeActor::UpdateHold(float dt)
{
    components::AnimComponent* anim = UserAnim();
    if (FramesInState(0) == 0) {
        if (anim) {
            anim->PlayAnim(0.0f, kBlend, 0.0f, 0.0f, kClip_Hold, 0, false, -1);
            anim->PlayAdditiveAnim(kClip_HoldAim, 0, true);
        }
        stateData.aimPitch.Set(field_1FC, AimPitch(), float(g_tgtRangeAimInterp));
        SetTimeScale(kEvent_UserAim, true);
        SetReticlePartsVisible(true);
    }
    stateData.aimPitch.target = AimPitch();
    stateData.aimPitch.Update(dt);
    field_1FC = stateData.aimPitch.current;

    const float layerTime = ape::Clamp(field_1FC / kQuarterPi * 0.5f + 0.5f, 0.0f, 1.0f);
    if (anim)
        anim->SetLayerTime(bool(g_tgtRangeBoneModAimEnabled) ? 0.5f : layerTime, true, 0);
    GetAppRuntime().players[field_358->PlayerSlot()].Rumble(float(g_tgtRangeChargeRumbleStrength), kBlend);
    if (!FireHeld()) {
        SetState(0, kTween_Shoot);
        return false;
    }
    return true;
}

// State 6: the shot. A simple shot fires the arrow at once from FireFrame
// toward what the lock-on sweep finds along the camera's view and goes back
// to aiming; otherwise the release clip plays and after
// Entity.TgtRange.ReleaseDelay the flight starts (9).
bool TargetRangeActor::UpdateShoot()
{
    if (FramesInState(0) == 0) {
        ShowReticleHud(false, true);
        SetAiming(false, false);
        if (tweenFlags & kTween_SimpleShot) {
            const ape::Matrix34 fire = FireFrame();
            const ape::Matrix34& view = static_cast<camera::FixedCameraMode*>(cameraMode)->transform;
            float distance = float(g_tgtRangeRangeMax);
            bool onTarget = false;
            SweepLockOn(view.translation, view.zAxis, distance, onTarget);
            const ape::Vec3 aimPoint{view.translation.x + view.zAxis.x * distance,
                                     view.translation.y + view.zAxis.y * distance,
                                     view.translation.z + view.zAxis.z * distance, 0.0f};
            const ape::Vec3 toAim{aimPoint.x - fire.translation.x, aimPoint.y - fire.translation.y,
                                  aimPoint.z - fire.translation.z, 0.0f};
            const ape::Matrix34 shot = UprightFrame(toAim, fire.translation);
            const auto* arrowDef = static_cast<const PhysicalEntityDef*>(field_1F8);
            SpawnProjectile(arrowDef->field_DC, field_1F8, field_358, shot, shot.zAxis, field_358->GetRenderId(),
                            nullptr, nullptr, true);
            SetTimeScale(kEvent_Shot, true);
            ScaleUserPropTime();
            SetState(0, kTween_Rearm);
            return false;
        }
        PlayUserClip(kClip_Release, 1.0f, kBlend, false);
    }
    if (!(tweenFlags & kTween_SimpleShot) && TimeInState(0) >= float(g_tgtRangeReleaseDelay)) {
        SetState(0, kTween_Flight);
        return false;
    }
    return true;
}

// State 8: after a miss the camera drifts back for
// Entity.TgtRange.CamPauseTime, then the shot counts as failed.
bool TargetRangeActor::UpdateCameraPause(float dt)
{
    if (FramesInState(0) == 0) {
        PlayUserClip(kClip_AimIdle, float(g_tgtRangeAttachSpeed), 0.0f, true);
        SetAiming(false, true);
        field_1FC = 0.0f;
    }
    if (TimeInState(0) >= float(g_tgtRangeCamPauseTime)) {
        ResetFov();
        FailShot();
        return false;
    }
    auto* fixed = static_cast<camera::FixedCameraMode*>(cameraMode);
    ape::Matrix34 view = fixed->transform;
    const float back = dt * float(g_tgtRangeCamPauseSpeed);
    view.translation.x -= view.zAxis.x * back;
    view.translation.y -= view.zAxis.y * back;
    view.translation.z -= view.zAxis.z * back;
    fixed->SetView(view);
    return true;
}

// The arrow of the flight state: launched from the camera at
// Entity.TgtRange.ArrowStartOffset along the view, in collision layer 8,
// with the flight clock full, optionally trailing a dangling rope; the user
// hides and the range shows.
void TargetRangeActor::LaunchFlightArrow()
{
    ReleaseEntities334();
    const ape::Matrix34& view = static_cast<camera::FixedCameraMode*>(cameraMode)->transform;
    ape::Matrix34 launch = view;
    ape::Matrix34TransformPoint(launch.translation, TuningPoint(g_tgtRangeArrowStartOffset), view);
    const auto* arrowDef = static_cast<const PhysicalEntityDef*>(field_1F8);
    field_32C = SpawnProjectile(arrowDef->field_DC, field_1F8, field_358, launch, launch.zAxis,
                                field_358->GetRenderId(), nullptr, nullptr, true);
    if (field_32C) {
        field_32C->AddRef();
        RigidBodySetFilterInfo(static_cast<PhysicalEntity*>(field_32C)->body, physics::CalcFilterInfo(8, 0, 0, 0));
    }
    flightAimVelocity[0] = flightAimVelocity[1] = 0.0f;
    flightAimAccel[0] = flightAimAccel[1] = 0.0f;
    field_270[0] = field_270[1] = 0;
    flightTimeLeft = flightDuration;
    SetInteractionFlag28(false);

    if ((tweenFlags & kTween_Dangling) && field_328 && field_32C) {
        const auto* tweenDef = static_cast<const TargetRangeActorDef*>(def);
        field_338 = SpawnRopePiece(field_328, uint32_t(int(g_tgtRangeFlightDanglingSegments)), transform,
                                   field_32C->object, nullptr, tweenDef->ropeOffset, tweenDef->field_170);
        if (auto* rope = static_cast<RopeEntity*>(field_338)) {
            rope->SetNoGravity(false);
            rope->SetRopeObjectVisible(false);
            rope->SetStartPinned(false);
            rope->SetSegmentsSlot13(uint8_t(int(g_tgtRangeFlightRopeAlpha)), true);
            rope->SetSharedObject(true);
        }
    }
    field_358->SetVisible(false, true, true, true);
    SetUserObjectVisible(false);
    SetAiming(false, true);
    SetTimeScale(kEvent_Flight, true);
}

// State 9: the player steers the arrow. The flight clock drains the user's
// power meter; when it runs out the shot fails. While the arrow flies the
// sticks bend its velocity sideways and up (with friction and a speed
// limit), a dangling rope is pushed along and the camera chases the arrow
// (pulled in front of walls). Once it lands, LandArrow decides.
bool TargetRangeActor::UpdateFlight(float dt)
{
    if (FramesInState(0) == 0)
        LaunchFlightArrow();
    SetVisible(true, true, true, true);
    if (!field_32C) {
        field_1FC = 0.0f;
        SetState(0, kTween_Rearm);
        return false;
    }

    GamePlayer& player = UserPlayer();
    flightTimeLeft -= dt;
    player.HoldMeter(player.meterMax * (flightDuration > 0.0f ? flightTimeLeft / flightDuration : 1.0f));
    if (flightTimeLeft <= 0.0f) {
        SignalFail();
        SetInteractionFlag28(true);
        ReleaseOwned(field_32C);
        ReleaseEntities334();
        ShowHud(false, true, false);
        field_1FC = 0.0f;
        SetState(0, kTween_Rearm);
        return false;
    }

    auto* arrow = static_cast<ScriptedEntity*>(field_32C);
    if (!arrow->IsAlive() || arrow->IsDead())
        return LandArrow();

    AppPlayer& pad = player.Pad();
    float steerX = ape::Clamp(pad.GetAnalog(0) + pad.GetAnalog(2), -1.0f, 1.0f);
    float steerY = ape::Clamp(pad.GetAnalog(1) + pad.GetAnalog(3), -1.0f, 1.0f);
    if (g_game->settings.flags & GameSettings::kFlag_InvertCameraX)
        steerX = -steerX;
    if (g_game->settings.flags & GameSettings::kFlag_InvertCameraY)
        steerY = -steerY;

    // The chase camera: Flight.CamOffset in the arrow's frame turned by
    // Flight.CamRotation, kept in front of anything between it and the arrow.
    const ape::Matrix34 arrowFrame = arrow->transform;
    const float* camRotation = g_tgtRangeFlightCamRotation.Get();
    ape::Quat rotation;
    ape::QuatFromEuler(camRotation[0] * kDegToRad, camRotation[1] * kDegToRad, camRotation[2] * kDegToRad, rotation);
    ape::Matrix34 view;
    ape::Matrix34FromQuat(view, rotation, ape::world::kWorldZero);
    ape::Matrix34 chase = arrowFrame;
    chase.translation = ape::world::kWorldZero;
    ape::Matrix34NormalizeAxes(chase);
    ape::Vec3 cameraPoint = TuningPoint(g_tgtRangeFlightCamOffset);
    ape::Matrix34TransformPointInPlace(cameraPoint, chase);
    cameraPoint.x += arrowFrame.translation.x;
    cameraPoint.y += arrowFrame.translation.y;
    cameraPoint.z += arrowFrame.translation.z;
    ape::Matrix34PreMultiply(chase, view);
    physics::RayHit hit;
    if (physics::CastRayClosest(arrowFrame.translation, cameraPoint, physics::CalcFilterInfo(0x10, 0, 0, 0), hit)) {
        cameraPoint = {arrowFrame.translation.x + (cameraPoint.x - arrowFrame.translation.x) * hit.fraction,
                       arrowFrame.translation.y + (cameraPoint.y - arrowFrame.translation.y) * hit.fraction,
                       arrowFrame.translation.z + (cameraPoint.z - arrowFrame.translation.z) * hit.fraction, 0.0f};
    }
    chase.translation = cameraPoint;

    // Steering.
    const float friction = 1.0f - float(g_tgtRangeFlightAimFriction) * dt;
    flightAimVelocity[0] *= friction;
    flightAimVelocity[1] *= friction;
    const float accel = float(g_tgtRangeFlightAimAccel) * dt;
    flightAimAccel[0] = accel * steerX;
    flightAimAccel[1] = -accel * steerY;
    const float speedMax = float(g_tgtRangeFlightAimVelocity);
    flightAimVelocity[0] = ape::Clamp(flightAimVelocity[0] + flightAimAccel[0], -speedMax, speedMax);
    flightAimVelocity[1] = ape::Clamp(flightAimVelocity[1] + flightAimAccel[1], -speedMax, speedMax);

    const ape::Vec3 velocity = arrow->GetVelocity();
    const ape::Vec3 up{0.0f, 1.0f, 0.0f, 0.0f};
    const ape::Vec3 side = Cross(Normalized(velocity), up);
    arrow->SetVelocity({velocity.x + side.x * flightAimVelocity[0] + up.x * flightAimVelocity[1],
                        velocity.y + side.y * flightAimVelocity[0] + up.y * flightAimVelocity[1],
                        velocity.z + side.z * flightAimVelocity[0] + up.z * flightAimVelocity[1], 0.0f});
    if (field_338)
        static_cast<RopeEntity*>(field_338)->PushSegment({flightAimVelocity[0], -flightAimVelocity[1], 0.0f, 0.0f},
                                                         0.5f);

    auto* fixed = static_cast<camera::FixedCameraMode*>(cameraMode);
    fixed->SetView(chase);
    fixed->fov = float(g_tgtRangeCamFOVDefault);
    return true;
}

// The arrow has landed. On the target (the hit entity named field_348) a
// stuck arrow (names[7]) is left where it hit (stuck in the hit object's
// parent), and a rope runs from the range to it; nearby hit markers start
// script names[5]. Listed props play their hit script. Then the flying
// arrow and its dangling rope go; a target hit ends the session (10), a
// miss pauses the camera (8, with kTween_KeepEntity) or fails.
bool TargetRangeActor::LandArrow()
{
    auto* arrow = static_cast<PhysicalEntity*>(field_32C);
    const int stage = arrow->contactStage;
    if (stage == 4)   // NOTE: a stage the PhysicalEntity port does not name
        SetTimeScale(kEvent_ArrowStuck, true);
    else
        SetTimeScale(kEvent_ArrowLanded, true);

    const bool onTarget = stage != 0 && field_348 && arrow->HitEntityName() == field_348;
    if (onTarget) {
        StringRopeToArrow(*arrow);
        GetAppRuntime().players[field_358->PlayerSlot()].Rumble(float(g_tgtRangeSuccessRumbleStrength),
                                                               float(g_tgtRangeSuccessRumbleTime));
        PostToListeners(this, kMsgKey_Tween, kMsg_TargetHit, 0);
    } else if (Entity* hit = arrow->hitEntity) {
        const uint32_t name = hit->DefNameHash();
        if (std::find(std::begin(kPropHitDefs), std::end(kPropHitDefs), name) != std::end(kPropHitDefs)) {
            if (ape::ApeAnimScriptInstance* script = StartObjectScript(kScript_PropHit, nullptr, 0, true))
                SetScriptMatrix(script, kVar_HitFrame, arrow->transform);
        }
    }

    if (!(tweenFlags & kTween_KeepEntity))
        ResetFov();
    if (ape::world::ApeObj* object = arrow->object) {
        if (ape::world::ApeObj* parent = object->GetParent())
            parent->DetachChild(object);
    }
    arrow->Release(false);
    field_32C = nullptr;
    if (field_338) {
        field_338->Release(true);
        field_338 = nullptr;
    }
    ShowHud(false, true, false);

    if (onTarget) {
        tweenFlags |= kTween_Succeeded;
        SetState(0, kTween_Finish);
    } else if (tweenFlags & kTween_KeepEntity) {
        SetState(0, kTween_CameraPause);
    } else {
        FailShot();
    }
    return false;
}

// @func 0x00755E4C TargetRangeActor::SetScriptMatrix
// The script's matrix variable `var`, if it has one, takes `value`.
void TargetRangeActor::SetScriptMatrix(ape::ApeAnimScriptInstance* script, uint32_t var, const ape::Matrix34& value)
{
    ape::ApeAnimScriptVar* found = script->FindVar(var);
    if (found && found->GetType() == ape::AnimScriptVarType::Matrix)
        static_cast<ape::ApeAnimScriptMatrixVar*>(found)->SetMatrix(value);
}

void TargetRangeActor::StringRopeToArrow(PhysicalEntity& arrow)
{
    const auto* tweenDef = static_cast<const TargetRangeActorDef*>(def);
    const auto* ropeDef = static_cast<const EntityDefRope*>(field_324);

    // Enough segments to reach the arrow. NOTE: the console divides by the
    // rope definition's +0xE4 times +0xEC.
    const ape::Vec3 toArrow{arrow.Position().x - Position().x, arrow.Position().y - Position().y,
                            arrow.Position().z - Position().z, 0.0f};
    const float length = std::sqrt(Dot(toArrow, toArrow));
    ropeSegmentCount = uint32_t(std::max(1, int(length / (ropeDef->segmentLength * ropeDef->tension) + 0.5f)));

    EntityDef* stuckDef = FindEntityDef(field_390[3] ? field_390[3] : kDefaultArrowDef);
    if (!stuckDef)
        return;
    if (field_330)
        ReleaseEntity330();

    // The stuck arrow points from the range to the hit, sunk in by
    // Entity.TgtRange.ArrowPenetration.
    ape::Matrix34 stuck = UprightFrame(toArrow, arrow.Position());
    ape::Matrix34TransformPoint(stuck.translation, {0.0f, 0.0f, float(g_tgtRangeArrowPenetration), 0.0f}, stuck);
    EntityPlacement placement(ape::TempFormat("%sArrow", GetDebugName()), stuckDef, nullptr, stuck,
                              ape::world::kWorldUnitScale, true, false, 0);
    field_330 = stuckDef->Spawn(&placement);
    if (!field_330)
        return;
    field_330->AddRef();
    field_330->SetVisible(true, true, true, true);

    // Stuck in what the arrow hit (in the hit object's parent).
    Entity* hit = arrow.hitEntity;
    ape::world::ApeObj* holder = hit && hit->object ? hit->object->GetParent() : nullptr;
    if (holder) {
        ape::Matrix34 toLocal;
        ape::Matrix34InverseRigid(toLocal, holder->GetWorld());
        ape::Matrix34 local = toLocal;
        ape::Matrix34PreMultiply(local, stuck);
        holder->AttachChild(field_330->object, -1);
        field_330->object->SetLocalTransform(local);
    }

    // The rope ends at the stuck arrow's rope bone (else the definition's end offset).
    ape::Vec3 endOffset = tweenDef->field_170;
    if (field_330->FindBone(kBone_RopeEnd) != -1) {
        const ape::Matrix34 bone = field_330->BoneTransform(field_330->FindBone(kBone_RopeEnd), true, true);
        const ape::Vec3& origin = field_330->object->GetWorld().translation;
        endOffset = {bone.translation.x - origin.x, bone.translation.y - origin.y, bone.translation.z - origin.z, 0.0f};
    }
    field_334 = SpawnRopePiece(field_324, ropeSegmentCount, transform, field_330->object, object,
                               tweenDef->ropeOffset, endOffset);
    if (auto* rope = static_cast<RopeEntity*>(field_334)) {
        rope->SetNoGravity(false);
        rope->SetRopeObjectVisible(true);
        rope->SetSharedObject(true);
    }
    tweenFlags |= kTween_RopeShown;
    if (field_390[0])
        StartObjectScript(field_390[0], components::WorldObjectScriptRef(object), 0, true);

    // A hit marker ("<hit object's definition>Arrow") within field_3D0 of
    // the arrow's line starts script names[5] at the stuck arrow.
    if (field_3D0 == 0.0f || !field_390[1] || !hit || !hit->object)
        return;
    const char* markerName = ape::TempFormat("%sArrow", hit->object->GetDef()->GetName());
    ape::world::ApeObj* marker = FindInHierarchy(hit->object, ape::HashNameNoCase(markerName));
    if (!marker)
        return;
    const ape::Matrix34& arrowFrame = field_330->transform;
    ape::Vec3 tail;
    ape::Matrix34TransformPoint(tail, {0.0f, 0.0f, -50.0f, 0.0f}, arrowFrame);
    const ape::Vec3& centre = marker->GetWorld().translation;
    const ape::Vec3 fromCentre{tail.x - centre.x, tail.y - centre.y, tail.z - centre.z, 0.0f};
    const float outside = Dot(fromCentre, fromCentre) - field_3D0 * field_3D0;
    const float along = Dot(arrowFrame.zAxis, fromCentre);
    if (outside > 0.0f && along < 0.0f && along * along >= outside) {
        if (ape::ApeAnimScriptInstance* script = StartObjectScript(field_390[1], components::WorldObjectScriptRef(object), 0, true))
            SetScriptMatrix(script, kVar_HitFrame, field_330->transform);
    }
}

// State 10: the session ends. The camera leaves and the props go; after a
// target hit the user plays the detach clip (unless it broke off), else
// the rumble stops and the arrow and rope go. The user is held at its
// frame until the clip is done (or it is no longer ready), then let go:
// the range offers itself again (state 0).
bool TargetRangeActor::UpdateFinish()
{
    if (FramesInState(0) == 0) {
        SetAiming(false, true);
        SetInteractionFlag28(false);
        ShowReticleHud(false, true);
        ShowHud(false, true, false);
        ReleaseCamera();
        SetTimeScale(kEvent_Finish, true);
        ReleaseUserProp();
        if (!(tweenFlags & kTween_Succeeded)) {
            GetAppRuntime().players[0].Rumble(0.0f, 0.0f);
            ReleaseEntities334();
            ReleaseOwned(field_32C);
            field_32C = nullptr;
        }
        if (!(tweenFlags & kTween_UserLeft) && field_358)
            PlayUserClip(kClip_Detach, 1.0f, kBlend, false);
        SetAiming(false, false);
    }

    bool userDone = false;
    if (field_358 && !field_358->IsAlive()) {
        TakeUser(nullptr);
        field_358 = nullptr;
        userDone = true;
    } else if (field_358) {
        ape::Matrix34 held = field_358->transform;
        held.translation = userFrame.translation;
        field_358->SetTransform(held);
        if (UserClipDone()) {
            static_cast<Character*>(field_358)->LeaveInteractState();
            userDone = true;
        }
    }
    const bool finished = (tweenFlags & kTween_UserLeft) || (field_358 && !UserReady()) || userDone;
    if (!finished)
        return true;

    if (tweenFlags & kTween_Succeeded) {
        auto* interaction = static_cast<InteractionComponent*>(EntityInteraction(this));   // never null here
        interaction->Withdraw();
        interaction->ClearUser();
        tweenFlags &= ~kTween_Succeeded;
    }
    TakeUser(nullptr);
    SetInteractionFlag28(true);
    SetState(0, kTween_Idle);
    return false;
}

} // namespace entity
} // namespace sly

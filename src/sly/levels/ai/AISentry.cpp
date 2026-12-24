// openTIT - Sentry behaviour (vtable 0x00B0E750).
#include "sly/levels/ai/AIBehaviours.h"

#include "sly/levels/ai/AIComponent.h"
#include "ape/core/ApeString.h"
#include "sly/levels/ai/AIHooks.h"
#include "sly/levels/ai/AIProxyPoints.h"
#include "sly/levels/LevelServices.h"
#include "sly/game/WorldInterface.h"
#include "sly/entity/Character.h"
#include "sly/entity/Entity.h"
#include "sly/entity/GameCamera.h"
#include "sly/camera/CameraModes.h"
#include "sly/game/GameEvent.h"
#include "sly/game/SlyGame.h"

#include <cmath>

namespace sly {
namespace levels {
namespace ai {

namespace {

constexpr uint32_t kGroup_Enemies = ape::NameHash("Enemies");
constexpr uint32_t kGroup_Sentries = ape::NameHash("ScriptedPath");  // the behaviour's own type hash
constexpr uint32_t kEvent_SentryHit = ape::NameHash("TargetDetected");  // NOTE: event name unknown
constexpr uint32_t kSentryDefault144 = ape::NameHash("Walk");  // NOTE: meaning unknown
constexpr int kState_Idle = 0;
constexpr int kState_MoveToPoint = 1;
constexpr int kState_Formation = 2;
constexpr int kState_Investigate = 3;
constexpr int kState_Hit = 4;
constexpr int kState_AfterAlert = 5;

constexpr uint32_t kClip_Alerted = ape::NameHash("VisualDetection");  // NOTE: clip names unknown
constexpr uint32_t kClip_AudioDetection = ape::NameHash("AudioDetection");

// Messages (NOTE: names unknown; grouped by what the sentry does with them).
constexpr uint32_t kMsg_AlarmA = ape::NameHash("MeleeHit");
constexpr uint32_t kMsg_BlastHit = ape::NameHash("BlastHit");
constexpr uint32_t kMsg_AlarmC = 0x61F07A50u;
constexpr uint32_t kMsg_SetReceiver = ape::NameHash("Following");
constexpr uint32_t kMsg_VisionOff = ape::NameHash("DisableVision");
constexpr uint32_t kMsg_VisionOn = ape::NameHash("EnableVision");
constexpr uint32_t kMsg_EscalateOn = 0x2AB6986Cu;
constexpr uint32_t kMsg_EscalateOff = 0x0E546CEEu;
constexpr uint32_t kMsg_NoiseA = ape::NameHash("BombAlert");
constexpr uint32_t kMsg_NoiseB = ape::NameHash("AudioAlert");
constexpr uint32_t kMsg_NoiseLoud = 0x39EE3E3Au;     // heard at any height
constexpr uint32_t kMsg_PlayerCaught = 0x9A986484u;

// Takes control away from a caught player: a character's controller is
// switched off and reset, a vehicle disabled.
void FreezePlayer(Entity* player)
{
    if (player->HasTypeBit(3)) {
        if (entity::EntityComponent* controller = static_cast<entity::Character*>(player)->controller) {
            controller->SetOption(false);
            controller->ResetState();
        }
    } else if (EntityHoldsAttention(player)) {
        VehicleSetEnabled(player, false);
    }
}

} // namespace

// @func 0x0003C990 SentryAI::OnMessage
void SentryAI::OnMessage(const entity::EntityMessage& msg)
{
    switch (msg.id) {
    case kMsg_AlarmA:
    case kMsg_BlastHit:
    case kMsg_AlarmC:
    case kEvent_SentryHit:
        if (state != kState_Hit)
            SetState(kState_Hit);
        return;
    case kMsg_SetReceiver:
        if (!alertReceiver)
            alertReceiver = msg.sender;
        return;
    case kMsg_VisionOff:
        visionEnabled = 0;
        return;
    case kMsg_VisionOn:
        visionEnabled = 1;
        return;
    case kMsg_EscalateOn:
        noiseRaisesAlarm = 1;
        return;
    case kMsg_EscalateOff:
        noiseRaisesAlarm = 0;
        return;
    case kMsg_NoiseA:
    case kMsg_NoiseB:
    case kMsg_NoiseLoud: {
        const float radius = PropFloat(settings, AIProp::Sentry_AudioAlertRadius);
        if (!PropBool(settings, AIProp::Sentry_Awareness) || !(radius > 0.0f) || AITargetingSuppressed())
            return;
        if (state == kState_AfterAlert || state == kState_Hit)
            return;
        const ape::Vec3& source = msg.sender->transform.translation;
        const ape::Vec3& self = transform.translation;
        const float dy = source.y - self.y;
        if (msg.id != kMsg_NoiseLoud && !(dy > PropFloat(settings, AIProp::Sentry_AudioAlertHeightMin) &&
                                          dy < PropFloat(settings, AIProp::Sentry_AudioAlertHeightMax)))
            return;
        const float dx = source.x - self.x, dz = source.z - self.z;
        if (!(dz * dz + dx * dx + 0.0f < radius * radius))
            return;
        noisePosition = source;
        if (state != kState_Investigate)
            SetState(kState_Investigate);
        else if (PropBool(settings, AIProp::Sentry_AudioAlertWhileALertFail) && noiseRaisesAlarm)
            SetState(kState_Hit);   // a second noise while investigating raises the alarm
        return;
    }
    case kMsg_PlayerCaught: {
        Entity* player = PlayerCharacter();
        if (player)
            FreezePlayer(player);
        // The default camera turns to show the sentry.
        entity::GameCamera* camera = g_game ? g_game->camera : nullptr;
        camera::CameraMode* mode = camera ? camera->TopMode() : nullptr;
        if (mode && mode->GetType() == camera::kCamMode_Default && player) {
            const ape::Vec3& self = transform.translation;
            const ape::Vec3& other = player->transform.translation;
            const ape::Vec3 toSentry{ self.x - other.x, self.y - other.y, self.z - other.z, 0.0f };
            static_cast<camera::DefaultCameraMode*>(mode)->TurnToward(toSentry);
        }
        if (state != kState_Hit)
            GameStateNotify();
        return;
    }
    default:
        AIController::OnMessage(msg);
        return;
    }
}

// @func 0x0003D0D8 SentryAI::ChooseState
void SentryAI::ChooseState()
{
    if (state == kState_Hit) {
        SetState(kState_AfterAlert);
        return;
    }
    if (state == kState_AfterAlert)
        return;
    if (state == kState_MoveToPoint) {
        // Walking a patrol: once inside the leash of the current point, go on
        // to the next one.
        const ape::Vec3& home = homePosition;
        const ape::Vec3& self = transform.translation;
        const float dx = home.x - self.x, dy = home.y - self.y, dz = home.z - self.z;
        if (!(flags0 & kF0_Leashed) || !(leashRadius > 0.0f) ||
            leashRadius * leashRadius <= dz * dz + dx * dx + dy * dy) {
            CharacterResetClipLoops(characterComp);
            return;
        }
        AdvancePatrol();
        if (!proxyPoint)
            return;
        homePosition = InstancePosition(proxyPoint->object);
        if ((flags0 & kF0_NavMoving) && navAgent) {
            NavAgentRequestGoal(navAgent, homePosition);
            homePosition = NavAgentGoal(navAgent);
        }
        return;
    }
    // Idle states repeat their clip; others return to the default state.
    if (state == field_1C) {
        if (CharacterClipFinished(characterComp)) {
            settled = 1;
            PlayClip(currentClip);
        }
    } else {
        SetState(field_1C);
    }
}

// @func 0x0003D350 SentryAI::EnterState
void SentryAI::EnterState()
{
    AIController::EnterState();
    switch (state) {
    case kState_Hit: {
        GameEvent alert;
        InitEvent03(alert, AsWorldObject(entity), 0, 0, 0);
        GameWorldPostEvent(0, alert);
        if (Entity* player = PlayerCharacter()) {
            // Face the player at once.
            const ape::Vec3& other = player->transform.translation;
            facing = { other.x - transform.translation.x, other.y - transform.translation.y,
                       other.z - transform.translation.z, 0.0f };
            if (!(flags1 & kF1_FreeFacing) && ((flags1 & kF1_FlatFacing) || !CanPitch()))
                facing.y = 0.0f;
            turnRate = 360.0f;
            const float inv = 1.0f / std::sqrt(facing.z * facing.z + facing.x * facing.x + facing.y * facing.y);
            facing = { facing.x * inv, facing.y * inv, facing.z * inv, 0.0f };
        }
        PlayClip(kClip_Alerted);
        break;
    }
    case kState_Investigate:
        PlayClip(kClip_AudioDetection);
        break;
    case kState_Formation:
        PlayClip(idleClip);
        break;
    case kState_MoveToPoint:
        BeginMove();
        PlayClip(moveClip);
        break;
    case kState_Idle:
        if (CharacterHasClip(characterComp, idleClip))
            PlayClip(idleClip);
        break;
    default:
        break;
    }
}

// @func 0x0003D7C8 SentryAI::UpdateState
void SentryAI::UpdateState(float dt)
{
    stateTime += dt;
    if (state != kState_Formation || !alertReceiver)
        return;

    // Keep the formation slot next to the alert receiver; while the
    // receiver's own controller is leashed the sentry does not settle.
    bool maySettle = true;
    if (auto* leader = dynamic_cast<AIController*>(alertReceiver->listener))
        if (leader->flags0 & kF0_Leashed)
            maySettle = false;
    const ape::Vec3 offset = PropVec3(settings, AIProp::Sentry_FormationOffset);
    const ape::Matrix34& frame = alertReceiver->transform;
    const ape::Vec3 slot{ frame.xAxis.x * offset.x + frame.yAxis.x * offset.y + frame.zAxis.x * offset.z + frame.translation.x,
                          frame.xAxis.y * offset.x + frame.yAxis.y * offset.y + frame.zAxis.y * offset.z + frame.translation.y,
                          frame.xAxis.z * offset.x + frame.yAxis.z * offset.y + frame.zAxis.z * offset.z + frame.translation.z,
                          0.0f };
    const ape::Vec3 goal = NavSnapPoint(slot);
    const float dx = goal.x - transform.translation.x;
    const float dz = goal.z - transform.translation.z;
    const float dist = std::sqrt(dx * dx + 0.0f + dz * dz);
    const ape::Vec3 leaderForward = frame.zAxis;
    homePosition = goal;
    if ((flags0 & kF0_NavMoving) && navAgent) {
        NavAgentRequestGoal(navAgent, goal);
        homePosition = NavAgentGoal(navAgent);
    }

    float speed = 1.0f;
    const bool behind = dx * leaderForward.x + 0.0f * leaderForward.y + dz * leaderForward.z > 0.0f;
    if (dist > 2.0f || (dist > 1.0f && behind)) {
        // Catch up, faster the further away (up to twice the normal speed).
        if (dist > 2.0f)
            speed = std::min(dist * 0.5f, 2.0f);
        if (currentClip != moveClip) {
            BeginMove();
            const uint32_t clip = moveClip;
            if (CharacterPlayClip(characterComp, clip))
                currentClip = clip;
        }
    } else if (dist < 0.5f && maySettle) {
        // In place: stop, idle and face the way the receiver faces.
        if (currentClip != idleClip) {
            flags0 &= static_cast<uint8_t>(~(kF0_Leashed | kF0_NavMoving));
            const uint32_t clip = idleClip;
            if (CharacterPlayClip(characterComp, clip))
                currentClip = clip;
        }
        facing = leaderForward;
        if (!(flags1 & kF1_FreeFacing) && ((flags1 & kF1_FlatFacing) || !CanPitch()))
            facing.y = 0.0f;
        const float inv = 1.0f / std::sqrt(facing.y * facing.y + facing.x * facing.x + facing.z * facing.z);
        facing = { facing.x * inv, facing.y * inv, facing.z * inv, 0.0f };
    } else if (dist < 1.0f) {
        speed = dist;   // slow down on the way in
    }
    // The walk is scaled through the entity's root motion.
    entity->rootMotionScale = { speed, speed, speed, 0.0f };
    entity->rootMotionWeight = 1.0f;
    entity->flags2 |= entity::kEnt2_RootMotionDamped;
}

// @func 0x0003C090 SentryAI::Attach
void SentryAI::Attach(Entity* newEntity)
{
    auto* component = static_cast<AIComponent*>(newEntity->GetComponent0D());
    settings = component ? component->GetSettings() : nullptr;
    AIController::Attach(newEntity);
    noiseRaisesAlarm = 0;
    flags0 &= static_cast<uint8_t>(~kF0_PatrolReverse);
    visionEnabled = 1;
    AddToListenerGroup(entity, kGroup_Enemies, true);
    AddToListenerGroup(entity, kGroup_Sentries, true);
    CreateNavAgent();
    alertReceiver = nullptr;
    settled = 0;
    idleClip = PropHash(settings, AIProp::Sentry_IdleAnimClip);
    moveClip = kSentryDefault144;
    field_1C = 0;
    SetState(0);
}

// @func 0x0003C1BC SentryAI::Update
void SentryAI::Update(float dt)
{
    if (!(entity->flags & (0x40u | 0x20u)))
        AIController::Update(dt);
}

// @func 0x0003CF00 SentryAI::OnDamaged
void SentryAI::OnDamaged(float amount, uint32_t kind, const AIDamageInfo* info)
{
    (void)kind;
    if (amount > 0.0f && (info->flags & 0x1000u)) {
        SetState(kState_Hit);
        if (alertReceiver)
            SendGameEvent(entity, alertReceiver, kEvent_SentryHit, 0, true);
    }
}

// @func 0x0003CFB0 SentryAI::GravitySpeed
float SentryAI::GravitySpeed()
{
    const bool supported = character && (character->classBits & 0x4000u);
    if (!supported && BodyMotionType(body) != 1)
        return -10.0f;
    return 0.0f;
}

// @func 0x0003D000 SentryAI::CanBeSneakedUpOn
bool SentryAI::CanBeSneakedUpOn()
{
    if (!PropBool(settings, AIProp::Sentry_SneakAllowed))
        return false;
    return !(flags0 & kF0_Bit0);
}

// @func 0x0003D044 SentryAI::IsSettled
bool SentryAI::IsSettled()
{
    return state != 0 || settled != 0;
}

// @func 0x0003D068 SentryAI::ShouldApplyGravity
bool SentryAI::ShouldApplyGravity(const ape::Vec3& velocity)
{
    if (PropBool(settings, AIProp::Sentry_AlwaysApplyGravity))
        return true;
    return velocity.y < 1e-05f;
}

// @func 0x0003DE48 SentryAI::ExitState
void SentryAI::ExitState()
{
    visionEnabled = 1;
    settled = 0;
    if (state == 1 || state == 2)
        flags0 &= static_cast<uint8_t>(~(kF0_Leashed | kF0_NavMoving));
    else if (state == 3)
        noiseRaisesAlarm = 0;
    else if (state == 4)
        GameStateNotify();
}

// @func 0x0003DC98 SentryAI::UpdateMovement
void SentryAI::UpdateMovement(float dt)
{
    AIController::UpdateMovement(dt);
    if (!PropBool(settings, AIProp::Sentry_OrientToTerrain) || !body || !BodyIsEnabled(body) ||
        BodyMotionType(body) != 1)
        return;
    const ape::Vec3 ground = BodyGroundNormal(body);
    if (ground.y <= 0.5f)
        return;
    // Lean the up axis a tenth of the way towards the ground normal and
    // rebuild the other two axes around it.
    ape::Matrix34& m = transform;
    const ape::Vec3 up = {m.yAxis.x * 0.9f + ground.x * 0.1f, m.yAxis.y * 0.9f + ground.y * 0.1f,
                          m.yAxis.z * 0.9f + ground.z * 0.1f, 0.0f};
    ape::Vec3 x = {up.y * m.zAxis.z - up.z * m.zAxis.y, up.z * m.zAxis.x - up.x * m.zAxis.z,
                   up.x * m.zAxis.y - up.y * m.zAxis.x, 0.0f};
    m.yAxis = up;
    const float xInv = 1.0f / std::sqrt(x.z * x.z + x.x * x.x + x.y * x.y);
    x = {x.x * xInv, x.y * xInv, x.z * xInv, 0.0f};
    m.xAxis = x;
    const ape::Vec3 z = {x.y * up.z - x.z * up.y, x.z * up.x - x.x * up.z, x.x * up.y - x.y * up.x, 0.0f};
    const float zInv = 1.0f / std::sqrt(z.z * z.z + z.x * z.x + z.y * z.y);
    m.zAxis = {z.x * zInv, z.y * zInv, z.z * zInv, 0.0f};
}

// @func 0x0003DED8 SentryAI::OnProxyPointReached
void SentryAI::OnProxyPointReached()
{
    const PropertyBlock* props =
        proxyPoint ? static_cast<const PropertyBlock*>(proxyPoint->properties) : nullptr;
    const char* anim = PropString(props, AIProp::ProxyPt_Anim);
    if (anim && anim[0] != '\0') {
        SetState(0);
        PlayClip(ape::HashNameNoCase(anim));
    }
    AIController::OnProxyPointReached();
}

} // namespace ai
} // namespace levels
} // namespace sly

namespace sly {
namespace levels {
namespace ai {

// @func 0x0003C208 SentryAI::UpdateTargetInfo
// NOTE: the console builds the horizontal view axes with the cylinder's y
// offset as their y component before normalising them; kept.
void SentryAI::UpdateTargetInfo(float dt)
{
    (void)dt;
    constexpr int kState_Alerted = 4;
    constexpr int kState_Attacking = 5;
    constexpr uint32_t kEvent_Spotted = ape::NameHash("TargetDetected");
    const float radius = PropFloat(settings, AIProp::Sentry_DetectionCylinderRadius);
    const float height = PropFloat(settings, AIProp::Sentry_DetectionCylinderHeight);
    const float yOffset = PropFloat(settings, AIProp::Sentry_DetectionCylinderYOffset);
    Entity* player = PlayerCharacter();
    if (!player || !player->HasTypeBit(1))
        return;
    if (!PropBool(settings, AIProp::Sentry_Awareness) || AITargetingSuppressed() || CrittersMayNotCharge())
        return;

    const ape::Vec3 playerPos = player->transform.translation;
    const ape::Vec3& base = transform.translation;
    bool detected = false;
    float dy = playerPos.y - (base.y + yOffset);
    if (dy >= 0.0f && dy <= height) {
        if (flags1 & kF1_FlatFacing)
            dy = 0.0f;
        const float dx = playerPos.x - base.x;
        const float dz = playerPos.z - base.z;
        detected = dx * dx + dz * dz + dy * dy < radius * radius;
    }
    if (!detected && visionEnabled) {
        const ape::Matrix34 bone =
            entity->BoneTransformByName(PropHash(settings, AIProp::Sentry_VisionAttachBone), true, true);
        ape::Vec3 side = bone.xAxis;
        ape::Vec3 ahead = bone.zAxis;
        if (!(flags0 & kF0_NavMoving)) {
            side = transform.xAxis;
            ahead = transform.zAxis;
        }
        auto flatten = [yOffset](const ape::Vec3& v) {
            const float inv = 1.0f / std::sqrt(v.x * v.x + yOffset * yOffset + v.z * v.z);
            return ape::Vec3{v.x * inv, yOffset * inv, v.z * inv, 0.0f};
        };
        ape::Matrix34 eye;
        eye.xAxis = flatten(side);
        eye.yAxis = ape::Vec3{0.0f, 1.0f, 0.0f, 0.0f};
        eye.zAxis = flatten(ahead);
        eye.translation = bone.translation;
        if (InVisionCone(eye, playerPos, PropFloat(settings, AIProp::Sentry_VisionDistance),
                         PropFloat(settings, AIProp::Sentry_VisionHeightMin),
                         PropFloat(settings, AIProp::Sentry_VisionHeightMax),
                         PropFloat(settings, AIProp::Sentry_VisionFOVAngle), false)) {
            const ape::Vec3 center = player->GetCenter();
            detected = TestLineOfSight(eye.translation, center, player);
        }
    }
    if (!detected || state == kState_Alerted || state == kState_Attacking)
        return;
    SetState(kState_Alerted);
    if (alertReceiver)
        SendGameEvent(entity, alertReceiver, kEvent_Spotted, 0, true);
}

// @func 0x0003C650 SentryAI::OnScriptCommand
void SentryAI::OnScriptCommand(uint32_t command, uint32_t arg1, uint32_t arg2, float value)
{
    (void)value;
    constexpr uint32_t kCmd_Alert = ape::NameHash("follow");
    constexpr uint32_t kCmd_PlayClip = ape::NameHash("PlayAnimOnce");
    constexpr uint32_t kCmd_IdleA = ape::NameHash("Idle");
    constexpr uint32_t kCmd_IdleB = ape::NameHash("PlayAnim");
    constexpr uint32_t kCmd_GoToPoint = ape::NameHash("FollowPath");
    constexpr uint32_t kCmd_Stop = ape::NameHash("Return");
    constexpr uint32_t kEvent_Alerted = ape::NameHash("Following");

    entity->SetActive(false);
    switch (command) {
    case kCmd_Alert:
        if (arg1)
            moveClip = arg1;
        alertReceiver = entity::FindEntity(arg2);
        SendGameEvent(entity, alertReceiver, kEvent_Alerted, 0, true);
        field_1C = 2;
        SetState(2);
        break;
    case kCmd_PlayClip:
        SetState(0);
        if (CharacterPlayClip(characterComp, arg1))
            currentClip = arg1;
        break;
    case kCmd_IdleA:
    case kCmd_IdleB:
        if (arg1)
            idleClip = arg1;
        field_1C = 0;
        SetState(0);
        break;
    case kCmd_GoToPoint: {
        if (arg1)
            moveClip = arg1;
        const AIProxyPointTable* points = GetAIProxyPointTable();
        const AIProxyPoint* point = points ? points->Find(arg2) : nullptr;
        flags0 &= static_cast<uint8_t>(~0x14u);
        field_1C = 1;
        if (point)
            homePosition = InstancePosition(point->object);
        proxyPoint = const_cast<AIProxyPoint*>(point);
        SetState(1);
        break;
    }
    case kCmd_Stop:
        CharacterPauseAnimLayer(entity->GetCharacterComponent(), 0);
        ChooseState();
        break;
    default:
        break;
    }
}

} // namespace ai
} // namespace levels
} // namespace sly

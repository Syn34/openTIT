// openTIT - Sentry behaviour (vtable 0x00B0E750).
#include "sly/levels/ai/AIBehaviours.h"

#include "sly/levels/ai/AIComponent.h"
#include "ape/core/ApeString.h"
#include "sly/levels/ai/AIHooks.h"
#include "sly/levels/ai/AIProxyPoints.h"
#include "sly/levels/LevelServices.h"
#include "sly/game/WorldInterface.h"
#include "sly/entity/Entity.h"

#include <cmath>

namespace sly {
namespace levels {
namespace ai {

namespace {

constexpr uint32_t kGroup_Enemies = 0xCB186A06u;
constexpr uint32_t kGroup_Sentries = 0x4908BDCFu;   // the behaviour's own type hash
constexpr uint32_t kEvent_SentryHit = 0x59C04B13u;  // NOTE: event name unknown
constexpr uint32_t kSentryDefault144 = 0x002889C9u; // NOTE: meaning unknown
constexpr int kState_Hit = 4;

} // namespace

// @func 0x0003C090 SentryAI::Attach
void SentryAI::Attach(Entity* newEntity)
{
    auto* component = static_cast<AIComponent*>(newEntity->GetComponent0D());
    settings = component ? component->GetSettings() : nullptr;
    AIController::Attach(newEntity);
    field_13D = 0;
    flags0 &= static_cast<uint8_t>(~kF0_PatrolReverse);
    field_13E = 1;
    AddToListenerGroup(entity, kGroup_Enemies, true);
    AddToListenerGroup(entity, kGroup_Sentries, true);
    CreateNavAgent();
    alertReceiver = nullptr;
    settled = 0;
    idleClip = PropHash(settings, AIProp::Sentry_IdleAnimClip);
    field_144 = kSentryDefault144;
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
    field_13E = 1;
    settled = 0;
    if (state == 1 || state == 2)
        flags0 &= static_cast<uint8_t>(~(kF0_Leashed | kF0_NavMoving));
    else if (state == 3)
        field_13D = 0;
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
    constexpr uint32_t kEvent_Spotted = 0x59C04B13u;   // NOTE: name unknown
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
    if (!detected && field_13E) {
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
    constexpr uint32_t kCmd_Alert = 0x7BF02FB1u;
    constexpr uint32_t kCmd_PlayClip = 0x2D1F6F46u;
    constexpr uint32_t kCmd_IdleA = 0x002237D4u;
    constexpr uint32_t kCmd_IdleB = 0x9EA78345u;
    constexpr uint32_t kCmd_GoToPoint = 0xA4244B56u;
    constexpr uint32_t kCmd_Stop = 0x8FE13130u;
    constexpr uint32_t kEvent_Alerted = 0xD3BF0271u;   // NOTE: name unknown

    entity->SetActive(false);
    switch (command) {
    case kCmd_Alert:
        if (arg1)
            field_144 = arg1;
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
            field_144 = arg1;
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

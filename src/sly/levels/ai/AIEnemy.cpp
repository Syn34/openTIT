// openTIT - Standard enemy behaviour (vtable 0x00B0E5B8).
#include "sly/levels/ai/AIBehaviours.h"

#include "ape/core/ApeString.h"
#include "sly/game/GameEvent.h"
#include "sly/levels/LevelServices.h"
#include "sly/levels/ai/AIHooks.h"
#include "sly/levels/ai/AIComponent.h"
#include "sly/entity/ScriptedEntity.h"
#include "ape/math/ApeMatrixOps.h"
#include "sly/levels/ai/AITuning.h"
#include "sly/levels/ai/AIProxyPoints.h"
#include "sly/levels/nav/NavGraph.h"
#include "ape/sys/ApeFrameClock.h"
#include "ape/sys/ApeGeometry.h"
#include "ape/anim/ApeAnimScript.h"
#include "sly/entity/EntityHooks.h"
#include "ape/world/ApeInstances.h"

#include <algorithm>
#include <cmath>

namespace sly {
namespace levels {
namespace ai {

namespace {

constexpr uint32_t kClip_EventAlert = 0x1DE2AB30u;   // NOTE: clip names unknown
constexpr uint32_t kClip_DodgeA = 0xE22B711Au;
constexpr uint32_t kClip_DodgeB = 0xBCD6F543u;
constexpr uint32_t kScriptState_Alarm = 0x39F5F435u;
constexpr uint32_t kGroup_Enemies = 0xCB186A06u;
constexpr uint32_t kEvent_CallForHelp = 0x752CA457u;

constexpr int kState_Alarmed = 0x12;
constexpr int kState_Dodge = 0x1A;
constexpr int kState_TurnInPlace = 0x22;
constexpr int kState_DeathA = 0x2C;   // NOTE: one of the death states
constexpr uint32_t kMsg_Kill = 0x03DE9A54u;
constexpr uint32_t kEvent_Pushed = 0xE0F679CCu;   // NOTE: name unknown
const ape::Vec3 kUpAxis = {0.0f, 1.0f, 0.0f, 0.0f};

bool Chance(float probability)
{
    return ape::RandomUnit(ape::g_gameRandom) < probability;
}

} // namespace

// @func 0x0002EE28 EnemyAI::Attach
void EnemyAI::Attach(Entity* newEntity)
{
    constexpr uint32_t kClip_CoverA = 0x37727C29u;    // NOTE: clip names unknown
    constexpr uint32_t kClip_CoverB = 0xB7336A1Au;
    constexpr uint32_t kClip_Walk = 0x002889C9u;      // "Walk"
    constexpr uint32_t kSpawnClip_Instant = 0x1A0B3B21u;
    constexpr int kState_Turret = 2;
    constexpr int kState_Patrol = 0x0C;
    constexpr int kState_Combat = 0x13;
    constexpr int kState_SpawnInstant = 0x24;
    constexpr int kState_Spawn = 0x1E;
    constexpr float kProbeHalfHeight = 2.0f;

    auto* component = static_cast<AIComponent*>(newEntity->GetComponent0D());
    settings = component ? component->GetSettings() : nullptr;
    AIController::Attach(newEntity);
    flags0 |= 0x80;
    const float scale = PropFloat(settings, AIProp::Enemy_Scale);
    entity->SetScale({ scale, scale, scale, 0.0f }, true);

    // Stand on the ground below (keeping the placement's orientation, made
    // upright when it is not).
    const ape::Vec3 position = transform.translation;
    const ape::Vec3 top = { position.x, position.y + kProbeHalfHeight, position.z, 0.0f };
    const ape::Vec3 bottom = { position.x, position.y - kProbeHalfHeight, position.z, 0.0f };
    ape::Vec3 ground;
    if (CritterAI::GroundProbe(top, bottom, ground)) {
        ape::Matrix34 placed;
        ape::Matrix34FromRotationTranslation(placed, entity->objectRestoreTransform, ground);
        if (placed.yAxis.y != 1.0f) {
            const ape::Vec3 up = kUpAxis;
            const ape::Vec3& z = placed.zAxis;
            ape::Vec3 x = { up.y * z.z - up.z * z.y, up.z * z.x - up.x * z.z, up.x * z.y - up.y * z.x, 0.0f };
            const float inv = 1.0f / std::sqrt(x.x * x.x + x.y * x.y + x.z * x.z);
            x = { x.x * inv, x.y * inv, x.z * inv, 0.0f };
            placed.xAxis = x;
            placed.yAxis = up;
            placed.zAxis = { x.y * up.z - x.z * up.y, x.z * up.x - x.x * up.z, x.x * up.y - x.y * up.x, 0.0f };
        }
        Teleport(placed, true);
    }
    lastPosition = transform.translation;
    field_F0 = lastPosition;
    followEntity = nullptr;
    followDistance = 5.0f;
    faceEntity = nullptr;
    lastDt = 0.0f;
    proxyClip = 0;
    enemyFlagsA &= static_cast<uint8_t>(~kEA_Bit3);
    shrinkTimer = 0.0f;
    reactionTime = 0.0f;
    field_194 = 0.0f;
    enemyFlagsC &= static_cast<uint8_t>(~(kEC_CoverA | kEC_CoverB | kEC_Dead));
    enemyFlagsB &= static_cast<uint8_t>(~(kEB_FarSearch | 0x01));

    // Cover: which of the two cover clips would end on the nav mesh (half
    // way through the rest of the clip).
    if (PropBool(settings, AIProp::Enemy_Cover)) {
        auto coverEndsOnNav = [this](uint32_t clip) {
            if (CharacterPlayClip(characterComp, clip))
                currentClip = clip;
            ape::Matrix34 end = transform;
            const float remaining = (1.0f - entity->GetAnimProgress(0)) * entity->GetAnimDuration(0);
            ape::Matrix34 delta;
            entity->RootMotionDelta(delta, false, 0, remaining * 0.5f);
            ape::Matrix34PreMultiply(end, delta);
            return IsAtNavPoint(end.translation);
        };
        if (coverEndsOnNav(kClip_CoverA))
            enemyFlagsC |= kEC_CoverA;
        else if (coverEndsOnNav(kClip_CoverB))
            enemyFlagsC |= kEC_CoverB;
    }

    const bool turret = PropBool(settings, AIProp::Enemy_Turret);
    enemyFlagsB = static_cast<uint8_t>((enemyFlagsB & ~kEB_Bit1) | (turret ? kEB_Bit1 : 0));
    if (EntityComponent* skinParts = character->GetComponent(0x14)) {
        EnemyMarkComponent14Record(entity, skinParts);
        if (turret)
            skinParts->SetVisible(false, true);
    }
    visionBone = entity->FindBone(PropHash(settings, AIProp::Enemy_VisionAttachBone));
    AddToListenerGroup(entity, kGroup_Enemies, true);
    const float health = PropFloat(settings, AIProp::Enemy_Health);
    static_cast<entity::ScriptedEntity*>(character)->maxHealth = health;
    static_cast<entity::ScriptedEntity*>(character)->health = std::max(health, 0.0f);
    const uint32_t movement = PropHash(settings, AIProp::Enemy_MovementAnim);
    moveClip = movement ? movement : kClip_Walk;

    if (turret) {
        field_1C = kState_Turret;
        flags0 |= kF0_Bit0;
    } else if (PropBool(settings, AIProp::Enemy_CombatAlways)) {
        entity->SetBusyFlag(true);
        AnimControllerSetEngaged(entity, true);
        field_1C = kState_Combat;
        flags0 |= kF0_Bit0;
    } else {
        field_1C = PropBool(settings, AIProp::Enemy_Patrol) && proxyPoint ? kState_Patrol : 0;
    }
    state = field_1C;
    SetActive(true);

    const uint32_t spawnClip = PropHash(settings, AIProp::Enemy_SpawnAnimClip);
    if (spawnClip == kSpawnClip_Instant) {
        SetState(kState_SpawnInstant);
    } else if (spawnClip) {
        SetState(kState_Spawn);
        if (CharacterPlayClip(characterComp, spawnClip))
            currentClip = spawnClip;
    }
}

// @func 0x0002EC04 EnemyAI::Disengage
void EnemyAI::Disengage()
{
    if (!(flags0 & kF0_Bit0))
        return;
    flags0 &= static_cast<uint8_t>(~kF0_Bit0);
    DropTarget();
    if (claimSlot)
        claimSlot->controller = nullptr;
    claimSlot = nullptr;
}

// @func 0x0002ED1C EnemyAI::~EnemyAI
// @func 0x0002ED84 EnemyAI::~EnemyAI (deleting)
EnemyAI::~EnemyAI()
{
    Disengage();
    CharacterSetEventListener(characterComp, nullptr);
}

// @func 0x0002F814 EnemyAI::SetActive
void EnemyAI::SetActive(bool active)
{
    if (!active) {
        CharacterSetEventListener(characterComp, nullptr);
    } else {
        enemyFlagsC &= static_cast<uint8_t>(~0x20u);
        enemyFlagsA &= kEA_Bit3;
        field_180 = 0;
        flags1 &= static_cast<uint8_t>(~kF1_Bit3);
        enemyFlagsB &= 0xC3u;
        field_1BC = ape::Vec3{};
        field_19C = ape::Vec3{};
        patrolInteractionTime = 0.0f;
        field_1B0 = 0.0f;
        field_181 = 0;
        field_1C8 = 0;
        attackTimer = PropFloat(settings, AIProp::Enemy_InitialAttackTime);
        CharacterSetEventListener(characterComp, this);
    }
    AIController::SetActive(active);
}

// @func 0x0002F900 EnemyAI::RefreshTarget
void EnemyAI::RefreshTarget()
{
    if (target && EntityHoldsAttention(target))
        return;
    AIManager* manager = GetAIManager();
    Entity* best = manager ? manager->PickTarget(this) : nullptr;
    if (best && best != target)
        SetTarget(best);
}

// @func 0x00030888 EnemyAI::PreUpdate
void EnemyAI::PreUpdate(float dt)
{
    (void)dt;
}

// @func 0x00030898 EnemyAI::OnEvent
void EnemyAI::OnEvent(int kind)
{
    if (kind == 0)
        enemyFlagsA |= kEA_Bit7;
    else if (kind == 1)
        PlayClip(kClip_EventAlert);
}

// @func 0x00030A70 EnemyAI::LockEntityAnimation
void EnemyAI::LockEntityAnimation()
{
    EntitySetEngaged(entity, true);
    entity->flags2 |= entity::kEnt2_NoUpdate;
}

// @func 0x0003094C EnemyAI::Engage
void EnemyAI::Engage(Entity* newTarget)
{
    if (!(flags0 & kF0_Bit0)) {
        if (!PropBool(settings, AIProp::Enemy_CombatAlways)) {
            GameEvent alert;
            InitEvent03(alert, AsWorldObject(entity), 0, 0, 0);
            GameWorldPostEvent(0, alert);
        }
        flags0 |= kF0_Bit0;
        if (!(enemyFlagsB & kEB_Bit1))
            field_1C = 0x13;
    }
    SetTarget(newTarget);
    field_1B8 = 0.0f;
}

// @func 0x00032740 EnemyAI::IsCharacterDead
bool EnemyAI::IsCharacterDead()
{
    return state == 0x2C || (state >= 0x37 && state <= 0x3A);
}

// @func 0x00032770 EnemyAI::IsHelpless
bool EnemyAI::IsHelpless()
{
    return state > 0x30 && state < 0x35;
}

// @func 0x00032794 EnemyAI::IsEngaged
bool EnemyAI::IsEngaged()
{
    const bool engaged = (flags0 & kF0_Bit0) != 0;
    if (!engaged || !(enemyFlagsB & kEB_Bit1) || !target || !target->IsAlive())
        return engaged;
    const float vision = PropFloat(settings, AIProp::Enemy_VisionDistanceCombat);
    const float range = std::fmax(PropFloat(settings, AIProp::Enemy_FarAttackRange), vision);
    return targetDist < range;
}

// @func 0x00032834 EnemyAI::CanBeTakenDown
bool EnemyAI::CanBeTakenDown()
{
    if (!AllowsInteraction())
        return false;
    // Heavies cannot be taken down while engaged unless helpless.
    if (PropBool(settings, AIProp::Enemy_Heavy) && (flags0 & kF0_Bit0) && !IsHelpless())
        return false;
    return true;
}

// @func 0x00032908 EnemyAI::AllowsInteraction
bool EnemyAI::AllowsInteraction()
{
    if (IsCharacterDead() || field_1B0 > 0.0f || (flags1 & kF1_HitLocked))
        return false;
    return state != 0x24 && state != 0x28 && state != 0x25;
}

// @func 0x000329A8 EnemyAI::OnAlarm
void EnemyAI::OnAlarm()
{
    if ((flags0 & kF0_Bit0) && state != 0x0B) {
        EntitySetScriptState(entity, kScriptState_Alarm);
        Disengage();
        SetState(kState_Alarmed);
    }
}

// @func 0x00032A30 EnemyAI::IsCalm
bool EnemyAI::IsCalm()
{
    return state == 8 || state == 7 || state == 9 || state == 10;
}

// @func 0x0003352C EnemyAI::StateName
const char* EnemyAI::StateName(int s)
{
    return ape::TempFormat("%d", s);
}

// @func 0x00033780 EnemyAI::OnAttacked
void EnemyAI::OnAttacked(Entity* attacker)
{
    if (!(state == 0x19 || state == 0x13 || state == 0x17 || state == 0x16) || !IsBodyKeyframed())
        return;
    if (!Chance(PropFloat(settings, AIProp::Enemy_DodgeRate)))
        return;
    bool hasComponent = false;
    const bool flag = AttackerComponentFlag(attacker, &hasComponent);
    if (!hasComponent)
        return;
    PlayClip(flag ? kClip_DodgeA : kClip_DodgeB);
    SetState(kState_Dodge);
}

// @func 0x000339A0 EnemyAI::OnTauntChance
void EnemyAI::OnTauntChance()
{
    if (Chance(PropFloat(settings, AIProp::Enemy_TauntRate)))
        enemyFlagsA |= kEA_Taunt;
}

// @func 0x00035D44 EnemyAI::CallForHelp
void EnemyAI::CallForHelp()
{
    if (!AITargetingSuppressed())
        BroadcastInRange(entity, PropFloat(settings, AIProp::Enemy_CallForHelpDist), kGroup_Enemies,
                         kEvent_CallForHelp, 0);
}

// @func 0x0003A92C EnemyAI::UpdateMovement
void EnemyAI::UpdateMovement(float dt)
{
    if (!(enemyFlagsA & kEA_Bit1) && state != 0x28)
        AIController::UpdateMovement(dt);
    else if (body)
        BodyRequestHold(body);
}

// @func 0x0003AA00 EnemyAI::GravitySpeed
float EnemyAI::GravitySpeed()
{
    if (state == 0x25 || state == 0x24)
        return -4.0f;
    if (!(character->classBits & 0x4000u) && !IsBodyKeyframed())
        return -10.0f;
    return 0.0f;
}

// @func 0x0003B78C EnemyAI::SetTarget
void EnemyAI::SetTarget(Entity* newTarget)
{
    if ((flags0 & kF0_Bit0) || (newTarget->classBits & 1u))
        AIController::SetTarget(newTarget);
}

// @func 0x0003BA6C EnemyAI::OnTurnInPlace
void EnemyAI::OnTurnInPlace()
{
    if (state != 0x27)
        SetState(kState_TurnInPlace);
}

// @func 0x0003B984 EnemyAI::OnPlatformLink
void EnemyAI::OnPlatformLink(const NavJumpLink* link, bool reversed)
{
    ape::Vec3 startEdge[2], endEdge[2];
    NavLinkEdges(link->link, startEdge, endEdge);
    const ape::Vec3* edge = reversed ? startEdge : endEdge;
    navGoal = ClosestPointOnSegment(edge[0], edge[1], transform.translation);
    OnNavGoalChanged();
}

// @func 0x0003B7F8 EnemyAI::OnNavGoalChanged
void EnemyAI::OnNavGoalChanged()
{
    SetFacing({navGoal.x - transform.translation.x, navGoal.y - transform.translation.y,
               navGoal.z - transform.translation.z, 0.0f});
    const float degrees = SignedAngle(transform.zAxis, facing) * 57.2957763671875f;
    SetState(std::fabs(degrees) > 60.0f ? 0x23 : 0x1F);
}

// @func 0x0003BAB8 EnemyAI::OnProxyPointReached
void EnemyAI::OnProxyPointReached()
{
    const PropertyBlock* props =
        proxyPoint ? static_cast<const PropertyBlock*>(proxyPoint->properties) : nullptr;
    if (const char* anim = PropString(props, AIProp::ProxyPt_Anim)) {
        proxyClip = ape::HashNameNoCase(anim);
        SetState(0x0D);
    }
    AIController::OnProxyPointReached();
}

// @func 0x0003BBB8 EnemyAI::NavFilter
int EnemyAI::NavFilter()
{
    if (PropBool(settings, AIProp::Enemy_Heavy) && state != 6 && state != 1 && state != 0x0C && state != 0x3B)
        return 1;
    return 2;
}

// @func 0x0003BE08 EnemyAI::FilterRootMotion
ape::Vec3 EnemyAI::FilterRootMotion(const ape::Vec3& step)
{
    return step;
}

// @func 0x0003BE30 EnemyAI::NavSearchRadius
float EnemyAI::NavSearchRadius()
{
    return (enemyFlagsB & kEB_FarSearch) ? 500.0f : 50.0f;
}

// @func 0x00034444 EnemyAI::TargetInAttackRange
bool EnemyAI::TargetInAttackRange()
{
    const float range = std::max(PropFloat(settings, AIProp::Enemy_RangedAttackRange),
                                 PropFloat(settings, AIProp::Enemy_FarAttackRange));
    if (!target || targetDist >= range)
        return false;
    if (!PropBool(settings, AIProp::Enemy_AttackRequiresLOS))
        return true;
    return TestLineOfSight(entity->GetCenter(), target->GetCenter(), target);
}

namespace {
constexpr uint32_t kClip_PatrolInteraction = 0x13BF9082u;   // NOTE: name unknown
constexpr int kState_PatrolInteraction = 13;
} // namespace

// @func 0x00039314 EnemyAI::CanStartPatrolInteraction
bool EnemyAI::CanStartPatrolInteraction(AIController* other, uint32_t clip)
{
    if (patrolInteractionTime <= PropFloat(settings, AIProp::Enemy_PatrolInteractionMinTime))
        return false;
    float distSq = partnerDistSq;
    if (other != partner) {
        const ape::Vec3& a = other->transform.translation;
        const ape::Vec3& b = transform.translation;
        const float dx = a.x - b.x, dy = a.y - b.y, dz = a.z - b.z;
        distSq = dx * dx + dy * dy + dz * dz;
    }
    const float minDist = PropFloat(settings, AIProp::Enemy_PatrolInteractionMinDist);
    const float maxDist = PropFloat(settings, AIProp::Enemy_PatrolInteractionMaxDist);
    if (distSq >= maxDist * maxDist || distSq <= minDist * minDist)
        return false;
    if (!CharacterHasClip(characterComp, clip) || clip != kClip_PatrolInteraction)
        return false;
    return state == 0 || state == 12 || state == 13;
}

// @func 0x00039178 EnemyAI::StartPatrolInteraction
void EnemyAI::StartPatrolInteraction(AIController* other, uint32_t clip)
{
    patrolInteractionTime = 0.0f;
    proxyClip = clip;
    const ape::Vec3& to = other->transform.translation;
    const ape::Vec3& from = transform.translation;
    facing = {to.x - from.x, to.y - from.y, to.z - from.z, 0.0f};
    if (!(flags1 & kF1_FreeFacing) && ((flags1 & kF1_FlatFacing) || !CanPitch()))
        facing.y = 0.0f;
    const float inv = 1.0f / std::sqrt(facing.x * facing.x + facing.y * facing.y + facing.z * facing.z);
    facing = {facing.x * inv, facing.y * inv, facing.z * inv, 0.0f};
    if (std::fabs(SignedAngle(facing, transform.zAxis)) > 0.7853982f) {
        OnTurnInPlace();
        stateAfterTurn = kState_PatrolInteraction;
    } else {
        SetState(kState_PatrolInteraction);
    }
}

} // namespace ai
} // namespace levels
} // namespace sly

namespace sly {
namespace levels {
namespace ai {

// @func 0x00030AD0 EnemyAI::Kill
void EnemyAI::Kill()
{
    if (enemyFlagsC & kEC_Dead)
        return;
    enemyFlagsC |= kEC_Dead;
    entity->SetTimeScale(kMsg_Kill, false);   // slot 32 hands the hash to the components
    GameEvent killed;
    InitEvent01(killed, AsWorldObject(character), 0, 0, 0, 0, 0);
    GameWorldPostEvent(0xFF, killed);
    Disengage();
    if (AIManager* manager = GetAIManager())
        manager->Unregister(this);
    if (EntityComponent* pieces = character->GetComponent(0x12)) {
        Component12Release(pieces, state == kState_DeathA);
        pieces->SetVisible(false, true);
    }
    if (body)
        BodySetEnabled(body, false);
    enemyFlagsA &= static_cast<uint8_t>(~kEA_Bit1);
    if (EntityComponent* comp = character->GetComponent(0x14))
        comp->SetVisible(false, true);
}

// @func 0x00033A40 EnemyAI::ApplyPush
void EnemyAI::ApplyPush(const ape::Vec3& velocity)
{
    flags1 |= kF1_Bit3;
    enemyFlagsA = static_cast<uint8_t>((enemyFlagsA | kEA_Bit1) & ~kEA_Bit0);
    const ape::Vec3& forward = transform.zAxis;
    FaceDirection({-forward.x, -forward.y, -forward.z, 0.0f});
    SendGameEvent(entity, entity, kEvent_Pushed, 0, true);
    const float frameTime = ape::GetFrameClock().deltaTime;
    BodySetVelocity(body, velocity, frameTime);
    UpdateMovement(frameTime);
}

// @func 0x0003BC40 EnemyAI::OnNavStep
void EnemyAI::OnNavStep()
{
    if (!partner || !(partnerDistSq < 9.0f) || partner->WritesEntityTransform())
        return;
    const ape::Vec3& other = partner->transform.translation;
    ape::Vec3 toPartner{other.x - transform.translation.x, 0.0f, other.z - transform.translation.z, 0.0f};
    const float inv = 1.0f / std::sqrt(toPartner.z * toPartner.z + toPartner.x * toPartner.x);
    toPartner = {toPartner.x * inv, 0.0f, toPartner.z * inv, 0.0f};
    const float angle = SignedAngle(toPartner, facing);
    if (std::fabs(angle) >= 0.7853982f)
        return;
    ape::Matrix34 turn;
    ape::MatrixAxisAngle(0.7853982f - angle, turn, kUpAxis);
    const ape::Vec3 f = facing;
    facing = {turn.xAxis.x * f.x + turn.yAxis.x * f.y + turn.zAxis.x * f.z,
              turn.xAxis.y * f.x + turn.yAxis.y * f.y + turn.zAxis.y * f.z,
              turn.xAxis.z * f.x + turn.yAxis.z * f.y + turn.zAxis.z * f.z, 0.0f};
}

namespace {
constexpr uint32_t kCmd_Idle = 0x002237D4u;            // "Idle"
constexpr uint32_t kCmd_Follow = 0x7BF02FB1u;          // "follow"
constexpr uint32_t kCmd_GotoPos = 0x376E1DF1u;         // "gotopos"
constexpr uint32_t kCmd_GotoPos2 = 0x04102685u;        // NOTE: name unknown, same as "gotopos"
constexpr uint32_t kCmd_Patrol = 0xA4244B56u;          // NOTE: name unknown
constexpr uint32_t kCmd_Anim = 0x9EA78345u;            // NOTE: name unknown
constexpr uint32_t kCmd_Turn = 0x0027787Du;            // "Turn"
constexpr uint32_t kCmd_Attack = 0x73B1E248u;          // "Attack"
constexpr uint32_t kCmd_Guard = 0x942B64F0u;           // NOTE: name unknown
constexpr uint32_t kCmd_Return = 0x8FE13130u;          // "return"
constexpr uint32_t kCmd_Die = 0x146D7244u;             // NOTE: name unknown
constexpr uint32_t kCmd_State33 = 0x04B536B7u;         // NOTE: the forced-state commands' names are unknown
constexpr uint32_t kCmd_State39 = 0xFB74B593u;
constexpr uint32_t kCmd_State37 = 0xF80F8020u;
constexpr uint32_t kCmd_State2A = 0xE0F679CCu;
constexpr uint32_t kCmd_State31 = 0xBACEBA73u;
constexpr uint32_t kClip_Walk = 0x002889C9u;           // "Walk"
constexpr uint32_t kScript_DieHeavy = 0xB5F5BC55u;     // NOTE: script names unknown
constexpr uint32_t kScript_Die = 0xB63000A4u;
constexpr uint64_t kClass_Targeted = 0x8000000u;       // NOTE: class bit 27 of a character an enemy attacks
} // namespace

// @func 0x00032A78 EnemyAI::OnScriptCommand
void EnemyAI::OnScriptCommand(uint32_t command, uint32_t arg1, uint32_t arg2, float value)
{
    entity->SetActive(false);
    // The entity's own frame becomes where the enemy stands now.
    auto anchorHere = [this]() { entity->objectRestoreTransform = transform; };
    switch (command) {
    case kCmd_State33:
        SetState(0x33);
        break;
    case kCmd_Turn:
        // Turn on the spot by `value` degrees with a clip scaled to it.
        SetState(0x1E);
        character->rootMotionScale = {1.0f, 1.0f, 1.0f, 0.0f};
        character->flags2 |= entity::kEnt2_RootMotionDamped;
        character->rootMotionWeight = std::fabs(value) / 120.0f;
        PlayClip(arg1);
        break;
    case kCmd_Idle:
        Teleport(transform, false);
        proxyClip = arg1 ? arg1 : PropHash(settings, AIProp::Enemy_IdleAnimClip);
        field_1C = 0;
        SetState(0);
        break;
    case kCmd_Follow:
        if (arg2 == 0)
            break;
        followEntity = entity::FindEntity(arg2);
        if (value > 0.0f)
            followDistance = value;
        moveClip = arg1 ? arg1 : kClip_Walk;
        field_1C = 0x0C;
        SetState(0x0C);
        break;
    case kCmd_Attack:
        if (Entity* victim = entity::FindEntity(arg2)) {
            Engage(victim);
            flags1 |= kF1_Bit1;
            if (enemyFlagsB & kEB_Bit1)
                anchorHere();
            if (victim->typeBits[0] & 0x10u)
                victim->SetClassBits(kClass_Targeted, true, false);
        }
        if (target) {
            field_1C = 0x13;
            SetState(0x13);
        }
        break;
    case kCmd_GotoPos:
    case kCmd_GotoPos2:
        if (arg2 != 0)
            if (auto* point = ape::world::ApeTInstanceList<ape::world::ApePointInstance>::Find(arg2))
                Teleport(point->GetLocal(), false);
        field_1C = 0;
        moveClip = arg1 ? arg1 : kClip_Walk;
        SetState(1);
        break;
    case kCmd_Die:
        if (state == 0x3A)
            break;
        Kill();
        StartOneShotScript(PropBool(settings, AIProp::Enemy_Heavy) ? kScript_DieHeavy : kScript_Die);
        SetState(0x3A);
        break;
    case kCmd_Patrol: {
        moveClip = arg1 ? arg1 : kClip_Walk;
        AIProxyPointTable* points = GetAIProxyPointTable();
        proxyPoint = points ? points->Find(arg2) : nullptr;
        if (proxyPoint) {
            field_1C = 0x0C;
            SetState(0x0C);
        }
        break;
    }
    case kCmd_Anim:
        proxyClip = arg1 ? arg1 : PropHash(settings, AIProp::Enemy_IdleAnimClip);
        field_1C = 0x1D;
        SetState(0x1D);
        break;
    case kCmd_Guard: {
        Entity* victim = entity::FindEntity(arg2);
        if (!victim)
            break;
        Engage(victim);
        flags1 |= kF1_Bit1;
        anchorHere();
        field_1C = 2;
        enemyFlagsB |= kEB_Bit1;
        SetState(3);
        break;
    }
    case kCmd_Return:
        CharacterStopClip(characterComp);
        SetState(field_1C);
        break;
    case kCmd_State39:
        if (state != 0x39)
            SetState(0x39);
        break;
    case kCmd_State37:
        SetState(0x37);
        break;
    case kCmd_State2A:
        SetState(0x2A);
        break;
    case kCmd_State31:
        SetState(0x31);
        break;
    default:
        break;
    }
}

// @func 0x0002F9C0 EnemyAI::Update
void EnemyAI::Update(float dt)
{
    lastDt = dt;
    field_1B0 -= dt;
    if (shrinkTimer > 0.0f) {
        // Shrunk: ease to the small scale over the interp time, stay, and
        // grow back during the last interp time.
        const float interp = g_aiShrinkInterpTime.Get();
        shrinkTimer -= dt;
        float amount;
        if (shrinkTimer <= 0.0f) {
            if (EntityComponent* comp = character->GetComponent(0x14))
                comp->SetVisible(true, true);
            amount = 0.0f;
        } else if (shrinkTimer < interp) {
            if (shrinkTimer + dt >= interp)
                EntitySetScriptState(entity, 0xBC43AA12u);
            amount = shrinkTimer / interp;
        } else {
            const float elapsed = g_aiShrinkTime.Get() - shrinkTimer;
            amount = elapsed < interp ? elapsed / interp : 1.0f;
        }
        const float scale = (amount * g_aiShrinkScale.Get() + (1.0f - amount)) * PropFloat(settings, AIProp::Enemy_Scale);
        entity->SetScale({scale, scale, scale, 0.0f}, true);
    }
    if (character->flags & (0x40u | 0x20u))
        return;
    patrolInteractionTime += dt;
    field_194 += dt;

    if (state != 0x22 && state != 0x23 && !(flags0 & kF0_NavMoving)) {
        if (faceEntity)
            SetFacing({faceEntity->transform.translation.x - transform.translation.x,
                       faceEntity->transform.translation.y - transform.translation.y,
                       faceEntity->transform.translation.z - transform.translation.z, 0.0f});
        else if (enemyFlagsB & 0x04)
            SetFacing(entity->objectRestoreTransform.zAxis);
        else
            SetFacing(IsEngaged() ? targetDir : transform.zAxis);
    }
    enemyFlagsC &= static_cast<uint8_t>(~kEC_Bit5);

    if (flags0 & kF0_Bit0) {
        // Taunts and the reaction to a downed player in the fighting states.
        const bool fightClip = (IsHeavy() && currentClip == 0x70CAC73Bu) ||
                               (PropBool(settings, AIProp::Enemy_RatTrooper) && currentClip == 0x70CAE26Cu);
        if (fightClip || state == 0x13 || state == 0x19 || state == 0x17 || state == 0x18 || state == 2 || state == 3) {
            Entity* player = entity::PlayerEntity(0);
            if (player && player->HasTypeBit(1) && CharacterIsDead(player)) {
                SetState(0x1C);
            } else if (enemyFlagsA & kEA_Taunt) {
                enemyFlagsA &= static_cast<uint8_t>(~kEA_Taunt);
                SetState(0x1B);
            }
        }
        // Keep a living target; otherwise look for another unless it holds
        // the attention.
        Entity* current = nullptr;
        const bool scripted = target && target->HasTypeBit(1);
        if (scripted && target->IsAlive() && !CharacterIsDead(target)) {
            current = target;
        } else {
            current = scripted ? target : nullptr;
            if (!target || !EntityHoldsAttention(target)) {
                const AIManager* manager = GetAIManager();
                Entity* better = manager ? manager->PickTarget(this) : nullptr;
                if (better && better != target)
                    SetTarget(better);
            }
        }
        Entity* player = entity::PlayerEntity(0);
        if (player && !player->HasTypeBit(1))
            player = nullptr;
        if (current && current == player && !(enemyFlagsB & kEB_Bit1))
            ClaimSurroundRecord(dt);
    }
    AIController::Update(dt);
}

namespace {
constexpr uint32_t kReaction_Stun = 0x04B536B7u;      // NOTE: reaction names unknown
constexpr uint32_t kReaction_Shrink = 0x91BF3A09u;
constexpr uint32_t kReaction_Scare = 0x04B111E4u;
constexpr uint32_t kReaction_Confuse = 0x76D3D3E6u;
constexpr uint32_t kReaction_Knockdown = 0xB9334DE1u;
constexpr uint8_t kEA_Knockdown = 0x20;
constexpr uint8_t kEA_Confused = 0x08;
constexpr uint8_t kEB_HitSide = 0x80;    // which side the hit came from (random unless the attack says)
constexpr uint8_t kEB_Projectile = 0x40;
} // namespace

// @func 0x00031E58 EnemyAI::OnDamaged
void EnemyAI::OnDamaged(float amount, uint32_t kind, const AIDamageInfo* info)
{
    (void)kind;
    const int category = info->flags >> 13;
    if (state == kState_DeathA || !(amount > 0.0f) || field_1B0 > 0.0f || (flags1 & kF1_HitLocked))
        return;
    if (category == 0 && !g_aiThrownObjDamageEnable.Get())
        return;
    const bool fromPlayer = (info->flags >> 12) & 1;
    lastHitReaction = info->reaction;
    flags1 = static_cast<uint8_t>((flags1 & ~kF1_Bit3) | (fromPlayer ? kF1_Bit3 : 0) | kF1_Hit);

    bool noReaction = false;
    if (state == 0x32 || state == 0x33 || shrinkTimer > 0.0f) {
        noReaction = true;
        amount = 9999.9f;
    } else if (info->reaction == kReaction_Stun || info->reaction == kReaction_Shrink) {
        noReaction = true;
    } else if (fromPlayer && category != 1 && !(flags0 & kF0_Bit0)) {
        Entity* player = entity::PlayerEntity(0);
        Engage(player && player->HasTypeBit(1) ? player : nullptr);
    }
    // NOTE: the console takes the side from the low bit of the random state.
    enemyFlagsB = static_cast<uint8_t>((enemyFlagsB & 0x3F) | (Chance(0.5f) ? kEB_HitSide : 0));

    const ape::Vec3& pos = transform.translation;
    switch (category) {
    case 4:
        hitDirection = info->direction;
        enemyFlagsB |= kEB_Projectile;
        if (info->knockdown)
            enemyFlagsA |= kEA_Knockdown;
        break;
    case 3:
        hitDirection = info->position;
        break;
    case 2:
        hitDirection = {pos.x - info->position.x, pos.y - info->position.y, pos.z - info->position.z, 0.0f};
        break;
    case 1:
        if (const AIHitSource* attack = info->hitSource) {
            if (((attack->flags44 >> 26) & 0xF) == 8)
                field_180 = 1;
            const uint32_t side = attack->flags48 >> 30;
            if (side == 2)
                enemyFlagsB |= kEB_HitSide;
            else if (side == 1)
                enemyFlagsB &= static_cast<uint8_t>(~(kEB_HitSide | kEB_Projectile));
        }
        if (info->source)
            hitDirection = {pos.x - info->source->transform.translation.x, pos.y - info->source->transform.translation.y,
                            pos.z - info->source->transform.translation.z, 0.0f};
        else
            hitDirection = {-info->direction.x, -info->direction.y, -info->direction.z, 0.0f};
        if (info->field_48 < 0 && !PropBool(settings, AIProp::Enemy_Heavy))
            enemyFlagsA |= kEA_Knockdown;
        break;
    case 0:
        hitDirection = info->direction;
        if (g_aiThrownObjDamageAmount.Get() >= 0.0f)
            amount = g_aiThrownObjDamageAmount.Get();
        break;
    default:
        hitDirection = {-transform.zAxis.x, -transform.zAxis.y, -transform.zAxis.z, 0.0f};
        break;
    }
    if (info->reaction == kReaction_Knockdown)
        enemyFlagsA |= kEA_Knockdown;

    switch (info->reaction) {
    case kReaction_Stun:
        if (state == 0x32 || state == 0x33)
            stateTime = 0.0f;
        else
            SetState(0x32);
        flags1 &= static_cast<uint8_t>(~kF1_Hit);
        break;
    case kReaction_Shrink: {
        const float shrinkTime = g_aiShrinkTime.Get();
        const float interp = g_aiShrinkInterpTime.Get();
        if (shrinkTimer > 0.0f) {
            if (shrinkTimer < interp)
                shrinkTimer = shrinkTime - shrinkTimer;   // was growing back: shrink again from there
            else if (shrinkTimer < shrinkTime - interp)
                shrinkTimer = shrinkTime - interp;
        } else {
            EntitySetScriptState(entity, 0xBAC96FD9u);
            shrinkTimer = shrinkTime;
        }
        if (EntityComponent* comp = character->GetComponent(0x14))
            comp->SetVisible(false, true);
        reactionTime = shrinkTimer;
        flags1 &= static_cast<uint8_t>(~kF1_Hit);
        break;
    }
    case kReaction_Scare:
        flags1 &= static_cast<uint8_t>(~kF1_Hit);
        reactionTime = g_aiScareTime.Get();
        break;
    case kReaction_Confuse:
        enemyFlagsA |= kEA_Confused;
        reactionTime = g_aiConfuseTime.Get();
        flags1 &= static_cast<uint8_t>(~kF1_Hit);
        break;
    default: {
        hitDirection.y = 0.0f;
        if (hitDirection.x == 0.0f && hitDirection.z == 0.0f)
            hitDirection.z = -1.0f;
        const float inv = 1.0f / std::sqrt(hitDirection.z * hitDirection.z + hitDirection.x * hitDirection.x +
                                           hitDirection.y * hitDirection.y);
        hitDirection = {hitDirection.x * inv, hitDirection.y * inv, hitDirection.z * inv, 0.0f};
        if (!PropBool(settings, AIProp::Enemy_PlayerDamageOnly) || fromPlayer)
            EntityDamage(character, amount, info->source, 0);
        Entity* attacker = info->source;
        if (attacker && !noReaction && attacker->HasTypeBit(3)) {
            SetTarget(attacker);
            if (!field_180 && !PropBool(settings, AIProp::Enemy_CombatAlways)) {
                GameEvent alert;
                InitEvent03(alert, AsWorldObject(entity), 0, 0, 0);
                GameWorldPostEvent(0, alert);
            }
        }
        break;
    }
    }
}

void EnemyAI::ClaimSurroundRecord(float dt)
{
    AIManager* manager = GetAIManager();
    if (!manager)
        return;
    const float wanted = (PropFloat(settings, AIProp::Enemy_OptimalTargetRangeMin) +
                          PropFloat(settings, AIProp::Enemy_OptimalTargetRangeMax)) * 0.5f;
    AISurroundRecord* held = claimSlot;
    if (held && held->goodTime > 0.0f && held->radius == wanted && held->onScreen)
        return;
    if (held)
        held->controller = nullptr;
    // The free record (tested at `radius`) whose spot is in reach, seen and
    // nearest, preferring spots on screen.
    auto pick = [&](float radius) -> AISurroundRecord* {
        AISurroundRecord* best = nullptr;
        float bestDistSq = 31337.0f;
        for (AISurroundRecord& record : manager->records50) {
            if (record.controller)
                continue;
            record.controller = this;
            record.radius = radius;
            manager->UpdateRecord50(record, 0.0f);
            record.controller = nullptr;
            if (!record.inRange || !record.visible)
                continue;
            if (!record.onScreen && best && best->onScreen)
                continue;
            const float dx = record.lastGoodPoint.x - transform.translation.x;
            const float dy = record.lastGoodPoint.y - transform.translation.y;
            const float dz = record.lastGoodPoint.z - transform.translation.z;
            const float distSq = dz * dz + dx * dx + dy * dy;
            if (distSq < bestDistSq) {
                bestDistSq = distSq;
                best = &record;
            }
        }
        if (best) {
            best->controller = this;
            best->goodTime = 1.0f;
        }
        return best;
    };
    AISurroundRecord* best = pick(wanted);
    if (!best && wanted > 10.0f)
        best = pick(5.0f);
    if (!best && wanted < 6.0f)
        best = pick(12.0f);
    if (!best && wanted < 12.0f)
        best = pick(16.0f);
    claimSlot = best;
    if (!best) {
        if ((flags0 & kF0_NavMoving) && !PropBool(settings, AIProp::Enemy_CombatAlways)) {
            field_1B8 += dt;
            if (field_1B8 > 8.0f) {
                EntitySetScriptState(entity, kScriptState_Alarm);
                Disengage();
                SetState(kState_Alarmed);
            }
        }
        return;
    }
    field_1B8 = 0.0f;
    homePosition = best->lastGoodPoint;
    if ((flags0 & kF0_NavMoving) && navAgent) {
        NavAgentRequestGoal(navAgent, homePosition);
        homePosition = NavAgentGoal(navAgent);
    }
}

// @func 0x00038BD0 EnemyAI::ExitState
void EnemyAI::ExitState()
{
    stateAfterTurn = -1;
    // The state script ends with the state that started it.
    auto endStateScript = [this]() {
        if (stateScript) {
            stateScript->SetRemoveWhenFinished(true);
            stateScript = nullptr;
        }
    };
    // Component 0x14 comes back unless the enemy is kept hidden.
    auto showComponent14 = [this]() {
        if (EntityComponent* comp = character->GetComponent(0x14))
            if (!(enemyFlagsB & kEB_Bit1))
                comp->SetVisible(true, true);
    };
    switch (state) {
    case 1: case 6: case 8: case 0x0C: case 0x13: case 0x27: case 0x3B:
        flags0 &= static_cast<uint8_t>(~(kF0_Leashed | kF0_NavMoving));
        break;
    case kState_PatrolInteraction:
        if (proxyClip == kClip_PatrolInteraction)
            proxyClip = PropHash(settings, AIProp::Enemy_IdleAnimClip);
        break;
    case 0x11:
        CallForHelp();
        faceEntity = nullptr;
        break;
    case kState_TurnInPlace: {
        // Finish the turn: face along the facing direction at once.
        const ape::Vec3 y = transform.yAxis;
        const ape::Vec3 z = facing;
        transform.zAxis = z;
        transform.xAxis = {y.y * z.z - y.z * z.y, y.z * z.x - y.x * z.z, y.x * z.y - y.y * z.x, 0.0f};
        break;
    }
    case 0x24:
        EntitySetScriptState(entity, 0xFC1CFB1Au);
        break;
    case 0x28: case 0x2A: case 0x2E:
        enemyFlagsA &= static_cast<uint8_t>(~0x04u);
        showComponent14();
        if (EntityComponent* pieces = character->GetComponent(0x12))
            Component12Reset(pieces, true);
        break;
    case 0x31:
        endStateScript();
        enemyFlagsA &= static_cast<uint8_t>(~0x30u);
        showComponent14();
        break;
    case 0x33:
        endStateScript();
        break;
    case 0x35:
        // Knocked out: wakes up fighting the player unless it died meanwhile.
        if (!AITargetingSuppressed() && CharacterHealth(character) > 0.0f) {
            Entity* player = entity::PlayerEntity(0);
            Engage(player && player->HasTypeBit(1) ? player : nullptr);
        }
        EntitySetScriptState(entity, 0xB39ED94Du);
        if (CharacterIsDead(character)) {
            StartOneShotScript(0x3FB4CAA3u);
            Kill();
            entity->SetBusyFlag(true);
            entity->flags2 |= entity::kEnt2_NoUpdate;
        }
        break;
    case 0x38:
        Kill();
        break;
    default:
        break;
    }
    enemyFlagsB &= static_cast<uint8_t>(~0x3Cu);
    EntityClearAnimLookTarget(entity);
}

// @func 0x00039470 EnemyAI::TryPatrolInteraction
void EnemyAI::TryPatrolInteraction(uint32_t clip)
{
    if (!partner || !partner->IsListedActive())
        return;
    const float maxDist = PropFloat(settings, AIProp::Enemy_PatrolInteractionMaxDist);
    if (!(partnerDistSq < maxDist * maxDist) || PatrolInteractionsBlocked())
        return;
    auto* other = dynamic_cast<EnemyAI*>(partner);
    if (!other)
        return;
    // Both have to face each other.
    const ape::Vec3 d{other->transform.translation.x - transform.translation.x,
                      other->transform.translation.y - transform.translation.y,
                      other->transform.translation.z - transform.translation.z, 0.0f};
    const ape::Vec3& mine = transform.zAxis;
    const ape::Vec3& theirs = other->transform.zAxis;
    if (!(d.z * mine.z + d.x * mine.x + d.y * mine.y > 0.0f))
        return;
    if (!(d.z * theirs.z + d.x * theirs.x + d.y * theirs.y < 0.0f))
        return;
    if (CanStartPatrolInteraction(other, clip) && other->CanStartPatrolInteraction(this, clip)) {
        StartPatrolInteraction(other, clip);
        other->StartPatrolInteraction(this, clip);
    }
}

} // namespace ai
} // namespace levels
} // namespace sly

// openTIT - Standard enemy behaviour (vtable 0x00B0E5B8).
#include "sly/levels/ai/AIBehaviours.h"
#include "sly/entity/Character.h"
#include "sly/entity/GameCamera.h"
#include "sly/camera/CameraModes.h"
#include "sly/anim/AnimController.h"
#include "sly/components/AnimComponent.h"
#include "sly/game/SlyGame.h"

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
#include "sly/components/AnimComponent.h"
#include "sly/components/Components.h"
#include "ape/world/ApeProjectors.h"
#include "sly/objects/Vehicle.h"
#include "sly/components/ProjectorComponent.h"
#include "sly/components/CombatComponent.h"
#include "sly/game/SlyGame.h"
#include "sly/game/AudioSystem.h"
#include "ape/world/ApeObj.h"
#include "ape/world/ApeSkeleton.h"
#include "sly/anim/AnimController.h"
#include "agl/AglRenderTarget.h"

#include "sly/physics/PhysicsWorld.h"
#include "sly/physics/PhysicsQuery.h"
#include "sly/components/PhysicsComponent.h"
#include "sly/game/GameMessages.h"
#include <algorithm>
#include <cmath>

namespace sly {
namespace levels {
namespace ai {

namespace {
// States Think leaves alone (spawning, scripted, caught-up, knocked-out and
// dying states).
bool ThinkLeavesStateAlone(int s)
{
    return (s >= 0x1C && s <= 0x1E) || s == 0x24 || s == 0x25 || s == 0x28 || s == 0x2B || s == 0x2C ||
           (s >= 0x37 && s <= 0x3E);
}
// Reaction states in which only a helpless enemy may be interrupted.
bool InReactionState(int s)
{
    return s >= 0x29 && s <= 0x3A;
}
constexpr uint32_t kReaction_20EE36 = ape::NameHash("Fire");  // NOTE: reaction names unknown
constexpr uint32_t kReaction_2DA0A51D = ape::NameHash("Electric");  // staggers (state 0x35) and calls for help
constexpr uint8_t kEA_Bit4 = 0x10;   // NOTE: a grounded enemy with it set is knocked down
constexpr uint32_t kClip_ProjectileHit = ape::NameHash("HitReactProjectile");
constexpr uint32_t kLayer_Reaction = ape::NameHash("UpperBody");  // the reaction plays over the base layer
constexpr uint32_t kClip_DeathFromStagger = ape::NameHash("DeathImpact");
} // namespace

namespace {

constexpr uint32_t kClip_EventAlert = ape::NameHash("SneakSyncReact");  // NOTE: clip names unknown
constexpr uint32_t kClip_DodgeA = ape::NameHash("CombatDodgeSide");
constexpr uint32_t kClip_DodgeB = ape::NameHash("CombatDodge");
constexpr uint32_t kScriptState_Alarm = ape::NameHash("TargetLost");
constexpr uint32_t kGroup_Enemies = ape::NameHash("Enemies");
constexpr uint32_t kEvent_CallForHelp = 0x752CA457u;

constexpr int kState_Caught = 0x0B;
constexpr int kState_Alarmed = 0x12;
constexpr int kState_Dodge = 0x1A;
constexpr int kState_TurnInPlace = 0x22;
constexpr int kState_DeathA = 0x2C;   // NOTE: one of the death states
constexpr uint32_t kMsg_Kill = ape::NameHash("Death");
constexpr uint32_t kEvent_Pushed = ape::NameHash("HitReact");
const ape::Vec3 kUpAxis = {0.0f, 1.0f, 0.0f, 0.0f};

bool Chance(float probability)
{
    return ape::RandomUnit(ape::g_gameRandom) < probability;
}

} // namespace

// @func 0x0002EE28 EnemyAI::Attach
void EnemyAI::Attach(Entity* newEntity)
{
    constexpr uint32_t kClip_CoverA = ape::NameHash("CombatJumpLeft");  // NOTE: clip names unknown
    constexpr uint32_t kClip_CoverB = ape::NameHash("CombatJumpRight");
    constexpr uint32_t kClip_Walk = ape::NameHash("Walk");
    constexpr uint32_t kSpawnClip_Instant = ape::NameHash("Parachute");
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
        silentHit = 0;
        flags1 &= static_cast<uint8_t>(~kF1_Bit3);
        enemyFlagsB &= 0xC3u;
        aimPitch = 0.0f;
        field_1C0 = 0.0f;
        aimWeight = 0.0f;
        idleTimer = 0.0f;
        suspicionTime = 0.0f;
        fallTime = 0.0f;
        patrolInteractionTime = 0.0f;
        hitImmunityTime = 0.0f;
        helpCallHeard = 0;
        searchStep = 0;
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
    engagedWithoutRecordTime = 0.0f;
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
    if (IsCharacterDead() || hitImmunityTime > 0.0f || (flags1 & kF1_HitLocked))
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

namespace {
constexpr uint32_t kClip_DisguiseSuspicious = ape::NameHash("ReactToCostumeStart");  // NOTE: names from use
constexpr uint32_t kClip_DisguiseReaction = 0xCF24F066u;
constexpr uint32_t kScriptState_Noticed = ape::NameHash("TargetSpotted");

// The point lies in the upright cylinder of `radius` reaching `height` up
// from `base` (only its horizontal distance counts with `flat`).
bool InCylinder(const ape::Vec3& point, const ape::Vec3& base, float radius, float height, bool flat)
{
    float dy = point.y - base.y;
    if (!(dy >= 0.0f) || !(dy <= height))
        return false;
    if (flat)
        dy = 0.0f;
    const float dx = point.x - base.x;
    const float dz = point.z - base.z;
    return dx * dx + dy * dy + dz * dz < radius * radius;
}

// The character's combat component (component 3) is attacking.
bool IsAttacking(const Entity* character)
{
    auto* combat = static_cast<const components::CombatComponent*>(entity::EntityComponent03(character));
    return combat && (combat->field_28 & 0x80000000u);
}
} // namespace

// @func 0x0003AA78 EnemyAI::UpdateTargetInfo
void EnemyAI::UpdateTargetInfo(float dt)
{
    // NOTE: the game world's halfword +0x128214 (CrittersMayNotCharge) also
    // holds the enemies' perception.
    if (ThinkLeavesStateAlone(state) || CrittersMayNotCharge() || IsHelpless() || state == 0x26 || state == 0x27 ||
        AITargetingSuppressed() || state == kState_Caught)
        return;
    AIController::UpdateTargetInfo(dt);

    Entity* candidate = target ? target : entity::PlayerEntity(0);
    if (!candidate)
        return;
    auto* targetCharacter = candidate->HasTypeBit(3) ? static_cast<entity::Character*>(candidate) : nullptr;
    auto* targetVehicle = candidate->HasTypeBit(74) ? static_cast<objects::VehicleEntity*>(candidate) : nullptr;
    if (PropBool(settings, AIProp::Enemy_CombatAlways) || (enemyFlagsB & kEB_Bit1)) {
        SetTarget(candidate);
        return;
    }

    const ape::Vec3 point = candidate->GetCenter();
    const ape::Vec3 self = entity->GetCenter();
    const ape::Vec3 toTarget = {point.x - self.x, point.y - self.y, point.z - self.z, 0.0f};
    const float distSq = ape::Vec3LengthSq(toTarget);

    if (flags0 & kF0_Bit0) {
        const float range = PropFloat(settings, AIProp::Enemy_VisionDistanceCombat);
        if (distSq < range * range && toTarget.y < PropFloat(settings, AIProp::Enemy_FarAttackHeightMax) &&
            TestLineOfSight(entity->GetCenter(), candidate->GetCenter(), candidate))
            SetTarget(candidate);
        return;
    }
    if (!PropBool(settings, AIProp::Enemy_Awareness))
        return;
    const float attackRange = std::max(PropFloat(settings, AIProp::Enemy_RangedAttackRange),
                                       PropFloat(settings, AIProp::Enemy_FarAttackRange));
    if (attackRange > 0.0f && distSq > attackRange * attackRange)
        return;

    const bool flat = (flags1 & kF1_FlatFacing) != 0;
    bool seen = false;
    if (GetAIManager()->targetingPause <= 0.0f) {   // no smoke in the way
        if (PropBool(settings, AIProp::Enemy_Heavy)) {
            // The cylinder below the flashlight (component 0x14, a projector).
            auto* light = static_cast<components::ProjectorComponent*>(entity::EntityComponent14(character));
            if (const components::RenderProjector* record = light ? light->Record() : nullptr) {
                const float height = PropFloat(settings, AIProp::Enemy_LightCylinderHeight);
                const ape::Vec3 base = {record->eye.x, record->eye.y - height, record->eye.z, 0.0f};
                if (InCylinder(point, base, record->width * 0.5f, height, flat))
                    seen = TestLineOfSight(character->GetCenter(), point, candidate);
            }
        } else {
            // The vision cone from the vision bone; its axes follow the bone
            // only while kF0_Messaged is set, else the body's facing.
            const ape::Matrix34 bone = character->BoneTransform(visionBone, true, true);
            ape::Matrix34 eye = bone;
            if (!(flags0 & kF0_Messaged)) {
                eye = transform;
                eye.translation = bone.translation;
            }
            if (InVisionCone(eye, point, PropFloat(settings, AIProp::Enemy_VisionDistance),
                             PropFloat(settings, AIProp::Enemy_VisionHeightMin),
                             PropFloat(settings, AIProp::Enemy_VisionHeightMax),
                             PropFloat(settings, AIProp::Enemy_VisionFOVAngle),
                             PropBool(settings, AIProp::Enemy_VisionHeightsRelativeToBase)))
                seen = TestLineOfSight(eye.translation, point, candidate);
        }
    }
    // Felt: anything too close, unless disguised or attacking.
    bool tooClose = false;
    if (!seen && !(targetCharacter && (targetCharacter->IsDisguised() || IsAttacking(targetCharacter)))) {
        tooClose = InCylinder(point, transform.translation, PropFloat(settings, AIProp::Enemy_TooCloseCylinderRadius),
                              PropFloat(settings, AIProp::Enemy_TooCloseCylinderHeight), flat);
        seen = tooClose;
    }

    if (!seen) {
        // A suspicious enemy gives up once the target is out of reach or
        // behind it.
        suspicionTime -= dt;
        if (suspicionTime <= 0.0f && (state == 0x0E || state == 0x0F)) {
            ape::Vec3 direction = toTarget;
            ape::Vec3Normalize(direction);
            if (distSq > 144.0f || ape::Vec3Dot(direction, transform.zAxis) < 0.0f)
                SetState(0x10);
        }
        return;
    }

    SetTarget(candidate);
    if (InReactionState(state) && !IsHelpless())
        return;
    if (targetCharacter && targetCharacter->IsDisguised()) {
        if (!targetCharacter->IsVariant04318BE6())
            return;
        if (CharacterHasClip(characterComp, kClip_DisguiseSuspicious)) {
            if (state != 0x0E && state != 0x0F && state != 0x10 && !IsCalm())
                SetState(0x0E);
            return;
        }
        if (CharacterHasClip(characterComp, kClip_DisguiseReaction)) {
            if (suspicionTime <= 0.0f) {
                suspicionTime = 3.0f;
                proxyClip = kClip_DisguiseReaction;
                SetState(0x0D);
            }
            return;
        }
    } else if (targetVehicle && targetVehicle->IsPlayerTeamVehicle() && !tooClose) {
        return;   // the player's own vehicles are only felt, not seen
    }
    EntitySetScriptState(entity, kScriptState_Noticed);
    Engage(candidate);
    if (state != 0x1F)
        SetState(0x11);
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

// @func 0x00033F10 EnemyAI::UpdateAimPose
void EnemyAI::UpdateAimPose()
{
    if (target) {
        if (enemyFlagsB & kEB_LookAt) {
            if (auto* controller = static_cast<anim::AnimController*>(entity->animController))
                controller->SetLookAtTarget(target->GetCenter());
        }
        if (enemyFlagsB & kEB_Aim) {
            aimWeight = std::min(aimWeight + lastDt * 2.0f, 1.0f);
            if (enemyFlagsB & kEB_AimPitch) {
                ape::Vec3 toTarget;
                ape::Vec3Sub(toTarget, target->GetCenter(), entity->GetCenter());
                const float sine = toTarget.y / std::sqrt(ape::Vec3LengthSq(toTarget));
                // NOTE: the console takes the sine of the ratio (not its arc sine).
                aimPitch = ape::FastSin(sine) + PropFloat(settings, AIProp::Enemy_TorsoIKAngleOffset) * 0.0174533f;
            }
        } else {
            aimWeight = std::max(aimWeight - lastDt * 2.0f, 0.0f);
        }
    }
    if (!(aimWeight > 0.0f))
        return;

    // A third of the pitch for each spine bone, about the bone's own -x axis.
    static const uint32_t kSpineBones[3] = {ape::NameHash("Spine_1"), ape::NameHash("Spine_2"), ape::NameHash("Spine_3")};
    const float angle = aimPitch / 3.0f * aimWeight * 0.5f;
    for (uint32_t boneName : kSpineBones) {
        ape::world::ApeSkeleton* skeleton = entity->object ? entity->object->GetSkeleton() : nullptr;
        const int bone = skeleton ? skeleton->FindBone(boneName) : -1;
        if (bone < 0)
            continue;
        ape::Vec3 axis = {-1.0f, 0.0f, 0.0f, 0.0f};   // 0x01164B80
        ape::Matrix34InvRotateVectorInPlace(axis, skeleton->model[bone]);
        const float inverseLength = 1.0f / std::sqrt(ape::Vec3LengthSq(axis));
        const float sine = ape::FastSin(angle);
        anim::AnimBoneOverride entry;
        entry.bone = bone;
        entry.mode = 1;
        entry.flags = 0;
        entry.translation = {0.0f, 0.0f, 0.0f, 0.0f};
        entry.rotation = {axis.x * inverseLength * sine, axis.y * inverseLength * sine, axis.z * inverseLength * sine,
                          ape::FastCos(angle)};
        auto* controller = static_cast<anim::AnimController*>(entity->animController);
        if (!controller->boneOverrides)
            controller->boneOverrides = new ape::ApeTArray<anim::AnimBoneOverride>();
        controller->boneOverrides->PushBack(entry);
    }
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
// The point is inside the main view's frustum, with a margin of 2 units.
bool InMainViewFrustum(const ape::Vec3& point)
{
    constexpr float kMargin = 2.0f;
    if (!g_game || !g_game->mainView)
        return false;
    for (const ape::Vec4& plane : g_game->mainView->frustum.planes) {
        if (plane.x * point.x + plane.y * point.y + plane.z * point.z + plane.w + kMargin < 0.0f)
            return false;
    }
    return true;
}
} // namespace

// @func 0x00033568 EnemyAI::AttackAllowed
bool EnemyAI::AttackAllowed()
{
    if (!target)
        return true;
    const bool playerControlled = (target->classBits & 1u) || !target->listener;
    if (playerControlled && PropBool(settings, AIProp::Enemy_AttackControllerUseTimer)) {
        if (!InMainViewFrustum(transform.translation))
            return false;
        AIManager* manager = GetAIManager();
        if (!manager || manager->attackRecovery >= 0.0f)
            return false;
        manager->attackRecovery = g_aiAttackFrequency.Get();
        return true;
    }
    if (!(target->typeBits[0] & 0x10u))
        return true;
    return ape::RandomUnit(ape::g_gameRandom) < 0.25f;
}

// @func 0x00030CE0 EnemyAI::PickSearchPoint
void EnemyAI::PickSearchPoint()
{
    ape::Vec3 goal = field_F0;
    if (PropBool(settings, AIProp::Enemy_Heavy)) {
        leashRadius = 5.0f;
    } else {
        leashRadius = 1.0f;
        if (int32_t(searchStep) > 0) {
            if (searchStep == 1) {
                float dir[2];
                ape::RandomDirection2D(-1.0f, 1.0f, ape::g_gameRandom, dir);
                faceDirection = {dir[0], 0.0f, dir[1], 0.0f};
            } else {
                ape::Matrix34 turn;
                ape::MatrixAxisAngle(1.5707964f, turn, {0.0f, 1.0f, 0.0f, 0.0f});
                ape::Matrix34RotateVectorInPlace(faceDirection, turn);
            }
            const float range = PropFloat(settings, AIProp::Enemy_SearchRange);
            goal = {goal.x + faceDirection.x * range, goal.y + faceDirection.y * range, goal.z + faceDirection.z * range, 0.0f};
        }
        goal = NavSnapPoint(goal);
    }
    SetHomePosition(goal);
}

namespace {
constexpr uint32_t kClip_PatrolInteraction = ape::NameHash("PatrolInteract");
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
constexpr uint32_t kCmd_Idle = ape::NameHash("Idle");
constexpr uint32_t kCmd_Follow = ape::NameHash("follow");
constexpr uint32_t kCmd_GotoPos = ape::NameHash("gotopos");
constexpr uint32_t kCmd_Guard = ape::NameHash("Guard");  // same as "gotopos"
constexpr uint32_t kCmd_FollowPath = ape::NameHash("FollowPath");
constexpr uint32_t kCmd_PlayAnim = ape::NameHash("PlayAnim");
constexpr uint32_t kCmd_Turn = ape::NameHash("Turn");
constexpr uint32_t kCmd_Attack = ape::NameHash("Attack");
constexpr uint32_t kCmd_Turret = ape::NameHash("Turret");
constexpr uint32_t kCmd_Return = ape::NameHash("return");
constexpr uint32_t kCmd_DeathDrown = ape::NameHash("DeathDrown");
constexpr uint32_t kCmd_Sleep = ape::NameHash("Sleep");
constexpr uint32_t kCmd_DeathFalling = ape::NameHash("DeathFalling");
constexpr uint32_t kCmd_DeathHitReact = ape::NameHash("DeathHitReact");
constexpr uint32_t kCmd_HitReact = ape::NameHash("HitReact");
constexpr uint32_t kCmd_Stunned = ape::NameHash("Stunned");
constexpr uint32_t kClip_Walk = ape::NameHash("Walk");
constexpr uint32_t kScript_DieHeavy = 0xB5F5BC55u;     // NOTE: script names unknown
constexpr uint32_t kScript_Die = ape::NameHash("Death_Drown_Light");
constexpr uint64_t kClass_Targeted = 0x8000000u;       // NOTE: class bit 27 of a character an enemy attacks
} // namespace

// @func 0x00032A78 EnemyAI::OnScriptCommand
void EnemyAI::OnScriptCommand(uint32_t command, uint32_t arg1, uint32_t arg2, float value)
{
    entity->SetActive(false);
    // The entity's own frame becomes where the enemy stands now.
    auto anchorHere = [this]() { entity->objectRestoreTransform = transform; };
    switch (command) {
    case kCmd_Sleep:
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
    case kCmd_Guard:
        if (arg2 != 0)
            if (auto* point = ape::world::ApeTInstanceList<ape::world::ApePointInstance>::Find(arg2))
                Teleport(point->GetLocal(), false);
        field_1C = 0;
        moveClip = arg1 ? arg1 : kClip_Walk;
        SetState(1);
        break;
    case kCmd_DeathDrown:
        if (state == 0x3A)
            break;
        Kill();
        StartOneShotScript(PropBool(settings, AIProp::Enemy_Heavy) ? kScript_DieHeavy : kScript_Die);
        SetState(0x3A);
        break;
    case kCmd_FollowPath: {
        moveClip = arg1 ? arg1 : kClip_Walk;
        AIProxyPointTable* points = GetAIProxyPointTable();
        proxyPoint = points ? points->Find(arg2) : nullptr;
        if (proxyPoint) {
            field_1C = 0x0C;
            SetState(0x0C);
        }
        break;
    }
    case kCmd_PlayAnim:
        proxyClip = arg1 ? arg1 : PropHash(settings, AIProp::Enemy_IdleAnimClip);
        field_1C = 0x1D;
        SetState(0x1D);
        break;
    case kCmd_Turret: {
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
    case kCmd_DeathFalling:
        if (state != 0x39)
            SetState(0x39);
        break;
    case kCmd_DeathHitReact:
        SetState(0x37);
        break;
    case kCmd_HitReact:
        SetState(0x2A);
        break;
    case kCmd_Stunned:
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
    hitImmunityTime -= dt;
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
                EntitySetScriptState(entity, ape::NameHash("ShrinkEnd"));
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
        const bool fightClip = (IsHeavy() && currentClip == ape::NameHash("CombatAttackFar")) ||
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
constexpr uint32_t kReaction_Stun = ape::NameHash("Sleep");  // NOTE: reaction names unknown
constexpr uint32_t kReaction_Shrink = ape::NameHash("Shrink");
constexpr uint32_t kReaction_Scare = ape::NameHash("Scare");
constexpr uint32_t kReaction_Confuse = ape::NameHash("Confusion");
constexpr uint32_t kReaction_HeavyStun = ape::NameHash("HeavyStun");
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
    if (state == kState_DeathA || !(amount > 0.0f) || hitImmunityTime > 0.0f || (flags1 & kF1_HitLocked))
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
        if (const components::CombatAttack* attack = info->attack) {
            if (attack->type == components::CombatAttack::kType_Sneak)
                silentHit = 1;
            const uint32_t side = attack->hitDirection;
            if (side == components::CombatAttack::kHit_Right)
                enemyFlagsB |= kEB_HitSide;
            else if (side == components::CombatAttack::kHit_Left)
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
    if (info->reaction == kReaction_HeavyStun)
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
            EntitySetScriptState(entity, ape::NameHash("ShrinkStart"));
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
            if (!silentHit && !PropBool(settings, AIProp::Enemy_CombatAlways)) {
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
            engagedWithoutRecordTime += dt;
            if (engagedWithoutRecordTime > 8.0f) {
                EntitySetScriptState(entity, kScriptState_Alarm);
                Disengage();
                SetState(kState_Alarmed);
            }
        }
        return;
    }
    engagedWithoutRecordTime = 0.0f;
    homePosition = best->lastGoodPoint;
    if ((flags0 & kF0_NavMoving) && navAgent) {
        NavAgentRequestGoal(navAgent, homePosition);
        homePosition = NavAgentGoal(navAgent);
    }
}

namespace {

constexpr uint32_t kClip_Idle = ape::NameHash("CombatIdle");  // NOTE: clip names unknown unless quoted
constexpr uint32_t kClip_Run = ape::NameHash("Run");
constexpr uint32_t kClip_WalkHome = ape::NameHash("Walk");
constexpr uint32_t kClip_Turn = ape::NameHash("VisualDetection");
constexpr uint32_t kClip_CounterAttack = ape::NameHash("PostHitReactCounter");
constexpr uint32_t kClip_Getup = ape::NameHash("Knockdown");

// Flat vector from the controller to `point`, with its squared length.
float FlatDistSq(const AIController& controller, const ape::Vec3& point)
{
    ape::Vec3 delta;
    ape::Vec3Sub(delta, point, controller.transform.translation);
    delta.y = 0.0f;
    return ape::Vec3LengthSq(delta);
}

// Angle in degrees between the controller's facing and its forward axis
// (the cosine is clamped to [0, 1]).
float FacingErrorDegrees(const AIController& controller)
{
    const float cosine = std::clamp(ape::Vec3Dot(controller.facing, controller.transform.zAxis), 0.0f, 1.0f);
    return ape::SafeACos(cosine) * 57.2957763671875f;
}

// Root motion of the character scaled per axis by `scale`, with `weight`
// of its rotation kept.
// @func 0x00734E20 DampRootMotion
void DampRootMotion(Entity* character, const ape::Vec3& scale, float weight)
{
    character->rootMotionScale = scale;
    character->rootMotionWeight = weight;
    character->flags2 |= entity::kEnt2_RootMotionDamped;
}

void HideComponent14(Entity* character, bool visible = false)
{
    if (EntityComponent* comp = EntityComponent14(character))
        comp->SetVisible(visible, true);
}

} // namespace

// @func 0x00036DF0 EnemyAI::EnterState
void EnemyAI::EnterState()
{
    AIController::EnterState();
    const ape::Vec3 kUnitScale = {1.0f, 1.0f, 1.0f, 0.0f};

    // The clip a move clip "ends at the nav mesh" test accepts: tried twice
    // (the clip may pick a variant), else `fallback` runs.
    auto playEndingOnNav = [this](uint32_t clip) {
        PlayClip(clip);
        if (ClipEndsAtNavPoint(1.0f))
            return true;
        PlayClip(clip);
        return ClipEndsAtNavPoint(1.0f);
    };

    switch (state) {
    case 0: {   // idle: back to the spawn point and its facing first
        field_1C = 0;
        const ape::Matrix34& home = entity->objectRestoreTransform;
        facing = home.zAxis;
        const float distSq = FlatDistSq(*this, home.translation);
        const float degrees = FacingErrorDegrees(*this);
        if (distSq > 0.16f) {
            const ape::Vec3 snapped = NavSnapPoint(home.translation);
            ape::Vec3 delta;
            ape::Vec3Sub(delta, snapped, transform.translation);
            if (ape::Vec3LengthSq(delta) > 0.16f) {
                moveClip = kClip_WalkHome;
                leashRadius = 0.4f;
                SetState(1);
                return;
            }
        }
        if (degrees > 10.0f) {
            SetState(0x22);
            return;
        }
        PlayClip(proxyClip ? proxyClip : PropHash(settings, AIProp::Enemy_IdleAnimClip));
        return;
    }
    case 1:     // walk home
    case 6:
        leashRadius = 0.4f;
        SetHomePosition(entity->objectRestoreTransform.translation);
        PlayClip(moveClip);
        BeginMove();
        return;
    case 2: {   // turret: hold the spawn point, attack on a timer
        field_1C = 2;
        idleTimer = ape::RandomRange(PropFloat(settings, AIProp::Enemy_PatrolIdleMinTime),
                                     PropFloat(settings, AIProp::Enemy_PatrolIdleMaxTime), ape::g_gameRandom);
        const float maxTime = PropFloat(settings, AIProp::Enemy_TurretAttackMaxTime);
        if (maxTime > 0.0f) {
            attackTimer = ape::RandomRange(PropFloat(settings, AIProp::Enemy_TurretAttackMinTime), maxTime,
                                           ape::g_gameRandom);
        }
        if (PropBool(settings, AIProp::Enemy_Cover))
            enemyFlagsB |= 0x04;
        const float distSq = FlatDistSq(*this, entity->objectRestoreTransform.translation);
        const float degrees = FacingErrorDegrees(*this);
        if (distSq > 0.16f && !PropBool(settings, AIProp::Enemy_Cover)) {
            moveClip = kClip_Run;
            SetState(6);
            return;
        }
        if (degrees > 10.0f && !PropBool(settings, AIProp::Enemy_Cover)) {
            SetState(0x22);
            return;
        }
        PlayClip(kClip_Idle);
        return;
    }
    case 3:     // attack (see the chooser below)
    case 0x14:
        break;
    case 4:     // cover
        turnRate = 720.0f;
        enemyFlagsB |= 0x05;
        PlayClip((enemyFlagsC & kEC_CoverA) ? ape::NameHash("CombatJumpLeft") : ape::NameHash("CombatJumpRight"));
        return;
    case 5:
        turnRate = 720.0f;
        enemyFlagsB = static_cast<uint8_t>((enemyFlagsB & ~0x01u) | 0x04u);
        PlayClip((enemyFlagsC & kEC_CoverA) ? ape::NameHash("CombatJumpRight") : ape::NameHash("CombatJumpLeft"));
        return;
    case 7:
        PlayClip(ape::NameHash("AudioDetection"));
        return;
    case 8:     // run to a point (heavies stop further away)
        field_1C = 8;
        leashRadius = PropBool(settings, AIProp::Enemy_Heavy) ? 5.0f : 1.0f;
        PlayClip(kClip_Run);
        BeginMove();
        return;
    case 9:     // patrol interaction
        turnRate = 180.0f;
        SetFacing(faceDirection);
        flags0 |= kF0_Messaged;
        PlayClip(searchStep ? ape::NameHash("SearchQuick") : ape::NameHash("Search"));
        return;
    case 10:
        turnRate = 180.0f;
        SetFacing(faceDirection);
        flags0 |= kF0_Messaged;
        PlayClip(ape::NameHash("Lost_Trail"));
        return;
    case 0xB:
        PlayClip(CharacterHasClip(characterComp, ape::NameHash("VisualDetection_Fail")) ? ape::NameHash("VisualDetection_Fail") : kClip_Turn);
        EntitySetScriptState(entity, ape::NameHash("MissionFailVO"));
        turnRate = 720.0f;
        return;
    case 0xC:   // patrol: walk the proxy points, idle a while at each
        if (!proxyPoint) {
            field_1C = 0;
            return;
        }
        ReturnToProxyPoint();
        leashRadius = 1.5f;
        field_1C = 0xC;
        PlayClip(moveClip);
        BeginMove();
        idleTimer = ape::RandomRange(PropFloat(settings, AIProp::Enemy_PatrolIdleMinTime),
                                     PropFloat(settings, AIProp::Enemy_PatrolIdleMaxTime), ape::g_gameRandom);
        return;
    case 0xD:
    case 0x1D:
        PlayClip(proxyClip);
        return;
    case 0xE:
        PlayClip(ape::NameHash("ReactToCostumeStart"));
        return;
    case 0xF:
        PlayClip(ape::NameHash("ReactToCostumeLoop"));
        return;
    case 0x10:
        PlayClip(ape::NameHash("ReactToCostumeEnd"));
        return;
    case 0x11:
        field_1C = 0x13;
        PlayClip(kClip_Turn);
        turnRate = 720.0f;
        return;
    case 0x12: {   // alarmed: turn to where the player was last seen
        enemyFlagsA &= static_cast<uint8_t>(~kEA_Taunt);
        field_1C = (PropBool(settings, AIProp::Enemy_Patrol) && proxyPoint) ? 0xC : 0;
        ape::Vec3 toPlayer;
        ape::Vec3Sub(toPlayer, GetAIManager()->lastPlayerPosition, transform.translation);
        SetFacing(toPlayer);
        turnRate = 180.0f;
        PlayClip(ape::NameHash("LOSLossFrustrated"));
        return;
    }
    case 0x13: {   // combat movement; heavies call out a chase when far
        field_1C = 0x13;
        PlayClip(PropHash(settings, AIProp::Enemy_CombatMovementAnim));
        if (IsHeavy()) {
            const ape::Vec3 targetPos = GetTargetPosition();
            ape::Vec3 delta;
            ape::Vec3Sub(delta, targetPos, transform.translation);
            const float range = PropFloat(settings, AIProp::Enemy_OptimalTargetRangeMax);
            AIManager* manager = GetAIManager();
            if (ape::Vec3LengthSq(delta) > range * range && manager->ConsumeChaseVO())
                EntitySetScriptState(entity, ape::NameHash("ChaseVO"));
        }
        BeginMove();
        return;
    }
    case 0x15:     // counter attack
        PlayClip((enemyFlagsB & 0x80) ? ape::NameHash("PostHitReactCounterB") : kClip_CounterAttack);
        flags1 |= kF1_HitLocked;
        return;
    case 0x16:
        if (!playEndingOnNav(ape::NameHash("CombatRecover")))
            flags1 |= kF1_ForceRethink;
        return;
    case 0x17:
        if (!playEndingOnNav(ape::NameHash("CombatBackpedal")))
            flags1 |= kF1_ForceRethink;
        return;
    case 0x18:
        PlayClip(kClip_Idle);
        return;
    case 0x19:
        if (!playEndingOnNav(PropHash(settings, AIProp::Enemy_CombatOtherAnim)))
            PlayClip(kClip_Idle);
        return;
    case 0x1B:
        PlayClip(ape::NameHash("CombatTaunt"));
        return;
    case 0x1C:
        PlayClip(ape::NameHash("Victory"));
        return;
    case 0x1F: {   // jump to the nav goal: the clip by the slope, root motion scaled to the gap
        ape::Vec3 delta;
        ape::Vec3Sub(delta, navGoal, transform.translation);
        ape::Vec3 direction = delta;
        ape::Vec3Normalize(direction);
        FaceDirection(direction);
        const float rise = delta.y;
        delta.y = 0.0f;
        const float run = ape::Vec3Length(delta);
        ape::Vec3 scale = kUnitScale;
        if (rise / run > 0.25f) {
            scale.y = std::max(rise / 7.5f, 0.4f);
            scale.z = run / 6.0f;
            PlayClip(ape::NameHash("JumpUp"));
        } else if (rise / run < -0.5f) {
            scale.z = run / 2.769f;
            PlayClip(ape::NameHash("JumpDown"));
        } else {
            scale.y = run / 12.34f;
            PlayClip(ape::NameHash("JumpAcross"));
            scale.z = scale.y;
        }
        ape::Vec3DivideInPlace(PropFloat(settings, AIProp::Enemy_Scale), scale);
        DampRootMotion(character, scale, 0.0f);
        const float speed = std::clamp(2.0f / (scale.y + scale.z), 0.8f, 1.5f);
        static_cast<components::AnimComponent*>(characterComp)->SetLayerSpeed(speed, 0);
        return;
    }
    case 0x20:
        fallTopHeight = transform.translation.y;
        PlayClip(ape::NameHash("Falling"));
        return;
    case 0x21:
        PlayClip(0x002389EBu);
        return;
    case 0x22:     // turn in place, the root rotation scaled to the angle
    case 0x23: {
        ape::Vec3 forward = transform.zAxis;
        ape::Vec3Normalize(forward);
        const float degrees = SignedAngle(forward, facing) * 57.2957763671875f;
        if (degrees < -1.0f)
            PlayClip(ape::NameHash("TurnLeft"));
        else if (degrees > 1.0f)
            PlayClip(ape::NameHash("TurnRight"));
        DampRootMotion(character, kUnitScale, std::fabs(degrees) / 120.0f);
        return;
    }
    case 0x24: {   // drop in from above
        Entity* self = entity;
        ape::Vec3 drop = {0.0f, ape::RandomRange(0.0f, 10.0f, ape::g_gameRandom) + 10.0f, 0.0f, 0.0f};
        ape::Vec3 position;
        ape::Vec3Add(position, transform.translation, drop);
        self->SetPosition(position);
        EntitySetScriptState(entity, ape::NameHash("ShowParachute"));
        PlayClip(ape::NameHash("Parachute"));
        return;
    }
    case 0x25:
        PlayClip(ape::NameHash("ParachuteDisconnect"));
        EntitySetScriptState(entity, ape::NameHash("ReleaseParachute"));
        return;
    case 0x26:
        PlayClip(ape::NameHash("PanicIdle"));
        return;
    case 0x27: {   // flee: a random spot nearby, or far from the player
        if (enemyFlagsA & kEA_Bit3)
            StartStateScript(ape::NameHash("Confused"));
        ape::Vec3 goal;
        if ((enemyFlagsA & kEA_Bit3) || reactionTime <= 0.0f) {
            ape::Vec3 offset = {ape::RandomRange(-5.0f, 5.0f, ape::g_gameRandom), 0.0f,
                                ape::RandomRange(-5.0f, 5.0f, ape::g_gameRandom), 0.0f};
            ape::Vec3Add(goal, transform.translation, offset);
        } else {
            ape::Vec3 toPlayer;
            ape::Vec3Sub(toPlayer, PlayerCharacter()->Position(), transform.translation);
            ape::Vec3 away;
            ape::Vec3Scale(away, toPlayer, -30.0f);
            ape::Vec3 base;
            ape::Vec3Add(base, transform.translation, away);
            const float x = ape::RandomRange(-10.0f, 10.0f, ape::g_gameRandom);
            const float z = ape::RandomRange(-10.0f, 10.0f, ape::g_gameRandom);
            ape::Vec3 offset = {x, 0.0f, z, 0.0f};
            ape::Vec3Add(goal, base, offset);
        }
        SetHomePosition(goal);
        leashRadius = 1.0f;
        BeginMove();
        PlayClip(ape::NameHash("PanicRun"));
        return;
    }
    case 0x28:
        PlayClip(ape::NameHash("Flail"));
        HideComponent14(character);
        if (EntityComponent* items = EntityComponent12(character))
            static_cast<components::InventoryComponent*>(items)->SetItemsOption(false);
        return;
    case 0x29:
        PlayClip((enemyFlagsB & 0x80) ? ape::NameHash("HitReactB") : kEvent_Pushed);
        CallForHelp();
        enemyFlagsA &= static_cast<uint8_t>(~kEA_Taunt);
        return;
    case 0x2A:     // pushed / knocked over
        enemyFlagsA &= static_cast<uint8_t>(~kEA_Taunt);
        fallTopHeight = transform.translation.y;
        if (enemyFlagsA & kEA_Bit1) {
            HideComponent14(character);
            PlayClip(ape::NameHash("Thrown"));
            return;
        }
        if (target == PlayerCharacter())
            CallForHelp();
        if (PropBool(settings, AIProp::Enemy_Heavy)) {
            if (IsBodyKeyframed())
                PlayClip(kClip_Getup);
            return;
        }
        PlayClip(kEvent_Pushed);
        return;
    case 0x2B:
        PlayClip(ape::NameHash("SneakHitReact"));
        return;
    case 0x2C:
        if (PropBool(settings, AIProp::Enemy_Heavy))
            HideComponent14(character);
        return;
    case 0x2D:
        PlayClip(ape::NameHash("EndSneakHitReact"));
        return;
    case 0x2E:
        PlayClip(ape::NameHash("HitReactImpactGround"));
        HideComponent14(character);
        return;
    case 0x2F:
        PlayClip(0x01A852DCu);
        return;
    case 0x30:
        PlayClip(0xB6675B29u);
        return;
    case 0x31:
        if (!IsHeavy()) {
            PlayClip(ape::NameHash("DamageStunned"));
        } else {
            HideComponent14(character);
            PlayClip(kClip_Getup);
        }
        StartStateScript(ape::NameHash("Daze_Heavy"));
        return;
    case 0x32:
        PlayClip(ape::NameHash("SleepHit"));
        return;
    case 0x33: {   // stunned: the game counts it
        PlayClip(ape::NameHash("Sleep"));
        StartStateScript(ape::NameHash("ZzzsA"));
        GameEvent event{};
        InitEvent1B(event, AsWorldObject(entity), 0, 0, 0);
        g_game->RecordEvent(0, event);
        return;
    }
    case 0x34:
        PlayClip(ape::NameHash("SleepRecover"));
        return;
    case 0x35:
        PlayClip(ape::NameHash("DamageElectric"));
        EntitySetScriptState(entity, ape::NameHash("start_electric_damage"));
        return;
    case 0x36:     // recovered: show component 14 again, maybe counter attack
        if (!(enemyFlagsB & 0x02))
            HideComponent14(character, true);
        if (IsHeavy() && (flags1 & kF1_Bit3))
            Engage(PlayerCharacter());
        if (targetDist < PropFloat(settings, AIProp::Enemy_CounterAttackRange) &&
            CharacterHasClip(characterComp, kClip_CounterAttack) && !IsHeavy()) {
            PlayClip(kClip_CounterAttack);
            flags1 |= kF1_HitLocked;
            return;
        }
        PlayClip(ape::NameHash("HitReactGetUp"));
        return;
    case 0x37:
        fallTopHeight = transform.translation.y;
        PlayClip(ape::NameHash("DeathHitReact"));
        return;
    case 0x38:
        PlayClip(kMsg_Kill);
        return;
    case 0x39:
        Kill();
        PlayClip(ape::NameHash("DeathFalling"));
        return;
    case 0x3A:
        LockEntityAnimation();
        return;
    case 0x3B:
        field_1C = 0x3B;
        leashRadius = 1.0f;
        PlayClip(kClip_WalkHome);
        BeginMove();
        return;
    default:
        return;
    }

    // Attack: shrunk enemies only move; otherwise the first attack whose
    // clip the character has and whose range, angle and height window the
    // target is in.
    if (shrinkTimer > 0.0f) {
        SetState(0x13);
        return;
    }
    ape::Vec3 targetPos = GetTargetPosition();
    if (Entity* victim = target) {
        if (!victim->HasTypeBit(4))
            CallForHelp();
        targetPos = victim->Position();
        SendGameEvent(entity, victim, 0xE0622733u, 0, true);
    }
    ape::Vec3 toTarget;
    ape::Vec3Sub(toTarget, targetPos, transform.translation);
    const float height = toTarget.y;
    ape::Vec3Normalize(toTarget);
    const float angle = (ape::Vec3Dot(toTarget, transform.zAxis) - 1.0f) * -3.1415927f;
    const bool reachable = TargetReachable();

    struct Attack {
        uint32_t clip;
        AIProp range, maxAngle, heightMin, heightMax;
        bool needsReach;
    };
    const uint32_t closeClip = PropHash(settings, AIProp::Enemy_CombatAttackCloseAnim);
    const uint32_t midClip = PropHash(settings, AIProp::Enemy_CombatAttackMidAnim);
    const uint32_t farClip = PropHash(settings, AIProp::Enemy_CombatAttackFarAnim);
    const uint32_t rangedClip = PropHash(settings, AIProp::Enemy_CombatAttackRangedAnim);
    const Attack attacks[] = {
        {closeClip, AIProp::Enemy_CloseAttackRange, AIProp::Enemy_CloseAttackAngle,
         AIProp::Enemy_CloseAttackHeightMin, AIProp::Enemy_CloseAttackHeightMax, false},
        {midClip, AIProp::Enemy_MidAttackRange, AIProp::Enemy_MidAttackAngle,
         AIProp::Enemy_MidAttackHeightMin, AIProp::Enemy_MidAttackHeightMax, true},
        {farClip, AIProp::Enemy_FarAttackRange, AIProp::Enemy_FarAttackAngle,
         AIProp::Enemy_FarAttackHeightMin, AIProp::Enemy_FarAttackHeightMax, false},
        {rangedClip, AIProp::Enemy_RangedAttackRange, AIProp::Enemy_RangedAttackAngle,
         AIProp::Enemy_RangedAttackHeightMin, AIProp::Enemy_RangedAttackHeightMax, false},
    };
    for (const Attack& attack : attacks) {
        if (!CharacterHasClip(characterComp, attack.clip) || (attack.needsReach && !reachable))
            continue;
        if (targetDist < PropFloat(settings, attack.range) &&
            std::fabs(angle) < PropFloat(settings, attack.maxAngle) &&
            PropFloat(settings, attack.heightMin) < height && height < PropFloat(settings, attack.heightMax)) {
            PlayClip(attack.clip);
            return;
        }
    }
    // Turrets always use the far attack; otherwise keep moving (or wait).
    if (PropFloat(settings, AIProp::Enemy_TurretAttackMaxTime) > 0.0f)
        PlayClip(farClip);
    else if (state == 0x14)
        SetState(PropBool(settings, AIProp::Enemy_AttackControllerUseTimer) ? 0x13 : 0x19);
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
        EntitySetScriptState(entity, ape::NameHash("ReleaseParachute"));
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
            StartOneShotScript(ape::NameHash("Death_Poof_A"));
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

namespace {

constexpr uint32_t kClip_HeavyRangedTurn = ape::NameHash("RunAttackRanged");
constexpr uint32_t kClip_Collapse = ape::NameHash("DeathImpact");
constexpr uint32_t kClip_GetupB = ape::NameHash("PanicRun");
constexpr uint32_t kVoice_JobFail = ape::NameHash("EnemyVO");  // NOTE: tracked voice waited for in state 0x0B

// Away from the cover spot (the spawn point, more than 2 m) while the
// player stands in front of it: the enemy has to move back behind it.
bool CoverOvertaken(const EnemyAI& enemy)
{
    const ape::Matrix34 home = enemy.entity->RestoreTransform();
    ape::Vec3 toHome;
    ape::Vec3Sub(toHome, home.translation, enemy.transform.translation);
    ape::Vec3 toPlayer;
    ape::Vec3Sub(toPlayer, GetAIManager()->lastPlayerPosition, enemy.transform.translation);
    toPlayer.y = 0.0f;
    return ape::Vec3LengthSq(toHome) > 4.0f && ape::Vec3Dot(toPlayer, home.zAxis) > 0.0f;
}

// The surround record the enemy holds is off screen.
bool ClaimOffScreen(const AISurroundRecord* record)
{
    return record && !record->onScreen;
}

} // namespace


// @func 0x00035DE0 EnemyAI::Think
bool EnemyAI::Think(float dt)
{
    Entity* player = PlayerCharacter();
    if (state == kState_Caught)
        return true;
    if (ThinkLeavesStateAlone(state))
        return false;
    if (flags1 & kF1_Hit)
        return ReactToHit(player);

    // Falls: a long drop kills, otherwise the falling state takes over.
    // While pushed (kEA_Bit1) the first 1.2 s of the state do not count.
    const bool pushHolds = (enemyFlagsA & kEA_Bit1) && !(stateTime > 1.2f);
    if (body && BodyIsEnabled(body) && state != 0x14 && state != 0x1F) {
        if (state == 0x20 || state == 0x2A || state == 0x2E || state == 0x2F) {
            if (BodyHeightAboveGround(body) > g_aiFatalFallDist.Get()) {
                fallTime += dt;
                if (fallTime > 0.15f && !pushHolds) {
                    SetState(0x39);
                    return true;
                }
            } else {
                fallTime = 0.0f;
            }
        }
        // NOTE: class bit 0x4000 of the character keeps it out of the fall.
        if (state != 0x35 && state != 0x20 && BodyMotionType(body) == 2 && BodyHeightAboveGround(body) > 2.0f &&
            !(character->classBits & 0x4000u) && !pushHolds)
            SetState(0x20);
    }

    // A scare / confuse / shrink reaction is running.
    if (reactionTime > 0.0f && state != 0x27 && !ThinkLeavesStateAlone(state) &&
        !(InReactionState(state) && !IsHelpless()) && state != 0x23 && state != 0x1F)
        SetState(0x27);

    // Answer a call for help: into combat against the player.
    if (!helpCallHeard)
        return false;
    if (InReactionState(state) && !IsHelpless())
        return false;
    helpCallHeard = 0;
    if ((flags0 & kF0_Bit0) || ThinkLeavesStateAlone(state) || !TargetReachable())
        return false;
    Engage(player);
    SetState(0x13);
    return true;
}

// Part of 0x00035DE0.
bool EnemyAI::ReactToHit(Entity* player)
{
    flags1 &= static_cast<uint8_t>(~kF1_Hit);
    hitImmunityTime = 0.25f;   // further hits are ignored for a moment
    StartOneShotScript(ape::NameHash("HitImpactA"));
    if (flags1 & kF1_Bit3)   // hit by the player
        StartOneShotScript(0x88845A44u);
    const bool heavy = PropBool(settings, AIProp::Enemy_Heavy);
    if (lastHitReaction == kReaction_20EE36)
        StartOneShotScript(heavy ? ape::NameHash("HeavyFireDamage") : ape::NameHash("LightFireDamage"));
    const ape::Vec3 awayFromHit = {-hitDirection.x, -hitDirection.y, -hitDirection.z, 0.0f};

    auto done = [this]() {
        silentHit = 0;
        return true;
    };

    if (lastHitReaction == kReaction_2DA0A51D) {
        CallForHelp();
        // Staggers; a second one while dead drops the body.
        SetState(CharacterHealth(character) <= 0.0f && state == 0x35 ? 0x20 : 0x35);
        return done();
    }

    if (CharacterHealth(character) <= 0.0f) {
        if (flags1 & kF1_Bit3)
            StartOneShotScript(ape::NameHash("DeathImpactFromPlayer"));
        FaceDirection(awayFromHit);
        if (state == 0x2A) {
            SetState(0x38);
            PlayClip(kClip_DeathFromStagger);
        } else {
            SetState(heavy ? 0x38 : 0x37);
        }
        return done();
    }

    if (state == 0x31 && heavy) {
        SetState(0x36);
        return done();
    }
    // Hit while knocked down or stunned: the attacker gets fought.
    if ((state == 0x31 || state == 0x33) && !AITargetingSuppressed())
        Engage(player);

    const int s = state;
    const bool grounded = body && BodyMotionType(body) == 1;
    if (flags0 & kF0_Bit0) {
        if (!heavy) {
            SetState(((enemyFlagsA & kEA_Bit4) && grounded) || IsHeavy() ? 0x31 : 0x2A);
        } else {
            if (!(enemyFlagsB & kEB_Bit1))
                field_1C = 0x13;
            if (s == 0x29 && targetDist < PropFloat(settings, AIProp::Enemy_CounterAttackRange) &&
                (stateRepeat >= 1 || Chance(0.5f))) {
                SetState(0x15);   // counter attack
            } else if (s == 0x2A) {
                SetState(0x2A);
            } else if (enemyFlagsA & kEA_Knockdown) {
                SetState(0x31);
            } else if ((enemyFlagsB & kEB_Projectile) && CharacterHasClip(characterComp, kClip_ProjectileHit)) {
                static_cast<components::AnimComponent*>(characterComp)
                    ->PlayAnim(1.0f, 0.25f, 0.0f, 0.0f, kClip_ProjectileHit, kLayer_Reaction, false, -1);
                EntitySetScriptState(entity, kClip_ProjectileHit);
            } else {
                SetState(0x29);
            }
        }
        FaceDirection(awayFromHit);
        return done();
    }

    // Not engaged: caught off guard.
    if ((enemyFlagsA & kEA_Bit1) && IsHeavy()) {
        SetState(0x21);
    } else if (silentHit && s != kState_Caught) {
        SetState(0x2B);   // a silent attack knocks it out
        FaceDirection(hitDirection);
    } else {
        enemyFlagsA |= kEA_Knockdown;
        SetState(((enemyFlagsA & kEA_Bit4) && grounded) || IsHeavy() ? 0x31 : 0x2A);
        if (!heavy)
            FaceDirection(awayFromHit);
    }
    enemyFlagsA &= static_cast<uint8_t>(~kEA_Bit1);
    return done();
}

// @func 0x00034598 EnemyAI::ChooseState
void EnemyAI::ChooseState()
{
    // A new state whose clip starts from its first loop.
    auto choose = [this](int next) {
        SetState(next);
        CharacterResetClipLoops(characterComp);
    };

    if (state == 0x1D) {   // proxy point clip: just play it again
        CharacterResetClipLoops(characterComp);
        PlayClip(proxyClip);
        return;
    }
    if ((flags0 & kF0_Bit0) && !(flags1 & kF1_Bit1))
        RefreshTarget();
    if (Entity* player = PlayerCharacter()) {
        if (CharacterIsDead(player) && (flags0 & kF0_Bit0)) {
            SetState(0x1C);
            return;
        }
    }
    // A pending taunt is played from the combat states.
    if (enemyFlagsA & kEA_Taunt) {
        enemyFlagsA &= static_cast<uint8_t>(~kEA_Taunt);
        switch (state) {
        case 2: case 3: case 0x13: case 0x14: case 0x15: case 0x17: case 0x18: case 0x19:
            SetState(0x1B);
            return;
        default:
            break;
        }
    }

    const bool engaged = (flags0 & kF0_Bit0) != 0;
    switch (state) {
    case 0:     // idle
        if (engaged)
            choose(0x13);
        else
            SetState(0);
        return;
    case 1:     // walking home
        if (engaged)
            choose(0x13);
        else if (IsWithinLeash())
            choose(0);
        return;

    case 2:     // turret
        if (PropBool(settings, AIProp::Enemy_Cover) && CoverOvertaken(*this)) {
            choose(5);
            return;
        }
        if ((!PropBool(settings, AIProp::Enemy_Cover) || PropBool(settings, AIProp::Enemy_AttackRequiresLOS)) &&
            TargetInAttackRange() && AttackAllowed()) {
            choose(3);
            return;
        }
        PlayClip(kClip_Idle);
        return;
    case 3:     // turret attack done
        choose(PropBool(settings, AIProp::Enemy_Cover) && CoverOvertaken(*this) ? 5 : 2);
        return;
    case 4:
    case 5:
        choose(2);
        return;
    case 6:     // running back to the turret spot
        if (IsWithinLeash())
            choose(2);
        return;

    case 7:     // heard something
        if (!PropBool(settings, AIProp::Enemy_AudioAlertInvestigate)) {
            choose(9);
            return;
        }
        PickSearchPoint();
        {
            ape::Vec3 toPoint;
            ape::Vec3Sub(toPoint, homePosition, transform.translation);
            const float distSq = ape::Vec3LengthSq(toPoint);
            if (distSq > leashRadius * leashRadius) {
                choose(8);
            } else if (distSq <= 1e-05f) {
                choose(9);
            } else {
                field_1C = 9;      // look around once turned to it
                SetFacing(toPoint);
                choose(kState_TurnInPlace);
            }
        }
        return;
    case 8:     // running to a search point
        if (IsWithinLeash())
            choose(searchStep == 2 ? 10 : 9);
        else if (NavAgentPathLength(navAgent) > NavSearchRadius())
            SetState(10);   // too far to walk: give up the search
        return;
    case 9:     // looking around at a search point; three points, then done
        if (PropBool(settings, AIProp::Enemy_Heavy)) {
            SetState(10);
        } else if (searchStep >= 2) {
            choose(10);
        } else {
            ++searchStep;
            if (PropBool(settings, AIProp::Enemy_Heavy)) {
                SetState(9);
            } else {
                PickSearchPoint();
                choose(8);
            }
        }
        return;
    case 10:    // search over: back to the patrol or home
        choose(PropBool(settings, AIProp::Enemy_Patrol) && proxyPoint ? 0x0C : 0);
        return;
    case 0x0B:
        PlayClip(kClip_Idle);
        return;
    case 0x0C:  // patrolling
        if (engaged) {
            SetState(0x13);
        } else if (IsWithinLeash()) {
            AIProxyPoint* reached = proxyPoint;
            AdvancePatrol();
            ReturnToProxyPoint();
            if (proxyPoint == reached) {
                // End of the patrol: this point becomes the spawn point.
                ape::Matrix34 home = ProxyPointTransform(reached);
                home.translation = homePosition;
                entity->objectRestoreTransform = home;
                field_1C = 0;
                SetState(0);
            }
        }
        return;
    case 0x0E:
    case 0x0F:
        choose(0x0F);
        return;
    case 0x11:
        SetState(0x14);
        return;

    case 0x13:  // chasing the target
        if (IsWithinLeash()) {
            AIManager* manager = GetAIManager();
            if (manager->timeSinceSeen > PropFloat(settings, AIProp::Enemy_LoseTargetTime) &&
                target == PlayerCharacter()) {
                // Lost the player: search around the last sighting.
                searchStep = 0;
                field_F0 = manager->lastPlayerPosition;
                PickSearchPoint();
                OnAlarm();
                stateAfterTurn = 8;
                return;
            }
        } else if (NavAgentPathLength(navAgent) > NavSearchRadius()) {
            OnAlarm();
            return;
        }
        if (PropFloat(settings, AIProp::Enemy_FarAttackRange) > 0.0f && IsTargetVisible() &&
            stateTime + stateRandom > PropFloat(settings, AIProp::Enemy_RangedAttackChaseFrequency) &&
            AttackAllowed()) {
            if (PropBool(settings, AIProp::Enemy_Heavy)) {
                // Heavies fire while running when they already face the target
                // (within 10 degrees).
                ape::Vec3 toTarget;
                ape::Vec3Sub(toTarget, GetTargetPosition(), transform.translation);
                toTarget.y = 0.0f;
                ape::Vec3Normalize(toTarget);
                const float cosine = ape::Vec3Dot(toTarget, transform.zAxis);
                if (std::fabs((cosine - 1.0f) * -3.14159274f) < 0.174533f) {
                    stateTime = 0.0f;
                    stateRandom = ape::RandomUnit(ape::g_gameRandom);
                    PlayClip(kClip_HeavyRangedTurn);
                    return;
                }
            }
            choose(0x14);
            return;
        }
        if (PropBool(settings, AIProp::Enemy_Heavy))
            PlayClip(kClip_Run);
        return;

    case 0x14:  // attack / counter-attack done
    case 0x15:
        if (enemyFlagsB & kEB_Bit1) {
            if (PropBool(settings, AIProp::Enemy_Cover)) {
                choose(2);
            } else {
                moveClip = kClip_Run;
                choose(6);
            }
            return;
        }
        if (targetDist < PropFloat(settings, AIProp::Enemy_OptimalTargetRangeMin) &&
            !PropBool(settings, AIProp::Enemy_Heavy)) {
            choose(0x17);   // too close: back off
            return;
        }
        if (!IsHeavy() && (currentClip == PropHash(settings, AIProp::Enemy_CombatAttackFarAnim) ||
                           currentClip == PropHash(settings, AIProp::Enemy_CombatAttackRangedAnim))) {
            choose(0x19);
            return;
        }
        if (targetDist > PropFloat(settings, AIProp::Enemy_OptimalTargetRangeMax) || ClaimOffScreen(claimSlot))
            choose(0x13);
        else
            choose(0x19);
        return;
    case 0x16:  // circling / waiting at range
    case 0x17:
    case 0x18:
    case 0x19:
        if (targetDist < PropFloat(settings, AIProp::Enemy_OptimalTargetRangeMax) && IsTargetVisible()) {
            if (AttackAllowed())
                choose(0x14);
            else if (ClaimOffScreen(claimSlot))
                choose(0x13);
            else
                choose(0x19);
        } else {
            choose(0x13);
        }
        return;

    case 0x1C:
    case 0x24:
    case 0x28:
    case 0x2C:
    case 0x31:
    case 0x33:
    case 0x3A:
        return;     // these states end on their own (UpdateState / scripts)
    case 0x1F:
        SetState(0x20);
        return;
    case 0x23:
        SetState(0x1F);
        return;
    case 0x25:
    case 0x35:
        choose(0x20);
        return;
    case 0x26:
        if (CharacterHasClip(characterComp, kClip_GetupB))
            choose(0x27);
        else
            SetState(0x26);
        return;
    case 0x27:
        if (IsWithinLeash())
            choose(0x27);
        return;
    case 0x29:  // blocked: counter when close enough
        choose(targetDist < PropFloat(settings, AIProp::Enemy_CounterAttackRange) ? 0x15 : 0x14);
        return;
    case 0x2A:
        if (!(enemyFlagsA & kEA_Bit1))
            SetState(0x2E);
        return;
    case 0x2B:
        if (!(enemyFlagsA & kEA_Bit7))
            SetState(0x2D);
        return;
    case 0x2D:  // sneak attack failed: fight the player
        Engage(PlayerCharacter());
        choose(0x14);
        return;
    case 0x2E:
    case 0x30:
        SetState((enemyFlagsA & 0x20) ? 0x31 : 0x36);
        return;
    case 0x2F:
        choose(0x30);
        return;
    case 0x32:
        SetState(0x33);
        return;
    case 0x36:  // getting up
        if (PropBool(settings, AIProp::Enemy_Cover) && !(enemyFlagsB & 0x01))
            choose(4);
        else if (engaged && !IsHeavy())
            choose(0x16);
        else
            choose(field_1C);
        return;
    case 0x37:
        choose(0x38);
        return;
    case 0x38:
    case 0x39:
        choose(0x3A);
        return;

    default:
        // Airborne bodies fall; otherwise the state queued after a turn, or
        // the base state.
        if (body && BodyMotionType(body) == 2 && BodyHeightAboveGround(body) > 2.0f)
            choose(0x20);
        else if (stateAfterTurn != -1)
            choose(stateAfterTurn);
        else
            choose(field_1C);
        return;
    }
}

// @func 0x00039670 EnemyAI::UpdateState
void EnemyAI::UpdateState(float dt)
{
    stateTime += dt;
    // Movement mode of the body: 1 on the ground, 2 in the air.
    const bool bodyOnGround = body && BodyMotionType(body) == 1;

    switch (state) {
    case 0: {   // idle: slide the last bit onto the spawn point
        ape::Vec3 toHome;
        ape::Vec3Sub(toHome, entity->RestoreTransform().translation, transform.translation);
        toHome.y = 0.0f;
        if (ape::Vec3LengthSq(toHome) > 1e-05f) {
            ape::Vec3 step;
            ape::Vec3Scale(step, toHome, 0.2f);
            ape::Vec3 position;
            ape::Vec3Add(position, transform.translation, step);
            SetPosition(position);
        }
        TryPatrolInteraction(kClip_PatrolInteraction);
        return;
    }
    case 2: {   // turret
        const bool cover = PropBool(settings, AIProp::Enemy_Cover);
        if (attackTimer > 0.0f) {
            attackTimer -= dt;
            if (attackTimer <= 0.0f)
                SetState(cover && !(enemyFlagsB & 0x01) ? 4 : 3);
        }
        if (!PropBool(settings, AIProp::Enemy_Cover) || !target)
            return;
        if (PropBool(settings, AIProp::Enemy_AttackRequiresLOS) && TargetInAttackRange() && AttackAllowed()) {
            SetState(3);
            return;
        }
        idleTimer -= dt;
        if (idleTimer < 0.0f && !(enemyFlagsB & 0x01)) {
            // Peek out when the target is in front of the cover and not close.
            ape::Vec3 toTarget;
            ape::Vec3Sub(toTarget, target->Position(), transform.translation);
            if (ape::Vec3Dot(toTarget, entity->objectRestoreTransform.zAxis) > 0.0f && targetDist > 7.0f)
                SetState(4);
        }
        return;
    }
    case 3:
        if (enemyFlagsA & kEA_Taunt)
            ChooseState();
        return;
    case 5: {   // into cover: ease onto the spot at the end of the clip
        const float progress = CharacterClipProgress(characterComp);
        if (!(progress > 0.9f))
            return;
        const ape::Vec3& home = entity->objectRestoreTransform.translation;
        const float dx = home.x - transform.translation.x;
        const float dz = home.z - transform.translation.z;
        if (dx * dx + dz * dz > 1e-05f) {
            const float t = std::clamp((CharacterClipProgress(characterComp) - 0.9f) * 10.0f, 0.0f, 1.0f);
            transform.translation.x += dx * t;
            transform.translation.z += dz * t;
        }
        return;
    }
    case 0x0B:  // waiting for the voice-over before the job fails
        if (stateTime > 1.0f && (stateTime > 3.0f || !audio::IsTrackedVoicePlaying(kVoice_JobFail)))
            GameStateNotify();
        return;
    case 0x0C:  // patrol
        if (!followEntity) {
            if (idleTimer > 0.0f) {
                idleTimer -= dt;
                if (idleTimer < 0.0f) {
                    proxyClip = PropHash(settings, AIProp::Enemy_IdleAnimClip);
                    SetState(0x0D);
                }
            }
        } else {
            // Following an entity: walk, run to catch up or idle when close
            // and it stands still.
            homePosition = followEntity->Position();
            if ((flags0 & kF0_NavMoving) && navAgent) {
                NavAgentRequestGoal(navAgent, homePosition);
                homePosition = NavAgentGoal(navAgent);
            }
            ape::Vec3 delta;
            ape::Vec3Sub(delta, followEntity->Position(), transform.translation);
            const float dist = std::sqrt(ape::Vec3LengthSq(delta));
            uint32_t clip = kClip_WalkHome;
            if (dist > followDistance + 5.0f) {
                CharacterSetLayerSpeed(characterComp, 0, 1.0f);
                clip = kClip_Run;
            } else if (dist < followDistance &&
                       (ape::Vec3LengthSq(followEntity->GetVelocity()) < 1e-05f || dist < followDistance * 0.5f)) {
                clip = PropHash(settings, AIProp::Enemy_IdleAnimClip);
            } else {
                CharacterSetLayerSpeed(characterComp, 0, dist / followDistance);
            }
            if (clip != moveClip) {
                moveClip = clip;
                if (CharacterPlayClip(characterComp, clip))
                    currentClip = clip;
            }
        }
        TryPatrolInteraction(kClip_PatrolInteraction);
        return;
    case 0x13: {   // chase
        homePosition = claimSlot ? claimSlot->lastGoodPoint : GetTargetPosition();
        if ((flags0 & kF0_NavMoving) && navAgent) {
            NavAgentRequestGoal(navAgent, homePosition);
            homePosition = NavAgentGoal(navAgent);
        }
        if (IsWithinLeash()) {
            if (IsTargetVisible() && AttackAllowed()) {
                SetState(0x14);
                return;
            }
            AIManager* manager = GetAIManager();
            if (manager->timeSinceSeen > PropFloat(settings, AIProp::Enemy_LoseTargetTime) &&
                target == PlayerCharacter()) {
                EntitySetScriptState(entity, kScriptState_Alarm);
                Disengage();
                searchStep = 0;
                field_F0 = manager->lastPlayerPosition;
                PickSearchPoint();
                SetState(8);
            } else {
                SetState(0x19);
            }
        } else if (IsTargetVisible() && targetDist < PropFloat(settings, AIProp::Enemy_OptimalTargetRangeMax) &&
                   AttackAllowed()) {
            SetState(0x14);
        }
        return;
    }
    case 0x1F:
    case 0x37:  // thrown / launched: the body came to rest
        if (bodyOnGround && bodyMotion == 2)
            SetState(state == 0x1F ? 0x21 : 0x38);
        return;
    case 0x20:  // falling
        if (bodyOnGround)
            SetState(0x21);
        if (stateTime > 2.0f)
            SetState(0x39);
        return;
    case 0x24:
        if (body) {
            const float height = BodyHeightAboveGround(body);
            if (height > 0.0f && height < 4.0f)
                SetState(0x25);
        }
        return;
    case 0x25:
        if (bodyOnGround)
            SetState(0x21);
        return;
    case 0x27:  // scared / confused for reactionTime
        if (reactionTime > 0.0f) {
            reactionTime -= dt;
            if (reactionTime <= 0.0f) {
                if (stateScript) {
                    // NOTE: flag 0x200 of the script instance (+0x88), read
                    // as "remove once finished".
                    stateScript->SetRemoveWhenFinished(true);
                    stateScript = nullptr;
                }
                SetTarget(PlayerCharacter());
                SetState(field_1C);
            }
        }
        return;
    case 0x2A:  // knocked down
    case 0x2F: {
        fallTopHeight = std::max(fallTopHeight, transform.translation.y);
        if (!bodyOnGround || !(bodyMotion == 2 || stateTime > 0.7f))
            return;
        if (state == 0x2F) {
            SetState(0x30);
            return;
        }
        if ((enemyFlagsA & kEA_Bit1) && !(enemyFlagsA & kEA_Bit0)) {
            // Thrown into something: the impact hurts (once).
            EntityDamage(character, g_aiImpactDamage.Get(), PlayerCharacter(), 0);
            flags1 &= static_cast<uint8_t>(~kF1_Hit);
            enemyFlagsA |= kEA_Bit0;
        }
        if (CharacterIsDead(character)) {
            SetState(0x38);
            if (CharacterPlayClip(characterComp, kClip_Collapse))
                currentClip = kClip_Collapse;
        } else {
            SetState(IsHeavy() ? 0x36 : 0x2E);
        }
        return;
    }
    case 0x2B:  // sneak attack window
        if (stateTime > g_aiSneakAttackWindow.Get())
            SetState((enemyFlagsA & kEA_Bit7) ? 0x2C : 0x2D);
        return;
    case 0x31:  // stunned
        if (stateTime + stateRandom >= PropFloat(settings, AIProp::Enemy_StunTime)) {
            Entity* player = PlayerCharacter();
            if (!IsHeavy() && player && !g_cheatUndetectable.Get()) {
                SetTarget(player);
                PickSearchPoint();
                field_1C = 8;
            }
            SetState(0x36);
        }
        return;
    case 0x33: {   // asleep
        const float sleepTime = PropFloat(settings, AIProp::Enemy_SleepTime);
        if (sleepTime > 0.0f && stateTime + stateRandom >= sleepTime)
            SetState(0x34);
        return;
    }
    case 0x3B:
        if (IsWithinLeash())
            SetState(0x1C);
        return;
    default:
        return;
    }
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

namespace sly {
namespace levels {
namespace ai {

namespace {
// Enemy messages. NOTE: the names are not in the binary; named after their effect.
constexpr uint32_t kMsg_PlayerCaught = 0x9A986484u;
constexpr uint32_t kMsg_Noise = ape::NameHash("AudioAlert");  // heard within Enemy.AudioAlertHeightMin..Max
constexpr uint32_t kMsg_LoudNoise = 0x39EE3E3Au;      // heard at any height
constexpr uint32_t kMsg_LookAtOn = ape::NameHash("EnableLookAtTarget");
constexpr uint32_t kMsg_LookAtOff = 0xFA81ADEBu;
constexpr uint32_t kMsg_LookAtStop = 0x10B77E74u;     // look-at off, its blend left alone
constexpr uint32_t kMsg_AimOn = 0x55787B52u;
constexpr uint32_t kMsg_AimOff = 0x34E65E6Du;
constexpr uint32_t kMsg_AimPitchOff = 0x15C24576u;
constexpr uint32_t kMsg_Scared = 0x04861257u;
constexpr uint32_t kMsg_Shrunk = ape::NameHash("SilentObliteration");
constexpr uint32_t kMsg_Attacked = 0xE0622733u;
constexpr uint32_t kMsg_LostSight = ape::NameHash("AbortIfNoLOS");
constexpr uint32_t kMsg_KillSilent = ape::NameHash("PlayerKill");
constexpr uint32_t kMsg_KillInstant = 0x0023335Eu;
constexpr uint32_t kMsg_Knockout = 0x0026E045u;
constexpr uint32_t kMsg_Die = ape::NameHash("SneakAttackStart");
constexpr uint32_t kMsg_RemoteStuck = ape::NameHash("BombAttached");    // one of Bentley's remotes stuck to him
constexpr uint32_t kMsg_BeingCarried = ape::NameHash("BeingCarried");
constexpr uint32_t kMsg_State2D = 0x782B4B5Au;
constexpr uint32_t kBone_Head = 0x0021C5E0u;
constexpr uint32_t kClip_Knockout = ape::NameHash("DeathImpact");
constexpr int kState_Investigate = 7;
constexpr int kState_Search = 8;
constexpr int kState_Panic = 0x26;
constexpr int kState_Knockout = 0x38;

// Takes control away from a caught player: a character's controller is
// switched off and reset, a vehicle disabled.
void FreezeCaughtPlayer(Entity* player)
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

// States in which a noise is ignored. NOTE: grouped from the console's
// range tests.
bool IgnoresNoise(int s)
{
    if (s <= 0x1B)
        return false;
    if (s <= 0x1E)
        return true;
    if (s <= 0x23)
        return false;
    return s == 0x24 || s == 0x25 || s == 0x28 || s == 0x2B || s == 0x2C || (s >= 0x37 && s <= 0x3E);
}

void SetLookAtBlend(Entity* e, float blend)
{
    auto* controller = static_cast<anim::AnimController*>(e->animController);
    if (controller && controller->lookAt)
        controller->lookAt->blendTarget = blend;
}
} // namespace

// @func 0x00031008 EnemyAI::OnMessage
void EnemyAI::OnMessage(const entity::EntityMessage& msg)
{
    if (state == kState_Caught)
        return;
    switch (msg.id) {
    case kMsg_PlayerCaught: {
        if (Entity* player = PlayerCharacter())
            FreezeCaughtPlayer(player);
        // A fixed camera from the current view onto the enemy's head.
        if (entity::GameCamera* camera = g_game ? g_game->camera : nullptr) {
            entity::CameraView view;
            camera->GetView(view);
            const ape::Matrix34 head = character->BoneTransformByName(kBone_Head, true, true);
            const ape::Vec3& eye = view.transform.translation;
            ape::Vec3 dir = {head.translation.x - eye.x, head.translation.y - eye.y, head.translation.z - eye.z, 0.0f};
            float inverse = 1.0f / std::sqrt(dir.x * dir.x + dir.y * dir.y + dir.z * dir.z);
            dir = {dir.x * inverse, dir.y * inverse, dir.z * inverse, 0.0f};
            ape::Vec3 side = {dir.z, 0.0f, -dir.x, 0.0f};
            inverse = 1.0f / std::sqrt(side.x * side.x + side.z * side.z);
            side = {side.x * inverse, 0.0f, side.z * inverse, 0.0f};
            ape::Matrix34 frame;
            frame.xAxis = side;
            frame.yAxis = {dir.y * side.z - dir.z * side.y, dir.z * side.x - dir.x * side.z,
                           dir.x * side.y - dir.y * side.x, 0.0f};
            frame.zAxis = dir;
            frame.translation = {eye.x, eye.y, eye.z, 0.0f};
            camera->PushMode(2.0f, new camera::FixedCameraMode(camera, frame, view.field_40, nullptr), false);
        }
        if (state == kState_Caught)
            return;
        Engage(PlayerCharacter());
        SetState(kState_Caught);
        return;
    }
    case kMsg_Noise:
    case kMsg_LoudNoise: {
        if (!PropBool(settings, AIProp::Enemy_Awareness) || !(PropFloat(settings, AIProp::Enemy_AudioAlertRadius) > 0.0f) ||
            g_cheatUndetectable)
            return;
        const ape::Vec3 source = msg.sender->transform.translation;
        const float dy = source.y - transform.translation.y;
        if (msg.id != kMsg_LoudNoise &&
            !(dy > PropFloat(settings, AIProp::Enemy_AudioAlertHeightMin) &&
              dy < PropFloat(settings, AIProp::Enemy_AudioAlertHeightMax)))
            return;
        field_F0 = source;
        searchStep = 0;
        if (IgnoresNoise(state) || (flags0 & kF0_Bit0))
            return;
        field_1C = kState_Search;
        if (state == 0x1F)
            return;
        if ((state >= 0x29 && state <= 0x3A) || IsHelpless())
            return;
        if (!IsCalm()) {
            SetState(kState_Investigate);
        } else if (state != kState_Investigate) {
            PickSearchPoint();
            SetState(kState_Search);
        }
        return;
    }
    case kEvent_CallForHelp: {
        Entity* caller = msg.sender;
        if ((flags0 & kF0_Bit0) || caller == entity || !PropBool(settings, AIProp::Enemy_RespondToDistressCall))
            return;
        helpCallHeard = 1;
        if (!caller)
            return;
        const float dy = caller->transform.translation.y - transform.translation.y;
        if (dy < PropFloat(settings, AIProp::Enemy_CallForHelpHeightMin) ||
            dy > PropFloat(settings, AIProp::Enemy_CallForHelpHeightMax))
            helpCallHeard = 0;
        return;
    }
    case kMsg_LookAtOn:
        enemyFlagsB |= kEB_LookAt;
        SetLookAtBlend(entity, 1.0f);
        return;
    case kMsg_LookAtOff:
        enemyFlagsB &= uint8_t(~kEB_LookAt);
        SetLookAtBlend(entity, 0.0f);
        return;
    case kMsg_LookAtStop:
        enemyFlagsB &= uint8_t(~kEB_LookAt);
        return;
    case kMsg_AimOn:
        enemyFlagsB |= kEB_Aim | kEB_AimPitch;
        return;
    case kMsg_AimOff:
        enemyFlagsB &= uint8_t(~(kEB_Aim | kEB_AimPitch));
        return;
    case kMsg_AimPitchOff:
        enemyFlagsB &= uint8_t(~kEB_AimPitch);
        return;
    case kMsg_Scared:
        reactionTime = g_aiScareTime;
        return;
    case kMsg_Shrunk:
        shrinkTimer = g_aiShrinkTime;
        if (EntityComponent* pieces = entity::EntityComponent14(character))
            pieces->SetVisible(false, true);
        return;
    case kMsg_Attacked:
        OnAttacked(msg.sender);
        return;
    case kMsg_LostSight:
        if (!IsTargetVisible())
            SetState(field_1C);
        return;
    case kMsg_KillSilent:
        flags1 |= kF1_Bit3;
        [[fallthrough]];
    case kMsg_KillInstant:
        Kill();
        entity->SetBusyFlag(true);
        entity->flags2 |= entity::kEnt2_NoUpdate;
        return;
    case kMsg_Knockout:
        flags1 |= kF1_Bit3;
        SetState(kState_Knockout);
        if (static_cast<components::AnimComponent*>(characterComp)->PlayAnim(1.0f, 0.25f, 0.0f, 0.0f, kClip_Knockout,
                                                                               0, false, -1))
            currentClip = kClip_Knockout;
        return;
    case kMsg_Die:
        if (state != kState_DeathA)
            SetState(kState_DeathA);
        return;
    case kEvent_Pushed:
        SetState(0x2A);
        return;
    case kMsg_RemoteStuck:   // the same busy states as for a noise keep him from it
        if (!IgnoresNoise(state) && !IsHelpless() && !IsHeavy())
            SetState(kState_Panic);
        return;
    case kMsg_BeingCarried:
        SetState(0x28);
        return;
    case kMsg_State2D:
        SetState(0x2D);
        return;
    default:
        AIController::OnMessage(msg);
        return;
    }
}

// @func 0x00033BB0 EnemyAI::OnContact
void EnemyAI::OnContact(physics::ContactPointEvent& event)
{
    constexpr uint32_t kMsg_Squash = 0xB939F916u;   // NOTE: message name not known
    constexpr int kState_Grabbed = 0x28;
    constexpr int kState_Thrown = 0x2A;
    constexpr uint8_t kEA_WallHit = 0x04;
    constexpr uint64_t kClass_Player = 1;
    const physics::Body* mine = body ? static_cast<components::PhysicsComponent*>(body)->body : nullptr;
    const physics::Body* other = event.bodies[0] == mine ? event.bodies[1] : event.bodies[0];
    Entity* otherEntity = physics::OwnerEntity(other);

    if (shrinkTimer > g_aiShrinkTime * 0.1f) {
        Entity* player = PlayerCharacter();
        if (otherEntity && player && player->HasTypeBit(1) && otherEntity == player)
            PostGameMessage(otherEntity, entity, kMsg_Squash, 0, true);
    }
    // PC: the character model meets the ground in the frame of the throw itself, before the state changes
    // to thrown (on the console the world steps after that): pushed off, he is held no more.
    if (state == kState_Grabbed && !(enemyFlagsA & kEA_Bit1))
        event.disabled = true;
    if (state != kState_Thrown || (enemyFlagsA & kEA_WallHit))
        return;
    if (otherEntity && !(otherEntity->classBits & kClass_Player))
        PostGameMessage(entity, otherEntity, kMsg_Squash, 0, true);
    if ((enemyFlagsA & kEA_Bit1) && !(enemyFlagsA & kEA_Bit0)) {
        PostGameMessage(otherEntity, entity, kMsg_Squash, 0, true);
        enemyFlagsA |= kEA_Bit0;
    }
    if (std::fabs(event.normal.y) < 0.5f) {
        FaceDirection(event.normal);
        enemyFlagsA |= kEA_WallHit;
    }
}

} // namespace ai
} // namespace levels
} // namespace sly

// openTIT - Player buddy behaviour (vtable 0x00B0E1B8).
#include "sly/levels/ai/AIBehaviours.h"

#include "ape/core/ApeString.h"
#include "ape/math/ApeMatrixOps.h"
#include "sly/levels/ai/AIComponent.h"
#include "sly/levels/ai/AIHooks.h"
#include "sly/levels/GameServices.h"
#include "sly/levels/nav/NavGraph.h"
#include "sly/entity/Character.h"
#include "sly/entity/CharacterHooks.h"
#include "sly/entity/GameEntityHooks.h"
#include "sly/game/GameMath.h"
#include "sly/game/WorldInterface.h"
#include "sly/physics/PhysicsWorld.h"
#include "sly/entity/PhysicsHooks.h"
#include "ape/sys/ApeFrameClock.h"
#include "ape/world/ApeDef.h"
#include "ape/world/ApeObj.h"
#include "ape/world/ApeInstances.h"

#include <algorithm>
#include <cmath>

namespace sly {
namespace levels {
namespace ai {

namespace {

const ape::Vec3 kUp = {0.0f, 1.0f, 0.0f, 0.0f};   // 0x01164B60

constexpr uint32_t kClip_Sprint = ape::NameHash("Sprint");
constexpr uint32_t kScriptState_Release = ape::NameHash("ExitShellInstant");

// Buddy messages (EntityMessage::id). NOTE: names unknown.
constexpr uint32_t kMsg_SetFlag40 = ape::NameHash("DoNotEngage");
constexpr uint32_t kMsg_ClearFlag40 = 0x7D2BB408u;
constexpr uint32_t kMsg_SetFlag20 = ape::NameHash("TurtleInCombat");
constexpr uint32_t kMsg_Mode0 = ape::NameHash("nodamagenoreact");
constexpr uint32_t kMsg_Mode1 = 0x632B318Bu;
constexpr uint32_t kMsg_Mode2 = ape::NameHash("DamageOnly");
constexpr uint32_t kMsg_Mode3 = 0x5A7E7E77u;
constexpr uint32_t kMsg_Warp = ape::NameHash("Teleport");

// Script commands (OnScriptCommand).
constexpr uint32_t kCmd_Idle = ape::NameHash("Idle");
constexpr uint32_t kCmd_Follow = ape::NameHash("follow");
constexpr uint32_t kCmd_Return = ape::NameHash("return");
constexpr uint32_t kCmd_GotoPos = ape::NameHash("gotopos");
constexpr uint32_t kCmd_GotoPos2 = ape::NameHash("Guard");  // NOTE: name unknown, same as "gotopos"
constexpr uint32_t kCmd_PlayClip = ape::NameHash("PlayAnim");  // NOTE: name unknown ("anim")
constexpr uint32_t kCmd_FollowEntity = ape::NameHash("Chase");
constexpr uint32_t kCmd_CarryTo = ape::NameHash("ChasePlayAnim");
constexpr uint32_t kSpeed_Walk = ape::NameHash("Walk");
constexpr uint32_t kSpeed_Run = ape::NameHash("Run");

constexpr uint32_t kClip_Jump = ape::NameHash("Jump");
constexpr uint32_t kClip_Alerted = 0x1193B352u;      // NOTE: name unknown
constexpr uint32_t kClip_Calm = 0x11EB856Bu;         // NOTE: name unknown
constexpr uint32_t kEvent_Activate = ape::NameHash("activate");
constexpr uint32_t kLocator_Land = 0x2AF3A6ADu;      // NOTE: name unknown

// Pad actions of the ControlAI input (two bits each: held, pressed).
constexpr int kAction_Sprint = 3;
constexpr int kAction_Attack = 4;

// Body request flags (BodySetRequestFlags).
constexpr uint32_t kBodyRequest_FollowEntity = 0x80000000u;
constexpr uint32_t kBodyRequest_Launch = 0x40000000u;

float DistanceSq(const ape::Vec3& a, const ape::Vec3& b)
{
    const float dx = a.x - b.x, dy = a.y - b.y, dz = a.z - b.z;
    return dz * dz + dx * dx + dy * dy;
}

bool IsIdentity(const ape::Matrix34& m)
{
    return m.xAxis.x == 1.0f && m.xAxis.y == 0.0f && m.xAxis.z == 0.0f &&
           m.yAxis.x == 0.0f && m.yAxis.y == 1.0f && m.yAxis.z == 0.0f &&
           m.zAxis.x == 0.0f && m.zAxis.y == 0.0f && m.zAxis.z == 1.0f &&
           m.translation.x == 0.0f && m.translation.y == 0.0f && m.translation.z == 0.0f;
}

void PressAction(uint32_t& actions, int action)
{
    actions = (actions & ~(3u << (action * 2))) | (3u << (action * 2));
}

// The level AI noticed a threat to the player (manager alert with its
// threat timer still running).
bool PlayerThreatened()
{
    const AIManager* manager = GetAIManager();
    return manager && manager->alert && manager->attackRecovery > 0.0f;
}

} // namespace

// @func 0x00024048 PlayerAI::SetMode
void PlayerAI::SetMode(int newMode)
{
    if (newMode == 0 || newMode == 1)
        flags1 |= kF1_HitLocked;
    else if (newMode == 2 || newMode == 3)
        flags1 &= static_cast<uint8_t>(~kF1_HitLocked);
    mode = newMode;
}

// @func 0x000240C0 PlayerAI::Attach
void PlayerAI::Attach(Entity* newEntity)
{
    auto* component = static_cast<AIComponent*>(newEntity->GetComponent0D());
    settings = component ? component->GetSettings() : nullptr;
    AIController::Attach(newEntity);
    character = (newEntity && (newEntity->typeBits[0] & 0x8u)) ? newEntity : nullptr;
    EntitySetEngaged(entity, true);
    AnimControllerSetEngaged(entity, true);
    carryTime = 0.0f;
    field_154 = 20.0f;
    platformLink = nullptr;
    followEntity = nullptr;
    buddyFlags &= static_cast<uint8_t>(~(kBuddy_Flag20 | kBuddy_Flag40));
    startPosition = transform.translation;
    SetMode(1);
    SetState(2);
}

void PlayerAI::PopState()
{
    if (stateDepth != 0)
        --stateDepth;
    SetState(stateStack[stateDepth]);
}

// @func 0x00024230 PlayerAI::SetActive
void PlayerAI::SetActive(bool active)
{
    if (active)
        return;
    if (state == 1) {
        PopState();
    } else if (state == 0x0C) {
        SetState(0x0D);
        PopState();
        EntitySetScriptState(entity, kScriptState_Release);
    } else if (state == 0x0D) {
        PopState();
        EntitySetScriptState(entity, kScriptState_Release);
    }
}

// @func 0x000243D0 PlayerAI::Update
void PlayerAI::Update(float dt)
{
    // The buddy follows its physics body.
    if (body)
        ape::Matrix34FromRotationTranslation(transform, BodyRotation(body), BodyPosition(body));
    if ((entity->flags & (0x40u | 0x20u)) || (entity->classBits & 1u))
        return;
    PreUpdate(dt);
    if (!Think(dt) && characterComp &&
        ((flags1 & kF1_ForceRethink) || CharacterClipFinished(characterComp) || IsWithinLeash()))
        ChooseState();
    UpdateState(dt);
    UpdateNavigation();
    lastPosition = transform.translation;
    moveSpeed = 1;
}

// @func 0x00024660 PlayerAI::PreUpdate
void PlayerAI::PreUpdate(float dt)
{
    (void)dt;
}

// @func 0x000248D0 PlayerAI::OnMessage
void PlayerAI::OnMessage(const entity::EntityMessage& msg)
{
    switch (msg.id) {
    case kMsg_SetFlag40:
        buddyFlags |= kBuddy_Flag40;
        if (state == 5)
            PopState();
        break;
    case kMsg_Mode0:
        mode = 0;
        break;
    case kMsg_Warp: {
        bool warped = false;
        for (int i = 0; i < stateDepth; ++i) {
            if (stateStack[i] == 0x0B) {
                WarpTo(linkEnd);
                warped = true;
                break;
            }
        }
        if (!warped)
            WarpTo(state == 7 ? navGoal : homePosition);
        break;
    }
    case kMsg_Mode2:
        mode = 2;
        break;
    case kMsg_ClearFlag40:
        buddyFlags &= static_cast<uint8_t>(~kBuddy_Flag40);
        break;
    case kMsg_Mode1:
        mode = 1;
        break;
    case kMsg_Mode3:
        mode = 3;
        break;
    case kMsg_SetFlag20:
        buddyFlags |= kBuddy_Flag20;
        break;
    default:
        break;
    }
    AIController::OnMessage(msg);
}

// @func 0x00024670 PlayerAI::WarpTo
void PlayerAI::WarpTo(const ape::Vec3& point)
{
    stateDepth = 0;
    SetState(stateStack[0]);
    SetFacing({point.x - transform.translation.x, point.y - transform.translation.y,
               point.z - transform.translation.z, 0.0f});
    const ape::Vec3 z = facing;
    transform.xAxis = {kUp.y * z.z - kUp.z * z.y, kUp.z * z.x - kUp.x * z.z, kUp.x * z.y - kUp.y * z.x, 0.0f};
    transform.yAxis = kUp;
    transform.zAxis = z;
    transform.translation = {kUp.x * 3.0f + point.x - z.x, kUp.y * 3.0f + point.y - z.y,
                             kUp.z * 3.0f + point.z - z.z, 0.0f};
    EntitySetTransform(entity, transform);
    BodySync(body);
    navGoal = point;
    OnNavGoalChanged();
}

// @func 0x00024B50 PlayerAI::OnScriptCommand
void PlayerAI::OnScriptCommand(uint32_t command, uint32_t arg1, uint32_t arg2, float value)
{
    entity->SetActive(false);
    stateDepth = 0;
    switch (command) {
    case kCmd_FollowEntity:
        entity->classBits &= ~uint64_t(1);
        followEntity = entity::FindEntity(arg2);
        leashRadius = value;
        SetState(kState_FollowEntity);
        break;
    case kCmd_Idle:
        SetState(kState_Idle);
        break;
    case kCmd_PlayClip:
        currentClip = arg1;
        SetState(kState_PlayClip);
        break;
    case kCmd_Return:
        CharacterStopClip(characterComp);
        stateDepth = 0;
        SetState(stateStack[0]);
        break;
    case kCmd_Follow:
        SetState(kState_Follow);
        break;
    case kCmd_CarryTo:
        entity->classBits &= ~uint64_t(1);
        followEntity = entity::FindEntity(arg2);
        leashRadius = value;
        currentClip = arg1;
        CharacterPlayClip(characterComp, arg1);
        SetState(kState_Carry);
        break;
    case kCmd_GotoPos:
    case kCmd_GotoPos2: {
        if (arg2 == 0)
            break;
        if (auto* point = ape::world::ApeTInstanceList<ape::world::ApePointInstance>::Find(arg2)) {
            startPosition = point->GetLocal().translation;
            MoveHomeTo(startPosition);
        }
        if (value > 0.0f)
            field_154 = value;
        if (arg1 == kSpeed_Walk)
            moveSpeed = 0;
        else if (arg1 == kClip_Sprint)
            moveSpeed = 2;
        else
            moveSpeed = 1;   // "Run" and anything else
        stateDepth = 0;
        SetState(kState_GotoPos);
        break;
    }
    default:
        break;
    }
}

// @func 0x000250A0 PlayerAI::FillControlInput
void PlayerAI::FillControlInput(components::ControlComponent::Input& input)
{
    if (!character)
        return;
    input.move = {0.0f, 0.0f, 0.0f, 0.0f};
    input.magnitude = 0.0f;
    // Sprint, attack and actions 5/6 are let go; action 0 loses its "pressed" bit.
    input.actions[0] &= ~(0x2u | (0xFFu << 6));
    if (!(flags0 & kF0_Leashed) && state != kState_Jump && state != kState_TurnToJump)
        return;

    const float distance = std::sqrt(DistanceSq(homePosition, transform.translation));
    const bool airborne = entity::EntityGetState(character, 0) == 1;
    const bool attackFrame = (ape::GetFrameClock().frame & 3u) == 0;
    auto walkAlongFacing = [&]() {
        input.move = facing;
        input.magnitude = 1.0f;
    };

    bool chase = false;
    if (state == kState_Attack && !airborne) {
        const ape::Vec3& forward = transform.zAxis;
        const float facingTarget = targetDir.x * forward.x + targetDir.y * forward.y + targetDir.z * forward.z;
        if (targetDist > leashRadius + 0.5f || facingTarget <= 0.0f || !target) {
            chase = true;
        } else {
            // A target whose controller is busy in one of its special states
            // (41-58) and not helpless is left alone.
            auto* other = static_cast<AIController*>(target->listener);
            bool leaveAlone = false;
            if (other && other->IsListedActive() && other->state > 0x28 && other->state < 0x3B)
                leaveAlone = !other->IsHelpless();
            if (!leaveAlone && other) {
                walkAlongFacing();
                if (attackFrame)
                    PressAction(input.actions[0], kAction_Attack);
            }
        }
    }

    if (distance <= leashRadius && !chase)
        return;
    walkAlongFacing();
    if (state == kState_GotoPos) {
        if (moveSpeed == 0)
            input.magnitude = 0.6f;
        else if (moveSpeed == 2 && distance > leashRadius + 3.0f)
            PressAction(input.actions[0], kAction_Sprint);
    } else if (distance >= leashRadius + 1.0f || state == kState_Attack) {
        if (distance > leashRadius + 3.0f && (state == kState_Follow || state == kState_FollowEntity))
            PressAction(input.actions[0], kAction_Sprint);
    } else {
        // Slow down over the last metre.
        input.magnitude = std::max(std::min(distance - leashRadius, 1.0f), 0.6f);
    }
}

// @func 0x00024AD8 PlayerAI::OnDamaged
void PlayerAI::OnDamaged(float amount, uint32_t kind, const AIDamageInfo* info)
{
    (void)kind;
    if (amount > 0.0f)
        EntityDamage(character, amount, info->source, 0);
}

// @func 0x00024FCC PlayerAI::StateName
const char* PlayerAI::StateName(int s)
{
    return ape::TempFormat("%d", s);
}

// @func 0x00024FF8 PlayerAI::IsSettled
bool PlayerAI::IsSettled()
{
    if (stateStack[0] != 9)
        return true;
    const float dx = homePosition.x - transform.translation.x;
    const float dy = homePosition.y - transform.translation.y;
    const float dz = homePosition.z - transform.translation.z;
    // NOTE: the console compares the squared distance with the radius itself.
    return dz * dz + dx * dx + dy * dy < leashRadius;
}

// @func 0x0002550C PlayerAI::RefreshComponents
void PlayerAI::RefreshComponents()
{
    characterComp = entity->GetCharacterComponent();
    body = entity->GetComponent00();
}

// @func 0x00025598 PlayerAI::ChooseState
void PlayerAI::ChooseState()
{
    if (state == 1) {
        PlayClip(currentClip);
    } else if (state == 4 && CharacterClipFinished(characterComp)) {
        PlayClip(kClip_Sprint);
    }
}

// @func 0x000256D0 PlayerAI::Think
bool PlayerAI::Think(float dt)
{
    (void)dt;
    return false;
}

// @func 0x00025708 PlayerAI::EnterState
void PlayerAI::EnterState()
{
    AIController::EnterState();
    switch (state) {
    case kState_PlayClip:
        if (EntityComponent* comp = entity->GetComponent(0x24))
            comp->ResetState();
        if (EntityComponent* comp = entity->GetComponent(0x03))
            comp->SetOption(false);
        PlayClip(currentClip);
        break;
    case kState_Follow:
        leashRadius = PropFloat(settings, AIProp::Buddy_FollowDist);
        BeginMove();
        break;
    case kState_FollowEntity:
        BeginMove();
        break;
    case kState_Carry:
        BeginMove();
        BodySetRequestFlags(body, kBodyRequest_FollowEntity);
        break;
    case kState_Attack:
        leashRadius = PropFloat(settings, AIProp::Buddy_AttackDist);
        BeginMove();
        break;
    case kState_Jump: {
        // Aim one metre above the higher of the two points and jump there
        // in a time that grows with the height and the distance (up to 10 m).
        navGoal.y = std::max(transform.translation.y, navGoal.y) + 1.0f;
        const float dx = navGoal.x - transform.translation.x;
        const float dz = navGoal.z - transform.translation.z;
        const float rise = navGoal.y - transform.translation.y;
        const float reach = std::min(std::sqrt(dz * dz + dx * dx), 10.0f);
        const float time = (std::max(rise, 0.0f) + reach) / 10.0f;
        EntityComponent* jumpBody = entity->GetComponent00();
        const ape::Vec3 gravity = BodyGravity(jumpBody);
        ape::Vec3 velocity;
        LaunchVelocity(time, velocity, transform.translation, navGoal, gravity);
        if (velocity.y <= 0.0f) {
            // Too low an arc: lob at 45 degrees instead.
            LaunchAtAngleQuery lob;
            lob.from = transform.translation;
            lob.to = navGoal;
            lob.targetVelocity = {0.0f, 0.0f, 0.0f, 0.0f};
            lob.angle = 0.7853982f;
            lob.maxRange = 40.0f;
            lob.gravity = -gravity.y;
            lob.passes = 7;
            ape::Vec3 direction, aimPoint;
            float speed = 0.0f;
            if (LaunchAtAngle(lob, direction, speed, aimPoint))
                velocity = {direction.x * speed, direction.y * speed, direction.z * speed, 0.0f};
        }
        // NOTE: the launch velocity goes through the physics component's
        // steering point slot (+0x2A0, mode 2).
        entity::PhysicsCompSetTarget(jumpBody, velocity);
        BodySetRequestFlags(jumpBody, kBodyRequest_Launch);
        CharacterPlayClipNoBlend(character->GetCharacterComponent(), kClip_Jump);
        entity::EntitySetState(character, 0, 1);
        entity::EntitySetState(character, 1, 1);
        CharacterMarkAIJump(character);
        break;
    }
    case kState_Walk8:
    case kState_GotoPos:
        leashRadius = 1.0f;
        BeginMove();
        break;
    case kState_LinkStep:
        leashRadius = 1.0f;
        flags0 |= kF0_Leashed;
        break;
    case kState_PlatformLink:
        // Wake the platform about to be reached.
        if (platformStep > 0 && platformStep <= platformLink->objectCount)
            if (Entity* platform = PlatformAt(platformStep - 1))
                SendGameEvent(entity, platform, kEvent_Activate, 0, true);
        break;
    case kState_Alerted:
        if (EntityComponent* comp = entity->GetComponent(0x24))
            comp->ResetState();
        if (EntityComponent* comp = entity->GetComponent(0x03))
            comp->SetOption(false);
        PlayClip(kClip_Alerted);
        break;
    case kState_Calm:
        PlayClip(kClip_Calm);
        break;
    default:
        break;
    }
}

Entity* PlayerAI::PlatformAt(int index) const
{
    if (!platformLink || index < 0 || index >= platformLink->objectCount)
        return nullptr;
    const int slot = (buddyFlags & kBuddy_LinkReversed) ? platformLink->objectCount - 1 - index : index;
    return platformLink->objects[slot];
}

ape::Vec3 PlayerAI::MoveHomeTo(const ape::Vec3& point)
{
    const ape::Vec3 snapped = NavSnapPoint(point);
    homePosition = snapped;
    if ((flags0 & kF0_NavMoving) && navAgent) {
        NavAgentRequestGoal(navAgent, homePosition);
        homePosition = NavAgentGoal(navAgent);
    }
    return snapped;
}

// @func 0x00025F00 PlayerAI::PlatformPoint
ape::Vec3 PlayerAI::PlatformPoint(Entity* platform)
{
    if (ape::world::ApeDef* def = platform->object ? platform->object->GetDef() : nullptr) {
        if (def->m_locators) {
            if (ape::world::ApeLocator* land = def->m_locators->Find(kLocator_Land)) {
                const ape::Vec3& p = land->transform.translation;
                const ape::Matrix34& m = platform->transform;
                return {m.xAxis.x * p.x + m.yAxis.x * p.y + m.zAxis.x * p.z + m.translation.x,
                        m.xAxis.y * p.x + m.yAxis.y * p.y + m.zAxis.y * p.z + m.translation.y,
                        m.xAxis.z * p.x + m.yAxis.z * p.y + m.zAxis.z * p.z + m.translation.z, 0.0f};
            }
        }
    }
    // Top centre of the platform's bounds: its rigid body's while the level
    // has a physics world, else the entity's own.
    ape::Aabb box;
    void* rigidBody = platform->GetRigidBody();   // slot 36 hands out the rigid body
    if (rigidBody && physics::CurrentWorld()) {
        entity::HavokShapeAabb(entity::RigidBodyShape(rigidBody), entity::RigidBodyTransform(rigidBody), box);
    } else {
        box = platform->GetBounds(true);
    }
    ape::Vec3 centre;
    ape::AabbCenter(box, centre);
    centre.y = box.max.y;
    return centre;
}

// @func 0x000261BC PlayerAI::PreviousPlatformPoint
ape::Vec3 PlayerAI::PreviousPlatformPoint() const
{
    if (platformStep > platformLink->objectCount)
        return linkEnd;
    if (platformStep > 0)
        if (Entity* platform = PlatformAt(platformStep - 1))
            return PlatformPoint(platform);
    return linkStart;
}

// @func 0x000262C8 PlayerAI::UpdateState
void PlayerAI::UpdateState(float dt)
{
    const int baseState = stateStack[0];
    stateTime += dt;

    // Shared by the idle, follow and "gotopos" states: join in when the
    // player is threatened, go for a target unless told to ignore them.
    auto watchForTrouble = [this]() {
        if ((buddyFlags & kBuddy_Flag20) && PlayerThreatened())
            PushState(kState_Alerted);
        if (target && !(buddyFlags & kBuddy_Flag40)) {
            SetTarget(target);
            PushState(kState_Attack);
        }
    };
    // Keeps the guard point at the buddy's place next to the player.
    auto guardPlayer = [this]() {
        Entity* player = PlayerCharacter();
        if (!player)
            return;
        const ape::Matrix34& m = player->transform;
        const ape::Vec3& o = surroundOffset;
        const ape::Vec3 place{m.xAxis.x * o.x + m.yAxis.x * o.y + m.zAxis.x * o.z + m.translation.x,
                              m.xAxis.y * o.x + m.yAxis.y * o.y + m.zAxis.y * o.z + m.translation.y,
                              m.xAxis.z * o.x + m.yAxis.z * o.y + m.zAxis.z * o.z + m.translation.z, 0.0f};
        startPosition = MoveHomeTo(place);
    };

    switch (state) {
    case kState_Idle:
        watchForTrouble();
        break;
    case kState_Follow:
        guardPlayer();
        watchForTrouble();
        break;
    case kState_FollowEntity:
    case kState_Carry:
        if (followEntity)
            MoveHomeTo(followEntity->transform.translation);
        if (state == kState_Carry) {
            // The body walks with the character, which faces where it goes
            // and moves by the root motion of its clip.
            ape::Matrix34 frame;
            ape::Matrix34FromRotationTranslation(frame, BodyRotation(body), BodyPosition(body));
            ape::Vec3 z{homePosition.x - transform.translation.x, 0.0f, homePosition.z - transform.translation.z, 0.0f};
            const float zInv = 1.0f / std::sqrt(z.z * z.z + z.x * z.x + z.y * z.y);
            z = {z.x * zInv, z.y * zInv, z.z * zInv, 0.0f};
            ape::Vec3 x{kUp.y * z.z - kUp.z * z.y, kUp.z * z.x - kUp.x * z.z, kUp.x * z.y - kUp.y * z.x, 0.0f};
            const float xInv = 1.0f / std::sqrt(x.z * x.z + x.x * x.x + x.y * x.y);
            frame.xAxis = {x.x * xInv, x.y * xInv, x.z * xInv, 0.0f};
            frame.yAxis = kUp;
            frame.zAxis = z;
            ape::Matrix34 delta;
            ape::Matrix34FromTranslation(delta, ape::Vec3{});
            character->RootMotionDelta(delta, true, 0, dt);
            if (!IsIdentity(delta))
                ape::Matrix34PreMultiply(frame, delta);
            static_cast<entity::Character*>(character)->SetTransformAll(frame);
            BodySetRequestFlags(body, kBodyRequest_FollowEntity);
        }
        break;
    case kState_Attack: {
        // The buddy cannot be hurt while it fights.
        auto* fighter = static_cast<entity::ScriptedEntity*>(character);
        fighter->health = std::max(fighter->maxHealth, 0.0f);
        const bool carrying = static_cast<entity::Character*>(character)->carried != nullptr;
        carryTime = carrying ? carryTime + dt : 0.0f;
        if (baseState == kState_Follow)
            guardPlayer();
        const bool tooFar = field_154 > 0.0f && target &&
                            DistanceSq(target->transform.translation, startPosition) >
                                (field_154 + 10.0f) * (field_154 + 10.0f);
        if (!target || tooFar) {
            DropTarget();
            stateDepth = 0;
            SetState(stateStack[0]);
        } else {
            SetTarget(target);
            MoveHomeTo(GetTargetPosition());
        }
        break;
    }
    case kState_TurnToJump:
        if (std::fabs(SignedAngle(transform.zAxis, facing)) < 0.3490658f)
            SetState(kState_Jump);
        break;
    case kState_Jump: {
        // Close above the goal: steer straight onto it.
        const float dx = navGoal.x - transform.translation.x;
        const float dz = navGoal.z - transform.translation.z;
        if (dz * dz + dx * dx < 4.0f && navGoal.y - transform.translation.y < 0.0f) {
            const ape::Vec3 velocity{dx * 6.0f, BodyVelocity(body).y, dz * 6.0f, 0.0f};
            BodySetVelocity(body, velocity, dt);
        }
        if (entity::EntityGetState(character, 0) == 0) {
            BodySync(body);
            PopState();
        }
        break;
    }
    case kState_GotoPos:
        SetHomePosition(NavSnapPoint(startPosition));
        watchForTrouble();
        break;
    case kState_LinkStep: {
        const ape::Vec3 point = PreviousPlatformPoint();
        const ape::Vec3 toPoint{point.x - transform.translation.x, point.y - transform.translation.y,
                                point.z - transform.translation.z, 0.0f};
        SetFacing(toPoint);
        if (toPoint.z * toPoint.z + toPoint.x * toPoint.x + toPoint.y * toPoint.y < leashRadius * leashRadius)
            PopState();
        else if (toPoint.y > 1.0f)
            WarpTo(linkEnd);   // cannot climb up there
        break;
    }
    case kState_PlatformLink: {
        if (platformStep > platformLink->objectCount) {
            PopState();
            break;
        }
        const ape::Vec3 previous = PreviousPlatformPoint();
        const float reach = std::max(platformLink->platformJumpDistXZ, 5.0f);
        if (DistanceSq(previous, transform.translation) > reach * reach) {
            WarpTo(linkEnd);   // fell off: skip the link
            break;
        }
        ape::Vec3 next = linkEnd;
        Entity* platform = PlatformAt(platformStep);
        if (platform)
            next = PlatformPoint(platform);
        const float dx = next.x - transform.translation.x;
        const float dy = next.y - transform.translation.y;
        const float dz = next.z - transform.translation.z;
        if (platform && !platform->Slot65())
            break;   // the platform is not ready yet
        const float jumpDist = platformLink->platformJumpDistXZ;
        const float jumpHeight = platformLink->platformJumpHeight;
        const float fallHeight = platformLink->platformFallHeight;
        const bool inReach = jumpDist == 0.0f || dz * dz + dx * dx < jumpDist * jumpDist;
        const bool notTooHigh = jumpHeight == 0.0f || dy - jumpHeight <= 0.5f;
        const bool notTooLow = fallHeight == 0.0f || dy + fallHeight >= -0.5f;
        if (inReach && notTooHigh && notTooLow) {
            ++platformStep;
            PushState(kState_LinkStep);
            if (!platformLink->walk) {
                navGoal = next;
                OnNavGoalChanged();
            }
        }
        break;
    }
    case kState_Alerted: {
        const AIManager* manager = GetAIManager();
        if (!manager || !manager->alert || manager->attackRecovery < -5.0f)
            SetState(kState_Calm);
        break;
    }
    case kState_Calm:
        if (CharacterClipFinished(characterComp))
            PopState();
        break;
    default:
        break;
    }
}

// @func 0x0002742C PlayerAI::ExitState
void PlayerAI::ExitState()
{
    switch (state) {
    case 1:
    case 0x0D:
        if (EntityComponent* comp = entity->GetComponent(0x24))
            ai::Component24Reset(comp);
        if (EntityComponent* comp = entity->GetComponent(0x03))
            comp->SetOption(true);
        break;
    case 4:
        flags0 &= static_cast<uint8_t>(~(kF0_Leashed | kF0_NavMoving));
        BodyClearRequestBit31(body);
        break;
    case 2: case 3: case 5: case 8: case 9:
        flags0 &= static_cast<uint8_t>(~(kF0_Leashed | kF0_NavMoving));
        break;
    case 10:
        flags0 &= static_cast<uint8_t>(~kF0_Leashed);
        break;
    default:
        break;
    }
}

// @func 0x00027588 PlayerAI::OnNavGoalChanged
void PlayerAI::OnNavGoalChanged()
{
    SetFacing({navGoal.x - transform.translation.x, navGoal.y - transform.translation.y,
               navGoal.z - transform.translation.z, 0.0f});
    if (stateDepth + 1 < 4)
        ++stateDepth;
    SetState(6);
}

// @func 0x000276C4 PlayerAI::OnPlatformLink
void PlayerAI::OnPlatformLink(const NavJumpLink* link, bool reversed)
{
    platformLink = link;
    for (int i = 0; i < link->objectCount; ++i) {
        Entity* platform = link->objects[i];
        platform->SetBusyFlag(true);
        platform->flags |= entity::kEnt_10000;
        if (platform->animController)
            entity::AnimControllerSetFlag(platform->animController, 0x1000, true);
    }
    if (reversed)
        buddyFlags |= kBuddy_LinkReversed;
    else
        buddyFlags &= static_cast<uint8_t>(~kBuddy_LinkReversed);
    ape::Vec3 startEdge[2], endEdge[2];
    NavLinkEdges(link->link, startEdge, endEdge);
    linkStart = reversed ? endEdge[0] : startEdge[0];
    linkEnd = reversed ? startEdge[0] : endEdge[0];
    if (const NavManager* nav = GetNavManager()) {
        linkStart = SnapToNavMesh(*nav, linkStart);
        linkEnd = SnapToNavMesh(*nav, linkEnd);
    }
    platformStep = 0;
    BodySync(body);
    PushState(kState_PlatformLink);
}

} // namespace ai
} // namespace levels
} // namespace sly

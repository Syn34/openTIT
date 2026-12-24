// openTIT - The West boss entity: construction, update, release, messages
// and the hit bookkeeping (0x000B8028-0x000BD6D0, 0x007440EC-0x00744300;
// see WestBoss.h). The phase and step handlers are in WestBossStates.cpp.
#include "sly/entity/WestBoss.h"

#include "sly/camera/CameraModes.h"
#include "sly/components/AnimComponent.h"
#include "sly/components/CombatDefs.h"
#include "sly/entity/ActorHooks.h"
#include "sly/entity/Character.h"
#include "sly/entity/CharacterHooks.h"
#include "sly/entity/EntityHooks.h"
#include "sly/entity/GameCamera.h"
#include "sly/entity/GameEntityHooks.h"
#include "sly/entity/PhysicsHooks.h"
#include "sly/entity/WestBossHooks.h"
#include "sly/game/hud/HudManager.h"
#include "sly/objects/ObjectsHooks.h"
#include "sly/objects/TriggerEnv.h"
#include "sly/tuning/WestBossTuning.h"
#include "ape/anim/ApeAnimScript.h"
#include "ape/anim/ApeAnimScriptVars.h"
#include "ape/core/ApeString.h"
#include "ape/math/ApeMatrixOps.h"
#include "ape/world/ApeBase.h"
#include "ape/world/ApeDef.h"
#include "ape/world/ApeObj.h"

#include <algorithm>

namespace sly {
namespace entity {

namespace {
// Event messages (game event listener group 0xAFEE1340) that start a phase
// of each round (0x00F646EC-0x00F6471B).
constexpr uint32_t kMsg_PhaseOne[3] = {ape::NameHash("StartWestBossPhase1Round1"), ape::NameHash("StartWestBossPhase1Round2"), ape::NameHash("StartWestBossPhase1Round3")};
constexpr uint32_t kMsg_PhaseTwo[3] = {0xAD36B458u, 0xAD36B459u, 0xAD36B45Au};
constexpr uint32_t kMsg_PhaseOneDone[3] = {0x3144C310u, 0x3144C311u, 0x3144C312u};
constexpr uint32_t kMsg_PhaseTwoDone[3] = {0x662AFE51u, 0x662AFE52u, 0x662AFE53u};
constexpr uint32_t kMsg_Defeated = ape::NameHash("WestBossFinished");
constexpr uint32_t kMsg_Restart = ape::NameHash("StartWestBossTutorial");
constexpr uint32_t kMsg_ValveTurned = 0x35A7B402u;
constexpr uint32_t kMsg_EntityReleased = ape::NameHash("EntityDeath");
constexpr uint32_t kMsg_MinesLanded = 0xC8C4545Bu;
constexpr uint32_t kEventGroup = ape::NameHash("EntityWestBossGroup");
// Layer 1 step of each action kind (0x00F6471C).
constexpr int kActionStep[5] = {2, 3, 4, 1, 0};

constexpr uint32_t kClassBitCharacter = 0x08;   // typeBits[0] bit 3

Entity* PlayerCharacter()
{
    Entity* player = PlayerEntity(0);
    return (player && (player->typeBits[0] & kClassBitCharacter)) ? player : nullptr;
}

void BindScriptVar(ape::ApeAnimScriptInstance* script, uint32_t var, Entity* entity)
{
    if (!script)
        return;
    ape::ApeAnimScriptVar* found = script->FindVar(var);
    if (!found || found->GetType() != ape::AnimScriptVarType::Object)
        return;
    auto* objectVar = static_cast<ape::ApeAnimScriptObjectVar*>(found);
    objectVar->SetSceneObject(entity ? entity->object : nullptr);
    objectVar->SetAnimController(entity ? entity->animController : nullptr);
}

ape::world::ApeObj* FindPoint(uint32_t name)
{
    return name ? ape::world::FindObject(name, ape::world::kObjType_PointInstance) : nullptr;
}

EntityDef* FindProjectileDef(uint32_t name)
{
    EntityDef* def = FindEntityDef(name);
    return (def && (def->classBits & kDefClass_Physical)) ? def : nullptr;
}
} // namespace

// @func 0x000B9020 WestBossEntity::WestBossEntity
WestBossEntity::WestBossEntity(const objects::ScriptedInstanceDesc& desc)
    : ScriptedEntity(desc)
{
    const auto* bossDef = static_cast<const WestBossDef*>(def);
    arena.frame = ape::world::kWorldIdentity;
    arena.bounds.min = {0.0f, 0.0f, 0.0f, 0.0f};
    arena.bounds.max = {0.0f, 0.0f, 0.0f, 0.0f};
    velocityHistory.begin = velocityStore.data();
    velocityHistory.end = velocityStore.data() + velocityStore.size();
    velocityHistory.write = velocityHistory.begin;
    velocityHistory.oldest = velocityHistory.begin;
    velocityHistory.capacity = uint32_t(velocityStore.size());
    velocityHistory.count = 0;
    valves.SetCapacity(bossDef->valves.Count());
    trapDoors.SetCapacity(bossDef->trapDoors.Count());

    // The arena: where the point instance is, limited to its bounds.
    if (ape::world::ApeObj* point = FindPoint(bossDef->arena)) {
        arena.frame = point->GetWorld();
        if (const ape::world::ApeDef* pointDef = point->GetDef())
            arena.bounds = pointDef->GetBounds();
    }

    // The furnaces, bound to "Furnace1".."Furnace3" of the script.
    for (int i = 0; i < 3; ++i) {
        Furnace& furnace = furnaces[i];
        furnace.entity = FindEntity(bossDef->furnaces[i].name);
        if (furnace.entity) {
            furnace.entity->AddRef();
            furnace.scriptVar = ape::HashNameNoCase(ape::TempFormat("Furnace%i", i + 1));
            BindScriptVar(animScript, furnace.scriptVar, furnace.entity);
        }
        furnace.point = FindPoint(bossDef->furnaces[i].point);
    }

    attacks[kAttack_Throw] = new WestBossThrowAttack(this, &bossDef->throwAttack, &arena);
    attacks[kAttack_Grab] = new WestBossGrabAttack(this, &bossDef->grabAttack);
    attacks[kAttack_Mines] = new WestBossMinesAttack(this, &bossDef->minesAttack);

    FindValvesAndTrapDoors();
    CreateBody();
    animComponent = GetCharacterComponent();
    hud::SetContext(this, bossDef->hudContext);
    EntityJoinListenerGroup(this, 0xABB250AEu, true);
    EntityJoinListenerGroup(this, kEventGroup, true);
    EntityJoinListenerGroup(this, 0x6A817B9Du, true);
    EntitySetState(this, 0, kPhase_None);
}

// @func 0x007440EC WestBossEntity::~WestBossEntity
// @func 0x007441E0 WestBossEntity::~WestBossEntity (deleting)
WestBossEntity::~WestBossEntity()
{
    for (WestBossAttack*& attack : attacks) {
        delete attack;
        attack = nullptr;
    }
}

// @func 0x000B8BE8 WestBossEntity::FindValvesAndTrapDoors
void WestBossEntity::FindValvesAndTrapDoors()
{
    const auto* bossDef = static_cast<const WestBossDef*>(def);
    for (uint32_t i = 0; i < bossDef->valves.Count(); ++i) {
        Entity* valve = FindEntity(bossDef->valves[i]);
        if (!valve)
            continue;
        valve->AddRef();
        const uint32_t var = ape::HashNameNoCase(ape::TempFormat("Valve%i", int(i) + 1));
        BindScriptVar(animScript, var, valve);
        valves.PushBack({valve, var, false});
    }
    for (uint32_t i = 0; i < bossDef->trapDoors.Count(); ++i) {
        const uint32_t name = bossDef->trapDoors[i];
        if (name == 0)
            continue;
        Entity* door = FindEntity(name);
        if (!door)
            continue;
        door->AddRef();
        const uint32_t var = ape::HashNameNoCase(ape::TempFormat("TrapDoor%i", int(i) + 1));
        BindScriptVar(static_cast<ape::ApeAnimScriptInstance*>(GetAnimScript()), var, door);
        trapDoors.PushBack({door, var});
    }
}

// @func 0x000B8028 WestBossEntity::CreateBody
void WestBossEntity::CreateBody()
{
    const auto* bossDef = static_cast<const WestBossDef*>(def);

    // The damage trigger: a box volume of the boss's size, off until the
    // phase 2 timeline.
    objects::TriggerVolume* volume = CreateBoxTriggerVolume(bossDef->halfExtents, transform);
    objects::DamageTriggerInstanceDesc triggerDesc(ape::TempFormat("%s_TrgDmg", GetDebugName()), nullptr);
    triggerDesc.typeBits[0] |= objects::kDefClass_DamageTrigger | 0x00400000u;
    triggerDesc.volume = volume;
    triggerDesc.aabbVolume = false;
    triggerDesc.ownsVolume = false;
    triggerDesc.startEnabled = false;
    triggerDesc.playersOnly = false;
    triggerDesc.allEvents = false;
    triggerDesc.navObstacle = false;
    triggerDesc.rotation = {0.0f, 0.0f, 0.0f, 0.0f};
    triggerDesc.reactType = bossDef->damageType;
    triggerDesc.amount = bossDef->damageAmount;
    triggerDesc.value2 = 0.0f;
    triggerDesc.knockback = bossDef->damageKnockback;
    triggerDesc.flags[0] = false;
    triggerDesc.flags[1] = false;
    triggerDesc.flags[2] = true;
    triggerDesc.flags[3] = false;
    triggerDesc.flags[4] = false;
    damageTrigger = new objects::DamageTrigger(triggerDesc);
    damageTrigger->OnSpawn();
    damageTrigger->AddRef();
    damageTrigger->SetEnabled(false);

    // The keyframed body that follows the boss.
    body = WestBossCreateBody(bossDef->halfExtents, transform, ape::TempFormat("%s_RB", GetDebugName()), this);

    // Each round's timeline with its points found; events whose points are
    // missing are left out.
    for (int r = 0; r < 3; ++r) {
        const WestBossRound& round = bossDef->rounds[r];
        timelines[r].SetCapacity(round.events.Count());
        for (const WestBossEvent& event : round.events) {
            TimelineEntry entry;
            entry.event = &event;
            bool usable = true;
            if (event.point != 0) {
                entry.point = FindPoint(event.point);
                usable = entry.point != nullptr;
            }
            if (event.kind == WestBossEvent::kFire) {
                entry.target = FindPoint(event.target);
                if (!entry.target)
                    continue;
            }
            if (usable)
                timelines[r].PushBack(entry);
        }
    }

    projectileDef = FindProjectileDef(bossDef->projectile);
    homingProjectileDef = FindProjectileDef(bossDef->homingProjectile);
    targetPoint = FindPoint(bossDef->targetPoint);
    cameraPoint = FindPoint(bossDef->cameraPoint);
}

// @func 0x000BB660 WestBossEntity::ClearCameras
void WestBossEntity::ClearCameras()
{
    awaitedProjectile = nullptr;
    hitFlags = 0;
    Script(0x529EC2A4u);
    GameCamera* camera = MainGameCamera();
    if (strafeCamera) {
        if (Entity* player = PlayerCharacter())
            static_cast<Character*>(player)->SetReference1AC(nullptr);
        if (camera)
            camera->RemoveMode(-1.0f, strafeCamera);
        delete strafeCamera;
        strafeCamera = nullptr;
    }
    if (fixedCamera) {
        if (camera)
            camera->RemoveMode(-1.0f, fixedCamera);
        delete fixedCamera;
        fixedCamera = nullptr;
    }
    if (damageTrigger) {
        damageTrigger->SetEnabled(false);
        objects::TriggerVolume* volume = damageTrigger->Volume();
        if (volume && objects::VolumeIsInWorld(volume))
            objects::VolumeRemoveFromWorld(volume);
    }
    if (body && RigidBodyInWorld(body))
        RigidBodyRemoveFromWorld(body);
}

// The common start of the phase messages and the kill: the player gets its
// control back, the action list restarts and every attack stops.
void WestBossEntity::ResetAttacks()
{
    if (Entity* player = PlayerCharacter())
        CharacterSetDefaultControl(player, true);
    actionIndex = 0;
    Script(0x529EC2A3u);
    for (WestBossAttack* attack : attacks)
        if (attack)
            attack->Stop();
    ClearCameras();
}

// @func 0x000BB8B0 WestBossEntity::Release
bool WestBossEntity::Release(bool kill)
{
    if (kill) {
        ResetAttacks();
        for (WestBossAttack*& attack : attacks) {
            delete attack;
            attack = nullptr;
        }
        for (Furnace& furnace : furnaces) {
            BindScriptVar(animScript, furnace.scriptVar, nullptr);
            if (furnace.entity)
                furnace.entity->Release(false);
        }
        for (const TrapDoor& door : trapDoors) {
            BindScriptVar(static_cast<ape::ApeAnimScriptInstance*>(GetAnimScript()), door.scriptVar, nullptr);
            if (door.entity)
                door.entity->Release(false);
        }
        trapDoors.Clear();
        for (const Valve& valve : valves) {
            BindScriptVar(animScript, valve.scriptVar, nullptr);
            if (valve.entity)
                valve.entity->Release(false);
        }
        valves.Clear();
        if (damageTrigger) {
            damageTrigger->Release(false);
            damageTrigger = nullptr;
        }
        if (body) {
            WestBossDestroyBody(body);
            body = nullptr;
        }
    }
    return ScriptedEntity::Release(kill);
}

// @func 0x000BC118 WestBossEntity::Update
bool WestBossEntity::Update(float dt)
{
    if (!ScriptedEntity::Update(dt))
        return false;

    // Average of the player's recent velocities (to lead throws and leaps).
    if (Entity* player = PlayerEntity(0)) {
        PushAndAverage(playerVelocity, velocityHistory, player->GetVelocity());
    } else {
        playerVelocity = {0.0f, 0.0f, 0.0f, 0.0f};
        velocityHistory.write = velocityHistory.begin;
        velocityHistory.oldest = velocityHistory.begin;
        velocityHistory.count = 0;
    }
    for (WestBossAttack* attack : attacks)
        if (attack && attack->running)
            attack->Update(dt);
    ProcessHits();

    switch (EntityGetState(this, 0)) {
    case kPhase_Intro: UpdateIntro(); break;
    case kPhase_One: UpdatePhaseOne(dt); break;
    case kPhase_OneCutscene: UpdatePhaseOneCutscene(); break;
    case kPhase_Two: UpdatePhaseTwo(dt); break;
    case kPhase_TwoCutscene: UpdatePhaseTwoCutscene(); break;
    default: break;
    }

    // The damage trigger sits at its offset from the boss, the body is
    // keyframed to the boss's transform.
    const auto* bossDef = static_cast<const WestBossDef*>(def);
    if (damageTrigger) {
        ape::Matrix34 frame = transform;
        const ape::Vec3& o = bossDef->triggerOffset;
        frame.translation = {transform.translation.x + transform.xAxis.x * o.x + transform.yAxis.x * o.y +
                                 transform.zAxis.x * o.z,
                             transform.translation.y + transform.xAxis.y * o.x + transform.yAxis.y * o.y +
                                 transform.zAxis.y * o.z,
                             transform.translation.z + transform.xAxis.z * o.x + transform.yAxis.z * o.y +
                                 transform.zAxis.z * o.z,
                             0.0f};
        damageTrigger->SetTransform(frame);
    }
    if (body && dt > 0.0f) {
        const ape::Matrix34 current = RigidBodyTransform(body);
        if (!ape::Matrix34Equal(0.0f, current, transform)) {
            ape::Quat rotation;
            ape::QuatFromMatrix34(rotation, transform);
            RigidBodyApplyHardKeyFrame(body, transform.translation, rotation, 1.0f / dt);
        }
    }
    return true;
}

// @func 0x000BBEA8 WestBossEntity::ProcessHits
void WestBossEntity::ProcessHits()
{
    if (EntityGetState(this, 0) == kPhase_Two && (hitFlags & 0xF0000000u) != 0) {
        const int step = EntityGetState(this, 1);
        if (step < 4) {
            // A vulnerable boss is knocked back by a damage hit (or any
            // melee hit when the tuning allows it).
            if (step == 3 && (g_westBossAllowAnyMeleeAttackForKnockback || (hitFlags & 0x80000000u)))
                EntitySetState(this, 1, 4);
        } else if (step == 5 && EntityGetState(this, 2) == 2) {
            // While struck, the side of the hit picks the reaction.
            if (hitFlags & 0x40000000u)
                EntitySetState(this, 2, 3);
            else if (hitFlags & 0x20000000u)
                EntitySetState(this, 2, 4);
            else
                EntitySetState(this, 2, 5);
        }
    }
    hitFlags &= 0x0FFFFFFFu;
}

// @func 0x000B6A58 WestBossEntity::NextAction
void WestBossEntity::NextAction()
{
    if (EntityGetState(this, 0) != kPhase_One)
        return;
    const auto* bossDef = static_cast<const WestBossDef*>(def);
    const ape::ApeTArray<WestBossAction>& list = bossDef->actions[round];
    if (list.Count() == 0)
        return;
    const WestBossAction& action = list[actionIndex];
    EntitySetState(this, 1, action.kind < 5 ? kActionStep[action.kind] : 0);
    if (uint8_t* data = StepData()) {
        auto* params = reinterpret_cast<WestBossAction::Param*>(data);
        switch (action.kind) {
        case WestBossAction::kThrow:
            std::copy(action.params, action.params + 4, params);
            break;
        case WestBossAction::kGrab:
        case WestBossAction::kMines:
            std::copy(action.params, action.params + 2, params);
            break;
        default:
            params[0] = action.params[0];
            break;
        }
    }
    if (++actionIndex >= list.Count())
        actionIndex = 0;
}

// @func 0x000BC728 WestBossEntity::BeginPhaseOne
void WestBossEntity::BeginPhaseOne()
{
    const auto* bossDef = static_cast<const WestBossDef*>(def);
    EntitySetState(this, 0, kPhase_One);
    EntitySetState(this, 1, 0);
    if (uint8_t* data = StepData())
        *reinterpret_cast<float*>(data) = bossDef->phase1Delay;
}

// @func 0x000BC7C8 WestBossEntity::OnValveTurned
void WestBossEntity::OnValveTurned(Entity* valve)
{
    if (!valve || !valve->IsAlive() || valves.Count() == 0 || EntityGetState(this, 0) != kPhase_One)
        return;
    uint32_t finished = 0;
    Entity* turned = nullptr;
    for (uint32_t i = 0; i < valves.Count(); ++i) {
        Valve& v = valves[i];
        if (!v.finished && v.entity == valve) {
            if (animScript)
                animScript->SetStateAndUpdate(ape::HashNameNoCase(ape::TempFormat("Valve%i_Finished", int(i) + 1)));
            v.finished = true;
            turned = v.entity;
        }
        if (v.finished)
            ++finished;
    }
    if (!turned)
        return;
    if (auto* script = static_cast<ape::ApeAnimScriptInstance*>(turned->GetAnimScript()))
        script->SetStateAndUpdate(ape::HashNameNoCase(ape::TempFormat("%i_Valve(s)_Finished", int(finished) + 1)));
    if (finished < valves.Count()) {
        // A waiting boss stops waiting.
        if (EntityGetState(this, 0) == kPhase_One) {
            const int step = EntityGetState(this, 1);
            if ((step == 0 || step == 1) && StepData())
                StepData()[4] = 1;
        }
    } else {
        EntityPostScriptMessage(this, kEventGroup, kMsg_PhaseOneDone[round], 0);
    }
}

void WestBossEntity::SetHealthCeiling(float ceiling)
{
    health = std::max(0.0f, std::min(ceiling, maxHealth));
}

// @func 0x000BCAB8 WestBossEntity::HandleMessage
void WestBossEntity::HandleMessage(const EntityMessage& msg)
{
    const auto* bossDef = static_cast<const WestBossDef*>(def);
    const uint32_t id = msg.id;
    if (id == kMsg_ValveTurned) {
        OnValveTurned(msg.sender);
        return;
    }
    if (id == kMsg_EntityReleased) {
        for (WestBossAttack* attack : attacks)
            if (attack)
                attack->OnEntityReleased(msg.argument);
        if (awaitedProjectile && awaitedProjectile->nameHash == msg.argument)
            awaitedProjectile = nullptr;
        return;
    }
    if (id == kMsg_MinesLanded) {
        auto* mines = static_cast<WestBossMinesAttack*>(attacks[kAttack_Mines]);
        if (mines->tutorial) {
            if (Entity* player = PlayerCharacter())
                CharacterSetDefaultControl(player, true);
        }
        if (mines->phase == WestBossMinesAttack::kLanded)
            mines->phase = WestBossMinesAttack::kSpanning;
        return;
    }

    // The round's health ceiling: full in round 1, else what the previous
    // round left.
    auto roundCeiling = [&]() { return round == 0 ? maxHealth : bossDef->rounds[round - 1].healthLeft; };
    if (id == kMsg_Defeated) {
        ResetAttacks();
        health = std::min(maxHealth, 0.0f);
        EntitySetState(this, 0, kPhase_Defeated);
        Script(kMsg_Defeated);
    } else if (id == kMsg_Restart) {
        ResetAttacks();
        health = std::max(maxHealth, 0.0f);
        round = 0;
        EntitySetState(this, 0, kPhase_Intro);
    } else {
        int which = -1;
        int kind = -1;
        for (int i = 0; i < 3 && which < 0; ++i) {
            if (id == kMsg_PhaseOne[i] || id == kMsg_PhaseTwo[i])
                kind = 0;
            else if (id == kMsg_PhaseOneDone[i])
                kind = 1;
            else if (id == kMsg_PhaseTwoDone[i])
                kind = 2;
            if (kind >= 0)
                which = i;
        }
        if (which < 0)
            return;
        ResetAttacks();
        round = uint32_t(which);
        Script(id);
        switch (kind) {
        case 0:
            if (id == kMsg_PhaseOne[which])
                BeginPhaseOne();
            else
                EntitySetState(this, 0, kPhase_Two);
            SetHealthCeiling(roundCeiling());
            break;
        case 1:
            EntitySetState(this, 0, kPhase_OneCutscene);
            SetHealthCeiling(roundCeiling());
            break;
        default:
            EntitySetState(this, 0, kPhase_TwoCutscene);
            SetHealthCeiling(round < 3 ? bossDef->rounds[round].healthLeft : 0.0f);
            break;
        }
    }

    hud::SnapMeterA();
    // Valves only count in phase 1.
    const bool phaseOne = EntityGetState(this, 0) == kPhase_One;
    for (Valve& valve : valves)
        if (valve.entity && valve.entity->IsAlive())
            valve.finished = !phaseOne;
}

// @func 0x007442EC WestBossEntity::GetRigidBody
void* WestBossEntity::GetRigidBody() { return body; }

// @func 0x007442F4 WestBossEntity::OnHitCategory0
void WestBossEntity::OnHitCategory0(EntityHitRecord& hit) { (void)hit; }
// @func 0x000BD6D0 WestBossEntity::OnHitCategory1
void WestBossEntity::OnHitCategory1(EntityHitRecord& hit)
{
    const components::CombatAttack* linked = hit.data.impact.linked;
    if (!linked)
        return;
    if ((hit.damageBits & 4u) != 0) {
        hitFlags |= 0x80000000u;
        return;
    }
    switch (linked->hitDirection) {
    case components::CombatAttack::kHit_Left:
        hitFlags |= 0x40000000u;
        break;
    case components::CombatAttack::kHit_Right:
        hitFlags |= 0x20000000u;
        break;
    default:
        hitFlags |= 0x10000000u;
        break;
    }
}

// @func 0x007442FC WestBossEntity::OnHitCategory2
void WestBossEntity::OnHitCategory2(EntityHitRecord& hit) { (void)hit; }
// @func 0x00744300 WestBossEntity::OnHitCategory3
void WestBossEntity::OnHitCategory3(EntityHitRecord& hit) { (void)hit; }
// @func 0x007442F8 WestBossEntity::OnHitCategory4
void WestBossEntity::OnHitCategory4(EntityHitRecord& hit) { (void)hit; }

// -- small helpers ----------------------------------------------------------------

bool WestBossEntity::AnimDone(bool countLoops)
{
    if (animComponent)
        return static_cast<components::AnimComponent*>(animComponent)->IsDone(0, countLoops);
    return IsAnimDone(0, countLoops);
}

void WestBossEntity::Script(uint32_t state)
{
    if (animScript)
        animScript->SetStateAndUpdate(state);
}

uint8_t* WestBossEntity::StepData() { return EntityStateData(this, 1); }

} // namespace entity
} // namespace sly

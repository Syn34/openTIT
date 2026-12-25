// openTIT - Small actor classes (see ActorVariants.h).
#include "sly/entity/ActorVariants.h"
#include "ape/core/ApeString.h"
#include "sly/entity/CharacterStateData.h"

#include <algorithm>
#include <cstring>

#include <cstring>

#include "ape/anim/ApeAnimScript.h"
#include "ape/anim/ApeAnimScriptVars.h"
#include "sly/entity/CharacterHooks.h"
#include "sly/entity/EntityHooks.h"
#include "sly/entity/GameEntityHooks.h"
#include "sly/entity/ActorDefs.h"
#include "sly/objects/EntityPlacements.h"
#include "sly/entity/ActorHooks.h"
#include "sly/entity/Character.h"
#include "sly/game/GameMath.h"
#include "sly/game/AppRuntime.h"
#include "sly/components/PhysicsComponent.h"
#include "sly/components/CombatComponent.h"
#include "sly/components/AnimComponent.h"
#include "sly/components/ComponentTuning.h"
#include "sly/entity/PhysicsHooks.h"
#include "sly/game/SlyGame.h"
#include "sly/objects/ObjectsHooks.h"
#include "ape/math/ApeMatrixOps.h"
#include "ape/world/ApeBase.h"
#include "ape/world/ApeObj.h"
#include "ape/world/ApeSkeleton.h"
#include <cmath>

namespace sly {
namespace entity {

namespace {
constexpr uint32_t kMsg_Damaged = ape::NameHash("EntityDamaged");
constexpr uint32_t kMsg_Killed = ape::NameHash("EntityDeath");
constexpr uint32_t kMsg_EntityCarried = ape::NameHash("EntityCarried");
// Messages of the small actors. NOTE: names unknown.
constexpr uint32_t kMsg_CountHit = 0xC6678E85u;
constexpr uint32_t kMsg_Signal = 0x86B846D5u;
// State names shared with the sound actors' slots. NOTE: strings unknown.
constexpr uint32_t kState_Slot1 = ape::NameHash("OffIdle");
constexpr uint32_t kState_Slot2 = ape::NameHash("RampUp");
constexpr uint32_t kState_Signalled = ape::NameHash("onRollerLocked");
// Damage bit of the projectiles a shielded counter ignores.
constexpr uint16_t kDamageBit_Shielded = 0x20;

ape::ApeAnimScriptInstance* ScriptOf(Entity* entity)
{
    return static_cast<ape::ApeAnimScriptInstance*>(entity->GetAnimScript());
}
} // namespace


// -- ActorGroup --------------------------------------------------------------------------

namespace {
// The script variable a group shares with its members (a float variable
// whose word is cleared).
constexpr uint32_t kVar_Group = ape::NameHash("timeInState");
// Event listener group every actor group joins. NOTE: name unknown.
constexpr uint32_t kListenerGroup_ActorGroups = 0xBD27942Du;

// A float variable of the script, or null.
ape::ApeAnimScriptVar* FindFloatVar(ape::ApeAnimScriptInstance* script, uint32_t name)
{
    ape::ApeAnimScriptVar* var = script->FindVar(name);
    return var && var->GetType() == ape::AnimScriptVarType::Float ? var : nullptr;
}

ape::ApeAnimScriptVar* TakeGroupVar(ape::ApeAnimScriptInstance* script, uint32_t name = kVar_Group)
{
    ape::ApeAnimScriptVar* var = FindFloatVar(script, name);
    if (var)
        GroupVarSetValue(var, 0.0f);
    return var;
}
} // namespace

// @func 0x001A990C ActorGroup::ActorGroup
ActorGroup::ActorGroup(const objects::ActorGroupInstanceDesc& desc)
    : ActorEntity(desc), anyState(desc.field_E0)
{
    for (int i = 0; i < 4; ++i)
        stateTimes[i] = desc.field_D0[i];
    if (!children)
        children = new ape::ApeTArray<EntityChildLink>();
    if (children->Count() != 0)
        members.SetCapacity(children->Count());
    for (const EntityChildLink& link : *children) {
        Entity* member = link.child;
        if (!member)
            continue;
        EntitySetState(member, 0, 0);
        ape::ApeAnimScriptVar* var = nullptr;
        if (ape::ApeAnimScriptInstance* script = ScriptOf(member)) {
            var = TakeGroupVar(script);
            script->SetStateAndUpdate(kState_Slot1);
        }
        members.PushBack(Member{member, var});
    }
    if (animScript)
        groupVar = TakeGroupVar(animScript);
    EntityJoinListenerGroup(this, kListenerGroup_ActorGroups, true);
    EntitySetState(this, 0, 0);
}

// @func 0x001A9C80 ActorGroupDef::Spawn
Entity* ActorGroupDef::Spawn(EntityPlacement* placement)
{
    objects::ActorGroupInstanceDesc desc(InstanceName(placement), this);
    desc.typeBits[1] |= 0x2000u;
    for (int i = 0; i < 4; ++i)
        desc.field_D0[i] = field_130[i];
    desc.field_E0 = field_140;
    placement->FillInstanceDesc(desc);
    auto* group = new ActorGroup(desc);
    group->OnSpawn();
    return group;
}

// PC: a member that died or was taken off the group is dropped. NOTE: the
// console keeps its pointers and goes on reading the freed member.
void ActorGroup::ForgetLostMembers()
{
    for (uint32_t i = members.Count(); i-- > 0;) {
        const Entity* entity = members[i].entity;
        bool attached = false;
        for (uint32_t c = 0; children && c < children->Count() && !attached; ++c)
            attached = (*children)[c].child == entity;
        if (!attached || !entity->IsAlive())
            members.RemoveAtSwap(i);
    }
}

// @func 0x001AA610 ActorGroup::PostUpdate
bool ActorGroup::PostUpdate(float dt)
{
    if (!ActorEntity::PostUpdate(dt))
        return false;
    constexpr uint32_t kState_Member2 = ape::NameHash("OnIdle");
    constexpr uint32_t kState_Member3 = ape::NameHash("RampDown");
    constexpr uint32_t kState_GroupDone = ape::NameHash("onFinishedStart");
    constexpr uint32_t kState_GroupReset = ape::NameHash("onFinishedEnd");
    constexpr uint32_t kEvent_GroupDone = 0x19;
    ForgetLostMembers();
    const int state = EntityGetState(this, 0);
    if (state == 0) {
        uint32_t waiting = 0;
        for (Member& member : members) {
            Entity* entity = member.entity;
            const int memberState = EntityGetState(entity, 0);
            const float time = EntityStateTime(entity, 0);
            ape::ApeAnimScriptInstance* script = nullptr;
            if (memberState == 1 && time >= stateTimes[1]) {
                if ((script = ScriptOf(entity)) != nullptr) {
                    if (member.record)
                        GroupVarSetValue(member.record, stateTimes[2]);
                    script->SetStateAndUpdate(kState_Member2);
                }
                EntitySetState(entity, 0, 2);
            } else if (memberState == 2) {
                if (time >= stateTimes[2]) {
                    if ((script = ScriptOf(entity)) != nullptr) {
                        if (member.record)
                            GroupVarSetValue(member.record, stateTimes[3]);
                        script->SetStateAndUpdate(kState_Member3);
                    }
                    EntitySetState(entity, 0, 3);
                } else {
                    ++waiting;
                }
            } else if (memberState == 3 && time >= stateTimes[3]) {
                if ((script = ScriptOf(entity)) != nullptr)
                    script->SetStateAndUpdate(kState_Slot1);
                EntitySetState(entity, 0, 0);
            }
        }
        const uint32_t needed = field_1D4 < 0 ? members.Count() : uint32_t(field_1D4);
        if (needed <= waiting) {
            if (groupVar)
                GroupVarSetValue(groupVar, stateTimes[0]);
            if (animScript)
                animScript->SetStateAndUpdate(kState_GroupDone);
            EntitySetState(this, 0, 1);
            // NOTE: posted for player 0.
            GameWorldPostEntityEvent(0, kEvent_GroupDone, this);
        }
    } else if (state == 1 && EntityStateTime(this, 0) >= stateTimes[0]) {
        if (animScript)
            animScript->SetStateAndUpdate(kState_GroupReset);
        EntitySetState(this, 0, 2);
    }
    return true;
}

// @func 0x001AAA70 ActorGroup::HandleMessage
void ActorGroup::HandleMessage(const EntityMessage& msg)
{
    if (msg.id == kMsg_Damaged) {
        ForgetLostMembers();
        Entity* sender = MessageSenderEntity(msg);
        for (Member& member : members) {
            if (member.entity != sender)
                continue;
            // Unless the group reacts in any state, busy members are skipped.
            if (!anyState && EntityGetState(member.entity, 0) != 0)
                continue;
            if (ape::ApeAnimScriptInstance* script = ScriptOf(member.entity)) {
                if (member.record)
                    GroupVarSetValue(member.record, stateTimes[1]);
                script->SetStateAndUpdate(kState_Slot2);
            }
            EntitySetState(member.entity, 0, 1);
            break;
        }
    }
    ActorEntity::HandleMessage(msg);
}

// @func 0x001AABD8 ActorGroup::ResetState
void ActorGroup::ResetState()
{
    ForgetLostMembers();
    EntitySetState(this, 0, 0);
    for (Member& member : members) {
        if (ape::ApeAnimScriptInstance* script = ScriptOf(member.entity))
            script->SetStateAndUpdate(kState_Slot1);
        EntitySetState(member.entity, 0, 0);
    }
}

// -- DamageMoverActor ---------------------------------------------------------------------

// @func 0x001AACEC DamageMoverActor::DamageMoverActor
DamageMoverActor::DamageMoverActor(const objects::DamageMoverActorInstanceDesc& desc) : ActorEntity(desc)
{
    for (int i = 0; i < 5; ++i)
        field_1A8[i] = desc.field_D0[i];
    counterFlags = (counterFlags & 0x1FFFFFFFu) | (desc.flags_E4 & 0xC0000000u);
    if (animScript) {
        var1BC = TakeGroupVar(animScript);
        var1C0 = TakeGroupVar(animScript, ape::NameHash("DamagePercent"));
    }
    const auto* counterDef = static_cast<const DamageMoverActorDef*>(def);
    const uint32_t index = uint32_t(counterDef->field_144);
    if (parts && index < parts->Count())
        key = uint32_t(reinterpret_cast<uintptr_t>((*parts)[index].body));   // as the projectile's contact message names it
    EntityJoinListenerGroup(this, 0x5924BAFAu, true);
    EntitySetState(this, 0, 0);
}

// @func 0x001AAF38 DamageMoverActorDef::Spawn
Entity* DamageMoverActorDef::Spawn(EntityPlacement* placement)
{
    objects::DamageMoverActorInstanceDesc desc(InstanceName(placement), this);
    desc.typeBits[1] |= 0x4000u;
    for (int i = 0; i < 5; ++i)
        desc.field_D0[i] = field_130[i];
    desc.flags_E4 = (desc.flags_E4 & 0x3FFFFFFFu) | (flags_148 & 0xC0000000u);
    placement->FillInstanceDesc(desc);
    auto* actor = new DamageMoverActor(desc);
    actor->OnSpawn();
    return actor;
}

// @func 0x001AC060 DamageMoverActor::HandleMessage
void DamageMoverActor::HandleMessage(const EntityMessage& msg)
{
    if (msg.id == kMsg_CountHit && key != 0 && msg.argument == key)
        ++hits;
    ActorEntity::HandleMessage(msg);
}

// @func 0x001AC0D4 DamageMoverActor::OnHitCategory4
void DamageMoverActor::OnHitCategory4(EntityHitRecord& hit)
{
    if (!ReceiveHit(hit))
        return;
    if ((counterFlags & (1u << 30)) && (hit.damageBits & kDamageBit_Shielded))
        counterFlags |= 1u << 29;
    else
        ActorEntity::OnHitCategory4(hit);
}

// @func 0x001AC158 DamageMoverActor::Damage
bool DamageMoverActor::Damage(float amount, Entity* source, uint32_t type)
{
    (void)type;
    if (key != 0 || amount <= 0.0f || (flags & kEnt_Suspended) || !source || !(source->classBits & 1))
        return true;
    const bool alive = health > 0.0f;
    ++hits;
    return alive;
}

// @func 0x001ABB30 DamageMoverActor::PostUpdate
bool DamageMoverActor::PostUpdate(float dt)
{
    constexpr uint32_t kScript_Started = 0xFF9E2141u;     // NOTE: names unknown
    constexpr uint32_t kScript_Emptied = ape::NameHash("onBackToRest");
    constexpr uint32_t kScript_Turned = 0xB7FE9E32u;
    constexpr uint32_t kScript_Full = ape::NameHash("onFinishBeforeInterp");
    constexpr uint32_t kScript_Filled = ape::NameHash("onFinishAfterInterpStart");
    constexpr uint32_t kScript_Done = ape::NameHash("onFinishAfterInterpEnd");
    constexpr uint32_t kCounter_StopWhenFull = 1u << 31;
    constexpr uint32_t kCounter_ShieldedHit = 1u << 29;

    if (!ActorEntity::PostUpdate(dt))
        return false;
    const float maxCount = field_1A8[0];
    const float perHit = field_1A8[1];
    const float fillRate = field_1A8[2];
    const float decayRate = field_1A8[3];
    const float holdTime = field_1A8[4];
    const auto showRatio = [&]() {
        if (var1C0)
            GroupVarSetValue(var1C0, maxCount > 0.0f ? count / maxCount : 1.0f);
    };
    const auto play = [this](uint32_t state) {
        if (animScript)
            animScript->SetStateAndUpdate(state);
    };
    const auto sign = [](float a, float b) { return a > b ? 1.0f : (a < b ? -1.0f : 0.0f); };

    switch (GetState(0)) {
    case 0: {
        const bool wasCounting = count > 0.0f;
        const float oldDirection = sign(targetCount, count);
        // A crack shot fills it at once; other hits add up and run back in between.
        if (counterFlags & kCounter_ShieldedHit)
            targetCount = maxCount;
        else if (hits != 0)
            targetCount = std::min(targetCount + perHit * float(hits), maxCount);
        else
            targetCount = std::max(targetCount - decayRate * dt, 0.0f);
        const float direction = sign(targetCount, count);
        count = std::max(std::min(count + fillRate * dt * direction, targetCount), 0.0f);
        showRatio();
        const bool counting = count > 0.0f;
        if (counting && !wasCounting)
            play(kScript_Started);
        else if (!counting && wasCounting)
            play(kScript_Emptied);
        if (direction != oldDirection)
            play(kScript_Turned);
        if ((counterFlags & kCounter_StopWhenFull) && targetCount >= maxCount) {
            play(kScript_Full);
            SetState(0, 1);
        }
        break;
    }
    case 1:
        count = std::min(count + fillRate * dt, targetCount);
        showRatio();
        if (count >= maxCount) {
            if (var1BC)
                GroupVarSetValue(var1BC, holdTime);
            play(kScript_Filled);
            SetState(0, 2);
            GameEvent event{};
            InitEvent18(event, reinterpret_cast<WorldObject*>(this), 0, 0, 0);
            g_game->RecordEvent(0, event);
        }
        break;
    case 2:
        if (TimeInState(0) >= holdTime) {
            play(kScript_Done);
            SetState(0, 3);
        }
        break;
    default:
        break;
    }
    hits = 0;
    counterFlags &= ~kCounter_ShieldedHit;
    return true;
}

// -- DispenserActor --------------------------------------------------------------------------

// @func 0x001AC1E8 DispenserActor::DispenserActor
DispenserActor::DispenserActor(const objects::ActorInstanceDesc& desc) : ActorEntity(desc)
{
    const auto* watchDef = static_cast<const DispenserActorDef*>(def);
    watchedDef = FindEntityDef(watchDef->field_134);
    if (!watchedDef) {
        EntitySetState(this, 0, 0);
        return;
    }
    if (watchDef->flags_13C & 0x80000000u)
        EntityJoinListenerGroup(this, 0x600AE700u, true);
    EntityJoinListenerGroup(this, 0xABB250AEu, true);
    if (animScript)
        var1B0 = FindFloatVar(animScript, kVar_Group);
    watched = nullptr;
    EntitySetState(this, 0, 1);
    EntitySetState(this, 1, 0);
}

// @func 0x001AC38C DispenserActorDef::Spawn
Entity* DispenserActorDef::Spawn(EntityPlacement* placement)
{
    objects::ActorInstanceDesc desc(InstanceName(placement), this);
    desc.typeBits[1] |= 0x8000u;
    placement->FillInstanceDesc(desc);
    auto* actor = new DispenserActor(desc);
    actor->OnSpawn();
    return actor;
}

// @func 0x001ACAA8 DispenserActor::Update
bool DispenserActor::Update(float dt)
{
    constexpr uint32_t kScript_Spawned = ape::NameHash("onDispense");
    constexpr uint32_t kScript_OnDispenseEnd = ape::NameHash("OnDispenseEnd");
    constexpr uint64_t kClass_Watched = 1ull << 16;
    constexpr uint64_t kClass_WatchedB = 1ull << 17;
    constexpr uint32_t kWatch_KeepAttached = 0x80000000u;   // flags_13C bit 31
    constexpr uint32_t kWatch_NoBit17 = 0x40000000u;        // flags_13C bit 30

    if (!ActorEntity::Update(dt))
        return false;
    if (GetState(0) != 1)
        return true;
    const auto* watchDef = static_cast<const DispenserActorDef*>(def);
    const int phase = GetState(1);
    if (phase == 0) {
        EntityPlacement placement("", watchedDef, nullptr, transform, ape::world::kWorldUnitScale, true, false, 0);
        watched = watchedDef ? SpawnFromDef(watchedDef, placement) : nullptr;
        if (watched) {
            EntityChildLink link(watched);
            link.partName = watchDef->field_130;
            link.flags |= kChild_RestoreState;
            AttachChild(link);
            watched->classBits |= kClass_Watched;
            if (!(watchDef->flags_13C & kWatch_NoBit17))
                watched->classBits |= kClass_WatchedB;
        }
        if (animScript) {
            if (var1B0)
                GroupVarSetValue(var1B0, watchDef->field_138);
            animScript->SetStateAndUpdate(kScript_Spawned);
        }
        SetState(1, 1);
    } else if (phase == 1 && TimeInState(1) >= watchDef->field_138) {
        if (animScript)
            animScript->SetStateAndUpdate(kScript_OnDispenseEnd);
        if (watched && (watched->flags & kEnt_Alive)) {
            watched->classBits &= ~kClass_Watched;
            if (!(watchDef->flags_13C & kWatch_KeepAttached))
                DetachChild(watched);
        }
        SetState(0, 0);
    }
    return true;
}

// @func 0x001AD044 DispenserActor::HandleMessage
void DispenserActor::HandleMessage(const EntityMessage& msg)
{
    if ((msg.id == kMsg_Killed || msg.id == kMsg_EntityCarried) && watched && watched->IsAlive() &&
        watched->nameHash == msg.argument) {
        watched = nullptr;
        EntitySetState(this, 0, 1);
        EntitySetState(this, 1, 0);
    }
    ActorEntity::HandleMessage(msg);
}

// -- RollerActor -------------------------------------------------------------------------

// @func 0x001AF6A0 RollerActor::RollerActor
RollerActor::RollerActor(const objects::RollerActorInstanceDesc& desc)
    : ActorEntity(desc), goalAngle(desc.field_D0[0]), windBackSpeed(desc.field_D0[1]), resetAfter(desc.field_D0[2])
{
    signalFlags = (signalFlags & 0x1FFFFFFFu) | (desc.flags_DC & 0xC0000000u);
    const auto* signalDef = static_cast<const RollerActorDef*>(def);
    const uint32_t index = signalDef->flags_174 >> 24;
    if (parts && index < parts->Count())
        partBody = (*parts)[index].body;
    // NOTE: the console reads the definition part without checking the index.
    if (signalDef->parts && index < signalDef->parts->Count())
        maxTurnSpeed = (*signalDef->parts)[index].field_60[2];
    EntitySetState(this, 0, 0);
}

// @func 0x001AF830 RollerActorDef::Spawn
Entity* RollerActorDef::Spawn(EntityPlacement* placement)
{
    objects::RollerActorInstanceDesc desc(InstanceName(placement), this);
    desc.typeBits[1] |= 0x40000u;
    desc.field_D0[0] = field_15C;
    desc.field_D0[1] = field_160;
    desc.field_D0[2] = field_168;
    desc.flags_DC = (desc.flags_DC & 0x3FFFFFFFu) | ((flags_174 & 0x00C00000u) << 8);
    placement->FillInstanceDesc(desc);
    auto* actor = new RollerActor(desc);
    actor->OnSpawn();
    return actor;
}

// @func 0x001B17F4 RollerActor::HandleMessage
void RollerActor::HandleMessage(const EntityMessage& msg)
{
    if (msg.id == kMsg_Signal) {
        if (animScript)
            animScript->SetStateAndUpdate(kState_Signalled);
        resetAfter = 0.0f;
        EntitySetState(this, 0, 2);
    }
    ActorEntity::HandleMessage(msg);
}

namespace {
constexpr uint32_t kVar_SignalProgress = ape::NameHash("rollerInputPercent");
constexpr uint32_t kVar_Signal1B0 = 0x131DCB42u;       // NOTE: name unknown
constexpr uint32_t kState_SignalReady = ape::NameHash("rollerInit");
constexpr uint32_t kState_SignalReset = 0xE4C3BE6Cu;   // NOTE: name unknown
constexpr uint32_t kEvent_Signalled = 0x0F;            // GameEvent init 0x004653F4

ape::ApeAnimScriptVar* ClearedFloatVar(ape::ApeAnimScriptInstance* script, uint32_t name)
{
    ape::ApeAnimScriptVar* var = script->FindVar(name);
    if (!var || var->GetType() != ape::AnimScriptVarType::Float)
        return nullptr;
    static_cast<ape::ApeAnimScriptFloatVar*>(var)->SetFloat(0.0f);
    return var;
}
} // namespace

// @func 0x001B0700 RollerActor::Update
bool RollerActor::Update(float dt)
{
    if (!ActorEntity::Update(dt))
        return false;
    if (!partBody)
        return true;

    switch (EntityGetState(this, 0)) {
    case 0:
        if (animScript) {
            progressVar = ClearedFloatVar(animScript, kVar_SignalProgress);
            speedVar = ClearedFloatVar(animScript, kVar_Signal1B0);
            animScript->SetStateAndUpdate(kState_SignalReady);
        }
        EntitySetState(this, 0, 1);
        break;
    case 1: {
        float fraction = 0.0f;
        if (goalAngle > 0.0f)
            fraction = std::clamp(progress / goalAngle, 0.0f, 1.0f);
        if (progressVar)
            static_cast<ape::ApeAnimScriptFloatVar*>(progressVar)->SetFloat(fraction);
        if ((signalFlags & 0x80000000u) && fraction >= 1.0f) {
            if (animScript)
                animScript->SetStateAndUpdate(kState_Signalled);
            GameWorldPostEntityEvent(0, kEvent_Signalled, this);
            progress = goalAngle;
            EntitySetState(this, 0, 2);
        }
        break;
    }
    case 2:
        if (resetAfter > 0.0f) {
            resetTimer += dt;
            if (resetTimer >= resetAfter) {
                resetTimer = 0.0f;
                if (animScript)
                    animScript->SetStateAndUpdate(kState_SignalReset);
                EntitySetState(this, 0, 1);
            }
        }
        break;
    default:
        break;
    }
    return true;
}

namespace {
constexpr uint32_t kState_SignalFilling = ape::NameHash("onRollInputStart");
constexpr uint32_t kState_SignalDraining = ape::NameHash("onRollInputEnd");
constexpr uint32_t kState_SignalEmpty = ape::NameHash("onRollInputBackToInit");
constexpr uint32_t kSignalDef_PushOff = 0x00100000u;     // carries a player who is slower than it along
constexpr uint32_t kSignalDef_Reverse = 0x00200000u;     // turns back (and drains faster) when nobody runs
constexpr uint32_t kSignal_NoDrain = 0x40000000u;        // placement: progress never drains
constexpr uint32_t kSignal_Loaded = 0x20000000u;         // somebody ran on it last frame
constexpr uint32_t kTypeBit_Character = 3;
constexpr ape::Vec3 kSignalUp = {0.0f, 1.0f, 0.0f, 0.0f};   // 0x01164B60
} // namespace

// @func 0x001B0AC0 RollerActor::PostUpdate
// A roller: the definition's direction (in the body's frame) is the axis it
// turns about, and the horizontal direction at right angles to it is the way
// to run. How fast the player on it runs that way (divided by the roller's
// radius, capped at its top speed) is the speed it is brought up to; while the
// signal waits (state 1) that speed also fills the progress the update turns
// into the signal. So sprinting gets there sooner.
bool RollerActor::PostUpdate(float dt)
{
    if (!ActorEntity::PostUpdate(dt))
        return false;
    if (!partBody || !RigidBodyInWorld(partBody))
        return true;
    const auto* signalDef = static_cast<const RollerActorDef*>(def);
    const ape::Matrix34 bodyFrame = RigidBodyTransform(partBody);
    const physics::Body* body = RigidBodyAsBody(partBody);

    // Against the way to run: the axis crossed with up, normalised.
    ape::Vec3 axis = signalDef->direction;
    ape::Matrix34RotateVectorInPlace(axis, bodyFrame);
    ape::Vec3 lever{};
    ape::Vec3Cross(lever, axis, kSignalUp);
    ape::Vec3Normalize(lever);

    // The fastest player on the roller; one who runs slower than it turns is
    // carried along with it.
    const float radius = signalDef->field_140[0];
    const float threshold = radius * turnSpeed;
    float rollSpeed = 0.0f;
    for (int i = 0; i < PlayerCount(); ++i) {
        Entity* player = PlayerEntity(i);
        if (!player || !player->HasTypeBit(kTypeBit_Character) || EntityGetState(player, 0) != 0)
            continue;   // only one who has his feet on the ground
        auto* physics = static_cast<components::PhysicsComponent*>(player->GetComponent00());
        if (!physics || !physics->IsBodyEnabled() || !physics->hasGround || physics->groundBody != body)
            continue;
        const ape::Vec3& run = reinterpret_cast<const charstate::GroundLocoData*>(player->StateData(0))->velocity;
        const float along = -(run.x * lever.x + run.y * lever.y + run.z * lever.z);
        if (along >= threshold) {
            rollSpeed = std::max(rollSpeed, along / radius);
        } else if (signalDef->flags_174 & kSignalDef_PushOff) {
            const float push = threshold - along;
            physics->field_2A0.x += push * lever.x;
            physics->field_2A0.y += push * lever.y;
            physics->field_2A0.z += push * lever.z;
        }
    }
    if (maxTurnSpeed > 1e-5f && rollSpeed > maxTurnSpeed)
        rollSpeed = maxTurnSpeed;

    if (EntityGetState(this, 0) == 1) {
        const float before = progress;
        float target = before;
        if (!(signalFlags & kSignal_NoDrain) && rollSpeed <= 0.0f && before > 0.0f) {
            float drain = windBackSpeed;
            if (signalDef->flags_174 & kSignalDef_Reverse)
                drain *= -turnSpeed / maxTurnSpeed;
            target = std::max(before - drain * dt, 0.0f);
        }
        if (rollSpeed > 0.0f)
            target += rollSpeed * dt;
        if (std::fabs(target - before) >= 1e-5f) {
            const ApproachProfile profile{signalDef->field_140[5], 0.0f, signalDef->field_140[6]};
            target = ApproachWithProfile(before, target, dt, profile, nullptr);
        }
        progress = target;

        const bool loaded = rollSpeed > 0.0f;
        const bool wasLoaded = (signalFlags & kSignal_Loaded) != 0;
        signalFlags = loaded ? (signalFlags | kSignal_Loaded) : (signalFlags & ~kSignal_Loaded);
        if (animScript && loaded && !wasLoaded)
            animScript->SetStateAndUpdate(kState_SignalFilling);
        else if (animScript && !loaded && wasLoaded)
            animScript->SetStateAndUpdate(kState_SignalDraining);

        if (loaded) {
            const float fraction = goalAngle > 0.0f ? std::min(progress / goalAngle, 1.0f) : 0.0f;
            if (fraction > 0.0f && signalDef->field_16C != 0.0f && signalDef->field_170 != 0.0f) {
                for (int i = 0; i < PlayerCount() && i < kLocalPlayerCount; ++i)
                    GetAppRuntime().players[i].Rumble(signalDef->field_16C, signalDef->field_170);
            }
        }
        if (before > 0.0f && progress <= 0.0f && animScript)
            animScript->SetStateAndUpdate(kState_SignalEmpty);
    }

    // The turning speed follows the rollSpeed (or winds back without it).
    if (rollSpeed == 0.0f) {
        const float rest = (signalDef->flags_174 & kSignalDef_Reverse) ? -maxTurnSpeed : 0.0f;
        const ApproachProfile profile{signalDef->field_140[3], 0.0f, signalDef->field_140[4]};
        turnSpeed = ApproachWithProfile(turnSpeed, rest, dt, profile, nullptr);
    } else {
        const ApproachProfile profile{signalDef->field_140[1], 0.0f, signalDef->field_140[2]};
        turnSpeed = ApproachWithProfile(turnSpeed, rollSpeed, dt, profile, nullptr);
    }
    float speed = turnSpeed;
    if ((signalDef->flags_174 & kSignalDef_Reverse) && progress == 0.0f) {
        speed = 0.0f;
        turnSpeed = 0.0f;
    }
    spinAngle += speed * dt;

    // Pose the part: the body's frame turned by spinAngle about the
    // definition's direction (in the body's frame).
    const uint32_t index = signalDef->flags_174 >> 24;
    if (parts && index < parts->Count()) {
        ape::Vec3 spinAxis = signalDef->direction;
        ape::Vec3Normalize(spinAxis);
        const float half = spinAngle * 0.5f;
        const float s = ape::FastSin(half);
        const ape::Quat spin = {spinAxis.x * s, spinAxis.y * s, spinAxis.z * s, ape::FastCos(half)};
        ape::Matrix34 frame;
        ape::Matrix34FromQuat(frame, spin, ape::Vec3{0.0f, 0.0f, 0.0f, 0.0f});
        ape::Matrix34 posed = bodyFrame;
        ape::Matrix34PreMultiply(posed, frame);
        if (ape::world::ApeObj* locator = (*parts)[index].locator) {
            ape::Matrix34 local = posed;
            if (ape::world::ApeObj* parent = locator->GetParent()) {
                ape::Matrix34 parentInverse;
                ape::Matrix34InverseRigid(parentInverse, parent->GetWorld());
                ape::Matrix34PostMultiply(local, parentInverse);
                // NOTE: the console also stores `posed` as the locator's world
                // matrix and clears its world-valid flag here.
            }
            locator->SetLocalTransform(local);
        }
        if (object) {
            object->UpdateWorld(false, false);
            object->MarkDirty();
        }
    }

    if (speedVar) {
        const float value = maxTurnSpeed > 0.0f ? turnSpeed / maxTurnSpeed : 0.0f;
        static_cast<ape::ApeAnimScriptFloatVar*>(speedVar)->SetFloat(value);
    }
    return true;
}

// -- SpringboardActor -------------------------------------------------------------------

namespace {
constexpr uint32_t kMsg_Release = ape::NameHash("Activate");  // also the state it plays. NOTE: name unknown
constexpr uint32_t kVar_HeldObject = ape::NameHash("Entity");
} // namespace

SpringboardActor::SpringboardActor(const objects::SpringboardActorInstanceDesc& desc)
    : ActorEntity(desc), launchVel(desc.launchVel), field_1C4(desc.field_E4)
{
    field_1B0 = {desc.field_D0[0], desc.field_D0[1], desc.field_D0[2], 0.0f};
    for (int i = 0; i < 3; ++i)
        field_1C8[i] = desc.field_E8[i];
    const auto* objectDef = static_cast<const SpringboardActorDef*>(def);
    if (launchVel < 0.0f)
        launchVel = objectDef->launchVel;
    if (field_1B0.x == 0.0f && field_1B0.y == 0.0f && field_1B0.z == 0.0f)
        field_1B0 = objectDef->field_140;
}

// @func 0x001BDAE8 SpringboardActorDef::Spawn
Entity* SpringboardActorDef::Spawn(EntityPlacement* placement)
{
    objects::SpringboardActorInstanceDesc desc(InstanceName(placement), this);
    desc.typeBits[1] |= 0x200u;
    desc.flags |= 0x10000u;
    placement->FillInstanceDesc(desc);
    auto* actor = new SpringboardActor(desc);
    actor->OnSpawn();
    return actor;
}

// @func 0x001BE750 SpringboardActor::HandleMessage
void SpringboardActor::HandleMessage(const EntityMessage& msg)
{
    if (msg.id == kMsg_Release && animScript) {
        if (ape::ApeAnimScriptVar* var = animScript->FindVar(kVar_HeldObject)) {
            if (var->GetType() == ape::AnimScriptVarType::Object)
                static_cast<ape::ApeAnimScriptObjectVar*>(var)->SetObject(nullptr);
        }
        animScript->SetState(kMsg_Release);
    }
    ActorEntity::HandleMessage(msg);
}

// @func 0x001BE078 SpringboardActor::Update
bool SpringboardActor::Update(float dt)
{
    constexpr uint32_t kTypeBit_Character = 3;
    constexpr uint32_t kMode_Ground = 1;
    constexpr uint32_t kMode_Air = 2;
    constexpr uint32_t kClip_Jump = ape::NameHash("Jump");
    constexpr uint32_t kMove_LaunchPending = 0x40000000u;   // NOTE: as in ControlScripted's launch
    constexpr float kDegToRad = 0.0174533f;

    if (!ActorEntity::Update(dt))
        return false;
    if (!parts || parts->Count() == 0)
        return true;
    if (PhysState() != kActorPhys_Enter && PhysState() != kActorPhys_Active)
        return true;
    void* launchBody = (*parts)[0].body;

    for (int i = 0; i < PlayerCount(); ++i) {
        Entity* player = PlayerEntity(i);
        if (!player || !player->HasTypeBit(kTypeBit_Character))
            continue;
        if (static_cast<ScriptedEntity*>(player)->IsDead() || !(player->flags & kEnt_Alive))
            continue;
        auto* physics = static_cast<components::PhysicsComponent*>(player->GetComponent00());
        if (!physics || uint32_t(physics->MovementMode()) != kMode_Ground)
            continue;
        if (!physics->hasGround || !physics->supportContact || physics->groundBody != launchBody)
            continue;

        // An attack in progress is called off.
        if (auto* combat = static_cast<components::CombatComponent*>(EntityComponent03(player))) {
            if (combat->IsAttacking())
                combat->ResetState();
        }

        // The launch direction: the actor's frame turned by the Euler angles.
        ape::Quat turn;
        ape::QuatFromEuler(field_1B0.x * kDegToRad, field_1B0.y * kDegToRad, field_1B0.z * kDegToRad, turn);
        ape::Matrix34 rotation;
        ape::Matrix34FromQuat(rotation, turn, ape::Vec3{0.0f, 0.0f, 0.0f, 0.0f});
        ape::Matrix34 frame = transform;
        ape::Matrix34PreMultiply(frame, rotation);
        const ape::Vec3 velocity{frame.yAxis.x * launchVel, frame.yAxis.y * launchVel, frame.yAxis.z * launchVel, 0.0f};

        physics->SetSteering(velocity, true);
        physics->SetMovementMode(kMode_Air);
        physics->input.flags |= 0x40000000u;
        if (auto* anim = static_cast<components::AnimComponent*>(player->GetCharacterComponent()))
            anim->PlayAnim(1.0f, 0.0f, 0.0f, 0.0f, kClip_Jump, 0, false, -1);
        player->SetState(0, 1);
        player->SetState(1, 1);

        if (auto* air = reinterpret_cast<charstate::AirStateData*>(player->StateData(0))) {
            air->moveFlags |= (field_1C8[0] ? 0x40000000u : 0u) | (field_1C8[1] ? 0x00000800u : 0u) |
                              (field_1C8[2] ? 0x00400000u : 0u);
            if (field_1C4 >= 0.0f) {
                air->moveFlags |= kMove_LaunchPending;
                const float gravity = components::g_physicsGravityScalar * physics->gravity.y * physics->gravityFactor;
                float roots[2];
                if (SolveQuadratic(gravity * 0.5f, velocity.y, -field_1C4, roots) != 0)
                    air->noAirControlTime = roots[0];
            }
        }

        if (animScript) {
            if (ape::ApeAnimScriptVar* var = animScript->FindVar(kVar_HeldObject)) {
                if (var->GetType() == ape::AnimScriptVarType::Object)
                    // NOTE: the console stores the entity itself; the port
                    // binds its world object, as the other entity variables do.
                    static_cast<ape::ApeAnimScriptObjectVar*>(var)->SetSceneObject(player->object);
            }
            animScript->SetState(kMsg_Release);
        }
    }
    return true;
}

// @func 0x001BE858 SpringboardActor::CanInteractWith
bool SpringboardActor::CanInteractWith(Entity* other, int kind, float* priority)
{
    if (PhysState() == kActorPhys_Enter && kind == kInteract_Player)
        return ActorEntity::CanInteractWith(other, kind, priority);
    return false;
}

// -- InputMoverActor ---------------------------------------------------------------------------

// @func 0x001D8560 InputMoverActor::Release
bool InputMoverActor::Release(bool kill)
{
    if (kill)
        StopUsing(false);
    return ActorEntity::Release(kill);
}


// @func 0x001DB978 InputMoverActor::SetPoints
void InputMoverActor::SetPoints(float value, bool scaled)
{
    if (scaled)
        value *= MaxPoints();
    shownPoints = value;
    points = value;
    const float ratio = MaxPoints() > 0.0f ? value / MaxPoints() : 0.0f;
    if (meter)
        meter->SetFloat(ratio);
}

// @func 0x001DBA44 InputMoverActor::SetPressButtons
void InputMoverActor::SetPressButtons(uint32_t buttons)
{
    if (control.mode == InputMoverControl::kMode_Buttons)
        control.press.buttons = buttons;
}

// @func 0x001DB9C8 InputMoverActor::ResetState
// NOTE: PC guard. The console resets the mover under the hands of whoever holds
// it and never tells him: grabbing a penguin of IceAge's 'Squeeze the Penguins' in
// the one frame between being counted and being moved away left Murray hugging
// nothing for good. A user is let go first, as at the end of Update.
void InputMoverActor::ResetState()
{
    if (Entity* user = InteractionUser(EntityInteraction(this))) {
        constexpr uint32_t kUserComponentOn = 0x10000000u;   // flags25C bit 28, set by InteractionEnd
        const int state = GetState(0);
        if (state == 5 || state == 6)
            user->GetComponent0D()->SetOption((flags25C & kUserComponentOn) != 0);
        StopUsing(true);   // leaves the user's interaction state too
    }
    points = 0.0f;
    EntitySetState(this, 0, 1);
    InteractionSetOffer(EntityInteraction(this), 0);
    pressTimer = 0.0f;
}

// @func 0x001D5C14 InputMoverActor::InputMoverActor
InputMoverActor::InputMoverActor(const objects::InputMoverActorInstanceDesc& desc)
    : ActorEntity(desc), field_1C0(desc.field_D0), field_1D0(desc.field_E0)
{
    for (int i = 0; i < 4; ++i)
        field_1E0[i] = desc.field_F0[i];
    control = desc.block;
    flags25C = (flags25C & 0x07FFFFFFu) | (desc.flags_144 & 0xC0000000u);
    EntitySetState(this, 0, 0);
}

// @func 0x001D5DC8 InputMoverActorDef::Spawn
// NOTE: without a definition the console starts from zero vectors, 50, 0.5,
// 0.5, 0.5 and an empty button control.
Entity* InputMoverActorDef::Spawn(EntityPlacement* placement)
{
    objects::InputMoverActorInstanceDesc desc(InstanceName(placement), this);
    desc.field_D0 = field_170;
    desc.field_E0 = field_180;
    const float values[4] = {field_190, field_194, field_198, field_19C};
    for (int i = 0; i < 4; ++i)
        desc.field_F0[i] = values[i];
    desc.block = control;
    desc.flags_144 = (desc.flags_144 & 0x3FFFFFFFu) | (((moverFlags >> 27) & 3u) << 30);
    desc.typeBits[2] |= 1u;
    placement->FillInstanceDesc(desc);
    auto* mover = new InputMoverActor(desc);
    mover->OnSpawn();
    return mover;
}

} // namespace entity
} // namespace sly

namespace sly {
namespace entity {

// -- PullHookActor (extending rail part) ---------------------------------------------------

namespace {
constexpr uint32_t kVar_RailDelay = ape::NameHash("pullDelayTime");  // float: the delay. NOTE: name unknown
constexpr uint32_t kState_RailWaiting = ape::NameHash("onPullFromRest");  // a rider arrived at rest: delay runs
constexpr uint32_t kState_RailExtend = ape::NameHash("onPull");  // a rider arrived on a moving part
constexpr uint32_t kState_RailDelayOver = ape::NameHash("onPullDelayFinished");  // the delay ran out: extending
constexpr uint32_t kState_RailAbandoned = 0xE0856145u;    // the rider left during the delay
constexpr uint32_t kState_RailLeftAtEnd = ape::NameHash("onRetractFromRest");  // the last rider left a fully extended part
constexpr uint32_t kState_RailLeft = ape::NameHash("onRetract");  // the last rider left a moving part
constexpr uint32_t kState_RailExtended = ape::NameHash("onPullEnd");  // reached maxExtent
constexpr uint32_t kState_RailRetracted = ape::NameHash("onRetractEnd");  // back at minExtent
constexpr int kState0_Rail = 3;                           // character layer 0 rail state

// `world` expressed in the frame `parent` (inverse of a rigid transform).
ape::Matrix34 InFrameOf(const ape::Matrix34& parent, const ape::Matrix34& world)
{
    ape::Matrix34 out;
    ape::Matrix34InvRotateVector(out.xAxis, world.xAxis, parent);
    ape::Matrix34InvRotateVector(out.yAxis, world.yAxis, parent);
    ape::Matrix34InvRotateVector(out.zAxis, world.zAxis, parent);
    ape::Matrix34InvTransformPoint(out.translation, world.translation, parent);
    return out;
}

ape::Vec3 TransformPoint(const ape::Matrix34& m, const ape::Vec3& p)
{
    return { p.x * m.xAxis.x + p.y * m.yAxis.x + p.z * m.zAxis.x + m.translation.x,
             p.x * m.xAxis.y + p.y * m.yAxis.y + p.z * m.zAxis.y + m.translation.y,
             p.x * m.xAxis.z + p.y * m.yAxis.z + p.z * m.zAxis.z + m.translation.z, 0.0f };
}

// Looks up a bone (and its parent) or, failing that, an object of the
// entity's hierarchy.
void ResolveAnchor(const Entity& entity, uint32_t name, ape::world::ApeSkeletonBone*& bone,
                   ape::world::ApeSkeletonBone*& parentBone, ape::world::ApeObj*& object)
{
    if (!name)
        return;
    bone = entity.GetBoneByName(name);
    if (bone)
        parentBone = entity.GetBone(bone->def->parent);
    else
        object = EntityFindObject(&entity, name);
}
} // namespace

// @func 0x001B1990 PullHookActor::PullHookActor
PullHookActor::PullHookActor(const objects::PullHookActorInstanceDesc& desc)
    : ActorEntity(desc),
      minExtent(desc.field_D0[0]),
      extent(desc.field_D0[0]),
      maxExtent(desc.field_D0[1]),
      extendRate(desc.field_D0[2]),
      retractRate(desc.field_D0[3]),
      delay(desc.field_D0[4])
{
    frame = ape::world::kWorldIdentity;
    const auto* railDef = static_cast<const PullHookActorDef*>(def);
    railFlags &= ~(kFlag_Extending | kFlag_SplinePending);
    if (railDef->field_130[0])
        railFlags |= kFlag_SplinePending;
    ResolveAnchor(*this, railDef->field_130[1], anchorBone, anchorParentBone, anchorObject);
    ResolveAnchor(*this, railDef->field_130[2], endBone, endParentBone, endObject);

    if ((anchorBone || anchorObject) && (endBone || endObject)) {
        if (ape::world::ApeSkeleton* skeleton = object->GetSkeleton())
            skeleton->UpdateModel();
        object->UpdateWorld(false, false);
        const ape::Vec3 anchor = AnchorPosition();
        if (endBone)
            ape::world::Matrix34Mul(frame, *endBone->model, object->GetWorld());
        else
            frame = endObject->GetWorld();
        direction = { frame.translation.x - anchor.x, frame.translation.y - anchor.y,
                      frame.translation.z - anchor.z, 0.0f };
        const float lengthSq = direction.x * direction.x + direction.y * direction.y + direction.z * direction.z;
        if (lengthSq >= 1e-5f) {
            const float inv = 1.0f / std::sqrt(lengthSq);
            direction = { direction.x * inv, direction.y * inv, direction.z * inv, 0.0f };
        }
    }
    if (animScript) {
        ape::ApeAnimScriptVar* var = animScript->FindVar(kVar_RailDelay);
        if (var && var->GetType() == ape::AnimScriptVarType::Float)
            static_cast<ape::ApeAnimScriptFloatVar*>(var)->SetFloat(delay);
    }
}

// @func 0x001B1EE8 PullHookActorDef::Spawn
Entity* PullHookActorDef::Spawn(EntityPlacement* placement)
{
    objects::PullHookActorInstanceDesc desc(InstanceName(placement), this);
    desc.typeBits[1] |= 0x10000u;
    for (int i = 0; i < 5; ++i)
        desc.field_D0[i] = field_13C[i];
    placement->FillInstanceDesc(desc);
    auto* actor = new PullHookActor(desc);
    actor->OnSpawn();
    return actor;
}

// @func 0x001B18A0 PullHookActor::AnchorPosition
ape::Vec3 PullHookActor::AnchorPosition() const
{
    if (anchorBone)
        return TransformPoint(object->GetWorld(), anchorBone->model->translation);
    if (anchorObject)
        return anchorObject->GetWorld().translation;
    // NOTE: the console reads the object without checking it.
    return { 0.0f, 0.0f, 0.0f, 0.0f };
}

// @func 0x001B2D84 PullHookActor::Update
bool PullHookActor::Update(float dt)
{
    if (!ActorEntity::Update(dt))
        return false;
    if (railFlags & kFlag_SplinePending) {
        const uint32_t name = static_cast<const PullHookActorDef*>(def)->field_130[0];
        if (animScript)
            if (void* fromScript = ScriptVarSplineInstance(animScript, name))
                spline = fromScript;
        if (!spline)
            spline = FindSplineInHierarchy(object, name);
        if (!spline)
            spline = objects::FindSplineDef(name);
        railFlags &= ~kFlag_SplinePending;
    }
    UpdateRiders(dt);
    return true;
}

// @func 0x001B2A48 PullHookActor::UpdateRiders
void PullHookActor::UpdateRiders(float dt)
{
    const bool wasExtending = (railFlags & kFlag_Extending) != 0;
    bool ridden = false;
    if (spline) {
        constexpr uint32_t kTypeBit_Character = 0x8;
        for (uint32_t i = 0; i < g_game->localPlayerCount && !ridden; ++i) {
            Entity* player = g_game->players[i].character;
            if (!player || !(player->flags & kEnt_Alive) || !(player->typeBits[0] & kTypeBit_Character))
                continue;
            if (EntityGetState(player, 0) != kState0_Rail)
                continue;
            uint32_t segment = 0;
            if (static_cast<Character*>(player)->AttachedSpline(nullptr, nullptr, &segment) != spline)
                continue;
            // NOTE: the meaning of the kind range 2..15 is not known.
            ridden = segment >= 2 && segment <= 15;
        }
    }

    auto playState = [this](uint32_t state) {
        if (animScript)
            animScript->SetStateAndUpdate(state);
    };
    if (delayTimer > 0.0f) {
        if (!ridden) {
            delayTimer = 0.0f;
            railFlags &= ~kFlag_Extending;
            playState(kState_RailAbandoned);
            return;
        }
        delayTimer = std::max(delayTimer - dt, 0.0f);
        if (delayTimer <= 0.0f) {
            playState(kState_RailDelayOver);
            railFlags |= kFlag_Extending;
        }
        return;
    }
    if (ridden && !wasExtending) {
        if (extent == minExtent) {
            delayTimer = delay;
            if (delay <= 0.0f)
                railFlags |= kFlag_Extending;
            else
                railFlags &= ~kFlag_Extending;
            playState(kState_RailWaiting);
        } else {
            delayTimer = 0.0f;
            railFlags |= kFlag_Extending;
            playState(kState_RailExtend);
        }
    } else if (!ridden && wasExtending) {
        railFlags &= ~kFlag_Extending;
        playState(extent == maxExtent ? kState_RailLeftAtEnd : kState_RailLeft);
    }
}

// @func 0x001B2F00 PullHookActor::PostUpdate
bool PullHookActor::PostUpdate(float dt)
{
    if (!ActorEntity::PostUpdate(dt))
        return false;
    if (railFlags & kFlag_Extending) {
        if (extent < maxExtent) {
            extent += extendRate * dt;
            if (extent >= maxExtent) {
                extent = maxExtent;
                if (animScript)
                    animScript->SetStateAndUpdate(kState_RailExtended);
            }
        }
    } else if (extent > minExtent) {
        extent -= retractRate * dt;
        if (extent <= minExtent) {
            extent = minExtent;
            if (animScript)
                animScript->SetStateAndUpdate(kState_RailRetracted);
        }
    }
    const ape::Vec3 anchor = AnchorPosition();
    frame.translation = { direction.x * extent + anchor.x, direction.y * extent + anchor.y,
                          direction.z * extent + anchor.z, frame.translation.pad };
    if (endBone) {
        // The skeleton is posed once the frame's animation has been applied.
        GameWorldQueueCallback(1, &PullHookActor::PoseEndBoneCallback, this, this);
    } else if (endObject) {
        endObject->m_world = frame;
        endObject->m_flags &= static_cast<uint16_t>(~ape::world::kObjFlag_Dirty);
        if (ape::world::ApeObj* parent = endObject->GetParent())
            endObject->m_local = InFrameOf(parent->GetWorld(), frame);
        else
            endObject->m_local = frame;
        endObject->MarkDirty();
        object->MarkDirty();
        object->UpdateWorld(false, false);
    }
    return true;
}

// @func 0x001B3420 PullHookActor::PoseEndBone
void PullHookActor::PoseEndBone()
{
    if (!endBone)
        return;
    *endBone->model = InFrameOf(object->GetWorld(), frame);
    *endBone->local = *endBone->model;
    // NOTE: the console takes the parent bone without checking it.
    if (endParentBone)
        *endBone->local = InFrameOf(*endParentBone->model, *endBone->local);
    if (ape::world::ApeSkeleton* skeleton = object->GetSkeleton()) {
        skeleton->flags |= ape::world::kSkelFlag_Dirty;
        skeleton->UpdateModel();
    }
    object->MarkDirty();
    object->UpdateWorld(false, false);
}

// @func 0x001B37C0 PullHookActor::PoseEndBoneCallback
void PullHookActor::PoseEndBoneCallback(void* unused, Entity* actor)
{
    (void)unused;
    static_cast<PullHookActor*>(actor)->PoseEndBone();
}

} // namespace entity
} // namespace sly

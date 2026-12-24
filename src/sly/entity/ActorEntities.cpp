// openTIT - Scripted actors (see ActorEntities.h).
#include "sly/entity/ActorEntities.h"
#include "ape/core/ApeString.h"
#include "sly/entity/EntityTuning.h"
#include <cstdio>
#include "agl/AglResources.h"
#include "sly/game/GameScripts.h"
#include "sly/game/ObjectHelpers.h"
#include "sly/game/hud/HudHooks.h"
#include "sly/objects/VehiclePhysics.h"
#include "sly/physics/PhysicsWorld.h"
#include "sly/physics/PhysicsQuery.h"
#include "sly/entity/ActorHooks.h"
#include "sly/entity/RopeEntity.h"
#include "sly/game/hud/HudManager.h"
#include "sly/entity/Character.h"
#include <algorithm>
#include "sly/entity/PhysicalEntity.h"
#include "sly/tuning/TargetRangeTuning.h"
#include "sly/objects/EntityPlacements.h"
#include "ape/world/ApeBase.h"
#include "sly/entity/PhysicsHooks.h"
#include <cmath>

#include "sly/entity/CharacterHooks.h"
#include "sly/entity/EntityHooks.h"

#include "ape/anim/ApeAnimScript.h"
#include "ape/anim/ApeAnimScriptVars.h"
#include "ape/memory/ApeMem.h"
#include "ape/world/ApeObj.h"
#include "ape/world/ApeSkeleton.h"
#include "ape/math/ApeMatrixOps.h"
#include "ape/world/ApeInstances.h"
#include "sly/camera/CameraHooks.h"
#include "sly/entity/GameCamera.h"
#include "sly/camera/CameraModes.h"
#include "sly/entity/GameEntityHooks.h"
#include "sly/entity/ActorDefs.h"
#include "sly/entity/Character.h"
#include "sly/entity/ActorVariants.h"
#include "sly/entity/PropEntities.h"
#include "sly/entity/EntityHits.h"
#include "sly/game/GameShellHooks.h"
#include "sly/game/SlyGame.h"
#include "sly/game/GameEvent.h"
#include "sly/components/AnimComponent.h"
#include "sly/game/GameMath.h"
#include "sly/levels/ai/AIHooks.h"

#include <cstring>

namespace sly {
namespace entity {

// @func 0x000C79C0 ActorDef::ActorDef
// @func 0x000E27FC ActorDef::ActorDef (thunk)
// NOTE: the Havok side of each part (rigid body construction info from the
// named body of the level's physics data, the new hkpRigidBody, its name
// and collision properties) is built by ActorPartCreateBody.
ActorDef::ActorDef(const ActorDefDesc& desc)
    : ScriptedEntityDef(desc), field_CC(desc.field_88), navMode(desc.navMode),
      navObstacleSize(desc.navObstacleSize)
{
    float* const damage[15] = {&impactScale, &field_F4, &blastScale, &field_FC, &collisionScale,
                               &collisionThreshold, &collisionMax, &meleeScale, &field_110, &projectileScale,
                               &attackerScale[0], &attackerScale[1], &attackerScale[2], &attackerScale[3],
                               &interactionPriority};
    for (int i = 0; i < 15; ++i)
        *damage[i] = desc.damage[i];
    defFlags = desc.defFlags & 0xFFC00000u;
    for (int i = 0; i < 6; ++i)
        interactionNeeds[i] = desc.interactionNeeds[i];
    if (collisionMax < 0.0f)
        collisionMax = desc.field_4C;

    if (!desc.parts)
        return;
    for (const ActorPartDesc& partDesc : *desc.parts) {
        void* body = ActorPartCreateBody(partDesc, navMode);
        if (!body)
            continue;
        Part part;
        static_cast<ActorPartFields&>(part) = partDesc;
        part.havokObject = body;
        if (!parts)
            parts = new ape::ApeTArray<Part>();
        parts->Add(part);
    }
}

// @func 0x000E281C ActorDef::~ActorDef
// @func 0x000E29EC ActorDef::~ActorDef (deleting)
// @func 0x000E2A34 ActorDef::~ActorDef (forwarding copy, called by derived destructors)
// Releases the Havok objects of the part table, then the definition base.
ActorDef::~ActorDef()
{
    if (parts) {
        for (Part& part : *parts) {
            if (part.havokObject)
                camera::HavokRemoveReference(part.havokObject);
        }
        delete parts;
    }
}

// @func 0x001AD158 GadgetActorDef::~GadgetActorDef
// @func 0x001AD188 GadgetActorDef::~GadgetActorDef (deleting)
GadgetActorDef::~GadgetActorDef() = default;

// @func 0x001DC8B8 PlayerTurretDef::~PlayerTurretDef
// @func 0x001DC910 PlayerTurretDef::~PlayerTurretDef (deleting)
PlayerTurretDef::~PlayerTurretDef()
{
    if (buffer)
        ape::FreeIfNotNull(buffer);
}

// @func 0x001E52E8 SafeDef::~SafeDef
// @func 0x001E5318 SafeDef::~SafeDef (deleting)
SafeDef::~SafeDef() = default;

// @func 0x001DC04C InteractiveProp::~InteractiveProp
// @func 0x001DC104 InteractiveProp::~InteractiveProp (deleting)
// @func 0x001DC1D4 InteractiveProp::~InteractiveProp (deleting thunk, +0x180)
// @func 0x001DC1FC InteractiveProp::~InteractiveProp (deleting thunk, +0x17C)
// @func 0x001DC22C InteractiveProp::~InteractiveProp (thunk, +0x180)
// @func 0x001DC2E8 InteractiveProp::~InteractiveProp (thunk, +0x17C)
InteractiveProp::~InteractiveProp() = default;

// @func 0x001DBA58 InteractivePropDef::Spawn
Entity* InteractivePropDef::Spawn(EntityPlacement* placement)
{
    objects::ActorInstanceDesc desc(InstanceName(placement), this);
    desc.typeBits[2] |= 0x4u;
    placement->FillInstanceDesc(desc);
    auto* prop = new InteractiveProp(desc);
    prop->OnSpawn();
    return prop;
}

// @func 0x001DC590 InteractiveProp::Update
bool InteractiveProp::Update(float dt)
{
    // NOTE: the console looks the interaction component up and discards it.
    (void)EntityInteraction(this);
    return ActorEntity::Update(dt);
}

// @func 0x001EA650 SearchlightActor::~SearchlightActor
// @func 0x001EA708 SearchlightActor::~SearchlightActor (deleting)
// @func 0x001EA7D8 SearchlightActor::~SearchlightActor (deleting thunk, +0x180)
// @func 0x001EA800 SearchlightActor::~SearchlightActor (deleting thunk, +0x17C)
// @func 0x001EA830 SearchlightActor::~SearchlightActor (thunk, +0x180)
// @func 0x001EA8EC SearchlightActor::~SearchlightActor (thunk, +0x17C)
SearchlightActor::~SearchlightActor() = default;

// @func 0x001E9C90 SearchlightActor::SearchlightActor
SearchlightActor::SearchlightActor(const objects::ActorInstanceDesc& desc) : ActorEntity(desc)
{
    const SearchlightDef* lightDef = Def();
    object_1B0 = EntityFindObject(this, lightDef->field_160[0]);
    object_1B4 = EntityFindObject(this, lightDef->field_160[1]);
    lightObject = EntityFindObject(this, lightDef->field_160[2]);
    object_1BC = EntityFindObject(this, lightDef->field_160[3]);
    if (lightObject)
        lightObject->SetVisible(false, false);
}

// @func 0x001E9D98 SearchlightDef::Spawn
Entity* SearchlightDef::Spawn(EntityPlacement* placement)
{
    objects::ActorInstanceDesc desc(InstanceName(placement), this);
    desc.typeBits[1] |= 0x20000000u;
    placement->FillInstanceDesc(desc);
    auto* light = new SearchlightActor(desc);
    light->OnSpawn();
    return light;
}

// @func 0x001EB078 SearchlightActor::GetAimPoint
ape::Vec3 SearchlightActor::GetAimPoint() { return ActorEntity::GetAimPoint(); }

// @func 0x001EA9A8 SearchlightActor::Release
bool SearchlightActor::Release(bool kill)
{
    return ActorEntity::Release(kill);
}

// @func 0x001EB0B4 SearchlightActor::InteractionOffer
uint32_t SearchlightActor::InteractionOffer(int /*kind*/, Entity* /*other*/)
{
    return 0x10;
}

// @func 0x001EB09C SearchlightActor::InteractionNeeds
uint32_t SearchlightActor::InteractionNeeds(int kind, Entity* /*other*/)
{
    return Def()->interactionNeeds[kind];
}

// @func 0x001EB0BC SearchlightActor::CameraOffset
ape::Vec3 SearchlightActor::CameraOffset() const
{
    const ape::Vec3& offset = Def()->cameraOffset;
    return { offset.x, offset.y, offset.z, 0.0f };
}

// @func 0x001EB0DC SearchlightActor::Field150
ape::Vec4 SearchlightActor::Field150() const
{
    return Def()->field_150;
}

// @func 0x001F62DC TimedStealProp::~TimedStealProp
// @func 0x001F6394 TimedStealProp::~TimedStealProp (deleting)
// @func 0x001F6464 TimedStealProp::~TimedStealProp (deleting thunk, +0x180)
// @func 0x001F648C TimedStealProp::~TimedStealProp (deleting thunk, +0x17C)
// @func 0x001F64BC TimedStealProp::~TimedStealProp (thunk, +0x180)
// @func 0x001F6578 TimedStealProp::~TimedStealProp (thunk, +0x17C)
TimedStealProp::~TimedStealProp() = default;

// @func 0x001AE468 GadgetActor::~GadgetActor
// @func 0x001AE574 GadgetActor::~GadgetActor (deleting)
// @func 0x001AE5BC GadgetActor::~GadgetActor (deleting thunk, +0x180)
// @func 0x001AE608 GadgetActor::~GadgetActor (deleting thunk, +0x17C)
// @func 0x001AE654 GadgetActor::~GadgetActor (thunk, +0x180)
// @func 0x001AE67C GadgetActor::~GadgetActor (thunk, +0x17C)
GadgetActor::~GadgetActor()
{
    for (SoundSlot& slot : sounds)
        audio::SoundNameRelease(slot.sound);
}

// @func 0x001AE980 GadgetActor::SetActive
void GadgetActor::SetActive(bool active)
{
    if (animScript)
        SetAnimScriptPaused(animScript, !active);
    ActorEntity::SetActive(active);
}


// @func 0x001AE6AC GadgetActor::Release
bool GadgetActor::Release(bool kill)
{
    if (kill) {
        slotTimer = nullptr;
        for (SoundSlot& slot : sounds) {
            audio::StopVoice(slot.voice, true);
            slot.voice = 0;
            slot.state = nullptr;
        }
    }
    return ActorEntity::Release(kill);
}

// @func 0x001AE768 GadgetActor::OnSuspend
void GadgetActor::OnSuspend()
{
    ScriptedEntity::OnSuspend();
    for (SoundSlot& slot : sounds) {
        audio::StopVoice(slot.voice, true);
        slot.voice = 0;
    }
}

// @func 0x001AE7F0 GadgetActor::OnResume
void GadgetActor::OnResume()
{
    ScriptedEntity::OnResume();
    const auto* d = static_cast<const GadgetActorDef*>(def);
    if (!d || currentSlot == -1)
        return;
    SoundSlot& slot = sounds[currentSlot];
    audio::StopVoice(slot.voice, true);
    if (d->slotSounds[currentSlot].name == 0)
        return;
    const ape::Vec3& o = d->soundOffset;
    const ape::Matrix34& m = transform;
    const ape::Vec3 at{m.translation.x + m.xAxis.x * o.x + m.yAxis.x * o.y + m.zAxis.x * o.z,
                       m.translation.y + m.xAxis.y * o.x + m.yAxis.y * o.y + m.zAxis.y * o.z,
                       m.translation.z + m.xAxis.z * o.x + m.yAxis.z * o.y + m.zAxis.z * o.z, 0.0f};
    slot.voice = PlayEntitySound(slot.sound, &at, nullptr);
}

// @func 0x001AED20 GadgetActor::PlaySlot
void GadgetActor::PlaySlot(int index, bool force)
{
    const auto* d = static_cast<const GadgetActorDef*>(def);
    if (!d)
        return;
    sequenceFlags &= ~kSeq_Scaled;
    if (Entity* player = PlayerEntity(0)) {
        for (EntityComponent* driver = player->GetComponent(kComp_17); driver;
             driver = player->GetComponent(kComp_17, driver)) {
            if (FxCurrentMode(driver) == 7) {
                sequenceFlags |= kSeq_Scaled;
                break;
            }
        }
    }
    if (currentSlot != -1)
        audio::StopVoice(sounds[currentSlot].voice, true);
    const float scale = (sequenceFlags & kSeq_Scaled) ? d->durationScale : 1.0f;
    SoundSlot& slot = sounds[index];
    const float duration = slot.duration * scale;
    if (force || duration > 0.0f) {
        if (d->slotSounds[index].name != 0) {
            const ape::Vec3& o = d->soundOffset;
            const ape::Matrix34& m = transform;
            const ape::Vec3 at{ m.translation.x + m.xAxis.x * o.x + m.yAxis.x * o.y + m.zAxis.x * o.z,
                                m.translation.y + m.xAxis.y * o.x + m.yAxis.y * o.y + m.zAxis.y * o.z,
                                m.translation.z + m.xAxis.z * o.x + m.yAxis.z * o.y + m.zAxis.z * o.z, 0.0f };
            slot.voice = PlayEntitySound(slot.sound, &at, nullptr);
        }
        if (animScript) {
            if (slotTimer)
                slotTimer->SetFloat(duration);
            SetSlotState(index, force);
        }
    }
    EntitySetState(this, 0, index);
    currentSlot = index;
}

// @func 0x001AEA50 GadgetActor::Update
bool GadgetActor::Update(float dt)
{
    if (!ActorEntity::Update(dt))
        return false;
    if (!def)
        return true;
    if (sequenceFlags & kSeq_ResumePending) {
        ResumeSequence();
        sequenceFlags &= ~kSeq_ResumePending;
    }
    // The timer of the state in effect decides whether to move on; a move
    // runs the next state's timer at once (at most 10000 steps per frame).
    using Timer = bool (GadgetActor::*)(float, float);
    static const Timer kTimers[7] = { &GadgetActor::AdvanceTo1, &GadgetActor::AdvanceTo2, &GadgetActor::AdvanceTo3,
                                      &GadgetActor::AdvanceTo4, &GadgetActor::AdvanceTo5, &GadgetActor::AdvanceTo6,
                                      &GadgetActor::AdvanceWrap };
    bool waiting = false;
    for (int step = 0; step < 10000 && !waiting; ++step) {
        const int state = EntityGetState(this, 0);
        if (state < 0 || state > 6)
            break;   // NOTE: the console spins through the remaining steps doing nothing
        const float elapsed = EntityStateTime(this, 0);
        waiting = (this->*kTimers[state])(elapsed, SlotDuration(state));
    }
    return true;
}

// @func 0x001AE9C8 GadgetActor::PlaySlotByName
void GadgetActor::PlaySlotByName(uint32_t name)
{
    for (int i = 0; i < 7; ++i) {
        if (kSlotNames[i] == name) {
            PlaySlot(i, false);
            return;
        }
    }
}

float GadgetActor::SlotDuration(int index) const
{
    const float scale = (sequenceFlags & kSeq_Scaled) ? static_cast<const GadgetActorDef*>(def)->durationScale : 1.0f;
    return sounds[index].duration * scale;
}

// @func 0x001AF470 GadgetActor::PlayFrom
void GadgetActor::PlayFrom(float time, int slot, bool force)
{
    if (!def)
        return;
    float remaining = time;
    if (time > 0.0f) {
        for (;;) {
            const float duration = SlotDuration(slot);
            remaining = time;
            if (time < duration)
                break;
            if (duration > 0.0f) {
                time -= duration;
            } else {
                // Slot 4 has no length of its own: the sequence rests there.
                remaining = 0.0f;
                if (slot == 4)
                    break;
            }
            if (++slot == 7)
                slot = 1;
        }
    }
    PlaySlot(slot, force);
    EntitySetStateTime(this, 0, remaining);
}

// @func 0x001AF56C GadgetActor::ResumeSequence
void GadgetActor::ResumeSequence()
{
    PlayFrom(savedTime, savedSlot, true);
}

namespace {
// Shared body of the slot timers.
bool AdvanceAfter(GadgetActor* actor, float elapsed, float duration, int next, bool force)
{
    if (actor->sequenceFlags & GadgetActor::kSeq_Held)
        return true;
    if (duration < 0.0f || duration <= elapsed) {
        actor->PlaySlot(next, force);
        return false;
    }
    return true;
}
} // namespace

// @func 0x001AF018 GadgetActor::AdvanceTo1
bool GadgetActor::AdvanceTo1(float elapsed, float duration) { return AdvanceAfter(this, elapsed, duration, 1, false); }
// @func 0x001AF0A8 GadgetActor::AdvanceTo2
bool GadgetActor::AdvanceTo2(float elapsed, float duration) { return AdvanceAfter(this, elapsed, duration, 2, false); }
// @func 0x001AF138 GadgetActor::AdvanceTo3
bool GadgetActor::AdvanceTo3(float elapsed, float duration) { return AdvanceAfter(this, elapsed, duration, 3, false); }
// @func 0x001AF1C8 GadgetActor::AdvanceTo4
bool GadgetActor::AdvanceTo4(float elapsed, float duration) { return AdvanceAfter(this, elapsed, duration, 4, true); }
// @func 0x001AF2F0 GadgetActor::AdvanceTo6
bool GadgetActor::AdvanceTo6(float elapsed, float duration) { return AdvanceAfter(this, elapsed, duration, 6, false); }
// @func 0x001AF380 GadgetActor::AdvanceWrap
bool GadgetActor::AdvanceWrap(float elapsed, float duration) { return AdvanceAfter(this, elapsed, duration, 1, false); }

// @func 0x001AF258 GadgetActor::AdvanceTo5
bool GadgetActor::AdvanceTo5(float elapsed, float duration)
{
    if (sequenceFlags & kSeq_Held)
        return true;
    if (duration < 0.0f || elapsed < duration)
        return true;
    PlaySlot(5, false);
    return false;
}

// @func 0x001D20D0 SentryLightActor::Release
bool SentryLightActor::Release(bool kill)
{
    return GadgetActor::Release(kill);
}

// -- GadgetActor subclasses --------------------------------------------------------------

namespace {
// Timer test shared by the subclasses: false (and the slot played) once the
// duration ran out; a negative duration runs out at once.
bool TimerExpired(float elapsed, float duration) { return duration < 0.0f || duration <= elapsed; }
// State names of the switch positions (0x00F64A18 / 0x00F64A20). NOTE:
// strings unknown; 0x00F64A10/14 next to them are "Off"/"On".
constexpr uint32_t kSwitchSlot4States[2] = { 0xDA129A8Fu, ape::NameHash("onIdle_switchOn") };
constexpr uint32_t kSwitchSlot1States[2] = { ape::NameHash("offIdle_switchOff"), 0x39DAE72Fu };
// Interaction kind mask offered by the switch per position.
constexpr uint32_t kSwitchInteraction[2] = { 4, 0 };
} // namespace

// @func 0x001C4280 PressDeactivateActor::PlaySlot
void PressDeactivateActor::PlaySlot(int index, bool force)
{
    GadgetActor::PlaySlot(index, force);
    if (index == 1) {
        lightFlags &= ~0x80;
        SetLight(true);
    }
}

// @func 0x001C3EF0 PressDeactivateActor::SetLight
void PressDeactivateActor::SetLight(bool on)
{
    const auto* d = static_cast<const PressDeactivateActorDef*>(def);
    if (!d)
        return;
    if (d->lightHasBodies) {
        for (size_t i = 0; i < lightBodies.Count(); ++i) {
            void* body = lightBodies[i];
            if (!body)
                continue;
            if (!on) {
                if (RigidBodyInWorld(body))
                    RigidBodyRemoveFromWorld(body);
            } else if (!RigidBodyInWorld(body)) {
                RigidBodyAddToWorld(body, ~0u);
                ape::Matrix34 placed;
                PartTransform(placed, d->bodyParts[i], ape::world::kWorldIdentity);
                RigidBodySetTransform(body, placed);
            }
        }
    }
    for (size_t i = 0; i < lightObjects.Count(); ++i) {
        if (lightObjects[i])
            lightObjects[i]->SetVisible(on, true);
    }
}

namespace {
constexpr uint32_t kVar_LightToucher = ape::NameHash("Player");

ape::world::ApeObj* FindLightObject(ActorEntity& actor, uint32_t name)
{
    if (actor.animScript) {
        if (void* spline = ScriptVarSplineInstance(actor.animScript, name))
            return static_cast<ape::world::ApeObj*>(spline);
    }
    if (ape::world::ApeSplineInstance* found = FindSplineInHierarchy(actor.object, name))
        return found;
    return levels::ai::FindLevelSplineInstance(name);
}

template <typename T>
bool Contains(const ape::ApeTArray<T>& list, const void* item)
{
    for (size_t i = 0; i < list.Count(); ++i) {
        if (list[i] == item)
            return true;
    }
    return false;
}
} // namespace

// @func 0x001C3CB8 PressDeactivateActor::Update
bool PressDeactivateActor::Update(float dt)
{
    if (!GadgetActor::Update(dt))
        return false;
    if (lightFlags & 0x40) {
        const auto* d = static_cast<const PressDeactivateActorDef*>(def);
        for (uint32_t name : d->lightNames) {
            // NOTE: names that resolve to nothing are left out of the list.
            if (ape::world::ApeObj* light = FindLightObject(*this, name))
                lightObjects.PushBack(light);
        }
        lightFlags &= ~0x40;
    }
    UpdateTouch(dt);
    return true;
}

// @func 0x001C37C8 PressDeactivateActor::UpdateTouch
void PressDeactivateActor::UpdateTouch(float dt)
{
    if (!def)
        return;
    lightFlags &= ~0x20;
    Entity* toucher = nullptr;
    for (int i = 0; i < PlayerCount() && !(lightFlags & 0x20); ++i) {
        Entity* player = PlayerEntity(i);
        if (!player || !player->IsAlive() || !(player->typeBits[0] & 0x8))
            continue;
        toucher = player;
        if (lightBodies.Count() != 0) {
            const bool riding = EntityGetState(player, 0) == 6 && EntityGetState(player, 1) == 1;
            if (void* body = riding ? CharacterRiddenBody(player) : CharacterSupportBody(player)) {
                if (Contains(lightBodies, body))
                    lightFlags |= 0x20;
            }
        }
        if (!(lightFlags & 0x20) && lightObjects.Count() != 0 && EntityGetState(player, 0) == 3) {
            uint32_t kind = 0;
            auto* spline = static_cast<Character*>(player)->AttachedSpline(nullptr, nullptr, &kind);
            if (spline && kind >= 2 && kind <= 15 && Contains(lightObjects, spline))
                lightFlags |= 0x20;
        }
    }

    if (lightFlags & 0x20) {
        if (lightFlags & 0x80) {
            touchTime += dt;
            return;
        }
        lightFlags |= 0x80;
        touchTime = 0.0f;
        EntitySetStateTime(this, 0, 0.0f);
        if (ape::ApeAnimScriptVar* var = animScript ? animScript->FindVar(kVar_LightToucher) : nullptr) {
            if (var->GetType() == ape::AnimScriptVarType::Object)
                static_cast<ape::ApeAnimScriptObjectVar*>(var)->SetSceneObject(toucher ? toucher->object : nullptr);
        }
        return;
    }
    // NOTE: the console unlights only when the touch was no longer than
    // activationTime; a longer one leaves the light on.
    if ((lightFlags & 0x80) && activationTime > 0.0f && touchTime <= activationTime) {
        PlaySlot(1, true);
        lightFlags &= ~0x80;
    }
}

// @func 0x001C42E8 PressDeactivateActor::AdvanceTo2
bool PressDeactivateActor::AdvanceTo2(float elapsed, float duration)
{
    if (!(lightFlags & 0x80))
        return true;
    return GadgetActor::AdvanceTo2(elapsed, duration);
}

// @func 0x001C4390 PressDeactivateActor::AdvanceTo3
// NOTE: the console passes the definition as a fourth argument; it is taken
// from the actor here.
bool PressDeactivateActor::AdvanceTo3(float elapsed, float duration)
{
    const auto* d = static_cast<const PressDeactivateActorDef*>(def);
    if ((sequenceFlags & kSeq_Held) || !TimerExpired(elapsed, duration)) {
        if (d->restartWhenWaiting && !(lightFlags & 0x20))
            PlaySlot(1, true);
        return true;
    }
    PlaySlot(3, false);
    if (d->unlightOnSlot3 && (lightFlags & 0x80))
        SetLight(false);
    return false;
}

// @func 0x001C44A8 PressDeactivateActor::AdvanceTo4
bool PressDeactivateActor::AdvanceTo4(float elapsed, float duration)
{
    const auto* d = static_cast<const PressDeactivateActorDef*>(def);
    if ((sequenceFlags & kSeq_Held) || !TimerExpired(elapsed, duration))
        return true;
    PlaySlot(4, true);
    if (d->unlightOnSlot4 && (lightFlags & 0x80))
        SetLight(false);
    return false;
}

// @func 0x001C4578 PressDeactivateActor::AdvanceWrap
bool PressDeactivateActor::AdvanceWrap(float elapsed, float duration)
{
    if ((sequenceFlags & kSeq_Held) || !TimerExpired(elapsed, duration))
        return true;
    PlaySlot(1, false);
    if (lightFlags & 0x80) {
        lightFlags &= ~0x80;
        SetLight(true);
    }
    return false;
}

// @func 0x001BF794 DamageSwitchActor::Release
bool DamageSwitchActor::Release(bool kill)
{
    return GadgetActor::Release(kill);
}

// @func 0x001BFE38 DamageSwitchActor::AdvanceTo2
bool DamageSwitchActor::AdvanceTo2(float elapsed, float duration)
{
    if (!(switchFlags & 0x08))
        return true;
    return GadgetActor::AdvanceTo2(elapsed, duration);
}

// @func 0x001BFEE0 DamageSwitchActor::AdvanceTo5
// Reaching slot 5 flips the switch: the interaction it offers follows the
// position and the switch disarms.
bool DamageSwitchActor::AdvanceTo5(float elapsed, float duration)
{
    if (delay > 0.0f || (sequenceFlags & kSeq_Held) || duration < 0.0f || elapsed < duration)
        return true;
    PlaySlot(5, false);
    if (resetTime >= 0.0f)
        position = 0;
    if (EntityComponent* interaction = EntityInteraction(this))
        InteractionSetOffer(interaction, kSwitchInteraction[position == 1 ? 1 : 0]);
    switchFlags &= ~0x08;
    return false;
}

// @func 0x001C0010 DamageSwitchActor::SetSlotState
void DamageSwitchActor::SetSlotState(int index, bool immediate)
{
    if (index == 1 || index == 4) {
        const uint32_t state = (index == 1 ? kSwitchSlot1States : kSwitchSlot4States)[position];
        if (immediate)
            animScript->SetStateAndUpdate(state);
        else
            animScript->SetState(state);
        return;
    }
    GadgetActor::SetSlotState(index, immediate);
}

// @func 0x001BFA50 DamageSwitchActor::Update
bool DamageSwitchActor::Update(float dt)
{
    if (!GadgetActor::Update(dt))
        return false;
    if (switchFlags & 0x40) {
        switchFlags &= ~0x40;
        Refresh();
    }
    if (delay > 0.0f)
        delay -= dt;
    return true;
}

// @func 0x001BF8E8 DamageSwitchActor::Refresh
void DamageSwitchActor::Refresh()
{
    constexpr uint32_t kEvent_SwitchOn = 0x0B;    // NOTE: kinds of 0x0046528C / 0x00465308
    constexpr uint32_t kEvent_SwitchOff = 0x0C;
    if (switchFlags & 0x20)
        return;
    if (resetTime >= 0.0f) {
        position = 1;
        delay = resetTime;
        PlaySlot(1, false);
    } else if (position == 0 || position == 1) {
        position = 1 - position;
    } else {
        return;
    }
    if (switchFlags & 0x80)
        switchFlags |= 0x20;
    GameWorldPostEntityEvent(uint8_t(flipPlayer), position == 1 ? kEvent_SwitchOn : kEvent_SwitchOff, this);
    switchFlags |= 0x08;
}

// @func 0x001BF850 DamageSwitchActor::HandleMessage
void DamageSwitchActor::HandleMessage(const EntityMessage& msg)
{
    constexpr uint32_t kMsg_Unlock = 0x4DA1B5C3u;   // NOTE: names unknown
    constexpr uint32_t kMsg_Lock = ape::NameHash("ForceLockSwitch");
    if (msg.id == kMsg_Unlock)
        switchFlags &= ~0x20;
    else if (msg.id == kMsg_Lock)
        switchFlags |= 0x20;
    ActorEntity::HandleMessage(msg);
}

namespace {
// Player slot of a player entity: the top byte of its flags.
int EntityPlayerSlot(const Entity* entity) { return int8_t(entity->flags >> 24); }
} // namespace

bool DamageSwitchActor::AcceptsFlip(EntityHitRecord& hit)
{
    if (!ReceiveHit(hit) || (switchFlags & 0x20))
        return false;
    if (switchFlags & 0x10)
        return true;
    if (switchFlags & 0x08)
        return false;
    return resetTime <= 0.0f || EntityGetState(this, 0) == 1;
}

// @func 0x001BFC10 DamageSwitchActor::OnHitCategory0
void DamageSwitchActor::OnHitCategory0(EntityHitRecord& hit)
{
    if (!AcceptsFlip(hit))
        return;
    const auto* d = static_cast<const ActorDef*>(def);
    if (d->collisionScale > 0.0f && d->collisionThreshold > 0.0f &&
        d->collisionThreshold < hit.data.collision.speed)
        QueueFlip(0);
}

// @func 0x001BFB00 DamageSwitchActor::OnHitCategory1
void DamageSwitchActor::OnHitCategory1(EntityHitRecord& hit)
{
    if (!AcceptsFlip(hit))
        return;
    if (static_cast<const ActorDef*>(def)->impactScale > 0.0f && (hit.source->classBits & 1))
        QueueFlip(EntityPlayerSlot(hit.source));
}

// @func 0x001BFD28 DamageSwitchActor::OnHitCategory4
void DamageSwitchActor::OnHitCategory4(EntityHitRecord& hit)
{
    if (!AcceptsFlip(hit))
        return;
    if ((hit.source->classBits & 1) && static_cast<const ActorDef*>(def)->projectileScale > 0.0f)
        QueueFlip(EntityPlayerSlot(hit.source));
}

// @func 0x001C1B50 PressSwitchActor::AdvanceTo2
bool PressSwitchActor::AdvanceTo2(float elapsed, float duration)
{
    if (!(flags240 & 0x08))
        return true;
    return GadgetActor::AdvanceTo2(elapsed, duration);
}

// @func 0x001C1BF8 PressSwitchActor::AdvanceTo3
bool PressSwitchActor::AdvanceTo3(float elapsed, float duration)
{
    if ((sequenceFlags & kSeq_Held) || (duration >= 0.0f && elapsed < duration))
        return true;
    PlaySlot(3, false);
    flags240 |= 0x80;
    return false;
}

// @func 0x001C1CA0 PressSwitchActor::AdvanceTo5
bool PressSwitchActor::AdvanceTo5(float elapsed, float duration)
{
    if (flags240 & 0x08)
        return true;
    return GadgetActor::AdvanceTo5(elapsed, duration);
}

namespace {
// Drops the tracked entities and their phantoms.
template <class Record>
void ReleaseTracked(Record (&tracked)[6])
{
    for (Record& record : tracked) {
        if (!record.entity)
            continue;
        if (record.entity->IsAlive())
            record.entity->Release(true);
        record.entity = nullptr;
        camera::DestroyPhantom(record.phantom);
        record.phantom = nullptr;
    }
}
} // namespace

bool DamageVolumeActor::IsOccupied() const
{
    return attached || spline || holdTime > 0.0f;
}

// @func 0x001C7B38 DamageVolumeActor::PostUpdate
bool DamageVolumeActor::PostUpdate(float dt)
{
    if (!ActorEntity::PostUpdate(dt))
        return false;
    const int state = EntityGetState(this, 0);
    const auto* d = static_cast<const DamageVolumeActorDef*>(def);
    const bool enabled = (state == 4 && d->triggerDelay < EntityStateTime(this, 0)) ||
                         ((occupancyFlags & kOccupancy_Bit26) && state == 6);
    for (Tracked& record : tracked) {
        if (record.entity)
            TriggerSetEnabled(record.entity, enabled);
    }
    return true;
}

// @func 0x001C70C8 DamageVolumeActor::Release
bool DamageVolumeActor::Release(bool kill)
{
    if (kill) {
        ReleaseTracked(tracked);
        if (attached) {
            attached->Release(false);
            attached = nullptr;
        }
    }
    return GadgetActor::Release(kill);
}

// @func 0x001C7D60 DamageVolumeActor::AdvanceTo2
bool DamageVolumeActor::AdvanceTo2(float elapsed, float duration)
{
    if (IsOccupied() && !(occupancyFlags & kOccupancy_Bit29))
        return true;
    return GadgetActor::AdvanceTo2(elapsed, duration);
}

// @func 0x001C7E38 DamageVolumeActor::AdvanceTo5
bool DamageVolumeActor::AdvanceTo5(float elapsed, float duration)
{
    // NOTE: the flag works the other way round here: an occupant holds
    // slot 5 only while bit 29 is set (and the definition does not say otherwise).
    const auto* d = static_cast<const DamageVolumeActorDef*>(def);
    if (IsOccupied() && (occupancyFlags & kOccupancy_Bit29) && !(d->options & (1u << 28)))
        return true;
    return GadgetActor::AdvanceTo5(elapsed, duration);
}

// @func 0x001C9B3C WindVolumeActor::PostUpdate
bool WindVolumeActor::PostUpdate(float dt)
{
    if (!ActorEntity::PostUpdate(dt))
        return false;
    const bool enabled = EntityGetState(this, 0) == 4;
    for (Tracked& record : tracked) {
        if (record.entity)
            TriggerSetEnabled(record.entity, enabled);
    }
    return true;
}

// @func 0x001C98C4 WindVolumeActor::Release
bool WindVolumeActor::Release(bool kill)
{
    if (kill)
        ReleaseTracked(tracked);
    return GadgetActor::Release(kill);
}

// @func 0x001C9D10 WindVolumeActor::AdvanceTo2
bool WindVolumeActor::AdvanceTo2(float elapsed, float duration) { return GadgetActor::AdvanceTo2(elapsed, duration); }

// @func 0x001C9DA0 WindVolumeActor::AdvanceTo5
bool WindVolumeActor::AdvanceTo5(float elapsed, float duration) { return GadgetActor::AdvanceTo5(elapsed, duration); }

// @func 0x001D46E8 RadiusActivateActor::Release
bool RadiusActivateActor::Release(bool kill)
{
    if (kill && attached) {
        attached->Release(false);
        attached = nullptr;
    }
    return GadgetActor::Release(kill);
}

// @func 0x001D47E4 RadiusActivateActor::Update
bool RadiusActivateActor::Update(float dt)
{
    if (!GadgetActor::Update(dt))
        return false;
    if (!def)
        return true;
    if (!(lookupFlags & 0x80)) {
        // Only entities of type bit 22 can be attached.
        Entity* found = FindEntity(attachedName);
        attached = (found && (found->typeBits[0] & 0x400000)) ? found : nullptr;
        if (attached)
            attached->AddRef();
        lookupFlags |= 0x80;
    }
    return true;
}

// @func 0x001D48B8 RadiusActivateActor::UpdateOpen
void RadiusActivateActor::UpdateOpen(bool& open)
{
    const auto* d = static_cast<const RadiusActivateActorDef*>(def);
    if (!d)
        return;
    if (attached) {
        // The attached entity is a trigger (occupant count at +0x160).
        open = TriggerOccupantCount(attached) != 0;
        return;
    }
    open = rangeSq <= 0.0f;
    for (int i = 0; i < PlayerCount(); ++i) {
        Entity* player = PlayerEntity(i);
        if (!player)
            continue;
        const ape::Vec3& p = player->Position();
        const ape::Vec3& at = Position();
        const float dx = p.x - at.x, dy = p.y - at.y, dz = p.z - at.z;
        if (dz * dz + dx * dx + dy * dy > rangeSq)
            continue;
        open = true;
        if (!d->requiredCharacter)
            return;
        const EntityDef* playerDef = player->def;
        if (!playerDef || !(playerDef->classBits & 0x08))
            return;
        const auto* character = static_cast<const CharacterDef*>(playerDef);
        open = character->characterName == d->requiredCharacter || character->disguise.episode != 0;
        return;
    }
}

// @func 0x001D4A28 RadiusActivateActor::PostUpdate
bool RadiusActivateActor::PostUpdate(float dt)
{
    if (!ActorEntity::PostUpdate(dt))
        return false;
    if (!def)
        return true;
    const int state = EntityGetState(this, 0);
    if (state == 5)
        return true;
    const bool wasOpen = holdWrap && state != 1;
    UpdateOpen(holdWrap);
    const bool opened = !wasOpen && holdWrap;
    const bool closed = wasOpen && !holdWrap;
    if (opened || closed)
        PlaySlot(opened ? 2 : 6, false);
    return true;
}

// @func 0x001D4B90 RadiusActivateActor::AdvanceWrap
bool RadiusActivateActor::AdvanceWrap(float elapsed, float duration)
{
    if (holdWrap || (sequenceFlags & kSeq_Held) || (duration >= 0.0f && elapsed < duration))
        return true;
    PlaySlot(1, false);
    return false;
}

// -- TurretActor ---------------------------------------------------------------------

namespace {
// Alternative slot states of TurretActor. NOTE: names unknown; the
// plain ones are the slot names.
constexpr uint32_t kB17270_AttackRampup = ape::NameHash("AttackRampup");
constexpr uint32_t kB17270_AttackRampdown = ape::NameHash("attackRampdown");
constexpr float kScriptStep = 1.0f / 60.0f;

bool B17270Waiting(TurretActor* actor, float elapsed, float duration, bool coolDown)
{
    return EntityGetState(actor, 1) != 0 || !actor->engaged || (coolDown && actor->coolDown > 0.0f) ||
           (actor->sequenceFlags & GadgetActor::kSeq_Held) || (duration >= 0.0f && elapsed < duration);
}
} // namespace

// @func 0x001CF710 TurretActor::AdvanceTo3
bool TurretActor::AdvanceTo3(float elapsed, float duration)
{
    if (B17270Waiting(this, elapsed, duration, true))
        return true;
    PlaySlot(3, false);
    return false;
}

// @func 0x001CF810 TurretActor::AdvanceTo4
bool TurretActor::AdvanceTo4(float elapsed, float duration)
{
    if (B17270Waiting(this, elapsed, duration, false))
        return true;
    PlaySlot(4, true);
    coolDown = field_2FC;
    flags357 |= 0x80;
    return false;
}

// @func 0x001CF910 TurretActor::AdvanceTo5
// A negative duration keeps it in slot 4.
bool TurretActor::AdvanceTo5(float elapsed, float duration)
{
    if (EntityGetState(this, 1) != 0 || !engaged || (sequenceFlags & kSeq_Held) || duration < 0.0f ||
        elapsed < duration)
        return true;
    PlaySlot(5, false);
    flags357 &= ~0x80;
    return false;
}

// @func 0x001CFA10 TurretActor::AdvanceTo6
// Slot 6 is passed through straight to slot 3.
bool TurretActor::AdvanceTo6(float elapsed, float duration)
{
    if (B17270Waiting(this, elapsed, duration, true))
        return true;
    PlaySlot(6, false);
    PlaySlot(3, false);
    return false;
}

// @func 0x001CFB38 TurretActor::AdvanceWrap
// Back to slot 1 only once disengaged.
bool TurretActor::AdvanceWrap(float elapsed, float duration)
{
    if (EntityGetState(this, 1) != 0 || field_355 || engaged || (sequenceFlags & kSeq_Held) ||
        (duration >= 0.0f && elapsed < duration))
        return true;
    PlaySlot(1, false);
    return false;
}

// @func 0x001CFC30 TurretActor::SetSlotState
void TurretActor::SetSlotState(int index, bool immediate)
{
    if (index == 2 || index == 6) {
        if (!animScript)
            return;
        uint32_t state;
        if (index == 2)
            state = (field_355 && engaged) ? kB17270_AttackRampup : kSlotNames[2];
        else
            state = field_355 ? kB17270_AttackRampdown : kSlotNames[6];
        if (animScript->SetState(state) && immediate)
            animScript->Update(kScriptStep);
        return;
    }
    GadgetActor::SetSlotState(index, immediate);
}

// @func 0x001CC338 TurretActor::Release
bool TurretActor::Release(bool kill)
{
    if (kill && linked) {
        linked->Release(false);
        linked = nullptr;
    }
    return GadgetActor::Release(kill);
}

// @func 0x001CE8B0 TurretActor::CanInteractWith
bool TurretActor::CanInteractWith(Entity* other, int kind, float* priority)
{
    constexpr float kScoreScale = 0.3f;   // these are targeted before others
    if (kind != 0)
        return false;
    if (priority)
        *priority *= kScoreScale;
    return Entity::CanInteractWith(other, kind, priority);
}

// @func 0x001CEC8C TurretActor::OnStruck
void TurretActor::OnStruck()
{
    constexpr uint32_t kState_Struck = 0x803E1667u;   // NOTE: name unknown
    if (EntityGetState(this, 1) == 2) {
        if (!IsInvulnerable() && animScript)
            animScript->SetStateAndUpdate(kState_Struck);
    } else {
        EntitySetState(this, 1, 2);
        EntitySetState(this, 2, 0);
    }
}

// @func 0x001CED90 TurretActor::OnHitCategory1
void TurretActor::OnHitCategory1(EntityHitRecord& hit)
{
    const auto* d = static_cast<const ActorDef*>(def);
    if (!d || !ReceiveHit(hit) || hit.source == this)
        return;
    if (d->impactScale > 0.0f && engaged)
        OnStruck();
}

// @func 0x001CEE30 TurretActor::OnHitCategory4
void TurretActor::OnHitCategory4(EntityHitRecord& hit)
{
    const auto* d = static_cast<const TurretActorDef*>(def);
    if (!d || !ReceiveHit(hit) || !(d->projectileScale > 0.0f))
        return;
    if (!d->field_1E7)
        ActorEntity::OnHitCategory4(hit);
    else if (field_355)
        OnStruck();
}

// @func 0x001CC440 TurretActor::SetTransform
void TurretActor::SetTransform(const ape::Matrix34& m)
{
    ActorEntity::SetTransform(m);
    baseTransform = m;
    aimFrame = baseTransform;
    ape::Vec3 aim = { aimFrame.zAxis.x, aimFrame.zAxis.y, aimFrame.zAxis.z, 0.0f };
    if (turretFlags & 0x80)
        aim.y = 0.0f;
    const float lengthSq = aim.z * aim.z + aim.x * aim.x + aim.y * aim.y;
    if (lengthSq >= 1e-05f) {
        const float inv = 1.0f / std::sqrt(lengthSq);
        aim = { aim.x * inv, aim.y * inv, aim.z * inv, 0.0f };
    }
    wantedAim = { aim.x, aim.y, aim.z, wantedAim.pad };
    currentAim = { aim.x, aim.y, aim.z, currentAim.pad };
    restAim = { aim.x, aim.y, aim.z, restAim.pad };
}

// @func 0x001CF620 TurretActor::AimAt
void TurretActor::AimAt(const ape::Vec3& point)
{
    const float dx = point.x - aimFrame.translation.x;
    const float dy = point.y - aimFrame.translation.y;
    const float dz = point.z - aimFrame.translation.z;
    const float inv = 1.0f / std::sqrt(dz * dz + dx * dx + dy * dy);
    wantedAim = { dx * inv, dy * inv, dz * inv, wantedAim.pad };
}

// @func 0x001CF690 TurretActor::IsAimed
bool TurretActor::IsAimed() const
{
    return std::fabs(currentAim.x - wantedAim.x) < 1e-05f && std::fabs(currentAim.y - wantedAim.y) < 1e-05f &&
           std::fabs(currentAim.z - wantedAim.z) < 1e-05f;
}

// @func 0x001CAA88 TurretActor::ResetAim
void TurretActor::ResetAim()
{
    const float interval = weapon ? SkinShotInterval(weapon) : 0.0f;
    if (shotCount > 1 && interval > 0.0f)
        shotDelay = float(shotCount - 1) * interval;
}

// @func 0x001CC174 TurretActor::AddTarget
void TurretActor::AddTarget(Entity* target)
{
    target->AddRef();
    targets.PushBack(target);
}

// @func 0x001CC214 TurretActor::SetOnlyTarget
void TurretActor::SetOnlyTarget(Entity* target)
{
    for (size_t i = 0; i < targets.Count(); ++i)
        targets[i]->Release(false);
    targets.Clear();
    if (target) {
        target->AddRef();
        targets.PushBack(target);
        field_328 = 0;
    }
}

// @func 0x001CFDB0 TurretActor::ResumeSequence
void TurretActor::ResumeSequence()
{
    PlayFrom(savedTime, savedSlot, true);
    field_355 = false;
    engaged = false;
    flags357 &= ~0x80;
}

// @func 0x001AF40C GadgetActor::SetSlotState
void GadgetActor::SetSlotState(int index, bool immediate)
{
    ape::ApeAnimScriptState* state = sounds[index].state;
    if (immediate)
        animScript->SetStateAndUpdate(state);
    else
        animScript->SetState(state);
}

// @func 0x001C33C4 PressDeactivateActor::~PressDeactivateActor
// @func 0x001C345C PressDeactivateActor::~PressDeactivateActor (deleting)
// @func 0x001C3510 PressDeactivateActor::~PressDeactivateActor (deleting thunk, +0x180)
// @func 0x001C35C8 PressDeactivateActor::~PressDeactivateActor (deleting thunk, +0x17C)
// @func 0x001C3688 PressDeactivateActor::~PressDeactivateActor (thunk, +0x180)
// @func 0x001C3724 PressDeactivateActor::~PressDeactivateActor (thunk, +0x17C)
PressDeactivateActor::~PressDeactivateActor() = default;

// @func 0x001CBE10 TurretActor::~TurretActor
// @func 0x001CBE90 TurretActor::~TurretActor (deleting)
// @func 0x001CBF2C TurretActor::~TurretActor (deleting thunk, +0x180)
// @func 0x001CBFCC TurretActor::~TurretActor (deleting thunk, +0x17C)
// @func 0x001CC06C TurretActor::~TurretActor (thunk, +0x180)
// @func 0x001CC0F0 TurretActor::~TurretActor (thunk, +0x17C)
TurretActor::~TurretActor()
{
    targets.Clear();
}

// @func 0x001D1D94 SentryLightActor::~SentryLightActor
// @func 0x001D1E0C SentryLightActor::~SentryLightActor (deleting)
// @func 0x001D1EA0 SentryLightActor::~SentryLightActor (deleting thunk, +0x180)
// @func 0x001D1F38 SentryLightActor::~SentryLightActor (deleting thunk, +0x17C)
// @func 0x001D1FD8 SentryLightActor::~SentryLightActor (thunk, +0x180)
// @func 0x001D2054 SentryLightActor::~SentryLightActor (thunk, +0x17C)
SentryLightActor::~SentryLightActor() = default;

// @func 0x001EB5E0 TeleporterActor::~TeleporterActor
// @func 0x001EB6E4 TeleporterActor::~TeleporterActor (deleting)
// @func 0x001EB72C TeleporterActor::~TeleporterActor (deleting thunk, +0x180)
// @func 0x001EB778 TeleporterActor::~TeleporterActor (deleting thunk, +0x17C)
// @func 0x001EB7C4 TeleporterActor::~TeleporterActor (thunk, +0x180)
// @func 0x001EB7EC TeleporterActor::~TeleporterActor (thunk, +0x17C)
TeleporterActor::~TeleporterActor()
{
    if (object_1F4)
        object_1F4->Release();
}

namespace {

constexpr uint32_t kTweenReticleHud = ape::NameHash("FX_SlyRobinFocus");  // NOTE: the lock-on HUD element (+0x350)
constexpr uint32_t kTweenReticlePart = ape::NameHash("STATIC_SlyRobinReticlePulseA");  // first of the four reticle parts (+i)
constexpr uint32_t kTweenReticleMaterial = ape::NameHash("Mat_SlyRobinPulse");
constexpr uint32_t kTweenDefaultName398 = ape::NameHash("ArrowBucketB_AttachArrow");
constexpr uint32_t kTweenFiredDefClass = kDefClass_Physical;
constexpr uint32_t kTweenOfferedDefType = 0x1000u;      // definition type bit 12
constexpr uint32_t kTweenPhantomLayer = 6;

// A definition by name when it has the given class bits (or type bits);
// otherwise none (the console prints the name in a warning).
EntityDef* FindDefWithClass(uint32_t name, uint32_t classBits)
{
    EntityDef* def = FindEntityDef(name);
    return def && (def->classBits & classBits) ? def : nullptr;
}
EntityDef* FindDefWithType(uint32_t name, uint32_t typeBits)
{
    EntityDef* def = FindEntityDef(name);
    return def && (def->typeBits & typeBits) ? def : nullptr;
}

} // namespace

// @func 0x001EBDF0 TargetRangeActor::TargetRangeActor
TargetRangeActor::TargetRangeActor(const objects::TargetRangeActorInstanceDesc& desc) : ActorEntity(desc)
{
    const float* angleMin = g_tgtRangeAimRotAngleMin.Get();
    const float* angleMax = g_tgtRangeAimRotAngleMax.Get();
    aimAngleMin[0] = desc.field_D0[0] != 0.0f ? desc.field_D0[0] : angleMin[0];
    aimAngleMin[1] = desc.field_D0[1] != 0.0f ? desc.field_D0[1] : angleMin[1];
    aimAngleMax[0] = desc.field_D8[0] != 0.0f ? desc.field_D8[0] : angleMax[0];
    aimAngleMax[1] = desc.field_D8[1] != 0.0f ? desc.field_D8[1] : angleMax[1];
    flightDuration = desc.field_10C > 0.0f ? desc.field_10C : float(g_tgtRangeFlightDuration);
    homeFrame = desc.transform;
    aimFrame = desc.transform;
    cameraFov = desc.field_114[5] ? float(g_tgtRangeCamFOVAim) : float(g_tgtRangeCamFOVDefault);

    field_390[0] = desc.names[4];
    field_390[1] = desc.names[5];
    field_390[2] = desc.names[6] ? desc.names[6] : kTweenDefaultName398;
    field_390[3] = desc.names[7];
    chargeTime = desc.chargeSpeed;
    field_3D0 = desc.field_110;

    // Option bytes 0..7 of the description become tween flags 30, 27..23,
    // 18 and 16; the other bits start clear.
    static constexpr uint32_t kOptionBits[8] = {30, 27, 26, 25, 24, 23, 18, 16};
    tweenFlags = 0;
    for (int i = 0; i < 8; ++i) {
        if (desc.field_114[i])
            tweenFlags |= 1u << kOptionBits[i];
    }
    field_348 = desc.names[3];

    const auto* tweenDef = static_cast<const TargetRangeActorDef*>(def);
    field_1F8 = FindDefWithClass(desc.names[0] ? desc.names[0] : tweenDef->projDefName, kTweenFiredDefClass);
    if (const uint32_t offered = desc.names[1] ? desc.names[1] : tweenDef->field_150)
        field_324 = FindDefWithType(offered, kTweenOfferedDefType);
    if (tweenDef->field_154)
        field_328 = FindDefWithType(desc.names[2], kTweenOfferedDefType);

    reticleHud = hud::Find(desc.names[8]);
    if (reticleHud) {
        for (uint32_t i = 0; i < 4; ++i) {
            ape::world::ApeObj* part = FindInHierarchy(reticleHud->object, kTweenReticlePart + i);
            if (!part)
                continue;
            if (!reticleMaterial)
                reticleMaterial = FindMaterialInHierarchy(part, kTweenReticleMaterial);
            part->SetVisible(false, false);
            reticleParts.PushBack(part);
        }
    }
    hudElement = hud::Find(kTweenReticleHud);

    phantom = objects::CreateSpherePhantom(float(g_tgtRangeLockOnTargetRadius),
                                           physics::MakeFilterInfo(kTweenPhantomLayer, GetRenderId()));
}

// @func 0x001EC5C8 TargetRangeActorDef::Spawn
// Description defaults: no aim limits or names of its own but the
// definition's names[5] (field_1A4), option bytes 1, 3 and 4 set; type bit
// 67 marks the entity as a tween actor.
Entity* TargetRangeActorDef::Spawn(EntityPlacement* placement)
{
    objects::TargetRangeActorInstanceDesc desc(InstanceName(placement), this);
    desc.names[5] = field_1A4;
    desc.field_114[1] = desc.field_114[3] = desc.field_114[4] = true;
    desc.typeBits[2] |= 0x8u;
    placement->FillInstanceDesc(desc);
    auto* actor = new TargetRangeActor(desc);
    actor->OnSpawn();
    return actor;
}

// @func 0x001EFA5C TargetRangeActor::SetReticlePartsVisible
void TargetRangeActor::SetReticlePartsVisible(bool visible)
{
    for (size_t i = 0; i < reticleParts.Count(); ++i)
        reticleParts[i]->SetVisible(visible, false);
    if (visible && reticleMaterial && reticleMaterial->anim) {
        reticleMaterial->anim->u.value = float(g_tgtRangeMatOffset);
        reticleMaterial->anim->v.value = float(g_tgtRangeMatOffset);
    }
}

// @func 0x001EFB30 TargetRangeActor::ShowReticleHud
void TargetRangeActor::ShowReticleHud(bool show, bool force)
{
    constexpr uint32_t kShown = 0x00080000u;               // tween flag 19
    constexpr uint32_t kScripted = 0x04000000u;            // tween flag 26
    constexpr uint32_t kIntroScript = ape::NameHash("FadeInReticle");
    constexpr uint32_t kOutroScript = ape::NameHash("FadeOutReticle");
    const bool shown = (tweenFlags & kShown) != 0;
    if (shown != show || force) {
        if (reticleHud) {
            const float rate = chargeTime / float(g_tgtRangeChargeSpeed);
            if (show) {
                reticleHud->animSpeed = float(g_tgtRangeReticleStartSpeed) * rate;
                reticleHud->ShowText(-1.0f, nullptr, true, false);
            } else {
                reticleHud->animSpeed = float(g_tgtRangeReticleEndSpeed) * rate;
                reticleHud->Show(true, false, false);
            }
            if (tweenFlags & kScripted)
                StartObjectScript(show ? kIntroScript : kOutroScript, hud::ObjectScriptRef(reticleHud->object), 0, true);
        }
        tweenFlags = show ? (tweenFlags | kShown) : (tweenFlags & ~kShown);
    }
    for (size_t i = 0; i < reticleParts.Count(); ++i)
        reticleParts[i]->SetVisible(false, false);
}

// @func 0x001EFDE8 TargetRangeActor::SpawnRopePiece
Entity* TargetRangeActor::SpawnRopePiece(EntityDef* pieceDef, uint32_t segments, const ape::Matrix34& frame,
                                   ape::world::ApeObj* endObject, ape::world::ApeObj* source,
                                   const ape::Vec3& startOffset, const ape::Vec3& endOffset)
{
    char name[0x40];
    std::snprintf(name, sizeof(name), "%s_Rope", GetDebugName());
    const bool ropeFlag = (tweenFlags & 0x00040000u) != 0;   // tween flag 18 (option byte 6)
    objects::RopePlacement placement(name, pieceDef, source, frame, ape::Vec3{1.0f, 1.0f, 1.0f, 0.0f}, true, false, 0,
                                     endObject, startOffset, endOffset, segments, ropeFlag);
    placement.cullDist = 4.0f * float(g_entityCullDistDefault);
    return field_324->Spawn(&placement);
}

// @func 0x001F46D4 TargetRangeActor::CutRope
void TargetRangeActor::CutRope(uint32_t segment)
{
    constexpr uint32_t kCutScript = 0x88F3C164u;
    constexpr uint32_t kCutFrameVar = ape::NameHash("CutMtx");
    for (Entity*& piece : field_33C) {
        if (piece)
            piece->Release(true);
        piece = nullptr;
    }
    auto* rope = static_cast<RopeEntity*>(field_334);
    if (!rope || !field_330)
        return;

    rope->SetRopeObjectVisible(false);
    rope->SetRenderObjectVisible(false);
    tweenFlags &= ~0x10000000u;   // the rope is no longer shown
    rope->SetSegmentsSlot13(0, true);
    SetVisible(true, true, true, true);

    // Leave at least two segments on either side.
    uint32_t cut = segment;
    if (cut <= 1)
        cut = 2;
    else if (cut > ropeSegmentCount - 1)
        cut = ropeSegmentCount - 2;

    auto segmentFrame = [](const RopeEntity::Segment& seg) {
        ape::Matrix34 m;
        m.xAxis = seg.xAxis;
        m.yAxis = seg.axis;
        m.zAxis = seg.zAxis;
        m.translation = seg.position;
        return m;
    };
    const ape::Matrix34 endFrame = segmentFrame(rope->SegmentAt(int(ropeSegmentCount)));
    const ape::Matrix34 cutFrame = segmentFrame(rope->SegmentAt(int(cut)));

    if (ape::ApeAnimScriptInstance* script = StartObjectScript(kCutScript, nullptr, 0, true)) {
        ape::ApeAnimScriptVar* var = script->FindVar(kCutFrameVar);
        if (var && var->GetType() == ape::AnimScriptVarType::Matrix)
            static_cast<ape::ApeAnimScriptMatrixVar*>(var)->SetMatrix(cutFrame);
    }

    const auto* tweenDef = static_cast<const TargetRangeActorDef*>(def);
    ape::world::ApeObj* anchor = field_330->object;
    field_33C[0] = SpawnRopePiece(field_324, cut, transform, anchor, nullptr, tweenDef->ropeOffset, tweenDef->field_170);
    field_33C[1] = SpawnRopePiece(field_324, ropeSegmentCount - cut, endFrame, anchor, nullptr, tweenDef->ropeOffset,
                                  tweenDef->field_170);
    auto* upper = static_cast<RopeEntity*>(field_33C[0]);
    auto* lower = static_cast<RopeEntity*>(field_33C[1]);

    // The upper piece takes the segments above the cut, the lower one those
    // below it, from the free end up.
    auto copySegment = [](RopeEntity::Segment& to, const RopeEntity::Segment& from) {
        to.xAxis = from.xAxis;
        to.axis = from.axis;
        to.zAxis = from.zAxis;
        to.position = from.position;
        to.push = from.push;
    };
    for (uint32_t i = 0; i < cut; ++i)
        copySegment(upper->SegmentAt(int(i)), rope->SegmentAt(int(i)));
    uint32_t j = 0;
    for (uint32_t i = ropeSegmentCount - 1; i >= cut; --i) {
        copySegment(lower->SegmentAt(int(j++)), rope->SegmentAt(int(i)));
        if (i == 0)
            break;
    }
    for (RopeEntity* piece : {upper, lower}) {
        piece->ropeFlags |= RopeEntity::kRope_8000;
        piece->ropeFlags &= ~RopeEntity::kRope_Anchored;
    }

    // The pieces fade out.
    tween_36C.from = 0xFF;
    tween_36C.to = 0;
    tween_36C.SetDuration(float(g_tgtRangeCutRopeFadeout));
    tween_36C.elapsed = 0.0f;

    ReleaseOwned(field_32C);
    if (field_330) {
        if (ape::world::ApeObj* object = field_330->object) {
            if (ape::world::ApeObj* parent = object->GetParent())
                parent->DetachChild(object);
        }
        field_330->SetVisible(false, true, true, true);
        field_330->Release(false);
        field_330->Release(true);
        field_330 = nullptr;
    }

    if (EntityComponent* interaction = EntityInteraction(this)) {
        tweenFlags &= ~0x00100000u;
        InteractionStop(interaction);
        SetComponentsOption(0x1B, true);
        static_cast<InteractionComponent*>(interaction)->SetState(0);
    }
}

int TargetRangeActor::FindRopeSegmentNear(float maxDistSq, const ape::Vec3& from, const ape::Vec3& to)
{
    auto* rope = static_cast<RopeEntity*>(field_334);
    if (!rope || !(tweenFlags & 0x10000000u))
        return -1;
    for (uint32_t i = 0; i + 1 < rope->segmentCount; ++i) {
        const ape::Vec3 top = rope->SegmentAt(int(i)).position;
        const ape::Vec3 bottom = rope->SegmentAt(int(i + 1)).position;
        if (SegmentSegmentDistanceSq(from, to, top, bottom) <= maxDistSq)
            return int(i);
    }
    return -1;
}

// @func 0x001F4DC0 TargetRangeActor::CutRopeIfHit
bool TargetRangeActor::CutRopeIfHit(float maxDistSq, const ape::Vec3& from, const ape::Vec3& to)
{
    const int segment = FindRopeSegmentNear(maxDistSq, from, to);
    if (segment < 0)
        return false;
    auto* rope = static_cast<RopeEntity*>(field_334);
    if (!rope->IsRopeObjectVisible() || !(rope->flags & kEnt_Visible))
        return false;
    CutRope(uint32_t(segment));
    return true;
}

// @func 0x001F4F38 TargetRangeActor::CutRopeAlong
void TargetRangeActor::CutRopeAlong(const ape::Vec3& from, const ape::Vec3& to)
{
    CutRopeIfHit(float(g_tgtRangeCutRopeColSizeSqr), from, to);
}

// @func 0x001EF330 TargetRangeActor::UpdateUserFrame
void TargetRangeActor::UpdateUserFrame()
{
    constexpr float kProbeAbove = 2.0f;
    constexpr float kProbeLength = 4.0f;
    constexpr uint32_t kGroundFilter = 0xD;
    const auto* tweenDef = static_cast<const TargetRangeActorDef*>(def);
    ape::Quat rotation;
    ape::QuatFromEuler(tweenDef->attachOffsetRot.x, tweenDef->attachOffsetRot.y, tweenDef->attachOffsetRot.z, rotation);
    ape::Matrix34 local;
    ape::Matrix34FromQuat(local, rotation, tweenDef->attachOffsetPos);
    userFrame = transform;
    ape::Matrix34PreMultiply(userFrame, local);

    ape::Vec3& position = userFrame.translation;
    const ape::Vec3 from{position.x, position.y + kProbeAbove, position.z, 0.0f};
    const ape::Vec3 to{from.x, from.y - kProbeLength, from.z, 0.0f};
    physics::RayHit hit;
    if (physics::CastRayClosest(from, to, kGroundFilter, hit))
        position.y = from.y - hit.fraction * kProbeLength;
}

// @func 0x001EEF20 TargetRangeActor::SweepLockOn
bool TargetRangeActor::SweepLockOn(const ape::Vec3& origin, const ape::Vec3& direction, float& distance, bool& hitTarget)
{
    auto* lockOn = static_cast<physics::WorldObject*>(phantom);
    if (!lockOn || !lockOn->GetWorld() || lockOn->Type() != physics::ObjectType::Phantom)
        return false;

    const float range = float(g_tgtRangeRangeMax);
    const ape::Vec3 to{origin.x + direction.x * range, origin.y + direction.y * range,
                       origin.z + direction.z * range, 0.0f};
    std::vector<physics::ShapeCastResult> hits;
    lockOn->AsPhantom()->LinearCastAll(origin, to, hits);   // nearest first

    bool touched = false;
    for (const physics::ShapeCastResult& hit : hits) {
        // Only bodies carry an owner; phantoms and level geometry have none.
        Entity* owner = nullptr;
        if (hit.object && hit.object->Type() == physics::ObjectType::Body)
            owner = reinterpret_cast<Entity*>((uintptr_t)hit.object->GetProperty(physics::kProp_OwnerPtr, 0));
        if (!touched && owner != this) {
            const float dx = hit.position.x - origin.x, dy = hit.position.y - origin.y,
                        dz = hit.position.z - origin.z;
            distance = std::sqrt(dx * dx + dy * dy + dz * dz);
            touched = true;
        }
        if (owner && field_348 && owner->object && owner->object->GetNameHash() == field_348) {
            hitTarget = true;
            break;
        }
    }
    return touched;
}

// @func 0x001F02A8 TargetRangeActor::FireFrame
ape::Matrix34 TargetRangeActor::FireFrame() const
{
    const float* fireOffset = g_tgtRangeFireOffset.Get();
    // The user's frame pitched by the aim; its position stays, raised.
    ape::Matrix34 pitched = field_358->transform;
    ape::Matrix34 pitch = ape::world::kWorldIdentity;
    ape::Matrix34RotationX(-AimPitch(), pitch);
    const ape::Vec3 base = pitched.translation;
    ape::Matrix34PreMultiply(pitched, pitch);
    const ape::Vec3 origin{base.x, base.y + fireOffset[1], base.z, 0.0f};
    const float ox = fireOffset[0], oz = fireOffset[2];
    const ape::Vec3 firePoint{origin.x + pitched.xAxis.x * ox + pitched.zAxis.x * oz,
                              origin.y + pitched.xAxis.y * ox + pitched.zAxis.y * oz,
                              origin.z + pitched.xAxis.z * ox + pitched.zAxis.z * oz, 0.0f};

    const ape::Vec3& forward = static_cast<const camera::FixedCameraMode*>(cameraMode)->transform.zAxis;
    const ape::Vec3 up{0.0f, 1.0f, 0.0f, 0.0f};
    ape::Matrix34 frame = ape::world::kWorldIdentity;
    frame.yAxis = up;
    frame.zAxis = {forward.x, forward.y, forward.z, 0.0f};
    ape::Vec3 side{up.y * forward.z - up.z * forward.y, up.z * forward.x - up.x * forward.z,
                   up.x * forward.y - up.y * forward.x, 0.0f};
    const float inv = 1.0f / std::sqrt(side.x * side.x + side.y * side.y + side.z * side.z);
    frame.xAxis = {side.x * inv, side.y * inv, side.z * inv, 0.0f};
    frame.translation = firePoint;
    return frame;
}

// @func 0x001F0694 TargetRangeActor::StartUserPropScript
void TargetRangeActor::StartUserPropScript()
{
    constexpr uint32_t kUserProp = ape::NameHash("SlyRobinArrow_01");
    constexpr uint32_t kVarThis = ape::NameHash("this");
    if (!field_358 || FindEntity(kUserProp))
        return;
    ape::ApeAnimScript* script = ape::ApeAnimScriptLibrary::FindScriptAnywhere(field_390[2], 0, true);
    if (!script)
        return;
    auto* instance = new ape::ApeAnimScriptInstance(script);
    ape::ApeAnimScriptVar* self = instance->FindVar(kVarThis);
    if (self && self->GetType() == ape::AnimScriptVarType::Object)
        static_cast<ape::ApeAnimScriptObjectVar*>(self)->SetSceneObject(field_358 ? field_358->object : nullptr);
    instance->SetRemoveWhenFinished(true);
    ape::ApeAnimScriptInstance::Register(instance);
}

// @func 0x001ED5F4 TargetRangeActor::~TargetRangeActor
// @func 0x001ED72C TargetRangeActor::~TargetRangeActor (deleting)
// @func 0x001ED774 TargetRangeActor::~TargetRangeActor (deleting thunk, +0x180)
// @func 0x001ED7C0 TargetRangeActor::~TargetRangeActor (deleting thunk, +0x17C)
// @func 0x001ED80C TargetRangeActor::~TargetRangeActor (thunk, +0x180)
// @func 0x001ED834 TargetRangeActor::~TargetRangeActor (thunk, +0x17C)
TargetRangeActor::~TargetRangeActor() = default;

// @func 0x001EEE40 TargetRangeActor::Update
bool TargetRangeActor::Update(float dt)
{
    return ActorEntity::Update(dt);
}

// @func 0x001EEE78 TargetRangeActor::PostUpdate
bool TargetRangeActor::PostUpdate(float dt)
{
    return ActorEntity::PostUpdate(dt);
}

// @func 0x001F4088 TargetRangeActor::UpdateTransform
void TargetRangeActor::UpdateTransform(float /*dt*/) {}

// @func 0x001F509C TargetRangeActor::ApplyVisibility
void TargetRangeActor::ApplyVisibility(bool visible)
{
    if (!visible && field_358)
        Reset(true);
}

namespace {
// Script message posted when an interaction with the tween actor begins.
// NOTE: names unknown.
constexpr uint32_t kMsgKey_TweenBegin = ape::NameHash("TgtRange");
constexpr uint32_t kMsg_TweenBegin = ape::NameHash("InteractBegin");
constexpr uint32_t kMsg_Damaged = ape::NameHash("EntityDamaged");
} // namespace

// @func 0x001EE3E4 TargetRangeActor::InteractionBegin
bool TargetRangeActor::InteractionBegin(Entity* /*user*/)
{
    EntitySetState(this, 0, 1);
    EntityPostScriptMessage(this, kMsgKey_TweenBegin, kMsg_TweenBegin, 0);
    EntityComponent* interaction = EntityInteraction(this);
    Entity* user = InteractionUser(interaction);
    if (user)
        TakeUser(user);
    field_1FC = 0;
    tweenFlags &= ~(1u << 21);
    if (user)
        field_3C8 = PlayerBlockValue10D8(user->PlayerSlot() & 0xFF);
    return true;
}

// @func 0x001EDD84 TargetRangeActor::TakeUser
void TargetRangeActor::TakeUser(Entity* user)
{
    if (field_358) {
        if (!user) {
            EntityComponent* character = field_358->GetCharacterComponent();
            if (character && CharacterCompHasController(character)) {
                CharacterCompSetPoseHook(character, nullptr, nullptr);
                for (int32_t& bone : userBones)
                    bone = 0;
            }
            field_D0 = savedFieldD0;
            savedFieldD0 = 0.0f;
        }
        ReleaseUserProp();
        field_358->Release(false);
    }
    field_358 = (user && user->HasTypeBit(3)) ? user : nullptr;
    if (!field_358)
        return;
    savedFieldD0 = field_D0;
    field_D0 = 1000000.0f;
    ++field_358->interactionCount;
    EntityComponent* character = field_358->GetCharacterComponent();
    if (character && CharacterCompHasController(character)) {
        static constexpr uint32_t kBones[3] = {ape::NameHash("Spine_1"), ape::NameHash("Spine_2"), ape::NameHash("Spine_3")};
        for (int i = 0; i < 3; ++i)
            userBones[i] = field_358->FindBone(kBones[i]);
        CharacterCompSetPoseHook(character, &TargetRangeActor::UserPoseHook, this);
    }
}

// @func 0x001EE4D8 TargetRangeActor::ReleaseCamera
void TargetRangeActor::ReleaseCamera()
{
    if (camera && cameraMode) {
        const float blend = (tweenFlags & (1u << 20)) ? -1.0f : float(g_tgtRangeCamPopTime);
        if (camera->HasMode(cameraMode))
            camera->RemoveMode(blend, cameraMode);
        delete cameraMode;
    }
    cameraMode = nullptr;
    camera = nullptr;
}

// @func 0x001F4098 TargetRangeActor::PoseUser
// While the user is in states 3-5 (and Entity.TgtRange.BoneModAimEnabled),
// each of its three aim bones turns by a third of the aim angle (plus the
// tuning offset) about its own -X axis, as a pose override on the user's
// animation controller.
void TargetRangeActor::PoseUser()
{
    Entity* user = field_358;   // NOTE: the hook is only installed while there is a user
    if (!user || !g_tgtRangeBoneModAimEnabled.Get())
        return;
    const int state = GetState(0);
    if (state < 3 || state > 5)
        return;
    const float halfAngle = (field_1FC + g_tgtRangeBoneModAimOffset.Get()) / 3.0f * 0.5f;
    for (int32_t bone : userBones) {
        if (bone == -1)
            continue;
        ape::Vec3 axis = {-1.0f, 0.0f, 0.0f, 0.0f};   // 0x01164B80
        if (ape::world::ApeSkeletonBone* skeletonBone = user->GetBone(bone))
            ape::Matrix34InvRotateVectorInPlace(axis, *skeletonBone->model);
        const float inv = 1.0f / std::sqrt(axis.x * axis.x + axis.y * axis.y + axis.z * axis.z);
        const float s = ape::FastSin(halfAngle);
        const ape::Vec4 rotation = {axis.x * inv * s, axis.y * inv * s, axis.z * inv * s, ape::FastCos(halfAngle)};
        AnimControllerAddBonePose(user->animController, bone, {0.0f, 0.0f, 0.0f, 0.0f}, rotation);
    }
}

// @func 0x001F4440 TargetRangeActor::UserPoseHook
void TargetRangeActor::UserPoseHook(void* actor)
{
    static_cast<TargetRangeActor*>(actor)->PoseUser();
}

// @func 0x001EE0CC TargetRangeActor::Release
bool TargetRangeActor::Release(bool kill)
{
    if (kill) {
        TakeUser(nullptr);
        ReleaseEntities334();
        ReleaseOwned(field_32C);
        ReleaseEntities33C();
        if (field_368)
            field_368->Release(false);
        field_368 = nullptr;
        ReleaseEntity330();
        if (phantom)
            camera::DestroyPhantom(phantom);   // out of its world (when in one) and dropped
        ReleaseAllOwned();
    }
    return ActorEntity::Release(kill);
}

// @func 0x001ED85C TargetRangeActor::ReleaseOwned
void TargetRangeActor::ReleaseOwned(Entity* entity)
{
    if (!entity)
        return;
    // NOTE: the definition is read as a physical one whatever its class.
    const auto* entityDef = static_cast<const PhysicalEntityDef*>(entity->def);
    if ((entityDef->defFlags & (1u << 21)) && entity->object) {
        if (ape::world::ApeObj* parent = entity->object->m_parent)
            parent->DetachChild(entity->object);
    }
    entity->Release(false);
    if (entity->flags & kEnt_Alive)
        entity->Release(true);
    if (entity == field_32C)
        field_32C = nullptr;
}

// @func 0x001ED964 TargetRangeActor::ReleaseOwnedPair
void TargetRangeActor::ReleaseOwnedPair(const OwnedPair& pair)
{
    if (pair.second)
        pair.second->Release(false);
    ReleaseOwned(pair.first);
}

// @func 0x001ED9D4 TargetRangeActor::ReleaseAllOwned
void TargetRangeActor::ReleaseAllOwned()
{
    for (const OwnedPair& pair : field_280)
        ReleaseOwnedPair(pair);
    field_280.Clear();
}

// @func 0x001EDA8C TargetRangeActor::ReleaseEntity330
void TargetRangeActor::ReleaseEntity330()
{
    Entity* entity = field_330;
    if (!entity)
        return;
    if (entity->object) {
        if (ape::world::ApeObj* parent = entity->object->m_parent)
            parent->DetachChild(entity->object);
    }
    entity->SetVisible(false, true, true, true);
    entity->Release(false);
    entity->Release(true);
    field_330 = nullptr;
}

// @func 0x001EDB90 TargetRangeActor::ReleaseEntities33C
void TargetRangeActor::ReleaseEntities33C()
{
    for (Entity*& entity : field_33C) {
        if (entity) {
            entity->Release(true);
            entity = nullptr;
        }
    }
}

// @func 0x001EDC2C TargetRangeActor::ReleaseEntities334
void TargetRangeActor::ReleaseEntities334()
{
    for (Entity** slot : {&field_334, &field_338}) {
        if (*slot) {
            (*slot)->Release(true);
            *slot = nullptr;
        }
    }
    tweenFlags &= ~(1u << 28);
}

// @func 0x001F4460 TargetRangeActor::PutAwayProps
void TargetRangeActor::PutAwayProps()
{
    ReleaseEntities33C();
    if (field_334) {
        field_334->SetVisible(false, true, true, true);
        static_cast<RopeEntity*>(field_334)->SetRopeObjectVisible(false);
    }
    ReleaseOwned(field_32C);
    ReleaseEntity330();
    if (EntityComponent* interaction = EntityInteraction(this))
        InteractionStop(interaction);
}

// @func 0x001EDCD4 TargetRangeActor::ReleaseUserProp
void TargetRangeActor::ReleaseUserProp()
{
    if (!field_358)
        return;
    if (Entity* prop = field_358->FindDescendant(ape::NameHash("SlyRobinArrow_01"))) {
        prop->SetVisible(false, true, true, true);
        prop->Release(true);
    }
}

// @func 0x001EE940 TargetRangeActor::InteractionCancel
void TargetRangeActor::InteractionCancel() { Reset(false); }

// @func 0x001EE964 TargetRangeActor::InteractionEnd
void TargetRangeActor::InteractionEnd(bool completed) { Reset(completed); }

// @func 0x001EEEB0 TargetRangeActor::HandleMessage
// Remembers that the entity using the actor was hurt.
void TargetRangeActor::HandleMessage(const EntityMessage& msg)
{
    if (msg.id == kMsg_Damaged && field_358 && MessageSenderEntity(msg) == field_358)
        tweenFlags |= 0x20000;
}

// @func 0x001F3FEC TargetRangeActor::SetVisible
void TargetRangeActor::SetVisible(bool visible, bool immediate, bool includeChildren, bool components)
{
    Entity::SetVisible(visible, immediate, includeChildren, components);
    if (visible)
        return;
    tweenFlags &= ~(1u << 29);
    if (field_368)
        field_368->Release(false);
    field_368 = nullptr;
}

// @func 0x001F6634 TimedStealProp::Release
bool TimedStealProp::Release(bool kill)
{
    if (kill && attached) {
        attached->Release(false);
        if (attached->IsAlive())
            attached->Release(true);
    }
    return ActorEntity::Release(kill);
}

// @func 0x001F70B4 TimedStealProp::OnMessage
bool TimedStealProp::OnMessage(const Message& message)
{
    if (message.type == kMsg_Update)
        return UpdateUseState();
    return true;
}

// @func 0x001F69B0 TimedStealProp::UpdateUseState
bool TimedStealProp::UpdateUseState()
{
    constexpr uint32_t kUseClip = 0xBDBF4061u;
    constexpr uint32_t kVar_Usable = ape::NameHash("StealSafe");  // see CanInteractWith
    constexpr uint32_t kReleaseScriptState = ape::NameHash("StealSuccess");
    constexpr uint32_t kEvent_TimedStealFail = ape::NameHash("TimedSteal_Fail");
    Entity* user = InteractionUser(EntityInteraction(this));
    if (user && !user->HasTypeBit(3))
        user = nullptr;

    const int state = GetState(0);
    if (state == 2) {
        if (TimeInState(0) < field_200)
            return true;
        SetState(0, 0);
        return false;
    }
    if (state != 1 || !user)   // NOTE: the console does not check for a missing user
        return true;

    auto* anim = static_cast<components::AnimComponent*>(user->GetCharacterComponent());
    if (FramesInState(0) == 0) {
        // The user turns to face the prop (on the ground plane) and starts
        // the use clip.
        ape::Vec3 toProp{Position().x - user->Position().x, 0.0f, Position().z - user->Position().z, 0.0f};
        const float inv = 1.0f / std::sqrt(toProp.x * toProp.x + toProp.z * toProp.z);
        toProp = {toProp.x * inv, 0.0f, toProp.z * inv, 0.0f};
        const ape::Vec3 up{0.0f, 1.0f, 0.0f, 0.0f};
        ape::Vec3 side{up.y * toProp.z - up.z * toProp.y, up.z * toProp.x - up.x * toProp.z,
                       up.x * toProp.y - up.y * toProp.x, 0.0f};
        const float sideInv = 1.0f / std::sqrt(side.x * side.x + side.y * side.y + side.z * side.z);
        ape::Matrix34 facing;
        facing.xAxis = {side.x * sideInv, side.y * sideInv, side.z * sideInv, 0.0f};
        facing.yAxis = up;
        facing.zAxis = toProp;
        facing.translation = user->Position();
        user->SetTransform(facing);
        anim->StopLayer(0);
        anim->PlayAnim(1.0f, 0.25f, 0.0f, 0.0f, kUseClip, 0, false, -1);
    }

    const float progress = anim->LayerTime(false, 0) / anim->LayerDuration(0);
    if (progress >= stealTime) {
        if (attached && animScript) {
            ape::ApeAnimScriptVar* var = animScript->FindVar(kVar_Usable);
            if (var && var->GetType() == ape::AnimScriptVarType::Int && var->GetInt() != 0) {
                // The prop lets go of what hangs from it.
                DetachChild(attached);
                auto* linked = static_cast<CollectItem*>(attached);
                linked->linkedFlags &= ~CollectItem::kLinked_OnProp;
                linked->linkedFlags |= CollectItem::kLinked_Dropped;
                attached->Release(false);
                attached = nullptr;
                SetTimeScale(kReleaseScriptState, true);
                SetState(0, 3);
                return false;
            }
        }
        if (useTime > 0.0f) {
            // A timed prop knocks the user away from it.
            ape::Vec3 away{user->Position().x - Position().x, user->Position().y - Position().y,
                           user->Position().z - Position().z, 0.0f};
            const float inv = 1.0f / std::sqrt(away.x * away.x + away.y * away.y + away.z * away.z);
            EntityHitRecord hit;
            hit.source = this;
            hit.reaction = field_204;
            hit.damageBits = 0;
            hit.flags = uint16_t(3u << 13);
            if (classBits & 1)
                hit.flags |= EntityHitRecord::kHit_FromPlayer;
            hit.vec10 = {away.x * inv, away.y * inv, away.z * inv, 0.0f};
            hit.data.knock.amount = useTime;
            hit.data.knock.knockback = 0.0f;
            static_cast<ScriptedEntity*>(user)->OnHitCategory3(hit);
            GameEvent event{};
            InitEvent1C(event, kEvent_TimedStealFail, 0, 0);
            g_game->RecordEvent(0, event);
            SetState(0, 2);
            return false;
        }
    }
    if (!anim->IsDone(0, false))
        return true;
    static_cast<Character*>(user)->LeaveInteractState();
    SetState(0, 0);
    return false;
}

// @func 0x001F66E8 TimedStealProp::InteractionBegin
bool TimedStealProp::InteractionBegin(Entity* /*user*/)
{
    Entity* user = InteractionUser(EntityInteraction(this));
    // NOTE: the console does not check for a missing user.
    if (!user) {
        EntitySetState(this, 0, 1);
        return true;
    }
    userTransform.xAxis = { user->transform.xAxis.x, user->transform.xAxis.y, user->transform.xAxis.z, userTransform.xAxis.pad };
    userTransform.yAxis = { user->transform.yAxis.x, user->transform.yAxis.y, user->transform.yAxis.z, userTransform.yAxis.pad };
    userTransform.zAxis = { user->transform.zAxis.x, user->transform.zAxis.y, user->transform.zAxis.z, userTransform.zAxis.pad };
    userTransform.translation = { user->Position().x, user->Position().y, user->Position().z, userTransform.translation.pad };
    EntitySetState(this, 0, 1);
    return true;
}

// @func 0x001F67B4 TimedStealProp::InteractionCancel
void TimedStealProp::InteractionCancel() { EntityInteraction(this); }

// @func 0x001F67D8 TimedStealProp::InteractionEnd
void TimedStealProp::InteractionEnd(bool completed) { (void)completed; EntityInteraction(this); }

// @func 0x001DEBA4 PlayerTurret::Release
bool PlayerTurret::Release(bool kill)
{
    if (kill) {
        camera::DestroyPhantom(phantomA);
        camera::DestroyPhantom(phantomB);
    }
    return ActorEntity::Release(kill);
}

// @func 0x001F7168 TimedStealProp::ApplyVisibility
void TimedStealProp::ApplyVisibility(bool visible)
{
    if (visible && !attached) {
        SpawnAttached();
        EntitySetState(this, 0, 0);
    } else if (!visible && attached) {
        DetachChild(attached);
        attached->Release(false);
        attached->Release(true);
        attached = nullptr;
        EntitySetState(this, 0, 3);
    }
}

// @func 0x001F6808 TimedStealProp::CanInteractWith
bool TimedStealProp::CanInteractWith(Entity* other, int kind, float* priority)
{
    constexpr uint32_t kVar_Usable = ape::NameHash("StealSafe");
    if (EntityGetState(this, 0) != 0 || !attached)
        return false;
    if (useTime <= 0.0f) {
        ape::ApeAnimScriptVar* var = animScript ? animScript->FindVar(kVar_Usable) : nullptr;
        if (!var || var->GetType() != ape::AnimScriptVarType::Int || var->GetInt() == 0)
            return false;
    }
    return ActorEntity::CanInteractWith(other, kind, priority);
}

// @func 0x001F54E8 TimedStealProp::TimedStealProp
TimedStealProp::TimedStealProp(const objects::TimedStealPropInstanceDesc& desc)
    : ActorEntity(desc), stealTime(desc.stealTime), useTime(desc.failDamage), field_200(desc.field_108),
      field_204(desc.field_10C), field_210(desc.field_E0), rotation(desc.rotation), attachedDef(desc.field_D0)
{
    if (desc.field_110) {
        SpawnAttached();
        EntitySetState(this, 0, 0);
    }
    EntityJoinListenerGroup(this, ape::NameHash("TimedSteal"), true);
}

// @func 0x001F5660 TimedStealPropDef::Spawn
Entity* TimedStealPropDef::Spawn(EntityPlacement* placement)
{
    objects::TimedStealPropInstanceDesc desc(InstanceName(placement), this);
    desc.typeBits[2] |= 0x10u;
    desc.field_D0 = field_130;
    desc.field_E0 = field_140;
    desc.rotation = rotation;
    desc.stealTime = field_160[0];
    desc.failDamage = field_160[1];
    desc.field_108 = field_160[2];
    desc.field_10C = field_16C;
    placement->FillInstanceDesc(desc);
    auto* prop = new TimedStealProp(desc);
    prop->OnSpawn();
    return prop;
}

// @func 0x001F50E4 TimedStealProp::SpawnAttached
void TimedStealProp::SpawnAttached()
{
    if (attached)
        return;
    EntityDef* attachedEntityDef = FindEntityDef(attachedDef);
    if (!attachedEntityDef)
        return;
    // Only linked targets (type bit 6) are taken.
    EntityPlacement placement(nullptr, attachedEntityDef);
    Entity* spawned = SpawnFromDef(attachedEntityDef, placement);
    if (spawned && spawned->HasTypeBit(6))
        attached = spawned;
    if (!attached)
        return;

    EntityChildLink link;
    link.child = attached;
    link.offset = {field_210.x, field_210.y, field_210.z, link.offset.pad};
    link.rotation = rotation;
    link.flags = kChild_ForwardAnim;
    AttachChild(link);
    // Bit 29 of the linked target's flags: it hangs from an interactive prop.
    static_cast<CollectItem*>(attached)->linkedFlags |= CollectItem::kLinked_OnProp;
}

// @func 0x001E40E0 PlayerTurret::InteractionEnd
void PlayerTurret::InteractionEnd(bool completed)
{
    (void)completed;
    InteractionCancel();
}

// HUD time and texts of the turret prompts ("Entity.PlayerTurret.MsgDisplayTime",
// "MsgFire" and "MsgMove").
float g_turretPromptTime = 5.0f;
const char* g_turretPromptTextA = "$BUTTON_R1_ANIM $STR_SHOOT";
const char* g_turretPromptTextB = "$GENERICSTICK_CIRCLE_ANIM $STR_AIM";

// @func 0x001E3A90 PlayerTurret::InteractionBegin
bool PlayerTurret::InteractionBegin(Entity* user)
{
    static const uint8_t kNoTint[4] = {0, 0, 0, 0};
    if (user && user->HasTypeBit(3)) {
        auto* character = static_cast<Character*>(user);
        const bool open = (propFlags & 0x80) != 0;
        if (!keyObject || (character->carried && character->carried == keyObject) || open) {
            if (open || !keyObject) {
                if (EntityGetState(this, 0) < 2)
                    EntitySetState(this, 0, 3);
            } else {
                character->SetCarried(nullptr, nullptr, nullptr, nullptr, true);
                propFlags |= 0x80;
                EntitySetState(this, 0, 2);
            }
            savedUserHealth = character->health;
            const float userMax = character->maxHealth;
            const float turretMax = maxHealth;
            const float lower = std::min(userMax, turretMax);
            character->health = lower > 0.0f ? lower : 0.0f;
            health = std::max(turretMax, 0.0f);
        }
    }
    if (hudPrompt)
        hudPrompt->ShowText(-1.0f, nullptr, true, true, nullptr, kNoTint);
    if (hudTextA)
        hudTextA->ShowText(g_turretPromptTime, g_turretPromptTextA, true);
    if (hudTextB)
        hudTextB->ShowText(g_turretPromptTime, g_turretPromptTextB, true);
    UpdateAimFrame();
    const auto* propDef = static_cast<const PlayerTurretDef*>(def);
    overheatState = propDef->bools268[0] ? (propDef->bools268[1] ? 2 : 1) : 0;
    return true;
}

// @func 0x001E43A0 PlayerTurret::OnHitCategory4
void PlayerTurret::OnHitCategory4(EntityHitRecord& hit)
{
    if (!ReceiveHit(hit) || turretMode == 5 || turretMode == 4)
        return;
    Entity* user = InteractionUser(EntityInteraction(this));
    if (!user)
        return;
    Entity* player = PlayerEntity(int(int8_t(user->flags >> 24)));
    if (!player || !player->HasTypeBit(3))
        return;
    EntityComponent* holder = EntityComponent03(player);
    if (holder && HolderComponentGuards(holder))
        return;
    auto* hurt = static_cast<ScriptedEntity*>(player);
    if (!hurt->Damage(hit.data.projectile.damage, hit.source, hit.reaction)) {
        const int state = EntityGetState(this, 0);
        if (state != 11 && state != 10 && state != 12)
            EntitySetState(this, 0, 10);
        return;
    }
    ActorEntity::OnHitCategory4(hit);
    CharacterPlayTurretHitClip(player->GetCharacterComponent());
}

// @func 0x001E4388 PlayerTurret::InteractionOffer
uint32_t PlayerTurret::InteractionOffer(int kind, Entity* other)
{
    (void)kind; (void)other;
    return 1;
}

// @func 0x001E4370 PlayerTurret::InteractionNeeds
uint32_t PlayerTurret::InteractionNeeds(int kind, Entity* other)
{
    (void)other;
    return static_cast<const PlayerTurretDef*>(def)->interactionFlags[kind];
}

// @func 0x001E4230 PlayerTurret::GetAimPoint
ape::Vec3 PlayerTurret::GetAimPoint()
{
    const ape::Vec3& o = static_cast<const PlayerTurretDef*>(def)->aimOffset;
    const ape::Matrix34& m = frameObject ? frameObject->GetWorld() : transform;
    return { m.translation.x + m.xAxis.x * o.x + m.yAxis.x * o.y + m.zAxis.x * o.z,
             m.translation.y + m.xAxis.y * o.x + m.yAxis.y * o.y + m.zAxis.y * o.z,
             m.translation.z + m.xAxis.z * o.x + m.yAxis.z * o.y + m.zAxis.z * o.z, 0.0f };
}

// @func 0x001E411C PlayerTurret::CanInteractWith
bool PlayerTurret::CanInteractWith(Entity* other, int kind, float* priority)
{
    if (kind == kInteract_Player && !(propFlags & 0x80) && other && (other->typeBits[0] & 0x08)) {
        EntityComponent* interaction = EntityInteraction(this);
        if (interaction && InteractionUsers(interaction) < 2 && CharacterCarried(other) != keyObject)
            return false;
    }
    return ActorEntity::CanInteractWith(other, kind, priority);
}

// -- InteractiveProp --------------------------------------------------------------------

// @func 0x001DC3A8 InteractiveProp::CanInteractWith
bool InteractiveProp::CanInteractWith(Entity* other, int kind, float* priority)
{
    if (kind == kInteract_Player && other && (other->classBits & 1)) {
        EntityComponent* interaction = EntityInteraction(this);
        const auto* d = static_cast<const InteractivePropDef*>(def);
        if (interaction && InteractionUsers(interaction) < 2 && d->sharedUse == 0) {
            bool cloaked = false;
            if (other->typeBits[0] & 0x08) {
                EntityComponent* driver = other->GetComponent(kComp_17);
                cloaked = driver && FxCurrentMode(driver) == 1;
            }
            if (PlayerBlockBusyTime(other->PlayerSlot() & 0xFF) <= 0.0f || cloaked)
                return false;
        }
    }
    return ActorEntity::CanInteractWith(other, kind, priority);
}

// @func 0x001DC504 InteractiveProp::InteractionBegin
bool InteractiveProp::InteractionBegin(Entity* user)
{
    const auto* d = static_cast<const InteractivePropDef*>(def);
    if (d->sharedUse == 0 && user && (user->typeBits[0] & 0x08)) {
        EntityComponent* driver = user->GetComponent(kComp_17);
        if (driver && FxCurrentMode(driver) != 1)
            FxSetMode(driver, 1);  // cloak
    }
    return true;
}

// -- SearchlightActor ----------------------------------------------------------------------

// @func 0x001EAD18 SearchlightActor::InteractionBegin
bool SearchlightActor::InteractionBegin(Entity* newUser)
{
    user = newUser;
    if (!newUser)
        return true;
    GameCamera* camera = MainGameCamera();
    auto* mode = new camera::SpotlightCameraMode(camera, newUser, this);
    cameraMode = mode;
    if (camera)
        camera->PushMode(0.7f, mode, false);
    newUser->SetVisible(false, true, true, true);
    if (lightObject) {
        lightObject->SetVisible(true, false);
        if (lightObject->GetType() == ape::world::kObjType_GeomInstance)
            lightObject->SetOpacity(0, false);
    }
    return true;
}

namespace {
// Opacity of a geometry object (the only kind whose slot 13 is its alpha).
void SetObjectAlpha(ape::world::ApeObj* object, float alpha)
{
    if (object && object->GetType() == ape::world::kObjType_GeomInstance)
        object->SetOpacity(uint8_t(int(alpha * 255.0f) & 0xFF), false);
}
} // namespace

// @func 0x001EAE88 SearchlightActor::InteractionCancel
void SearchlightActor::InteractionCancel()
{
    useTime = 0.0f;
    if (cameraMode) {
        if (GameCamera* camera = MainGameCamera())
            camera->RemoveMode(-1.0f, cameraMode);
        delete cameraMode;
        cameraMode = nullptr;
    }
    if (user) {
        user->SetVisible(true, true, true, true);
        user = nullptr;
    }
    if (lightObject)
        lightObject->SetVisible(false, false);
    SetObjectAlpha(object_1B0, 1.0f);
    SetObjectAlpha(object_1B4, 1.0f);
    SetObjectAlpha(object_1BC, 1.0f);
}

// @func 0x001EA9E8 SearchlightActor::Update
bool SearchlightActor::Update(float dt)
{
    EntityComponent* interaction = EntityInteraction(this);
    if (interaction && InteractionUsers(interaction) == 2) {
        useTime += dt;
        if (user && user->HasTypeBit(3)) {
            GameCamera* camera = MainGameCamera();
            if (camera && camera->TopMode() == cameraMode && CharacterWantsToLeave(user))
                InteractionWithdraw(EntityInteraction(this));
        }
        // Eases from 0 to 1 over 0.7 seconds.
        const float t = std::min(useTime / 0.7f, 1.0f);
        const float in = (ape::FastCos(-(t * 3.1415927f - 3.1415927f)) + 1.0f) * 0.5f;
        const float out = 1.0f - in;
        SetObjectAlpha(lightObject, in);
        SetObjectAlpha(object_1B0, out);
        SetObjectAlpha(object_1B4, out);
        const float keep = Def()->field_170;
        SetObjectAlpha(object_1BC, (1.0f - keep) * out + keep);
    }
    return ActorEntity::Update(dt);
}

// -- Safe ------------------------------------------------------------------------------------

// @func 0x001E6FA0 Safe::Release
bool Safe::Release(bool kill)
{
    if (kill) {
        GameWorldDequeueSafeCallback(this);
        audio::SoundNameRelease(failSound);
        audio::SoundNameRelease(openSound);
        for (int i = 0; i < 3; ++i) {
            audio::SoundNameRelease(tickSounds[i]);
            audio::SoundNameRelease(solvedSounds[i]);
        }
        delete script;
        script = nullptr;
    }
    return ActorEntity::Release(kill);
}

// @func 0x001E9050 Safe::InteractionCancel
// The return-treasure microgame resumes and the AI entities show again.
void Safe::InteractionCancel()
{
    Entity* user = InteractionUser(EntityInteraction(this));
    GameCamera* camera = MainGameCamera();
    if (camera && cameraMode) {
        camera->RemoveMode(-1.0f, cameraMode);
        delete cameraMode;
        cameraMode = nullptr;
    }
    if (user)
        user->SetVisible(true, true, true, true);
    g_game->PauseReturnTreasure(false);
    SetAiEntitiesVisible(true);
}

// @func 0x001E9164 Safe::InteractionEnd
void Safe::InteractionEnd(bool completed)
{
    (void)completed;
    EntityComponent* interaction = EntityInteraction(this);
    InteractionClearFlag20(interaction);
    InteractionSetOffer(interaction, 2);
}

// @func 0x001EE680 TargetRangeActor::Reset
// Ends the use: the user's settings and player block value go back, the
// script hears it; a completed use also shows the user again, hides its
// object 0x03BA7BE9, releases the camera and lets go of the user. The actor
// enters state 10.
void TargetRangeActor::Reset(bool completed)
{
    EntityComponent* interaction = EntityInteraction(this);
    Entity* user = InteractionUser(interaction);
    if (!user)
        return;
    user->SetTimeScale(ape::NameHash("Idle"), false);  // NOTE: slot 32 with these arguments
    InteractionClearFlag20(interaction);
    EntityPostScriptMessage(this, ape::NameHash("TgtRange"), ape::NameHash("InteractEnd"), 0);
    PlayerBlockSetValue10D8(user->PlayerSlot(), field_3C8);
    if (completed) {
        if (field_358) {
            field_358->SetVisible(true, true, true, true);
            SetUserObjectVisible(false);
        }
        ReleaseCamera();
        TakeUser(nullptr);
    }
    EntitySetState(this, 0, 10);
}

// @func 0x001EE5A4 TargetRangeActor::SetUserObjectVisible
void TargetRangeActor::SetUserObjectVisible(bool visible)
{
    if (!field_358)
        return;
    auto* script = static_cast<ape::ApeAnimScriptInstance*>(field_358->GetAnimScript());
    if (!script)
        return;
    // NOTE: the script variable holds a world object (the script layer hands
    // objects out as reference-counted handles).
    if (auto* object = reinterpret_cast<ape::world::ApeObj*>(script->ResolveObject(ape::NameHash("ARROW"), false)))
        object->SetVisible(visible, false);
}

// @func 0x001F7128 TimedStealProp::SetVisible
void TimedStealProp::SetVisible(bool visible, bool immediate, bool children, bool components)
{
    Entity::SetVisible(visible, immediate, children, components);
}

} // namespace entity
} // namespace sly

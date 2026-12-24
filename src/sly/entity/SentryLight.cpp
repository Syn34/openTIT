// openTIT - Sentry light (SentryLightActor): construction, the setting
// association and definition spawn, switching on and off, the patrol along
// the spline and the alert (0x001D0F68-0x001D3968; see ActorEntities.h).
#include "sly/entity/SentryLight.h"

#include "ape/anim/ApeAnimScript.h"
#include "ape/core/ApeString.h"
#include "ape/setting/ApeSetting.h"
#include "ape/world/ApeDefTypes.h"
#include "ape/world/ApeInstances.h"
#include "ape/world/ApeObj.h"
#include "ape/world/ApeSkeleton.h"
#include "sly/components/WeaponComponent.h"
#include "sly/entity/ActorDefs.h"
#include "sly/entity/ActorHooks.h"
#include "sly/entity/CharacterHooks.h"
#include "sly/entity/EntityHooks.h"
#include "sly/entity/GameEntityHooks.h"
#include "sly/entity/ScriptedEntity.h"
#include "sly/game/SAISettings.h"
#include "sly/objects/ChainTuning.h"
#include "sly/objects/ObjectsHooks.h"

#include <algorithm>
#include <cfloat>
#include <cmath>

namespace sly {
namespace entity {

namespace {
constexpr uint32_t kTypeBit_SentryLight = 0x8000000;   // definition type bit
constexpr uint32_t kTypeBit_Trigger = 22;
constexpr uint32_t kTypeBit_Player = 0;
constexpr uint32_t kTypeBit_Scripted = 1;
constexpr uint32_t kTypeBit_Character = 3;
constexpr uint32_t kEnt_Valid = 1u << 18;

constexpr uint32_t kLight_SetUp = 1u << 25;
constexpr uint32_t kLight_Locked = 1u << 26;
constexpr uint32_t kLight_On = 1u << 27;
constexpr uint32_t kLight_TriggerOccupied = 1u << 28;
constexpr uint32_t kLight_HideActor = 1u << 29;
constexpr uint32_t kLight_Reverse = 1u << 30;
constexpr uint32_t kLight_StartReversed = 1u << 31;

// Anim script states.
constexpr uint32_t kState_On = ape::NameHash("onEnable");
constexpr uint32_t kState_Off = ape::NameHash("onDisable");
constexpr uint32_t kState_Moving = ape::NameHash("onStartSentryLightMove");
constexpr uint32_t kState_Stopped = ape::NameHash("onStartSentryLightIdle");
constexpr uint32_t kState_Alert = ape::NameHash("onAlertStart");
constexpr uint32_t kState_AlertLost = ape::NameHash("onAlertEnd");

const ape::Vec3 kZero = {0.0f, 0.0f, 0.0f, 0.0f};      // 0x01164B40
const ape::Vec3 kForward = {0.0f, 0.0f, 1.0f, 0.0f};   // 0x01164B70 (assumed +Z)
const ape::Matrix34 kIdentity = {{1.0f, 0.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 1.0f, 0.0f},
                                 {0.0f, 0.0f, 0.0f, 1.0f}};   // 0x01164BD0

// Moves `from` towards `to` by at most `step`; true when it got there.
bool StepTowards(ape::Vec3& from, const ape::Vec3& to, float step)
{
    ape::Vec3 d = {to.x - from.x, to.y - from.y, to.z - from.z, 0.0f};
    float distance = d.x * d.x + d.y * d.y + d.z * d.z;
    if (distance > 1e-5f) {
        distance = std::sqrt(distance);
        const float inv = 1.0f / distance;
        d = {d.x * inv, d.y * inv, d.z * inv, 0.0f};
    }
    if (step < distance) {
        from = {from.x + d.x * step, from.y + d.y * step, from.z + d.z * step, from.pad};
        return false;
    }
    return true;
}
} // namespace

// @func 0x001D1170 SentryLightActor::SentryLightActor
SentryLightActor::SentryLightActor(const SentryLightActorInstanceDesc& desc)
    : GadgetActor(desc), spline(desc.spline), activationTrigger(desc.activationTrigger),
      speedOverrideForward(desc.speedForward), speedOverrideBackward(desc.speedBackward),
      waitOverrideForward(desc.waitForward), waitOverrideBackward(desc.waitBackward), patrolMode(desc.patrolMode),
      startStop(desc.startStop)
{
    homeFrame = kIdentity;
    aimFrame = kIdentity;
    linkOffset = kIdentity;
    lightFlags = (lightFlags & 0x09FFFFFFu) | kLight_On |
                 ((desc.flags & 0x80000000u) ? (kLight_StartReversed | kLight_Reverse) : 0u) |
                 ((desc.flags & 0x40000000u) ? kLight_HideActor : 0u);
    const auto* lightDef = static_cast<const SentryLightActorDef*>(def);
    if (!lightDef)
        return;

    light = EntityComponent14(this);
    gun = EntitySkin(this);
    if (light) {
        if (desc.halfAngle > 0.0f)
            LightSetHalfAngle(light, desc.halfAngle);
        if (desc.length > 0.0f)
            LightSetLength(light, desc.length);
    }
    for (const PatrolPoint& point : desc.patrol)
        patrol.PushBack(point);

    // The two parts: a bone of the object (with its parent) or a placed object.
    if (lightDef->field_190) {
        linkBone = GetBoneByName(lightDef->field_190);
        if (!linkBone)
            linkObject = EntityFindObject(this, lightDef->field_190);
        else
            linkParentBone = GetBone(linkBone->def->parent);
    }
    if (lightDef->field_194) {
        aimBone = GetBoneByName(lightDef->field_194);
        if (!aimBone)
            aimObject = EntityFindObject(this, lightDef->field_194);
        else
            aimParentBone = GetBone(aimBone->def->parent);
    }

    aimFrame = object ? object->GetWorld() : transform;
    if (aimBone)
        ape::world::Matrix34Mul(aimFrame, *aimBone->model, GetLocalTransform());
    else if (aimObject)
        aimFrame = aimObject->GetWorld();
    homeFrame = aimFrame;
    if (linkBone)
        ape::world::Matrix34Mul(linkOffset, *linkBone->model, GetLocalTransform());
    else if (linkObject)
        linkOffset = linkObject->GetWorld();
    Reset();
}

// @func 0x001D0F68 SentryLightActor::Reset
void SentryLightActor::Reset()
{
    aimFrame = homeFrame;
    patrolWait = 0.0f;
    splineParam = 0.0f;
    targetParam = 0.0f;
    aimTarget = kZero;
    patrolIndex = 0;
    tangent = kForward;
    patrolDirection = 1.0f;
    lightFlags = (lightFlags & ~kLight_Reverse) | ((lightFlags & kLight_StartReversed) ? kLight_Reverse : 0u);
    speed = 0.0f;
    if (gun) {
        static_cast<components::WeaponComponent*>(gun)->flags &= ~components::WeaponComponent::kFlag_FireOnce;
        SkinSetTarget(gun, nullptr);
    }
    if (light)
        LightSetAlert(light, false);
    alertOrigin = kZero;
    lockedTarget = kZero;
    alertGoal = kZero;
    alertTarget = nullptr;
    targetLocked = 0;
    if (spline && startStop >= 0 && uint32_t(startStop) < patrol.Count()) {
        const PatrolPoint& start = patrol[size_t(startStop)];
        splineParam = start.param;
        spline->Evaluate(start.param, aimTarget, tangent, false);
        PoseLight();
        AdvancePatrol(true);
    }
}

// @func 0x001D218C SentryLightActor::SetOn
void SentryLightActor::SetOn(bool on)
{
    if (((lightFlags & kLight_On) != 0) != on) {
        lightFlags = on ? (lightFlags | kLight_On) : (lightFlags & ~kLight_On);
        if (!on) {
            speed = 0.0f;
            if (gun) {
                static_cast<components::WeaponComponent*>(gun)->flags &= ~components::WeaponComponent::kFlag_FireOnce;
                SkinSetTarget(gun, nullptr);
            }
            if (light)
                LightSetAlert(light, false);
            alertOrigin = kZero;
            lockedTarget = kZero;
            alertGoal = kZero;
            alertTarget = nullptr;
            targetLocked = 0;
            if (animScript)
                animScript->SetStateAndUpdate(kState_Off);
        } else if (animScript) {
            animScript->SetStateAndUpdate(kState_On);
        }
    }
    const bool visible = (lightFlags & kLight_On) != 0;
    if (lightFlags & kLight_HideActor)
        SetVisible(visible, true, true, true);
    else if (light)
        light->SetVisible(visible, true);
}

// @func 0x001D3968 SentryLightActor::SetSpline
void SentryLightActor::SetSpline(ape::world::ApeSplineInstance* newSpline)
{
    if (!spline)
        return;
    if (!newSpline) {
        spline = nullptr;
        return;
    }
    const uint32_t count = spline->GetSplineDef()->m_spline.GetNumPoints() & 0x7FFF;
    if (count == (newSpline->GetSplineDef()->m_spline.GetNumPoints() & 0x7FFF)) {
        spline = newSpline;
        Reset();
    }
}

// @func 0x001D2370 SentryLightActor::Update
bool SentryLightActor::Update(float dt)
{
    if (!GadgetActor::Update(dt))
        return false;
    if (lightFlags & kLight_Locked)
        return true;

    // The activation trigger: on while occupied.
    if (!(lightFlags & kLight_SetUp)) {
        lightFlags |= kLight_SetUp;
        if (activationTrigger) {
            const bool occupied = TriggerOccupantCount(activationTrigger) != 0;
            lightFlags = occupied ? (lightFlags | kLight_TriggerOccupied) : (lightFlags & ~kLight_TriggerOccupied);
            SetOn(occupied);
        }
    }
    if (activationTrigger) {
        const bool wasOccupied = (lightFlags & kLight_TriggerOccupied) != 0;
        const bool occupied = TriggerOccupantCount(activationTrigger) != 0;
        lightFlags = occupied ? (lightFlags | kLight_TriggerOccupied) : (lightFlags & ~kLight_TriggerOccupied);
        if (occupied != wasOccupied) {
            SetOn(occupied);
            Reset();
        }
    }

    bool moved = aimBone || linkBone;
    bool posed = false;
    if (spline && (lightFlags & kLight_On) && patrolIndex < patrol.Count()) {
        const PatrolPoint& stop = patrol[patrolIndex];
        float newSpeed = 0.0f;
        if (patrolWait > 0.0f) {
            patrolWait = std::max(patrolWait - dt, 0.0f);
        } else {
            float base;
            if (!(lightFlags & kLight_Reverse))
                base = speedOverrideForward > 0.0f ? speedOverrideForward : stop.field_0C;
            else
                base = speedOverrideBackward > 0.0f ? speedOverrideBackward : stop.field_10;
            newSpeed = base * patrolDirection;
        }
        if (animScript) {
            if (speed == 0.0f && newSpeed != 0.0f)
                animScript->SetStateAndUpdate(kState_Moving);
            else if (speed != 0.0f && newSpeed == 0.0f)
                animScript->SetStateAndUpdate(kState_Stopped);
        }
        speed = newSpeed;
        if (newSpeed != 0.0f) {
            splineParam = std::clamp(newSpeed * dt + splineParam, 0.0f, 1.0f);
            moved = true;
        }
        // Reaching (or passing) the stop moves on to the next one.
        if (patrolWait <= 0.0f) {
            const float at = stop.param;
            const bool reached = splineParam == at || (patrolDirection > 0.0f && at < splineParam) ||
                                 (patrolDirection < 0.0f && splineParam < at);
            if (reached && AdvancePatrol(false))
                posed = true;
        }
    }
    if (!moved && !posed)
        return true;
    if (spline) {
        spline->Evaluate(splineParam, aimTarget, tangent, false);
        PoseLight();
    }
    return true;
}

// @func 0x001D2728 SentryLightActor::PostUpdate
bool SentryLightActor::PostUpdate(float dt)
{
    if (!ActorEntity::PostUpdate(dt))
        return false;
    if (!(lightFlags & kLight_On) || (lightFlags & kLight_Locked))
        return true;

    auto dropAlert = [this]() {
        if (gun) {
            static_cast<components::WeaponComponent*>(gun)->flags &= ~components::WeaponComponent::kFlag_FireOnce;
            SkinSetTarget(gun, nullptr);
        }
        if (light)
            LightSetAlert(light, false);
    };

    switch (targetLocked) {
    case 0: {
        // Watching: player 0 caught in the cone, visible and not disguised.
        Entity* player = PlayerEntity(0);
        if (!player || !light || !(player->flags & kEnt_Valid))
            return true;
        if (player->HasTypeBit(kTypeBit_Character)) {
            if (static_cast<ScriptedEntity*>(player)->IsDead() || objects::IsCharacterDisguised(player))
                return true;
        }
        if (!LightContains(light, player))
            return true;
        targetLocked = 1;
        alertTarget = player;
        alertOrigin = aimTarget;
        lockedTarget = aimTarget;
        alertGoal = {player->transform.translation.x, alertOrigin.y, player->transform.translation.z, 0.0f};
        if (gun) {
            Entity* aimAt = alertTarget->HasTypeBit(kTypeBit_Player) ? alertTarget : nullptr;
            static_cast<components::WeaponComponent*>(gun)->SetTarget(aimAt, true);
        }
        if (light)
            LightSetAlert(light, true);
        if (animScript)
            animScript->SetStateAndUpdate(kState_Alert);
        return true;
    }
    case 1: {
        // Following, as long as the target stays near where it was spotted.
        Entity* target = alertTarget;
        bool lost = !target || !(target->flags & kEnt_Valid);
        if (!lost && target->HasTypeBit(kTypeBit_Scripted) && static_cast<ScriptedEntity*>(target)->IsDead())
            lost = true;
        if (!lost) {
            const float dx = lockedTarget.x - alertOrigin.x;
            const float dz = lockedTarget.z - alertOrigin.z;
            float drift = dz * dz + dx * dx;
            if (drift > 1e-5f)
                drift = std::sqrt(drift);
            if (drift <= objects::g_sentryLightAlertFollowDistMax.Get()) {
                alertGoal = {target->transform.translation.x, alertOrigin.y, target->transform.translation.z, 0.0f};
                const float step = objects::g_sentryLightAlertOnTgtSpeed.Get() * dt;
                StepTowards(lockedTarget, alertGoal, step);
                if (gun)
                    static_cast<components::WeaponComponent*>(gun)->flags |= components::WeaponComponent::kFlag_FireOnce;
                return true;
            }
        }
        targetLocked = 2;
        dropAlert();
        if (animScript)
            animScript->SetStateAndUpdate(kState_AlertLost);
        return true;
    }
    case 2:
        // Easing back to the patrol aim.
        alertGoal = aimTarget;
        if (!StepTowards(lockedTarget, alertGoal, objects::g_sentryLightAlertCooldownTgtSpeed.Get() * dt))
            return true;
        dropAlert();
        alertOrigin = kZero;
        lockedTarget = kZero;
        alertGoal = kZero;
        alertTarget = nullptr;
        targetLocked = 0;
        return true;
    default:
        return true;
    }
}

// @func 0x001D1B18 SentryLightActorDef::Spawn
Entity* SentryLightActorDef::Spawn(EntityPlacement* placement)
{
    SentryLightActorInstanceDesc desc(InstanceName(placement), this);
    desc.timeOffset = 0.0f;
    desc.typeBits[1] |= 0x80000u;
    for (int i = 0; i < 7; ++i)
        desc.slotTimes[i] = slotSounds[i].duration;
    desc.typeBits[1] |= kTypeBit_SentryLight;
    placement->FillInstanceDesc(desc);
    auto* sentry = new SentryLightActor(desc);
    sentry->OnSpawn();
    return sentry;
}

namespace {

namespace params = sai_params;

// Movement types of the setting ("MovementType", 0x00F64A28).
constexpr uint32_t kMovementTypes[2] = {ape::NameHash("PingPong") /* PingPong */, ape::NameHash("Linear") /* Linear */};

// @func 0x001D2EA8 CreateSentryLight
// The deferred half of the association: the sentry light of
// the setting's definition at the point `objectName` names; the point's
// first child spline carries the patrol.
void CreateSentryLight(void* target, uint32_t objectName)
{
    auto* setting = static_cast<ape::setting::Setting*>(target);
    ape::world::ApeObj* place = ape::world::FindObject(objectName, ape::world::kObjType_PointInstance);
    if (!place) {
        ape::TempFormat("Cannot find the sentry light point instance (%s) to associate with Entity Sentry",
                        ape::TempHexString(objectName));
        return;
    }
    const char* defName = setting->Value(params::SentryLightEntityDef).str;
    if (!defName || !*defName)
        return;
    EntityDef* def = FindEntityDef(ape::HashNameNoCase(defName));
    if (!def) {
        ape::TempFormat("Cannot find entity def for the SentryLightSettingTag '%s'!\n", defName);
        return;
    }
    if (!(def->typeBits & kTypeBit_SentryLight)) {
        ape::TempFormat("Entity def found for the SentryLightSettingTag '%s' is not of type SentryLight!\n",
                        defName);
        return;
    }
    const auto* lightDef = static_cast<const SentryLightActorDef*>(def);

    SentryLightActorInstanceDesc desc(place->GetName(), def, nullptr, place->GetLocal(),
                                      ape::world::kWorldUnitScale, true, false);
    desc.timeOffset = 0.0f;
    desc.typeBits[1] |= 0x80000u;
    for (int i = 0; i < 7; ++i)
        desc.slotTimes[i] = lightDef->slotSounds[i].duration;
    desc.typeBits[1] |= kTypeBit_SentryLight;

    // The patrol spline is the point's first child, when it has points.
    ape::world::ApeObj* child = place->GetFirstChild();
    if (child && child->GetType() == ape::world::kObjType_SplineInstance) {
        auto* childSpline = static_cast<ape::world::ApeSplineInstance*>(child);
        if (childSpline->GetSplineDef() && (childSpline->GetSplineDef()->m_spline.GetNumPoints() & 0x7FFF) != 0)
            desc.spline = childSpline;
    }
    const char* triggerName = setting->Value(params::SentryActivationTrigger).str;
    if (triggerName && *triggerName) {
        if (Entity* trigger = FindEntity(ape::HashNameNoCase(triggerName)))
            desc.activationTrigger = trigger->HasTypeBit(kTypeBit_Trigger) ? trigger : nullptr;
    }
    if (desc.spline) {
        desc.halfAngle = setting->Value(params::SentryLightHalfAngle).f;
        desc.length = setting->Value(params::SentryLightLength).f;
        desc.speedForward = setting->Value(params::UniversalForwardMoveSpeed).f;
        desc.speedBackward = setting->Value(params::UniversalReverseMoveSpeed).f;
        desc.waitForward = setting->Value(params::UniversalForwardWaitTime).f;
        desc.waitBackward = setting->Value(params::UniversalReverseWaitTime).f;
        const uint32_t movement = setting->Value(params::MovementType).u;
        desc.patrolMode = 0;
        for (int i = 0; i < 2; ++i) {
            if (kMovementTypes[i] == movement) {
                desc.patrolMode = i;
                break;
            }
        }
        desc.startStop = setting->Value(params::StartSeqPointIndex).i - 1;
        desc.flags = (setting->Value(params::StartSeqReversed).b ? 0x80000000u : 0u) |
                     (setting->Value(params::SetInvisibleWhenDisabled).b ? 0x40000000u : 0u);
        for (uint32_t i = 0; i < 16; ++i) {
            const params::SentryLightPointParams& point = params::SentryLightPoints[i];
            if (!setting->Value(point.isEnabled).b)
                continue;
            SentryLightActor::AddPatrolPoint(&desc.patrol, desc.spline, i, setting->Value(point.splinePointIdx).i,
                                             setting->Value(point.forwardMoveSpeed).f,
                                             setting->Value(point.reverseMoveSpeed).f,
                                             setting->Value(point.forwardWaitTime).f,
                                             setting->Value(point.reverseWaitTime).f);
        }
    }
    new SentryLightActor(desc);
}

// The sentry light and teleporter settings reach their entities through the
// association hooks.
struct InstallAssociations {
    InstallAssociations()
    {
        g_saiAssociationHooks.sentryLight = &AssociateSentryLight;
        g_saiAssociationHooks.teleporter = &AssociateTeleporter;
    }
} s_installAssociations;

} // namespace

// @func 0x001D2CFC AssociateSentryLight
void AssociateSentryLight(ape::setting::Setting* setting, const char* objectName, bool reload)
{
    (void)reload;
    if (!objectName)
        return;
    using Callback = void (*)(void*, uint32_t);
    const Callback callback = &CreateSentryLight;
    QueueDeferredEvent(setting, ape::HashNameNoCase(objectName), reinterpret_cast<uintptr_t>(callback));
}

} // namespace entity
} // namespace sly

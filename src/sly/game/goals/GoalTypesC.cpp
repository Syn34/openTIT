// openTIT - Follow, health monitor and entity marker goals.
#include "sly/game/goals/GoalTypes.h"

#include "ape/anim/ApeAnimScript.h"
#include "ape/core/ApeString.h"
#include "ape/xml/ApeXml.h"
#include "sly/game/goals/GoalHooks.h"

#include <algorithm>
#include <cstdlib>
#include <cstdio>

namespace sly {
namespace goals {

namespace {

constexpr uint32_t kAttr_Target = ape::NameHash("Entity");
const float kZero[3] = {0.0f, 0.0f, 0.0f};

// The option attributes shared by the entity goals, highest bit first.
constexpr uint32_t kOptionAttrs[6] = {
    ape::NameHash("HideMarker"), ape::NameHash("HideMarkerFooter"), ape::NameHash("HideArrow"), 0x09DA53D5, 0x04656B91, 0x310F51B2,
};

uint32_t ReadOptions(ape::xml::XmlElement* xml, const uint32_t* attrs, int count, int topBit)
{
    uint32_t bits = 0;
    for (int i = 0; i < count; ++i) {
        bool value = false;
        xml->GetBool(attrs[i], &value, false);
        if (value)
            bits |= 1u << (topBit - i);
    }
    return bits;
}

void SetVec3(ape::Vec3& v, const float in[3])
{
    v.x = in[0];
    v.y = in[1];
    v.z = in[2];
}

// Follow hint script states.
constexpr uint32_t kFollow_StateWarnOn   = ape::NameHash("OnStartAlert");
constexpr uint32_t kFollow_StateWarnOff  = ape::NameHash("onStopAlert");
constexpr uint32_t kFollow_StateFar      = ape::NameHash("onEnterFailZone");
constexpr uint32_t kFollow_StateMid      = 0xAADA026B;
constexpr uint32_t kFollow_StateNear     = ape::NameHash("onEnterCompleteZone");

} // namespace

// ===========================================================================
// GoalFollow

// @func 0x0033162C GoalFollow::GoalFollow
GoalFollow::GoalFollow(const GoalDesc* desc, const float offsetIn[3], uint32_t targetName,
                       float minDistance, float maxDistance, float failAfter, float completeAfter,
                       uint32_t options)
    : Goal(desc)
{
    SetVec3(offset, offsetIn);
    target = targetName;
    minDistanceSq = minDistance * minDistance;
    maxDistanceSq = maxDistance * maxDistance;
    failTime = failAfter;
    completeTime = completeAfter;
    entity = nullptr;
    farTime = 0.0f;
    nearTime = 0.0f;
    followFlags = options;
    lastDistanceSq = -1.0f;
}

// @func 0x00331788 GoalFollow::~GoalFollow
// @func 0x00331A28 GoalFollow::~GoalFollow (deleting)
GoalFollow::~GoalFollow() = default;

// @func 0x00331A78 GoalFollow::Create
Goal* GoalFollow::Create(ape::xml::XmlElement* xml, const GoalDesc* desc)
{
    float offset[3];
    xml->GetVec3(ape::NameHash("MarkerOffset"), offset, kZero);
    uint32_t target = 0;
    xml->GetHash(ape::NameHash("FollowEntity"), &target, 0);
    float minDistance = 0.0f;
    float maxDistance = 0.0f;
    float failAfter = 0.0f;
    float completeAfter = -1.0f;
    xml->GetFloat(ape::NameHash("FollowRadius"), &minDistance, 0.0f);
    xml->GetFloat(ape::NameHash("WarnRadius"), &maxDistance, 0.0f);
    xml->GetFloat(ape::NameHash("failTime"), &failAfter, 0.0f);
    xml->GetFloat(ape::NameHash("CompletionTime"), &completeAfter, -1.0f);
    bool marker = false;
    xml->GetBool(ape::NameHash("ShowMarker"), &marker, false);
    bool unused = false;
    xml->GetBool(0x3B66FD69u, &unused, false);
    // NOTE: the order the six option bools land in bits 30-25 is assumed.
    uint32_t options = ReadOptions(xml, kOptionAttrs, 6, 30);
    if (marker)
        options |= kFollow_ShowMarker;
    return new GoalFollow(desc, offset, target, minDistance, maxDistance, failAfter, completeAfter,
                          options);
}

// @func 0x00331D90 GoalFollow::Update
uint8_t GoalFollow::Update(int player, const GameEvent& e)
{
    if (status != kGoal_Active)
        return Goal::Update(player, e);
    if (!entity)
        return kGoal_Complete;
    if (e.type != kEvent_06)
        return Goal::Update(player, e);

    if (!GoalEntityAlive(entity)) {
        SetStatus(kGoal_Failed, false);
        return Goal::Update(player, e);
    }
    void* character = PlayerCharacter(player);
    if (!character)
        return Goal::Update(player, e);
    if (!GoalEntityAlive(character)) {
        SetStatus(kGoal_Failed, false);
        return Goal::Update(player, e);
    }

    float a[3];
    float b[3];
    EntityPosition(entity, a);
    EntityPosition(character, b);
    const float dx = a[0] - b[0];
    const float dy = a[1] - b[1];
    const float dz = a[2] - b[2];
    const float distSq = dz * dz + dx * dx + dy * dy;
    const bool far = distSq > maxDistanceSq;
    const bool mid = distSq > minDistanceSq && distSq <= maxDistanceSq;
    const bool near = distSq <= minDistanceSq;

    if (lastDistanceSq != distSq) {
        bool wasFar = false;
        bool wasMid = false;
        bool wasNear = false;
        if (lastDistanceSq >= 0.0f) {
            wasFar = lastDistanceSq > maxDistanceSq;
            wasMid = lastDistanceSq > minDistanceSq && lastDistanceSq <= maxDistanceSq;
            wasNear = lastDistanceSq <= minDistanceSq;
        }
        // Out of the inner range: warn on the HUD and in the hint script.
        const bool warn = mid || far;
        if (warn != ((followFlags & kFollow_TooFar) != 0)) {
            HudSetFollowWarning(warn);
            followFlags = warn ? (followFlags | kFollow_TooFar) : (followFlags & ~kFollow_TooFar);
            if (hintScript)
                hintScript->SetStateAndUpdate(warn ? kFollow_StateWarnOn : kFollow_StateWarnOff);
        }
        if (far && !wasFar) {
            if (hintScript)
                hintScript->SetStateAndUpdate(kFollow_StateFar);
        } else if (mid && !wasMid) {
            if (hintScript)
                hintScript->SetStateAndUpdate(kFollow_StateMid);
        } else if (near && !wasNear && hintScript) {
            hintScript->SetStateAndUpdate(kFollow_StateNear);
        }
        lastDistanceSq = distSq;
    }

    if (near) {
        farTime = 0.0f;
        nearTime += e.arg0Float;
    } else if (far) {
        nearTime = 0.0f;
        farTime += e.arg0Float;
    }
    if (failTime >= 0.0f && failTime < farTime) {
        SetStatus(kGoal_Failed, false);
        return kGoal_Failed;
    }
    // NOTE: byte +0x10 (the group repeat count) gates the timed completion.
    if (repeatCount == 0 || completeTime <= 0.0f)
        return kGoal_Complete;
    if (completeTime <= nearTime) {
        SetStatus(kGoal_Complete, false);
        return kGoal_Complete;
    }
    return Goal::Update(player, e);
}

// @func 0x00332330 GoalFollow::ResetHints
void GoalFollow::ResetHints(bool stopHintScript)
{
    farTime = 0.0f;
    nearTime = 0.0f;
    if (entity) {
        JobOwnerUntarget(job, GoalEntityName(entity));
        GoalEntityRelease(entity);
        entity = nullptr;
    }
    Goal::ResetHints(stopHintScript);
}

// @func 0x003323EC GoalFollow::ReapplyHints
void GoalFollow::ReapplyHints(Goal* owner)
{
    Goal::ReapplyHints(owner);
    if (status != kGoal_Active)
        return;
    ResetHints(false);
    if (!entity && target != 0) {
        entity = GoalFindEntity(target);
        if (entity)
            GoalEntityAddRef(entity);
    }
}

// @func 0x00332490 GoalFollow::CollectMarkers
void GoalFollow::CollectMarkers(GoalMarkerList* list)
{
    if (status == kGoal_Active && entity && (followFlags & kFollow_ShowMarker))
        GoalAddEntityMarker(list, entity, offset, 7, 0,
                            ((followFlags >> 2) & 0x1F800000u) | (GoalMarkerBits(*this) >> 1))
            .radarPathWidth = 1.0f;
}

// @func 0x00332624 GoalFollow::SetStatus
void GoalFollow::SetStatus(uint8_t newStatus, bool force)
{
    if ((force || newStatus != status) && newStatus != kGoal_Active)
        ResetHints(false);
    if (newStatus == kGoal_Active) {
        followFlags &= ~kFollow_TooFar;
    } else if (followFlags & kFollow_TooFar) {
        HudSetFollowWarning(false);
        followFlags &= ~kFollow_TooFar;
        if (hintScript)
            hintScript->SetStateAndUpdate(kFollow_StateWarnOff);
    }
    Goal::SetStatus(newStatus, force);
}

// ===========================================================================
// GoalHealthMonitor

// @func 0x0033273C GoalHealthMonitor::GoalHealthMonitor
GoalHealthMonitor::GoalHealthMonitor(const GoalDesc* desc, const ape::ApeTArray<float>& list,
                                     uint32_t targetName, bool isPercent)
    : Goal(desc), thresholds(4)
{
    entity = nullptr;
    lastHealth = 0.0f;
    target = targetName;
    percent = isPercent;
    for (float value : list)
        thresholds.PushBack(value);
}

// @func 0x00332DF4 CompareThresholds
// Sort order of the thresholds: highest first (the console's qsort callback).
static int CompareThresholds(const void* a, const void* b)
{
    const float x = *static_cast<const float*>(a);
    const float y = *static_cast<const float*>(b);
    if (x < y)
        return 1;
    if (y < x)
        return -1;
    return 0;
}

// @func 0x00332898 GoalHealthMonitor::Create
Goal* GoalHealthMonitor::Create(ape::xml::XmlElement* xml, const GoalDesc* desc)
{
    ape::ApeTArray<float> list(4);
    uint32_t target = 0;
    bool percent = false;
    xml->GetHash(kAttr_Target, &target, 0);
    xml->GetBool(0x4FCD42D9u, &percent, false);
    for (ape::xml::XmlElement* child = xml->FirstChildElement(); child;
         child = child->NextSiblingElement()) {
        if (child->GetNameHash() != ape::NameHash("Threshold"))
            continue;
        float value = 0.0f;
        child->GetFloat(ape::NameHash("HealthValue"), &value, 0.0f);
        list.PushBack(value);
    }
    std::qsort(list.Data(), list.Count(), sizeof(float), CompareThresholds);
    return new GoalHealthMonitor(desc, list, target, percent);
}

// @func 0x00332AA8 GoalHealthMonitor::Update
uint8_t GoalHealthMonitor::Update(int player, const GameEvent& e)
{
    if (status != kGoal_Active)
        return Goal::Update(player, e);
    if (entity && GoalEntityAlive(entity) && e.type == kEvent_06) {
        float health = GoalEntityHealth(entity);
        float last = lastHealth;
        if (health < last) {
            const float maxHealth = GoalEntityMaxHealth(entity);
            if (percent && maxHealth > 0.0f) {
                last /= maxHealth;
                health /= maxHealth;
            }
            for (uint32_t i = 0; i < thresholds.Count(); ++i) {
                const float t = thresholds[i];
                if (t <= last && health <= t) {
                    if (hintScript) {
                        char state[32];
                        std::snprintf(state, sizeof(state), "Threshold%i_Passed", int(i + 1));
                        hintScript->SetStateAndUpdate(ape::HashNameNoCase(state));
                    }
                    break;
                }
            }
        }
        // NOTE: with `percent` the console stores the normalised value.
        lastHealth = health;
    }
    return kGoal_Complete;
}

// @func 0x00332C00 GoalHealthMonitor::ResetHints
void GoalHealthMonitor::ResetHints(bool stopHintScript)
{
    lastHealth = 0.0f;
    if (entity) {
        GoalEntityRelease(entity);
        entity = nullptr;
    }
    Goal::ResetHints(stopHintScript);
}

// @func 0x00332C84 GoalHealthMonitor::ReapplyHints
void GoalHealthMonitor::ReapplyHints(Goal* owner)
{
    Goal::ReapplyHints(owner);
    if (status != kGoal_Active)
        return;
    ResetHints(false);
    if (entity || target == 0)
        return;
    void* found = GoalFindEntity(target);
    if (found && GoalEntityIsActor(found)) {
        entity = found;
        lastHealth = GoalEntityHealth(found);
        GoalEntityAddRef(found);
    }
}

// @func 0x00332D58 GoalHealthMonitor::SetStatus
void GoalHealthMonitor::SetStatus(uint8_t newStatus, bool force)
{
    if ((force || newStatus != status) && newStatus != kGoal_Active)
        ResetHints(false);
    Goal::SetStatus(newStatus, force);
}

// ===========================================================================
// GoalMarkEntity

// @func 0x00332E28 GoalMarkEntity::GoalMarkEntity
GoalMarkEntity::GoalMarkEntity(const GoalDesc* desc, uint32_t targetName, const float offsetIn[3],
                               uint32_t options, uint32_t value)
    : Goal(desc)
{
    SetVec3(offset, offsetIn);
    target = targetName;
    field_A10 = value;
    entity = nullptr;
    countsForGroup = false;
    markFlags = options;
}

// @func 0x00332F44 GoalMarkEntity::~GoalMarkEntity
// @func 0x003331E4 GoalMarkEntity::~GoalMarkEntity (deleting)
GoalMarkEntity::~GoalMarkEntity() = default;

// @func 0x0033322C GoalMarkEntity::Create
Goal* GoalMarkEntity::Create(ape::xml::XmlElement* xml, const GoalDesc* desc)
{
    uint32_t target = 0;
    xml->GetHash(kAttr_Target, &target, 0);
    float offset[3];
    xml->GetVec3(ape::NameHash("offset"), offset, kZero);
    bool unused = false;
    xml->GetBool(0x3B66FD69u, &unused, false);
    // NOTE: assumed bit order: the shared options in bits 31-26, then the
    // goal's own 0x37785A87 in bit 25 (the only bit it tests).
    static const uint32_t kAttrs[7] = {
        ape::NameHash("HideMarker"), ape::NameHash("HideMarkerFooter"), ape::NameHash("HideArrow"), 0x09DA53D5, 0x04656B91, 0x310F51B2, 0x37785A87,
    };
    uint32_t value = 0;
    xml->GetHash(ape::NameHash("MarkerDef"), &value, 0);
    const uint32_t options = ReadOptions(xml, kAttrs, 7, 31);
    return new GoalMarkEntity(desc, target, offset, options, value);
}

// @func 0x00333478 GoalMarkEntity::Update
uint8_t GoalMarkEntity::Update(int player, const GameEvent& e)
{
    if (status == kGoal_Active)
        return kGoal_Complete;
    return Goal::Update(player, e);
}

// @func 0x003334C8 GoalMarkEntity::ResetHints
void GoalMarkEntity::ResetHints(bool stopHintScript)
{
    if (entity) {
        JobOwnerUntarget(job, GoalEntityName(entity));
        GoalEntityRelease(entity);
        entity = nullptr;
    }
    Goal::ResetHints(stopHintScript);
}

// @func 0x00333578 GoalMarkEntity::ReapplyHints
void GoalMarkEntity::ReapplyHints(Goal* owner)
{
    Goal::ReapplyHints(owner);
    if (status != kGoal_Active)
        return;
    ResetHints(false);
    if (!entity && target != 0) {
        entity = GoalFindEntity(target);
        if (entity)
            GoalEntityAddRef(entity);
    }
}

// @func 0x0033361C GoalMarkEntity::CollectMarkers
void GoalMarkEntity::CollectMarkers(GoalMarkerList* list)
{
    if (status != kGoal_Active || !entity)
        return;
    if ((markFlags & kMark_HideWhileTargeted) && GoalEntityMarkerSuppressed(entity))
        return;
    if (GoalEntityAllowsMarker(entity))
        GoalAddEntityMarker(list, entity, offset, 1, field_A10,
                            ((markFlags >> 3) & 0x1F800000u) | (GoalMarkerBits(*this) >> 1))
            .radarPathWidth = 1.0f;
}

// @func 0x0033380C GoalMarkEntity::SetStatus
void GoalMarkEntity::SetStatus(uint8_t newStatus, bool force)
{
    const bool changed = force || newStatus != status;
    if (changed && newStatus != kGoal_Active)
        ResetHints(false);
    Goal::SetStatus(newStatus, force);
    if (changed && newStatus == kGoal_Active && !entity)
        ReapplyHints(nullptr);
}

} // namespace goals
} // namespace sly

namespace sly {
namespace goals {

// ===========================================================================
// GoalOperationMousetrap

namespace {
constexpr uint32_t kMousetrapListenerGroup = ape::NameHash("GoalOperationMouseTrap");
} // namespace

// @func 0x00334304 GoalOperationMousetrap::~GoalOperationMousetrap
// @func 0x003343D0 GoalOperationMousetrap::~GoalOperationMousetrap (deleting)
GoalOperationMousetrap::~GoalOperationMousetrap()
{
    Stop();
}

// @func 0x00333BC8 GoalOperationMousetrap::SetPhase
void GoalOperationMousetrap::SetPhase(int32_t newPhase, bool force)
{
    if (newPhase == phase && !force)
        return;
    auto setTargeted = [this](void* entity, bool on) {
        if (on)
            JobOwnerAddTarget(job, entity);
        else
            JobOwnerRemoveTarget(job, entity);
    };
    switch (newPhase) {
    case kPhase_None:
    case kPhase_SetB:
        for (void* entity : entitiesB)
            setTargeted(entity, newPhase == kPhase_SetB);
        for (void* entity : entitiesA)
            setTargeted(entity, false);
        if (helper)
            setTargeted(helper, false);
        break;
    case kPhase_SetA:
        for (void* entity : entitiesB)
            setTargeted(entity, false);
        for (void* entity : entitiesA)
            setTargeted(entity, true);
        if (helper)
            setTargeted(helper, false);
        break;
    case kPhase_Helper:
        if (!helper)
            break;
        for (void* entity : entitiesB)
            setTargeted(entity, false);
        for (void* entity : entitiesA)
            setTargeted(entity, false);
        setTargeted(helper, true);
        break;
    default:
        break;
    }
    phase = newPhase;
}

// @func 0x00334114 GoalOperationMousetrap::Stop
void GoalOperationMousetrap::Stop()
{
    if (!started)
        return;
    SetPhase(kPhase_None, true);
    for (void* entity : entitiesA) {
        JobOwnerRemoveTarget(job, entity);
        GoalEntityRelease(entity);
    }
    entitiesA.Clear();
    for (void* entity : entitiesB) {
        JobOwnerRemoveTarget(job, entity);
        GoalEntityRelease(entity);
    }
    entitiesB.Clear();
    if (helper) {
        JobOwnerRemoveTarget(job, helper);
        GoalEntityRelease(helper);
        helper = nullptr;
    }
    GoalStopListening(this);
    started = false;
}

// @func 0x00334954 GoalOperationMousetrap::SpawnHelper
void GoalOperationMousetrap::SpawnHelper()
{
    if (helper)
        return;
    helper = SpawnMousetrapHelper();
    if (helper)
        GoalEntityAddRef(helper);
}

// @func 0x00334B74 GoalOperationMousetrap::Start
void GoalOperationMousetrap::Start()
{
    if (started)
        return;
    for (uint32_t name : namesA) {
        if (void* entity = GoalFindEntity(name)) {
            GoalEntityAddRef(entity);
            entitiesA.PushBack(entity);
        }
    }
    for (uint32_t name : namesB) {
        if (void* entity = GoalFindEntity(name)) {
            GoalEntityAddRef(entity);
            entitiesB.PushBack(entity);
        }
    }
    SpawnHelper();
    GoalListenTo(this, kMousetrapListenerGroup);
    wantSetA = true;
    SetPhase(kPhase_SetA, true);
    started = true;
}

// @func 0x00334D88 GoalOperationMousetrap::Tick
void GoalOperationMousetrap::Tick()
{
    if (!started)
        Start();

    switch (phase) {
    case kPhase_SetB:
        if (wantSetA)
            SetPhase(kPhase_SetA, false);
        break;
    case kPhase_SetA:
        if (!wantSetA)
            SetPhase(kPhase_SetB, false);
        break;
    case kPhase_Helper:
        // The helper was picked up (or is gone): back to the normal sets.
        if (!helper || !GoalEntityAlive(helper) || GoalEntityParent(helper))
            SetPhase(wantSetA ? kPhase_SetA : kPhase_SetB, false);
        break;
    default:
        break;
    }

    if (helper && !GoalEntityAlive(helper)) {
        JobOwnerRemoveTarget(job, helper);
        GoalEntityRelease(helper);
        helper = nullptr;
        SpawnHelper();
        SetPhase(kPhase_Helper, false);
    }

    // Drop dead entities; the goal completes once the second set is empty.
    for (uint32_t i = 0; i < entitiesA.Count(); ++i) {
        void* entity = entitiesA[i];
        if (GoalEntityAlive(entity))
            continue;
        JobOwnerRemoveTarget(job, entity);
        GoalEntityRelease(entity);
        entitiesA.RemoveAtSwap(i--);
    }
    bool allGone = true;
    for (uint32_t i = 0; i < entitiesB.Count(); ++i) {
        void* entity = entitiesB[i];
        if (GoalEntityAlive(entity)) {
            allGone = false;
            continue;
        }
        JobOwnerRemoveTarget(job, entity);
        GoalEntityRelease(entity);
        entitiesB.RemoveAtSwap(i--);
    }
    if (allGone)
        SetStatus(kGoal_Complete, false);
}

// @func 0x00335174 GoalOperationMousetrap::Update
uint8_t GoalOperationMousetrap::Update(int player, const GameEvent& e)
{
    if (status == kGoal_Active) {
        Tick();
        return status;
    }
    return GoalGroup::Update(player, e);
}

// @func 0x003351D0 GoalOperationMousetrap::HandleMessage
void GoalOperationMousetrap::HandleMessage(const GoalMessage& msg)
{
    if (msg.id == kMsg_TargetSetA)
        wantSetA = true;
    else if (msg.id == kMsg_TargetSetB)
        wantSetA = false;
}

// @func 0x0033521C GoalOperationMousetrap::ResetHints
void GoalOperationMousetrap::ResetHints(bool stopHintScript)
{
    (void)stopHintScript;   // the console always passes false on
    GoalGroup::ResetHints(false);
    Stop();
}

// @func 0x00335258 GoalOperationMousetrap::SetStatus
void GoalOperationMousetrap::SetStatus(uint8_t newStatus, bool force)
{
    GoalGroup::SetStatus(newStatus, force);
    if (newStatus != kGoal_Active || force)
        Stop();
}

} // namespace goals
} // namespace sly

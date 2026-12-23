// openTIT - The radar component (see RadarComponent.h).
#include "sly/components/RadarComponent.h"
#include "ape/core/ApeString.h"

#include "sly/components/ComponentHooks.h"
#include "sly/components/ComponentTuning.h"
#include "sly/entity/EntityDef.h"
#include "sly/game/AudioSystem.h"
#include "sly/game/GamePlayer.h"
#include "sly/game/LevelParams.h"
#include "sly/game/SlyGame.h"
#include "sly/game/hud/HudManager.h"
#include "sly/game/hud/HudType8000.h"
#include "sly/levels/ai/AIHooks.h"
#include "sly/components/Binocucom.h"
#include "sly/entity/Awards.h"
#include "sly/entity/Character.h"
#include "sly/game/goals/JobManager.h"
#include "sly/game/hud/HudHooks.h"

#include "ape/anim/ApeAnimScript.h"
#include "ape/anim/ApeAnimScriptVars.h"
#include "ape/world/ApeDefTypes.h"
#include "ape/world/ApeInstances.h"
#include "ape/world/ApeObj.h"

#include "sly/game/FxManager.h"
#include "sly/objects/TriggerTypes.h"
#include "sly/objects/EntityPlacements.h"
#include "sly/game/ObjectHelpers.h"
#include "ape/level/ApeGui.h"
#include "sly/tuning/GameTuning.h"
#include "sly/game/GameMath.h"
#include "ape/math/ApeMatrixOps.h"
#include "ape/sys/ApeGeometry.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <limits>
#include <vector>

namespace sly {
namespace components {

namespace {

// Sound played when the radar activates (bank 0x0224F156).
constexpr uint32_t kSound_Activate = 0xBEC875BEu;
constexpr uint32_t kSoundBank_Activate = ape::NameHash("SFX_Global_UI");

// Point instances marking the level exit.
constexpr uint32_t kPoint_ExitStart = 0x36A46DA8u;
constexpr uint32_t kPoint_ExitEnd = 0x4C3087AFu;

// States of the activation script. NOTE: names unknown; named after their use.
constexpr uint32_t kScriptState_Active = ape::NameHash("onActive");  // lasts activeDuration
constexpr uint32_t kScriptState_Refresh = ape::NameHash("onRefresh");  // lasts refreshDuration
constexpr uint32_t kScriptState_Timeout = ape::NameHash("onDeactive");  // the duration ran out
constexpr uint32_t kScriptState_Stop = ape::NameHash("stop");

// Script variables: the sweep geometry and its "scale".
constexpr uint32_t kVar_Sweep = ape::NameHash("Player_Compass");
constexpr uint32_t kVar_Scale = ape::NameHash("scale");

// HUD counters the radar shows (the coin counter name is 0x00F64CDC, the
// treasure status element 0x00F64CCC).
constexpr uint32_t kHud_CoinCounter = ape::NameHash("CoinCounter");
constexpr uint32_t kHud_TreasureStatus = ape::NameHash("Ticker");

// Marker flag bits (GoalMarker::flags78).
// Entity type bits: job triggers (type 0x1E) and characters (word 0 bit 3).
constexpr uint32_t kEntityType_JobTrigger = 0x1Eu;
constexpr uint32_t kEntityTypeBit_Character = 0x8u;

// The "Compass" trophy, for activating the radar AwardNumActivate times.
constexpr uint32_t kAward_Compass = ape::NameHash("Compass");

// Display option (GameSettings::flags bit 25) that shows the follow element.
constexpr uint32_t kSettings_FollowElement = 0x02000000u;

// Tint of the counter texts (0x01164CA4, transparent black).
const uint8_t kNoTint[4] = {0, 0, 0, 0};

// An element in its update (2) or idle (3) state only holds longer.
bool IsUpdatingOrIdle(const hud::HudObject* element)
{
    const uint32_t state = element->animState >> 1;
    return state == 2 || state == 3;
}

// Colour name of the level exit marker.
constexpr uint32_t kColor_Safehouse = ape::NameHash("Safehouse");

// Guide script states.
constexpr uint32_t kGuideState_Activate = ape::NameHash("OnActivate");
constexpr uint32_t kGuideState_Deactivate = 0x63663B93u;  // NOTE: name unknown, the guide leaves

// Guide flight modes (guideMode).
constexpr uint32_t kGuide_ToSpline = 0;
constexpr uint32_t kGuide_OnSpline = 1;
constexpr float kGuideEpsilon = 1e-5f;

const ape::Vec3 kZeroVec = {0.0f, 0.0f, 0.0f, 0.0f};  // 0x01164B40
const ape::Vec3 kUnitX = {1.0f, 0.0f, 0.0f, 0.0f};    // 0x01164B50
const ape::Vec3 kUpVec = {0.0f, 1.0f, 0.0f, 0.0f};    // 0x01164B60

constexpr uint32_t kMarker_UsePath = 1u << 22;   // the marker asks for a nav path
constexpr uint32_t kMarker_Safe = 0x04000000u;     // NOTE: bit 26, meaning unknown
constexpr uint32_t kMarker_DefaultFlags = 0x80000000u;
constexpr uint32_t kMarker_KeptBits = 0x001FFFFFu;

// p * m (row vectors, translation included).
ape::Vec3 TransformPoint(const ape::Vec3& p, const ape::Matrix34& m)
{
    return {p.x * m.xAxis.x + p.y * m.yAxis.x + p.z * m.zAxis.x + m.translation.x,
            p.x * m.xAxis.y + p.y * m.yAxis.y + p.z * m.zAxis.y + m.translation.y,
            p.x * m.xAxis.z + p.y * m.yAxis.z + p.z * m.zAxis.z + m.translation.z, 0.0f};
}

uint32_t ScriptStateOf(const ape::ApeAnimScriptInstance* instance)
{
    const ape::ApeAnimScriptState* state = instance ? instance->GetState() : nullptr;
    return state ? state->GetNameHash() : 0;
}

void ShowCounter(uint32_t name)
{
    if (hud::HudObject* element = hud::Find(name))
        element->Show(false, true, false);
}

void SetCounterSuppressed(uint32_t name, bool suppressed)
{
    hud::HudObject* element = hud::Find(name);
    if (!element)
        return;
    hud::RefreshElement(element);
    hud::SetSuppressed(element, suppressed);
}

} // namespace

RadarComponent* EntityRadar(const entity::Entity* entity)
{
    return entity ? static_cast<RadarComponent*>(entity::EntityTargeting(entity)) : nullptr;
}

// @func 0x0025AAE0 RadarComponent::RadarComponent
RadarComponent::RadarComponent(const RadarComponentDesc* desc)
    : EntityComponent(desc),
      initScript(desc->initScript),
      activateScript(desc->onActivateScript),
      compassScale(desc->compassScale),
      hash8E8(desc->hash4C),
      activeDuration(desc->activeDuration),
      refreshDuration(desc->refreshDuration)
{
    markerTypes.Init(desc->markerTypes.Count(), nullptr, false);
    defs.Init(desc->defs.Count(), nullptr, false);
    paths.Init(desc->defs.Count(), nullptr, false);
    jobTriggers.Init(16, nullptr, false);
    for (goals::GoalMarker& marker : markers) {
        marker.flags78 = (marker.flags78 & kMarker_KeptBits) | kMarker_DefaultFlags;
        marker.field_7C = 1.0f;
    }
    activateSound = audio::CreateSoundName(kSound_Activate, kSoundBank_Activate);
    ignoreEntities = desc->ignoreEntities != 0;

    for (uint32_t type : desc->markerTypes)
        markerTypes.PushBack(type);

    // The sweep geometry; without it the definition list stays empty.
    if (ape::world::ApeObj* geometry = MarkerGeometry(desc->hash44)) {
        sweep = geometry;
        for (const RadarDefEntry& entry : desc->defs)
            defs.PushBack(entry);
    }

    // The level's radar options for the owner's player.
    const uint8_t* options = nullptr;
    if (g_game && g_game->levelParams && owner && static_cast<int8_t>(owner->flags >> 24) != -1) {
        const auto& radar = g_game->levelParams->radar;
        const uint32_t slot = static_cast<uint32_t>(static_cast<int8_t>(owner->flags >> 24));
        if (slot < radar.size())
            options = reinterpret_cast<const uint8_t*>(radar[slot].flags);
    }
    showOption0 = options ? options[0] != 0 : true;
    showOption1 = options ? options[1] != 0 : true;
    showGoals = options ? options[2] != 0 : false;
    showOption3 = options ? options[3] != 0 : false;

    // The guide entity.
    if (desc->hash50 != 0) {
        if (entity::EntityDef* def = entity::FindEntityDef(desc->hash50)) {
            entity::EntityPlacement placement(nullptr, def);
            guide = entity::SpawnFromDef(def, placement);
        }
    }

    exitStart = FindPointInstance(kPoint_ExitStart);
    exitEnd = FindPointInstance(kPoint_ExitEnd);
    RunScript(initScript, true);
    HideAll();
    InitExit();
}

// @func 0x0029A108 RadarComponent::~RadarComponent
// @func 0x0029A3C0 RadarComponent::~RadarComponent (deleting)
RadarComponent::~RadarComponent()
{
    audio::SoundNameRelease(activateSound);
    activateSound = nullptr;
    if (sweep) {
        sweep->Release();
        sweep = nullptr;
    }
    if (script) {
        script->SetRemoveWhenFinished(true);
        script = nullptr;
    }
    if (guide && (guide->flags & entity::kEnt_Alive) != 0) {
        guide->Release(true);
        guide = nullptr;
    }
    for (RadarPath* path : paths)
        DestroyPath(path);
    paths.Release();
    defs.Release();
    jobTriggers.Release();
    levels::ai::NavPointRelease(exitNavPoint);
    exitNavPoint = nullptr;
}

// @func 0x0025A8A8 RadarComponent::RunScript
ape::ApeAnimScriptInstance* RadarComponent::RunScript(uint32_t scriptHash, bool removeWhenFinished)
{
    if (scriptHash == 0)
        return nullptr;
    ape::ApeAnimScriptLibrary* library = ape::ApeAnimScriptLibrary::Get(0);
    if (!library)
        return nullptr;
    ape::ApeAnimScript* source = library->FindScript(scriptHash);
    if (!source)
        return nullptr;
    auto* instance = new ape::ApeAnimScriptInstance(source);
    ape::ApeAnimScriptVar* var = instance->FindVar(kVar_Sweep);
    if (var && var->GetType() == ape::AnimScriptVarType::Object)
        static_cast<ape::ApeAnimScriptObjectVar*>(var)->SetSceneObject(sweep);
    instance->SetRemoveWhenFinished(removeWhenFinished);
    ape::ApeAnimScriptInstance::Register(instance);
    instance->Update(1.0f / 60.0f);
    return instance;
}

// @func 0x0025A690 RadarComponent::HideAll
void RadarComponent::HideAll()
{
    if (sweep)
        sweep->SetVisible(false, true);
    if (guide)
        guide->SetVisible(false, true, true, true);
    for (RadarPath* path : paths) {
        if (!path)
            continue;
        if (path->guide) {
            path->guide->SetVisible(false, false, true, true);
            RadarGuideHide(path->guide);
        }
        for (RadarPath::Piece& piece : path->pieces)
            if (piece.object)
                piece.object->SetVisible(false, true);
    }
}

// @func 0x0025A55C RadarComponent::InitExit
void RadarComponent::InitExit()
{
    hasExitNavPoint = false;
    hasExit = false;
    if (!exitStart || !exitEnd)
        return;
    hasExit = true;
    exitPosition = PointInstanceTransform(exitEnd).translation;
    levels::ai::NavPointRelease(exitNavPoint);
    exitNavPoint = levels::ai::NavCreatePoint(exitPosition, levels::ai::NavQuery{});
    hasExitNavPoint = levels::ai::NavPointIsValid(exitNavPoint);
}

// @func 0x00299F74 RadarComponent::DestroyPath
void RadarComponent::DestroyPath(RadarPath* path)
{
    if (!path)
        return;
    if (path->target && path->target->interactionCount > 0)
        path->target->Release(false);
    if (path->guide && (path->guide->flags & entity::kEnt_Alive) != 0)
        path->guide->Release(true);
    for (RadarPath::Piece& piece : path->pieces) {
        if (piece.object) {
            piece.object->Release();
            piece.object = nullptr;
        }
        piece.part = nullptr;
    }
    path->pieces.Release();
    for (levels::ai::NavAgent*& agent : path->navAgent) {
        levels::ai::NavAgentDestroy(agent);
        agent = nullptr;
    }
    delete path;
}

// @func 0x0029998C RadarComponent::PathMatches
bool RadarComponent::PathMatches(const RadarPath* path, const goals::GoalMarker& marker)
{
    const bool sameSource = (marker.entity && marker.entity == path->target) ||
                            (marker.spline && marker.spline == path->spline) ||
                            (marker.point && marker.point == path->point);
    if (!sameSource)
        return false;
    if (path->guide && marker.field_28 != 0) {
        const entity::EntityDef* def = path->guide->def;
        if ((def ? def->nameHash : 0) != marker.field_28)
            return false;
    }
    // Marker flag bits 24-27 against path flag bits 26-29.
    for (int bit = 0; bit < 4; ++bit)
        if (((marker.flags78 >> (24 + bit)) & 1u) != ((path->flags >> (26 + bit)) & 1u))
            return false;
    return true;
}

// @func 0x0029A420 RadarComponent::Activate
void RadarComponent::Activate(bool activate)
{
    if (!activate) {
        if (script)
            script->SetStateAndUpdate(kScriptState_Timeout);
        refreshPending = false;
        stopping = true;
        return;
    }
    refreshPending = false;
    stopping = false;
    running = true;
    if (script && ScriptStateOf(script) == kScriptState_Active) {
        script->SetStateAndUpdate(kScriptState_Refresh);
    } else {
        if (script) {
            levels::ai::ReleaseAnimScript(script);
            script = nullptr;
        }
        script = RunScript(activateScript, false);
    }
    if (!script)
        return;
    ape::ApeAnimScriptVar* var = script->FindVar(kVar_Scale);
    if (var && var->GetType() == ape::AnimScriptVarType::Vec3)
        static_cast<ape::ApeAnimScriptVec3Var*>(var)->SetVec3({compassScale, 1.0f, compassScale, 0.0f});
}

// @func 0x0029A598 RadarComponent::RestartGuide
// The guide starts at the owner and flies to the closest point of the goal
// spline (or follows the spline right away when the owner is on it). A new
// start is refused while the input wait time of the last one runs.
void RadarComponent::RestartGuide()
{
    if (!guideSpline) {
        guideAlpha = 0.0f;
        return;
    }
    if (guideCooldown > 0.0f)
        return;
    if (guide) {
        if (game::FxManager* fx = game::GetFxManager())
            fx->KillEffectsOn(guide->object);
        guide->SetScriptState(kGuideState_Activate);
    }

    // The owner's visual centre (its world bounds) when it has an object.
    ape::Vec3 start = owner->Position();
    if (owner->object) {
        const auto& bounds = owner->object->m_worldBounds;
        start = {bounds.x, bounds.y, bounds.z, 0.0f};
    }
    guideParam = guideSpline->FindClosestParam(start, nullptr, nullptr);
    guidePosition = start;

    ape::Vec3 onSpline = kZeroVec;
    ape::Vec3 tangent = kZeroVec;
    guideSpline->Evaluate(guideParam, onSpline, tangent, false);
    ape::Vec3 offset;
    ape::Vec3Sub(offset, onSpline, start);
    if (ape::Vec3LengthSq(offset) > kGuideEpsilon) {
        // Fly over to the spline first.
        guideTarget = onSpline;
        guideMode = kGuide_ToSpline;
        guideDirection = tangent;
        guidePosition = start;
    } else {
        StartSplineFlight();
    }
    guideAlpha = 1.0f;
    guideCooldown = g_radarSplineMoveInputWaitTime;
}

// Switches the guide to following the spline at SplineMoveSpeed (in spline
// parameter per second) for at most SplineMoveTimeout seconds.
void RadarComponent::StartSplineFlight()
{
    guideMode = kGuide_OnSpline;
    guideSpeed = 0.0f;
    if (guideSpline)
        guideSpeed = g_radarSplineMoveSpeed / guideSpline->GetSplineDef()->m_spline.GetLength();
    guideTimeLeft = g_radarSplineMoveTimeout;
}

// @func 0x0029A828 RadarComponent::FindGoalSpline
// The spline of the owner's active goal (Goal slot 17), updated when it
// changed.
void RadarComponent::FindGoalSpline()
{
    if (!owner || !g_game)
        return;
    const int8_t slot = static_cast<int8_t>(owner->flags >> 24);
    if (slot == -1)
        return;
    for (goals::Goal* goal : g_game->Player(slot).goals) {
        if (!goal || goal->status != goals::kGoal_Active)
            continue;
        const uint32_t splineName = goal->Field8A0();
        if (guideSpline && guideSpline->GetNameHash() == splineName)
            return;
        if (splineName == 0) {
            guideSpline = nullptr;
            return;
        }
        guideSpline = levels::ai::FindLevelSplineInstance(splineName);
        if (guideSpline)
            guideSpline->UpdateWorld(false, false);
        return;
    }
}

// @func 0x0029A978 RadarComponent::Update
void RadarComponent::Update(float dt)
{
    if (!triggersCollected) {
        ape::ApeTArray<entity::Entity*> found;
        entity::CollectEntitiesOfType(kEntityType_JobTrigger, found);
        for (entity::Entity* trigger : found)
            jobTriggers.PushBack(trigger);
        triggersCollected = true;
    }
    if (activatePending || deactivatePending) {
        Activate(activatePending);
        activatePending = false;
        deactivatePending = false;
    }
    FindGoalSpline();

    if (owner && (owner->classBits & 1u) != 0 && g_game) {
        const int8_t slot = static_cast<int8_t>(owner->flags >> 24);
        const uint8_t profile = g_game->Player(slot).index;

        // A new press of the radar button.
        bool pressed = false;
        bool held = false;
        if (RadarButtonHeld(owner, &held)) {
            pressed = !buttonHeld && held && !blocked;
            buttonHeld = held;
            if (pressed) {
                RestartGuide();
                if (!running) {
                    int16_t* uses = ProfileRadarActivations(profile);
                    if (uses && *uses != -1 && ++*uses >= g_radarAwardNumActivate.Get())
                        AwardTrophyByName(kAward_Compass);
                }
            }
        }

        entity::EntityComponent* gadget = entity::EntityGadget(owner);
        const bool gadgetAway = !gadget || static_cast<BinocucomComponent*>(gadget)->IsPutAway();
        if (!hudHidden && pressed && gadgetAway)
            ShowCounters(profile);

        UpdateActivation(pressed);
        UpdateFollowElement(dt, slot);
    }

    if (script) {
        if (scriptTimer > 0.0f) {
            scriptTimer -= dt;
            if (scriptTimer <= 0.0f) {
                scriptTimer = 0.0f;
                script->SetStateAndUpdate(kScriptState_Timeout);
            }
        }
        const uint32_t state = ScriptStateOf(script);
        if (lastScriptState != kScriptState_Active && state == kScriptState_Active)
            scriptTimer = activeDuration;
        if (lastScriptState != kScriptState_Refresh && state == kScriptState_Refresh)
            scriptTimer = refreshDuration;
        lastScriptState = state;
    }
}

// The coin, clue bottle and treasure counters, shown (or held longer) when
// the radar button is pressed.
void RadarComponent::ShowCounters(uint8_t profile)
{
    char text[32];
    if (!HudCoinCounterLocked()) {
        if (hud::HudObject* coins = hud::Find(kHud_CoinCounter)) {
            if (IsUpdatingOrIdle(coins)) {
                coins->RestartHold();
            } else {
                std::snprintf(text, sizeof text, "%d", hud::ProfileCoinCount(profile));
                coins->ShowText(-1.0f, text, true, false, nullptr, kNoTint);
            }
        }
    }

    game::JobManager* jobs = game::GetJobManager();
    if (hud::HudObject* bottles = hud::Find(hud::g_bottleCounterName)) {
        if (IsUpdatingOrIdle(bottles)) {
            bottles->RestartHold();
        } else if (jobs && (!jobs->currentJob || jobs->currentJob->numBottles != 0)) {
            const uint32_t fields = bottles->def ? bottles->def->textFieldCount : 0;
            if (fields < 2) {
                std::snprintf(text, sizeof text, "%d/%d", jobs->collectedBottles, game::g_defaultBottleCount);
                bottles->ShowText(-1.0f, text, true, false, nullptr, kNoTint);
            } else {
                std::snprintf(text, sizeof text, "%d", jobs->collectedBottles);
                bottles->ShowText(-1.0f, text, true, false, nullptr, kNoTint);
                std::snprintf(text, sizeof text, "%d", game::g_defaultBottleCount);
                bottles->SetFieldText(text, 1);
            }
        }
    }

    if (hud::HudObject* treasure = hud::Find(kHud_TreasureStatus)) {
        const char* status = treasure->FieldText(0);
        bool fromJob = false;
        if (jobs && jobs->instance && jobTextPending) {
            status = jobs->TrackedGoalDescription();
            fromJob = true;
        }
        jobTextPending = false;
        if (status && status[0]) {
            if (IsUpdatingOrIdle(treasure)) {
                treasure->RestartHold();
                if (fromJob)
                    treasure->SetFieldText(status, 0);
            } else {
                treasure->ShowText(HudTreasureTextTime(), status, true);
            }
        }
    }

    if ((owner->typeBits[0] & kEntityTypeBit_Character) != 0)
        static_cast<entity::Character*>(owner)->RefreshHudPrompts();
}

// The activation script follows the button and the refresh requests; with
// both level options 2 and 3 the radar is always on.
void RadarComponent::UpdateActivation(bool pressed)
{
    if (showGoals && showOption3) {
        if (refreshPending) {
            const uint32_t state = ScriptStateOf(script);
            if (!script || state == kScriptState_Timeout || state == kScriptState_Stop)
                Activate(true);
            refreshPending = false;
        }
        running = true;
        return;
    }
    if (!running) {
        if (pressed)
            hud::PlayHudSound(activateSound);
        if (pressed || refreshPending) {
            Activate(true);
            return;
        }
    }
    if (!stopping && sweep && pressed && running) {
        // Pressing again stops it.
        Activate(false);
    } else if (!script) {
        running = false;
    } else if (script->IsFinished(false) && ScriptStateOf(script) == kScriptState_Timeout) {
        running = false;
    }
    if (!running && script) {
        script->SetRemoveWhenFinished(true);
        script = nullptr;
    }
}

// The follow element (compass) is shown while the display option asks for
// it, the gadget is put away and nothing sits at the HUD anchor 3; it comes
// back RadarDeactivateTime seconds after that anchor empties.
void RadarComponent::UpdateFollowElement(float dt, int8_t slot)
{
    hud::HudType8000* follow = hud::HudType8000::FollowElement();
    if ((g_game->settings.flags & kSettings_FollowElement) == 0) {
        if (follow && follow->object && hud::ObjectVisible(follow->object))
            follow->Hide8000(false, false);
        return;
    }
    if (!follow)
        return;
    entity::Entity* character = g_game->PlayerCharacter(slot);
    entity::EntityComponent* gadget = character ? entity::EntityGadget(character) : nullptr;
    if (gadget && !static_cast<BinocucomComponent*>(gadget)->IsPutAway())
        return;
    const bool shown = follow->object && hud::ObjectVisible(follow->object);
    if (hud::CountElementsAtAnchor(3) == 0) {
        if (!shown) {
            if (counterTimer > 0.0f) {
                counterTimer -= dt;
                if (counterTimer <= 0.0f) {
                    counterTimer = 0.0f;
                    follow->ShowTimed8000(-1.0f, false, nullptr);
                }
            } else {
                follow->ShowTimed8000(-1.0f, false, nullptr);
            }
        }
    } else {
        if (shown)
            follow->Hide8000(false, false);
        counterTimer = g_radarRadarDeactivateTime;
    }
    follow->stateWord &= ~uint32_t(hud::HudType8000::kF_Suppressed);
}

namespace {

// Which side of the plane through `direction` and the up axis (the x axis
// when `direction` is vertical) `reference` lies on.
bool SideOf(const ape::Vec3& direction, const ape::Vec3& reference)
{
    const float upDot = ape::Vec3Dot(direction, kUpVec);
    const bool vertical = std::fabs(std::fabs(upDot) - 1.0f) < kGuideEpsilon;
    ape::Vec3 normal;
    ape::Vec3Cross(normal, direction, vertical ? kUnitX : kUpVec);
    return ape::Vec3Dot(normal, reference) > 0.0f;
}

} // namespace

// @func 0x0029B5F0 RadarComponent::UpdateGuide
void RadarComponent::UpdateGuide(float dt)
{
    if (guideCooldown > 0.0f)
        guideCooldown = std::max(0.0f, guideCooldown - dt);
    if (guideAlpha == 0.0f)
        return;

    if (guideMode == kGuide_ToSpline) {
        // Straight towards the closest spline point, facing the way it flies.
        ape::Vec3 toTarget;
        ape::Vec3Sub(toTarget, guideTarget, guidePosition);
        bool arrived = true;
        ape::Vec3 next = guideTarget;
        if (ape::Vec3LengthSq(toTarget) > kGuideEpsilon) {
            ape::Vec3Normalize(toTarget);
            ape::Vec3 step;
            ape::Vec3Scale(step, toTarget, g_radarSplineMoveSpeed * dt);
            ape::Vec3Add(next, guidePosition, step);
            ape::Vec3 remaining;
            ape::Vec3Sub(remaining, guideTarget, next);
            arrived = false;
            if (ape::Vec3LengthSq(remaining) > kGuideEpsilon) {
                // Passing the target flips the side of the spline tangent.
                ape::Vec3Normalize(remaining);
                if (SideOf(toTarget, guideDirection) != SideOf(remaining, guideDirection))
                    arrived = true;
            } else {
                arrived = true;
            }
            if (arrived)
                next = guideTarget;
            if (guide) {
                ape::Matrix34 frame;
                ape::Matrix34FromTranslation(frame, next);
                OrientAlong(toTarget, frame);
                ape::Matrix34NormalizeAxes(frame);
                guide->SetTransform(frame);
            }
            guidePosition = next;
        } else if (guide) {
            // Already there: keep the guide's facing.
            ape::Matrix34 frame;
            ape::Matrix34FromRotationTranslation(frame, guide->transform, guideTarget);
            guide->SetTransform(frame);
        }
        if (arrived)
            StartSplineFlight();
        return;
    }

    // Along the spline until the timeout, then the guide leaves.
    guideTimeLeft -= dt;
    const bool timedOut = guideTimeLeft <= 0.0f;
    if (timedOut)
        guideTimeLeft = 0.0f;
    guideParam = std::min(1.0f, guideParam + guideSpeed * dt);
    if (guide) {
        ape::Matrix34 frame;
        ape::Matrix34FromTranslation(frame, kZeroVec);
        if (guideSpline)
            guideSpline->Evaluate(guideParam, frame.translation, frame.zAxis, false);
        OrientAlong(frame.zAxis, frame);
        ape::Matrix34NormalizeAxes(frame);
        guide->SetTransform(frame);
        if (timedOut) {
            if (game::FxManager* fx = game::GetFxManager())
                fx->KillEffectsOn(guide->object);
            guide->SetScriptState(kGuideState_Deactivate);
        }
    }
    guideAlpha = timedOut ? 0.0f : 1.0f;
}

// @func 0x0029C240 RadarComponent::UpdatePath
float RadarComponent::UpdatePath(float dt, RadarPath* path, int32_t& order)
{
    float distance = std::numeric_limits<float>::max();
    if (!path || (!path->target && !path->point && !path->spline) || !sweep)
        return distance;
    const uint8_t sweepAlpha = sweep->m_byteA8;
    const bool sweepShown = sweepAlpha != 0 && sweep->IsVisible();
    const bool showGuide = (path->flags & RadarPath::kShowGuide) != 0;
    const bool showPieces = ((path->flags & RadarPath::kShowPieces) != 0 || sweepShown) && pathsVisible;

    // The guide entity at the marker.
    if (entity::Entity* guide = path->guide) {
        guide->SetVisible(showGuide || sweepShown, false, true, true);
        RadarGuideSetAlpha(guide, showGuide ? 0xFF : sweepAlpha);
        if (auto* script = static_cast<ape::ApeAnimScriptInstance*>(guide->GetAnimScript())) {
            if (script->GetScript() && script->GetScript()->GetNameHash() == ape::NameHash("onHide"))
                script->SetStateAndUpdate(ape::NameHash("onShow"));
        }
    }

    // Where the marker is: the entity (its aim point for players, its
    // bounds for physical ones), the point instance or ahead on the spline.
    ape::Vec3 target{0.0f, 0.0f, 0.0f, 0.0f};
    if (showGuide || sweepShown || showPieces) {
        ape::Matrix34 from = ape::world::kWorldIdentity;
        ape::Matrix34 to = ape::world::kWorldIdentity;
        if (path->spline) {
            from.translation = SplinePointAhead(path->spline);
            to = from;
        } else if (entity::Entity* entity = path->target) {
            if (entity->typeBits[0] & 1u) {
                from.translation = entity->GetAimPoint();
                to.translation = entity->Position();
            } else if (entity->typeBits[0] & 0x00400000u) {
                // NOTE: the console takes x and z of the bounds' centre and
                // the height from their extent; the port uses the centre.
                const ape::Aabb bounds = entity->GetBounds(false);
                from.translation = {(bounds.min.x + bounds.max.x) * 0.5f, (bounds.min.y + bounds.max.y) * 0.5f,
                                    (bounds.min.z + bounds.max.z) * 0.5f, 0.0f};
                to = from;
            } else {
                from.translation = entity->Position();
                to = from;
            }
            const ape::Vec3& offset = path->targetPosition;
            if (!ape::Vec3NearlyEqual(1.0e-5f, offset, kZeroVec)) {
                ape::Vec3AddInPlace(from.translation, offset);
                ape::Vec3AddInPlace(to.translation, offset);
            }
        } else if (path->point) {
            from.translation = path->point->GetWorld().translation;
            to = from;
        }
        if (path->guide) {
            RadarGuideSetAnchor(path->guide, from);
            path->guide->SetTransform(to);
        }
        target = to.translation;
    }

    if (showPieces && path->pieces.Count() != 0) {
        // Along the nav mesh: the route's first step, as far as the route is long.
        const bool navRoute = (path->flags & RadarPath::kOpt21) == 0 &&
                              (usePath || ((goalWantsPath || (path->flags & RadarPath::kOpt22)) && !hasExit));
        if (navRoute && path->navAgent[0] && path->navAgent[1] && owner) {
            levels::ai::NavAgent* agent = path->navAgent[0];
            const ape::Vec3 start = owner->Position();
            levels::ai::NavAgentSetPosition(agent, start);
            levels::ai::NavAgentRequestGoal(agent, target);
            const ape::Vec3 next = levels::ai::NavAgentNextPoint(agent);
            const ape::Vec3 goal = levels::ai::NavAgentGoal(agent);
            const float routeLength = NavAgentPathLength(agent);
            const ape::Vec3 gap{goal.x - target.x, goal.y - target.y, goal.z - target.z, 0.0f};
            if (ape::Vec3Length(gap) < routeLength) {
                levels::ai::NavPathStep step;
                levels::ai::NavAgentPathStep(agent, 3.0f, step);
                ape::Vec3 along{step.point.x - start.x, step.point.y - next.y, step.point.z - start.z, 0.0f};
                ape::Vec3Normalize(along);
                target = {along.x * routeLength + start.x, along.y * routeLength + start.y,
                          along.z * routeLength + start.z, 0.0f};
            }
        }

        // Heading on the ground and elevation of the marker from the sweep.
        const ape::Vec3& centre = sweep->m_local.translation;
        ape::Vec3 full{target.x - centre.x, target.y - centre.y, target.z - centre.z, 0.0f};
        ape::Vec3 flat{full.x, 0.0f, full.z, 0.0f};
        if (ape::Vec3NearlyEqual(1.0e-5f, flat, kZeroVec))
            flat = {0.0f, 0.0f, 1.0f, 0.0f};
        else
            ape::Vec3Normalize(flat);
        const float lengthSq = ape::Vec3LengthSq(full);
        if (lengthSq > 1.0e-5f)
            ape::Vec3ScaleInPlace(1.0f / std::sqrt(lengthSq), full);
        distance = lengthSq * path->width;
        const ape::Vec3 up = full.y < 0.0f ? ape::Vec3{0.0f, -1.0f, 0.0f, 0.0f} : ape::Vec3{0.0f, 1.0f, 0.0f, 0.0f};
        const float elevation = ape::AngleFromCosine(ape::Vec3Dot(full, flat));
        const uint32_t count = path->pieces.Count();
        const float sector = count > 1 ? 90.0f / float(count - 1) : 90.0f;
        const uint32_t chosen = uint32_t(int32_t(elevation * 57.295776f / sector));

        for (uint32_t i = 0; i < count; ++i) {
            RadarPath::Piece& piece = path->pieces[i];
            if (!piece.object)
                continue;
            if (i != chosen) {
                piece.object->SetVisible(false, true);
                continue;
            }
            // The arrow turns towards the heading at most MaxCompassArrowRotSpeed.
            ape::Vec3 heading = flat;
            if (path->headPiece != -1) {
                uint32_t previous = uint32_t(path->headPiece);
                if (previous >= count || !path->pieces[previous].object)
                    previous = chosen;
                const ape::Vec3 was = path->pieces[previous].object->GetLocal().zAxis;
                ape::Vec3 turn;
                ape::Vec3Cross(turn, was, flat);
                const float side = float((turn.y > 1.0e-5f) - (turn.y < -1.0e-5f));
                float angle = side * ape::AngleFromCosine(ape::Vec3Dot(flat, was));
                const float maxTurn = g_radarMaxCompassArrowRotSpeed.Get() * 0.017453292f * dt;
                if (std::fabs(angle) > maxTurn) {
                    angle = std::min(std::max(angle, -maxTurn), maxTurn);
                    ape::Matrix34 rotation;
                    ape::Matrix34RotationY(angle, rotation);
                    heading = {was.x * rotation.xAxis.x + was.y * rotation.yAxis.x + was.z * rotation.zAxis.x,
                               was.x * rotation.xAxis.y + was.y * rotation.yAxis.y + was.z * rotation.zAxis.y,
                               was.x * rotation.xAxis.z + was.y * rotation.yAxis.z + was.z * rotation.zAxis.z, 0.0f};
                }
            }
            path->headPiece = int32_t(chosen);
            ape::Vec3 side;
            ape::Vec3Cross(side, heading, up);
            ape::Matrix34 frame;
            ape::Matrix34FromAxes(frame, side, up, heading, centre);
            if (!ape::Matrix34Equal(0.0f, frame, piece.object->GetLocal()))
                piece.object->SetLocalTransform(frame);
            const ape::Vec3& scale =
                (path->flags & RadarPath::kShowPieces) ? ape::world::kWorldUnitScale : sweep->GetScale();
            if (!ape::Vec3NearlyEqual(1.0e-5f, piece.object->GetScale(), scale))
                piece.object->SetScale(scale, false);
            piece.object->VirtualSlot12(uint32_t(order), true);
            piece.object->VirtualSlot13((path->flags & RadarPath::kShowPieces) ? 0xFF : sweepAlpha, true);
            piece.object->SetVisible(true, true);
            piece.object->UpdateWorld(false, false);
            if (piece.part)
                piece.part->SetVisible(false, true);
        }
        order += 5;
    } else if (!sweepShown) {
        for (RadarPath::Piece& piece : path->pieces) {
            if (!piece.object)
                continue;
            piece.object->VirtualSlot13(sweepAlpha, true);
            piece.object->SetVisible(false, true);
        }
    }
    return distance;
}

// @func 0x0029BD38 RadarComponent::SpreadPathHeads
void RadarComponent::SpreadPathHeads()
{
    constexpr float kMinGap = 0.03141593f;   // pi / 100
    constexpr float kSpread = 0.06283186f;   // pi / 50
    if (!sweep)
        return;
    std::vector<float> used;
    for (RadarPath* path : paths) {
        if (path->headPiece == -1 || path->pieces.Count() == 0)
            continue;
        ape::world::ApeObj* head = path->pieces[static_cast<uint32_t>(path->headPiece)].object;
        const ape::Matrix34& local = head->GetLocal();
        float heading = std::atan2(local.zAxis.x, local.zAxis.z);
        // Step away from headings already taken.
        for (float other : used) {
            const float delta = heading - other;
            if (delta >= 0.001f && delta < kMinGap)
                heading = other + kSpread;
            else if (delta < 0.001f && delta > -kMinGap)
                heading = other - kSpread;
        }
        used.push_back(heading);

        const ape::Vec3 forward = {ape::FastSin(heading), 0.0f, ape::FastCos(heading), 0.0f};
        ape::Matrix34 frame = local;
        frame.zAxis = forward;
        ape::Vec3Cross(frame.xAxis, forward, local.yAxis);
        frame.translation = sweep->GetLocal().translation;
        const auto same = [](const ape::Vec3& a, const ape::Vec3& b) {
            return a.x == b.x && a.y == b.y && a.z == b.z;
        };
        if (!same(frame.xAxis, local.xAxis) || !same(frame.zAxis, local.zAxis) ||
            !same(frame.translation, local.translation))
            head->SetLocalTransform(frame);
    }
}

// @func 0x0029D2A8 RadarComponent::UpdatePaths
// Updates every path; the path nearest its marker (or the first safehouse
// path with pieces) keeps its pieces, the others only show their arrow part.
void RadarComponent::UpdatePaths(float dt)
{
    int best = -1;
    float bestDistance = std::numeric_limits<float>::max();
    bool bestForced = false;
    int32_t order = 0;
    for (uint32_t i = 0; i < paths.Count(); ++i) {
        RadarPath* path = paths[i];
        const float distance = UpdatePath(dt, path, order);
        const bool forced = (path->flags & RadarPath::kHideout) != 0 && path->pieces.Count() != 0;
        if (!bestForced && (forced || distance < bestDistance)) {
            best = static_cast<int>(i);
            bestDistance = distance;
            bestForced = forced;
        }
    }
    SpreadPathHeads();
    if (best == -1)
        return;
    for (uint32_t i = 0; i < paths.Count(); ++i) {
        RadarPath* path = paths[i];
        if (!path)
            continue;
        const bool primary = static_cast<int>(i) == best || paths.Count() < 2;
        for (RadarPath::Piece& piece : path->pieces) {
            if (!piece.object)
                continue;
            if (primary) {
                if (piece.part) {
                    piece.part->SetVisible(piece.object->IsVisible(), true);
                    piece.part->SetScale({compassScale, 1.0f, compassScale, 0.0f}, false);
                }
            } else {
                piece.object->SetVisible(false, true);
                if (piece.part)
                    piece.part->SetVisible(piece.object->IsVisible(), true);
            }
        }
    }
}

// @func 0x002997C8 RadarPath::RadarPath
RadarPath::RadarPath(const goals::GoalMarker& marker, entity::Entity* guideEntity, bool showGuide, bool showPieces)
    : spline(marker.spline),
      target(static_cast<entity::Entity*>(marker.entity)),
      targetPosition{marker.position[0], marker.position[1], marker.position[2], 0.0f},
      point(marker.point),
      guide(guideEntity),
      width(marker.field_7C)
{
    pieces.Init(8, nullptr, false);
    const uint32_t m = marker.flags78;
    auto bit = [](bool on, uint32_t mask) { return on ? mask : 0u; };
    flags = bit(showGuide, kShowGuide) | bit(showPieces, kShowPieces) |
            (((m >> 24) & 0xFu) << kOptShift) |
            bit((m & kMarker_UsePath) != 0, kOpt22) | bit((m & (1u << 21)) != 0, kOpt21) |
            bit((m & kMarkerHideout) != 0, kHideout);
    // NOTE: the console fills the agent settings with their defaults and
    // sets the word +0x18 to 16 and +0x10 to 1 (meanings unknown).
    levels::ai::NavAgentDesc desc;
    desc.field_18 = 16;
    ape::Vec3 placed{};
    navAgent[0] = levels::ai::NavAgentCreate(desc, placed);
    navAgent[1] = levels::ai::NavAgentCreate(desc, placed);
}

// @func 0x0029C0E8 RadarComponent::SplinePointAhead
ape::Vec3 RadarComponent::SplinePointAhead(ape::world::ApeSplineInstance* spline) const
{
    ape::Vec3 out = kZeroVec;
    if (!spline)
        return out;
    const float closest = spline->FindClosestParam(owner->Position(), nullptr, nullptr);
    const float length = spline->GetSplineDef()->m_spline.GetLength();
    const float t = std::clamp(closest + g_radarGuidanceSplnPosOffset / length, 0.0f, 1.0f);
    spline->EvaluatePosition(t, out, false);
    return out;
}

// @func 0x0029D58C RadarComponent::AddPieces
void RadarComponent::AddPieces(RadarPath* path, const goals::GoalMarker& marker)
{
    if (!path)
        return;
    uint8_t tint[4];
    if (marker.color[3] == 0) {
        // No colour of its own: the owner's HUD colour.
        const uint8_t white[4] = {0xFF, 0xFF, 0xFF, 0xFF};
        NamedHudColor(owner->def ? owner->def->DefSlot4() : 0, white, tint);
    } else {
        std::memcpy(tint, marker.color, sizeof tint);
    }
    for (const RadarDefEntry& entry : defs) {
        ape::world::ApeObj* source = ape::world::FindGeomInstance(entry.def);
        if (!source)
            continue;
        ape::world::ApeObj* piece = source->Clone(7);
        if (!piece)
            continue;
        GeomMarkMaterialsTinted(piece);
        std::memcpy(static_cast<ape::world::ApeRenderObj*>(piece)->m_color, tint, sizeof tint);
        RadarPath::Piece record;
        record.object = piece;
        record.part = FindInHierarchy(piece, entry.value);
        path->pieces.PushBack(record);
    }
}

// @func 0x0029D8B0 RadarComponent::CreatePath
// `showGuideOption` / `showPiecesOption` are the level options (or marker
// bits 28 / 23) asking for the guide and the pieces.
void RadarComponent::CreatePath(const goals::GoalMarker& marker, entity::EntityDef* guideDef, void* label,
                                bool wantsPieces, bool showGuideOption, bool showPiecesOption)
{
    auto* entity = static_cast<entity::Entity*>(marker.entity);
    if (!marker.spline && !marker.point && !entity)
        return;
    // NOTE: definition registry flag 0x80, meaning unknown (marker definitions have it).
    if (!guideDef || (guideDef->registryFlags & 0x80u) == 0)
        return;
    if (entity)
        entity->AddRef();

    const uint32_t m = marker.flags78;
    const bool noGuide = (m & kMarkerOpt27) != 0;
    const bool guideLabelFlag = (m & kMarkerOpt26) != 0;
    const bool noPieces = (m & kMarkerOpt25) != 0;
    const bool showGuide = showGuideOption && showOption0 && !noGuide;

    entity::Entity* guideEntity = nullptr;
    if (showOption0 && !noGuide) {
        // The guide marker stands at the source: ahead on the spline, at the
        // entity (with the marker's offset), or at the point instance.
        ape::Matrix34 frame;
        ape::Matrix34FromTranslation(frame, kZeroVec);
        if (marker.spline) {
            frame.translation = SplinePointAhead(marker.spline);
        } else if (entity) {
            const ape::Vec3 offset = {marker.position[0], marker.position[1], marker.position[2], 0.0f};
            frame = entity->transform;
            frame.translation = TransformPoint(offset, entity->transform);
        } else if (marker.point) {
            frame = marker.point->GetWorld();
        }
        objects::PlacementB193A8 placement(guideDef->name, guideDef, frame, true, label, guideLabelFlag);
        guideEntity = guideDef->Spawn(&placement);
    }

    const bool showPieces = showPiecesOption && wantsPieces && !noPieces;
    auto* path = new RadarPath(marker, guideEntity, showGuide, showPieces);
    if (wantsPieces && !noPieces)
        AddPieces(path, marker);
    paths.PushBack(path);
    if (!running && enabled) {
        stopping = false;
        refreshPending = true;
    }
}

// @func 0x0029DFC0 RadarComponent::BuildPaths
// A new path for every marker (with a source) no path matches yet; matched
// paths drop or regain their pieces and take the marker's guide / pieces
// bits.
void RadarComponent::BuildPaths(const goals::GoalMarkerList& list)
{
    const uint32_t existing = paths.Count();
    for (const goals::GoalMarker& marker : list.markers) {
        if (!marker.point && !marker.entity && !marker.spline)
            continue;
        RadarPath* match = nullptr;
        for (uint32_t i = 0; i < existing && !match; ++i)
            if (PathMatches(paths[i], marker))
                match = paths[i];

        const uint32_t m = marker.flags78;
        const bool wantsPieces = showOption1 && (m & kMarkerDefault) != 0;
        if (!match) {
            const bool showGuideOption = showGoals || (m & kMarkerOpt28) != 0;
            const bool showPiecesOption = showGoals ? (showOption3 || (m & kMarkerOpt23) != 0)
                                                    : (m & kMarkerOpt23) != 0;
            void* label = MarkerLabel(marker);
            const uint32_t defName = marker.field_28 != 0 ? marker.field_28
                                     : marker.kind < markerTypes.Count() ? markerTypes[marker.kind] : 0;
            CreatePath(marker, entity::FindEntityDef(defName), label, wantsPieces, showGuideOption,
                       showPiecesOption);
            continue;
        }

        const bool hasPieces = match->pieces.Count() != 0;
        if (wantsPieces && !hasPieces && (m & kMarkerOpt25) == 0) {
            AddPieces(match, marker);
        } else if (!wantsPieces && hasPieces) {
            for (RadarPath::Piece& piece : match->pieces) {
                if (piece.object) {
                    piece.object->Release();
                    piece.object = nullptr;
                }
                piece.part = nullptr;
            }
            match->pieces.Clear();
        }
        match->flags &= ~(RadarPath::kShowGuide | RadarPath::kShowPieces);
        if (m & kMarkerOpt28)
            match->flags |= RadarPath::kShowGuide;
        if (m & kMarkerOpt23)
            match->flags |= RadarPath::kShowPieces;
    }
}

// The name tag of a job trigger's or the safehouse's marker: an instance of
// the HUD screen's name text with the job name / the enter prompt; null for
// other markers.
void* RadarComponent::MarkerLabel(const goals::GoalMarker& marker)
{
    const char* screenName = nullptr;
    const char* textName = nullptr;
    const char* text = nullptr;
    auto* trigger = static_cast<objects::JobTrigger*>(marker.entity);
    if ((marker.flags78 & kMarkerJobTrigger) != 0 && trigger && trigger->HasTypeBit(kEntityType_JobTrigger)) {
        screenName = "InGame.TriggerJob";
        textName = "JobName";
        if (const auto* job = static_cast<const game::Episode*>(trigger->GetJob()))
            text = job->name;
    }
    ape::ApeGuiObject* screen = screenName ? ape::FindGuiObject(screenName, nullptr) : nullptr;
    ape::ApeGuiObject* source = screen ? ape::FindGuiObject(textName, screen) : nullptr;
    if (!source && (marker.flags78 & kMarkerHideout) != 0) {
        screen = ape::FindGuiObject("InGame.HideoutMarker", nullptr);
        source = screen ? ape::FindGuiObject("HideoutName", screen) : nullptr;
        text = "$STR_INTERACT_SAFEHOUSE_ENTER";
    }
    if (!source)
        return nullptr;
    ape::ApeGuiObject* label = source->Clone("MarkerName_Inst", screen, source->owner, true);
    if (!label || label->GetType() != ape::kGuiObject_Text)
        return nullptr;
    label->SetVisible(false);
    if (text)
        label->SetText(text, true);
    return label;
}

// @func 0x0029E684 RadarComponent::PrunePaths
void RadarComponent::PrunePaths(const goals::GoalMarkerList& list)
{
    for (uint32_t i = 0; i < paths.Count(); ++i) {
        RadarPath* path = paths[i];
        bool wanted = false;
        for (const goals::GoalMarker& marker : list.markers) {
            if (PathMatches(path, marker)) {
                wanted = true;
                break;
            }
        }
        if (wanted)
            continue;
        DestroyPath(path);
        // The last path takes its place (and is not looked at this pass).
        paths.RemoveAtSwap(i);
    }
}

// @func 0x0029E7A0 RadarComponent::CollectMarkers
void RadarComponent::CollectMarkers(goals::GoalMarkerList* list) const
{
    for (int i = 0; i < markerCount; ++i)
        list->markers.PushBack(markers[i]);
}

// @func 0x0029E820 RadarComponent::CollectSafeMarker
// Once every clue bottle of the episode is found, a marker on the safe.
void RadarComponent::CollectSafeMarker(goals::GoalMarkerList* list)
{
    game::JobManager* jobs = game::GetJobManager();
    if (!jobs || !jobs->safeSource || game::SafeSourceState(jobs->safeSource) >= 2)
        return;
    if (game::g_defaultBottleCount == 0 ||
        jobs->collectedBottles < static_cast<uint32_t>(game::g_defaultBottleCount))
        return;
    goals::GoalMarker marker;
    marker.entity = SafeSourceEntity(jobs->safeSource);
    marker.position[1] = g_radarSafeMarkerYOffset;
    marker.field_28 = RadarSafeMarkerDef();
    marker.flags78 = (marker.flags78 & kMarker_KeptBits) | kMarker_Safe;
    marker.field_7C = 1.0f;
    list->markers.PushBack(marker);
}

// @func 0x0029E958 RadarComponent::CollectTriggerMarkers
// While no job runs: a marker on every job trigger whose job the owner may
// start now. In free roaming levels also one on the level exit (the
// safehouse), tinted with the safehouse colour.
void RadarComponent::CollectTriggerMarkers(goals::GoalMarkerList* list)
{
    game::JobManager* jobs = game::GetJobManager();
    const bool jobRunning = jobs && jobs->instance;
    if (jobs && !jobRunning) {
        for (entity::Entity* entity : jobTriggers) {
            auto* trigger = static_cast<objects::JobTrigger*>(entity);
            if (!trigger || !trigger->IsJobAvailable())
                continue;
            if (!jobs->IsJobCharacter(owner, static_cast<const game::Episode*>(trigger->GetJob())))
                continue;
            goals::GoalMarker marker;
            std::memcpy(marker.color, kNoTint, sizeof marker.color);
            marker.entity = trigger;
            marker.field_28 = trigger->GetJobField1E8();
            marker.flags78 = kMarkerDefault | kMarkerJobTrigger | (trigger->Flag1B5() ? kMarkerOpt26 : 0u);
            marker.field_7C = 1.0f;
            list->markers.PushBack(marker);
            goalWantsPath = trigger->Flag1B4();
        }
    }

    const LevelParams* level = g_game ? g_game->levelParams : nullptr;
    if (!level || (level->flags & LevelParams::kFlag_FreeRoam) == 0)
        return;
    if (jobRunning && !flag922_1)
        return;
    goals::GoalMarker marker;
    const uint8_t white[4] = {0xFF, 0xFF, 0xFF, 0xFF};
    NamedHudColor(kColor_Safehouse, white, marker.color);
    marker.point = static_cast<ape::world::ApeObj*>(exitEnd);
    marker.field_28 = g_entityMarkerSafehouseDef.Get();
    marker.flags78 = kMarkerHideout | kMarkerOpt26;
    if (flag922_1)
        marker.flags78 |= kMarkerDefault | kMarkerOpt28 | kMarkerOpt23;
    marker.field_7C = 1.0f;
    list->markers.PushBack(marker);
}

// @func 0x0029ECD4 RadarComponent::CollectGoalMarkers
// The markers of the player's active goal.
void RadarComponent::CollectGoalMarkers(goals::GoalMarkerList* list)
{
    if (!owner || (owner->classBits & 1u) == 0 || !g_game)
        return;
    const int8_t slot = static_cast<int8_t>(owner->flags >> 24);
    for (goals::Goal* goal : g_game->Player(slot).goals) {
        if (!goal || goal->status != goals::kGoal_Active)
            continue;
        goal->CollectMarkers(list);
        goals::GoalTarget target;
        goal->GetTarget(&target);
        markerWantsPath = false;
        for (const goals::GoalMarker& marker : list->markers)
            markerWantsPath = markerWantsPath || (marker.flags78 & kMarker_UsePath) != 0;
        goalWantsPath = (goal->field_8B4 & 1) != 0;
        return;
    }
}

// @func 0x0029EF74 RadarComponent::PostUpdate
void RadarComponent::PostUpdate(float dt)
{
    // The sweep geometry stays on the owner.
    if (sweep) {
        const ape::Vec3& position = owner->Position();
        ape::Matrix34 local = sweep->GetLocal();
        if (local.translation.x != position.x || local.translation.y != position.y ||
            local.translation.z != position.z) {
            local.translation.x = position.x;
            local.translation.y = position.y;
            local.translation.z = position.z;
            sweep->SetLocalTransform(local);
        }
    }

    if (running || showGoals || showOption3 || flag922_3) {
        goals::GoalMarkerList list;
        CollectGoalMarkers(&list);
        CollectTriggerMarkers(&list);
        CollectSafeMarker(&list);
        CollectMarkers(&list);
        PrunePaths(list);
        BuildPaths(list);
        if (paths.Count() == 0) {
            if (script)
                script->SetStateAndUpdate(kScriptState_Stop);
            refreshPending = false;
            stopping = false;
            running = false;
        } else {
            // Whether the paths follow the nav mesh: a path from the exit
            // point to the player exists.
            usePath = false;
            if ((goalWantsPath || markerWantsPath || g_radarUsePathAlways) && !g_radarUsePathNever) {
                if (hasExitNavPoint && !levels::ai::NavPointIsValid(exitNavPoint))
                    InitExit();
                if (levels::ai::NavPointIsValid(exitNavPoint))
                    usePath = levels::ai::NavPathToPlayerExists(exitNavPoint, levels::ai::NavQuery{});
            }
        }
    }
    UpdatePaths(dt);
    UpdateGuide(dt);
}

// @func 0x0029D838 RadarComponent::RequestRefresh
void RadarComponent::RequestRefresh(bool force)
{
    if (force)
        running = false;
    if (!running && enabled) {
        stopping = false;
        refreshPending = true;
    }
}

// @func 0x0029F26C RadarComponent::ClearTargets
void RadarComponent::ClearTargets()
{
    HideAll();
    if (script)
        script->SetStateAndUpdate(kScriptState_Stop);
    refreshPending = false;
    stopping = false;
    running = false;
    if (!hudHidden) {
        ShowCounter(hud::g_bottleCounterName);
        if (!HudCoinCounterLocked())
            ShowCounter(kHud_CoinCounter);
        ShowCounter(kHud_TreasureStatus);
    }
    hud::HudType8000::HideElement(hud::HudType8000::FollowElement());
}

// @func 0x0029F374 RadarComponent::SetHudHidden
void RadarComponent::SetHudHidden(bool hidden)
{
    hudHidden = hidden;
    SetCounterSuppressed(hud::g_bottleCounterName, hidden);
    if (!HudCoinCounterLocked())
        SetCounterSuppressed(kHud_CoinCounter, hidden);
}

// @func 0x0029F510 RadarComponent::RemovePathsFor
void RadarComponent::RemovePathsFor(uint32_t entityName)
{
    for (uint32_t i = 0; i < paths.Count(); ++i) {
        RadarPath* path = paths[i];
        if (!path->target || path->target->nameHash != entityName)
            continue;
        DestroyPath(path);
        paths.RemoveAtSwap(i);
    }
}

// @func 0x0029F5D8 RadarComponent::SetPathsVisible
void RadarComponent::SetPathsVisible(bool show)
{
    if (!show) {
        for (RadarPath* path : paths)
            for (RadarPath::Piece& piece : path->pieces)
                if (piece.object)
                    piece.object->SetVisible(false, true);
    }
    pathsVisible = show;
}

// @func 0x0029F6E8 RadarComponent::SetActiveDuration
void RadarComponent::SetActiveDuration(float seconds)
{
    activeDuration = seconds;
    if (script && ScriptStateOf(script) == kScriptState_Active)
        scriptTimer = seconds;
}

// @func 0x0029F724 RadarComponent::SetRefreshDuration
void RadarComponent::SetRefreshDuration(float seconds)
{
    refreshDuration = seconds;
    if (script && ScriptStateOf(script) == kScriptState_Refresh)
        scriptTimer = seconds;
}

// @func 0x0029F760 RadarComponent::AddMarker
goals::GoalMarker* RadarComponent::AddMarker()
{
    if (markerCount >= kMaxMarkers)
        return nullptr;
    return &markers[markerCount++];
}

// @func 0x0029F7A0 RadarComponent::RemoveMarker
void RadarComponent::RemoveMarker(void* entity)
{
    for (int i = 0; i < markerCount; ++i) {
        if (markers[i].entity != entity)
            continue;
        // The last marker takes its place (and is not looked at this pass);
        // the low flag bits of the slot stay.
        --markerCount;
        const uint32_t kept = markers[i].flags78 & kMarker_KeptBits;
        markers[i] = markers[markerCount];
        markers[i].flags78 = (markers[i].flags78 & ~kMarker_KeptBits) | kept;
    }
}

// @func 0x0029F9CC RadarComponent::SetVisible
void RadarComponent::SetVisible(bool show, bool immediate)
{
    (void)immediate;
    const bool wasEnabled = enabled;
    visible = show;
    if (show && wasEnabled) {
        deactivatePending = false;
        activatePending = true;
    } else {
        activatePending = false;
        deactivatePending = true;
    }
}

// @func 0x0029FA28 RadarComponent::SetVisibleFromOwner
void RadarComponent::SetVisibleFromOwner(bool show, bool immediate)
{
    if (enabled == show)
        return;
    enabled = show;
    SetVisible(show, immediate);
}

} // namespace components
} // namespace sly

// openTIT - The radar component (see RadarComponent.h).
#include "sly/components/RadarComponent.h"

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

#include "ape/anim/ApeAnimScript.h"
#include "ape/anim/ApeAnimScriptVars.h"
#include "ape/world/ApeInstances.h"
#include "ape/world/ApeObj.h"

namespace sly {
namespace components {

namespace {

// Sound played when the radar activates (bank 0x0224F156).
constexpr uint32_t kSound_Activate = 0xBEC875BEu;
constexpr uint32_t kSoundBank_Activate = 0x0224F156u;

// Point instances marking the level exit.
constexpr uint32_t kPoint_ExitStart = 0x36A46DA8u;
constexpr uint32_t kPoint_ExitEnd = 0x4C3087AFu;

// States of the activation script. NOTE: names unknown; named after their use.
constexpr uint32_t kScriptState_Active = 0x9F6559A5u;    // lasts activeDuration
constexpr uint32_t kScriptState_Refresh = 0xD3380BFCu;   // lasts refreshDuration
constexpr uint32_t kScriptState_Timeout = 0xDC2411A6u;   // the duration ran out
constexpr uint32_t kScriptState_Stop = 0x00270002u;      // "stop"

// Script variables: the sweep geometry and its "scale".
constexpr uint32_t kVar_Sweep = 0x618B8D94u;  // NOTE: name unknown
constexpr uint32_t kVar_Scale = 0x04B1112Au;  // "scale"

// HUD counters the radar shows (the coin counter name is 0x00F64CDC, the
// treasure status element 0x00F64CCC).
constexpr uint32_t kHud_CoinCounter = 0xAC86E62Bu;     // "CoinCounter"
constexpr uint32_t kHud_TreasureStatus = 0x937B5F0Au;  // NOTE: name unknown

// Marker flag bits (GoalMarker::flags78).
constexpr uint32_t kMarker_UsePath = 1u << 22;   // the marker asks for a nav path
constexpr uint32_t kMarker_DefaultFlags = 0x80000000u;
constexpr uint32_t kMarker_KeptBits = 0x001FFFFFu;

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
        piece.field_04 = 0;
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
                            (marker.field_04 && marker.field_04 == path->markerField04) ||
                            (marker.field_20 && marker.field_20 == path->markerField20);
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

// TODO(0x0029A598 RadarComponent::RestartGuide): places the guide on the
// goal spline nearest the owner and starts its "OnActivate" state.
void RadarComponent::RestartGuide() {}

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

// TODO(0x0029A978 RadarComponent::Update): the activation logic (radar
// button, refresh and stop requests, the "Compass" trophy count) and the
// coin / bottle / treasure counters it shows while active.
void RadarComponent::Update(float dt)
{
    (void)dt;
}

// TODO(0x0029B5F0 RadarComponent::UpdateGuide): moves the guide along the
// goal spline at its speed, turning it to face the way it flies.
void RadarComponent::UpdateGuide(float dt)
{
    (void)dt;
}

// TODO(0x0029D2A8 RadarComponent::UpdatePaths): fades and places the path
// pieces (0x0029BD38, 0x0029C0E8, 0x0029C240).
void RadarComponent::UpdatePaths(float dt)
{
    (void)dt;
}

// TODO(0x0029DFC0 RadarComponent::BuildPaths): a new path (0x002997C8,
// 0x0029D8B0) for every marker no path matches yet.
void RadarComponent::BuildPaths(const goals::GoalMarkerList& list)
{
    (void)list;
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

// TODO(0x0029E820 RadarComponent::CollectCounterMarker): a marker for the
// job manager's counter once its target count is reached.
void RadarComponent::CollectCounterMarker(goals::GoalMarkerList* list)
{
    (void)list;
}

// TODO(0x0029E958 RadarComponent::CollectTriggerMarkers): markers for the
// job triggers of the jobs the owner may start, and for the level exit.
void RadarComponent::CollectTriggerMarkers(goals::GoalMarkerList* list)
{
    (void)list;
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
        CollectCounterMarker(&list);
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

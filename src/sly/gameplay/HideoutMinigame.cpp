// openTIT - The hideout minigame: construction, set-up and shutdown (see
// HideoutMinigame.h).
#include "sly/gameplay/HideoutMinigame.h"

#include "ape/anim/ApeAnimScript.h"
#include "ape/anim/ApeAnimScriptVars.h"
#include "ape/core/ApeString.h"
#include "ape/core/ApeBitFlags.h"
#include "sly/game/AudioVoices.h"
#include "ape/level/ApeGui.h"
#include "ape/math/ApeMatrixOps.h"
#include "ape/world/ApeBase.h"
#include "ape/world/ApeObj.h"
#include "sly/anim/AnimController.h"
#include "sly/camera/CameraMode.h"
#include "sly/components/AnimComponent.h"
#include "sly/components/ComponentHooks.h"
#include "sly/entity/Entity.h"
#include "sly/entity/EntityDef.h"
#include "sly/entity/GameCamera.h"
#include "sly/game/AppRuntime.h"
#include "sly/game/AudioSystem.h"
#include "sly/game/GamePlayer.h"
#include "sly/game/GameScripts.h"
#include "sly/game/SlyGame.h"
#include "sly/game/Upgrades.h"
#include "sly/game/goals/JobManager.h"
#include "sly/game/hud/HudManager.h"
#include "sly/game/hud/HudEpisodeElements.h"
#include "sly/game/hud/HudJobList.h"
#include "sly/game/SlyGameStateData.h"
#include "ape/sys/ApeFrameClock.h"
#include "ape/sys/ApeGeometry.h"
#include "ape/xml/ApeStringTable.h"
#include "sly/game/Localization.h"
#include "sly/game/SpawnManager.h"
#include "sly/gameplay/BvpTuning.h"
#include "sly/gameplay/MinigameClasses.h"
#include "sly/levels/script/ScriptVars.h"
#include "agl/AglRenderTarget.h"
#include "ape/world/ApeProcAnim.h"
#include "sly/camera/CameraSettings.h"

#include "sly/camera/CameraModes.h"
#include "ape/world/ApeInstances.h"
#include "ape/world/ApeSceneSetup.h"
#include "sly/game/ObjectHelpers.h"
#include "ape/math/ApeMath.h"
#include <algorithm>
#include <cmath>
#include "sly/game/GameMath.h"

namespace sly {
namespace gameplay {

namespace {

// Director script variables (NOTE: names unknown).
constexpr uint32_t kVar_Camera = ape::NameHash("Camera");  // object: the game camera
constexpr uint32_t kVar_HiddenView = ape::NameHash("TreasureSelectIndicator");  // object hidden when the hideout opens
constexpr uint32_t kVar_CostumeView = ape::NameHash("CostumeSelectIndicator");  // object: the costume view target
constexpr uint32_t kVar_CharacterView = 0xBE907220u;   // object: the character view target
constexpr uint32_t kVar_LevelView = ape::NameHash("VanSelectIndicator");  // object: the level select view target
constexpr uint32_t kVar_ArcadeView = 0xDB0CC563u;      // object: the arcade view target
constexpr uint32_t kVar_TreasureA = ape::NameHash("DoorL");  // object
constexpr uint32_t kVar_TreasureB = 0x03E35A64u;       // object
constexpr uint32_t kVar_TreasuresReady = ape::NameHash("playDoorAnims");  // int
constexpr uint32_t kVar_Flag24 = ape::NameHash("pingPongAvailable");  // int: flags618 bit 24
constexpr uint32_t kVar_NoOpenJob = ape::NameHash("arcadeAvailable");  // int: no job, or the job is complete
constexpr uint32_t kVar_PendingLevel = ape::NameHash("HideoutName");  // hash: the level travelled to
constexpr uint32_t kVar_BoardMissing = ape::NameHash("CameraShake");  // int: the level board is not the "TimeMachineWest" one

constexpr uint32_t kVar_This = ape::NameHash("this");

constexpr uint32_t kFlag24 = 1u << 24;
constexpr uint32_t kFlag_OpenedInJob = 1u << 25;
constexpr uint32_t kFlag_OpenedAfterJob = 1u << 27;
constexpr uint32_t kFlags_ClearedOnClose = 0x1E000000u;   // bits 25..28

constexpr uint32_t kLevelBoardDef = ape::NameHash("TimeMachineWest");

ape::ApeAnimScriptObjectVar* ObjectVar(ape::ApeAnimScriptInstance* script, uint32_t name)
{
    if (!script)
        return nullptr;
    ape::ApeAnimScriptVar* var = script->FindVar(name);
    if (!var || var->GetType() != ape::AnimScriptVarType::Object)
        return nullptr;
    return static_cast<ape::ApeAnimScriptObjectVar*>(var);
}

ape::world::ApeObj* BoundObject(ape::ApeAnimScriptInstance* script, uint32_t name)
{
    ape::ApeAnimScriptObjectVar* var = ObjectVar(script, name);
    return var ? var->GetSceneObject() : nullptr;
}

template <typename Var>
Var* TypedVar(ape::ApeAnimScriptInstance* script, uint32_t name, ape::AnimScriptVarType type)
{
    if (!script)
        return nullptr;
    ape::ApeAnimScriptVar* var = script->FindVar(name);
    return var && var->GetType() == type ? static_cast<Var*>(var) : nullptr;
}

// Binds an object variable to an entity's world object (and its animation
// controller as the variable's data), or clears it.
void BindEntity(ape::ApeAnimScriptObjectVar* var, entity::Entity* entity)
{
    if (!var)
        return;
    var->SetSceneObject(entity ? entity->object : nullptr);
    var->SetAnimController(entity ? entity->animController : nullptr);
}

void SetAlwaysAnimate(entity::Entity* entity, bool on)
{
    if (auto* controller = static_cast<anim::AnimController*>(entity->animController)) {
        if (on)
            controller->flags |= anim::AnimController::kFlag_AlwaysAnimate;
        else
            controller->flags &= uint16_t(~anim::AnimController::kFlag_AlwaysAnimate);
    }
}

// Runs the global script `script` with "this" bound to `entity`'s object.
void RunEntityScript(uint32_t script, entity::Entity* entity)
{
    ape::ApeAnimScriptInstance* instance = StartObjectScript(script, nullptr, 0, true);
    if (ape::ApeAnimScriptObjectVar* self = ObjectVar(instance, kVar_This))
        BindEntity(self, entity);
}

void RunObjectScript(uint32_t script, ape::world::ApeObj* object)
{
    ape::ApeAnimScriptInstance* instance = StartObjectScript(script, nullptr, 0, true);
    if (ape::ApeAnimScriptObjectVar* self = ObjectVar(instance, kVar_This))
        self->SetSceneObject(object);
}

// Board camera point of a level select page (0 and 1; none for others).
uint32_t LevelPagePoint(int page)
{
    constexpr uint32_t kPoint_LevelPage0 = ape::NameHash("STATIC_IndicatorReplay");
    constexpr uint32_t kPoint_LevelPage1 = ape::NameHash("STATIC_IndicatorTravel");
    return page == 0 ? kPoint_LevelPage0 : (page == 1 ? kPoint_LevelPage1 : 0u);
}

// Puts a view object at `frame` and records the frame's position as the
// view's current and target position.
void PlaceView(ape::world::ApeObj* object, const ape::Matrix34& frame, HideoutMinigame::ViewTarget& view)
{
    view.target = frame.translation;
    view.position = frame.translation;
    view.time = 0.0f;
    object->SetLocal(frame);
    object->MarkDirty();
}

// World frame of the instance `name`, or identity (with a warning) when the
// level has none.
ape::Matrix34 InstanceFrame(uint32_t name, const ape::Matrix34& fallback)
{
    if (ape::world::ApeObj* instance = ape::world::FindInstance(name, 0))
        return instance->GetWorld();
    ape::TempHexString(name);   // NOTE: the console formats a "missing instance" warning
    return fallback;
}

uint32_t DefName(const entity::Entity* entity)
{
    return entity && entity->def ? entity->def->nameHash : 0u;
}

// Pad button of each hideout input (HideoutMinigame::HideoutInput).
constexpr uint32_t kInputButtons[HideoutMinigame::kInputCount] = {
    0x100u, 0x200u, 0x4u, 0x8u, 0x1u, 0x2u, 0x80u, 0x10u, 0x40u, 0x10u, 0x80u, 0x10u,
};

} // namespace

// @func 0x003B835C HideoutMinigame::HideoutMinigame
HideoutMinigame::HideoutMinigame(SlyGame* gameIn, const LevelParams* levelParamsIn, const Mechanic* configIn,
                                 void* ownerIn)
    : Minigame(gameIn, 0, configIn->field_04, ownerIn), levelParams(levelParamsIn), config(configIn),
      stations(10)
{
    arcadeCameraFrom = ape::world::kWorldIdentity;
    field_4D0 = ape::world::kWorldIdentity;
    field_560 = ape::world::kWorldIdentity;
    flags618 = kFlag24;
    flags1C |= 0x2u;
}

// @func 0x0077B194 HideoutMinigame::~HideoutMinigame
// @func 0x0077E92C HideoutMinigame::~HideoutMinigame (deleting)
HideoutMinigame::~HideoutMinigame() = default;

// @func 0x003CB1BC HideoutMinigame::OnGamePaused
void HideoutMinigame::OnGamePaused(bool paused)
{
    if (shownTreasure)
        shownTreasure->SetVisible(!paused, true);
}

// @func 0x003B8C50 HideoutMinigame::BindScriptObjects
void HideoutMinigame::BindScriptObjects()
{
    if (!script)
        return;
    entity::GameCamera* camera = GetGame()->camera;
    BindEntity(ObjectVar(script, kVar_Camera), camera);
    if (camera) {
        camera->SetActive(true);
        SetAlwaysAnimate(camera, true);
    }
    for (Station& station : stations) {
        entity::Entity* character = station.entity;
        if (!character)
            continue;
        character->SetActive(true);
        SetAlwaysAnimate(character, true);
        if (station.config->field_F4)
            BindEntity(ObjectVar(script, station.config->field_F4), character);
    }
}

// @func 0x003BB1AC HideoutMinigame::UnbindScriptObjects
void HideoutMinigame::UnbindScriptObjects()
{
    if (!script)
        return;
    entity::GameCamera* camera = GetGame()->camera;
    BindEntity(ObjectVar(script, kVar_Camera), nullptr);
    if (camera) {
        camera->SetActive(false);
        SetAlwaysAnimate(camera, false);
    }
    for (Station& station : stations) {
        entity::Entity* character = station.entity;
        if (!character)
            continue;
        character->SetActive(false);
        SetAlwaysAnimate(character, false);
        // NOTE: the variable is found by the character's definition name.
        if (const uint32_t name = DefName(character))
            BindEntity(ObjectVar(script, name), nullptr);
    }
}

// @func 0x003B8F30 HideoutMinigame::SetUpArcade
void HideoutMinigame::SetUpArcade(const decltype(Mechanic::station9AF3)& arcade)
{
    constexpr uint32_t kScript_Idle = ape::NameHash("Arcade_Unlocked");
    constexpr uint32_t kScript_NewJob = ape::NameHash("Arcade_Locked");  // NOTE: name from use (a job waits)
    constexpr uint32_t kSignA = 0x5F0F7647u;
    constexpr uint32_t kSignB = ape::NameHash("INST_OutOfOrder1");
    constexpr uint32_t kHud_HighScores = ape::NameHash("ScoreMenuHO");
    constexpr int kRanks = 5;

    ape::world::ApeObj* cabinet = ape::world::FindInstance(arcade.instanceName, 0);
    game::JobManager* jobs = game::GetJobManager();
    const bool noOpenJob = !jobs->currentJob || jobs->currentJob->IsCompleted();
    if (cabinet)
        RunObjectScript(noOpenJob ? kScript_Idle : kScript_NewJob, cabinet);
    if (ape::world::ApeObj* sign = ape::world::FindInstance(kSignA, 0))
        sign->SetVisible(!noOpenJob, true);
    if (ape::world::ApeObj* sign = ape::world::FindInstance(kSignB, 0))
        sign->SetVisible(!noOpenJob, true);

    // The level's high score table: rank, score and initials per row.
    if (hud::HudObject* table = hud::Find(kHud_HighScores)) {
        const auto& scores = g_game->progress.arcade[g_game->levelParams->field_15CC];
        for (int rank = 0; rank < kRanks; ++rank) {
            char initials[5] = {scores.initials[rank][0], scores.initials[rank][1], scores.initials[rank][2],
                                scores.initials[rank][3], '\0'};
            const uint32_t field = uint32_t(rank) * 3;
            hud::SetFieldText(table, ape::TempFormat("%d.", rank + 1), field + 4);
            hud::SetFieldText(table, ape::TempFormat("%d", scores.scores[rank]), field + 5);
            hud::SetFieldText(table, initials, field + 6);
        }
    }

    arcadeHashes[0] = arcade.field_14;
    arcadeHashes[1] = arcade.field_18;
    arcadeHashes[2] = arcade.field_1C;
    arcadeHashes[3] = arcade.field_20;
}

// @func 0x003B92D8 HideoutMinigame::StartCostumeScripts
void HideoutMinigame::StartCostumeScripts(const decltype(Mechanic::costumeSelect)& costumes, uint32_t* selected)
{
    game::JobManager* jobs = game::GetJobManager();
    *selected = 0;
    for (uint32_t i = 0; i < costumes.count; ++i) {
        const LevelParams::CostumeEntry& costume = costumes.costumes[i];
        if (entity::Entity* cabinet = entity::FindEntity(costume.instance))
            RunEntityScript(jobs->IsJobValueFlagged(costume.entityDef) ? costume.unlockedScript : costume.lockedScript,
                            cabinet);
    }
    if (ape::world::ApeObj* view = BoundObject(script, kVar_CostumeView)) {
        if (!jobs->IsJobValueFlagged(config->costumeSelect.costumes[selectedCostume].entityDef))
            view->SetVisible(false, true);
    }
}

// @func 0x003B94C8 HideoutMinigame::SpawnStations
void HideoutMinigame::SpawnStations(const Mechanic& mechanic, uint32_t* selected)
{
    constexpr uint32_t kName_Bentley = ape::NameHash("Bentley");
    constexpr uint32_t kName_Bentley2 = ape::NameHash("BentleyBartender");
    constexpr uint32_t kName_Murray = ape::NameHash("Murray");
    constexpr uint32_t kName_Sly = 0x00014120u;

    game::JobManager* jobs = game::GetJobManager();
    game::Job* job = jobs->currentJob;
    // In the middle of a job (another than the last started one) the
    // characters' alternative names count.
    const bool midJob = job && job != jobs->LastStartedJob();
    stations.Clear();
    ape::ApeTArray<game::Episode::HideoutCharacter> offered(12);
    jobs->CollectHideoutCharacters(offered);

    bool selectionMade = false;
    for (uint32_t i = 0; i < mechanic.stationCount; ++i) {
        const StationConfig& config = mechanic.stations[i];
        const uint32_t name = ape::HashNameNoCase(config.field_04);
        bool isOffered = false;
        for (const auto& character : offered) {
            const uint32_t offeredName = midJob && character.originalName ? character.originalName : character.name;
            if (offeredName == name) {
                isOffered = true;
                break;
            }
        }
        if (!(config.persistent && midJob) && !isOffered && job)
            continue;

        entity::EntityDef* def = entity::FindEntityDef(config.def);
        if (!def) {
            // A station without its character.
            if (config.def) {
                Station station;
                const ape::Vec3 origin = ape::world::kWorldIdentity.translation;
                station.position = origin;
                station.targetPosition = origin;
                stations.PushBack(station);
            }
            continue;
        }

        // The character stands at the station point (else at the origin).
        ape::Matrix34 frame = ape::world::kWorldIdentity;
        if (config.spawnPointStart) {
            if (ape::world::ApeObj* point = ape::world::FindObject(config.spawnPointStart, ape::world::kObjType_PointInstance))
                frame = point->GetLocal();
        }
        entity::EntityPlacement placement(ape::TempFormat("Hideout_Selectable_%i", int(i)), nullptr);
        placement.transform = frame;
        entity::Entity* character = entity::SpawnEntity(config.def, placement);
        if (!character)
            continue;

        if (name == kName_Bentley || name == kName_Bentley2)
            bentleyStation = character;
        else if (name == kName_Sly)
            slyStation = character;
        else if (name == kName_Murray)
            murrayStation = character;
        character->AddRef();

        Station station;
        ape::QuatFromMatrix34(station.rotation, frame);
        ape::QuatFromMatrix34(station.targetRotation, frame);
        station.position = frame.translation;
        station.targetPosition = frame.translation;
        station.entity = character;
        if (jobs->CurrentStageUsesCharacter(name)) {
            if (ape::world::ApeObj* geometry = ape::world::FindGeomInstance(config.field_E8)) {
                station.marker = geometry->Clone(5);
                if (station.marker) {
                    station.marker->SetVisible(true, true);
                    if (ape::world::ApeObj* at = ape::world::FindInstance(config.indicatorObj, 0)) {
                        station.marker->SetLocal(at->GetWorld());
                        station.marker->MarkDirty();
                    }
                }
            }
        }
        const uint32_t pointNames[5] = {config.field_CC, config.field_D0, config.field_D4, config.field_D8,
                                        config.field_DC};
        for (int p = 0; p < 5; ++p)
            if (pointNames[p])
                station.points[p] = ape::world::FindObject(pointNames[p], ape::world::kObjType_PointInstance);
        station.config = &config;
        stations.PushBack(station);

        // The station to start on: the character of the current job's
        // stage, else (without a job) the last default station.
        if (selectionMade)
            continue;
        if (job) {
            const uint8_t stage = job->CurrentStage();
            for (uint8_t s = 0; s < job->stageCount; ++s) {
                const game::Episode& entry = job->stages[s];
                if (entry.order == stage && entry.associatedDef == name) {
                    selectionMade = true;
                    *selected = uint32_t(stations.Count()) - 1;
                    break;
                }
            }
        } else if (config.startSelected) {
            *selected = uint32_t(stations.Count()) - 1;
        }
    }
}

// @func 0x003B9ED8 HideoutMinigame::Reset
void HideoutMinigame::Reset()
{
    static const uint8_t kNoTint[4] = {0, 0, 0, 0};   // 0x01164CA4
    constexpr uint32_t kEntity62C = 0xA1B86543u;
    constexpr uint32_t kEntity634 = 0x155B95D2u;
    constexpr uint32_t kEntity64C = 0xDBC6BC18u;
    constexpr uint32_t kClip_BoardIdle = ape::NameHash("Hideout_Idle_shut");
    constexpr uint32_t kGeom_UpgradeMarker = ape::NameHash("STATIC_ThiefNetHO");
    constexpr uint32_t kPoint_UpgradeMarker = ape::NameHash("STATIC_ThiefNetNew");
    constexpr uint32_t kHud_ButtonLeft = ape::NameHash("LeftButtonPrimary");
    constexpr uint32_t kHud_ButtonRight = ape::NameHash("RightButtonPrimary");
    constexpr uint32_t kHud_TreasureStatus = ape::NameHash("Ticker");  // console global 0x00F64CCC
    constexpr uint32_t kPoint_Arcade = ape::NameHash("STATIC_IndicatorArcade");
    constexpr uint32_t kSound_Costume = 0x97DD65BBu;
    constexpr uint32_t kSound_Hub = 0x0DF282B2u;
    constexpr float kCostumeViewHeight = 2.75f;
    constexpr float kViewBlend = 0.25f;
    constexpr int kCostumeSlots = 5;

    game::JobManager* jobs = game::GetJobManager();
    // Back from a job (or from the job board): its job is the current one.
    if (game::IsInJob())
        jobs->SelectJobByValue(game::CurrentJobValue());
    else if (game::ProgressFlag149())
        jobs->SelectJobByValue(game::ProgressField14C());

    entity62C = entity::FindEntity(kEntity62C);
    levelBoard = entity::FindEntity(config->levelSelect.field_10[0]);
    entity634 = entity::FindEntity(kEntity634);
    entity64C = entity::FindEntity(kEntity64C);

    SpawnStations(*config, &selectedStation);
    RefreshStationStates();
    promptKind = 0;
    StartCostumeScripts(config->costumeSelect, &selectedCostume);
    SetUpArcade(config->station9AF3);
    if (levelBoard) {
        if (auto* anim = static_cast<components::AnimComponent*>(levelBoard->GetCharacterComponent()))
            anim->PlayAnim(1.0f, 0.25f, 0.0f, 0.0f, kClip_BoardIdle, 0, false, -1);
    }
    BindScriptObjects();
    SetState(0, 0);

    // The button hints show unless the current episode is about to play
    // its start movie or the last job ended with a movie.
    bool hints = true;
    game::Job* episode = jobs->CurrentEpisode();
    if (episode && episode == jobs->currentJob && !episode->Flag80() && episode->startMovie[0])
        hints = false;
    else if (const game::Episode* finished = jobs->lastFinished;
             finished && !finished->field_194 && finished->movieOnJobComplete[0])
        hints = false;
    if (hints) {
        hud::ShowTextByName(0.0f, kHud_ButtonLeft, "$HIDEOUT_BUTTON_LEFT", true, false, nullptr, kNoTint);
        hud::ShowTextByName(0.0f, kHud_ButtonRight, "$HIDEOUT_BUTTON_RIGHT", true, false, nullptr, kNoTint);
        if (hud::HudObject* status = hud::Find(kHud_TreasureStatus))
            status->ShowText(-1.0f, "", true, false, nullptr, kNoTint);
    }

    // A new upgrade waits: its marker stands at its point.
    if (AnyNewUpgrade()) {
        if (ape::world::ApeObj* geometry = ape::world::FindGeomInstance(kGeom_UpgradeMarker)) {
            upgradeMarker = geometry->Clone(5);
            if (ape::world::ApeObj* at = ape::world::FindInstance(kPoint_UpgradeMarker, 0); at && upgradeMarker) {
                upgradeMarker->SetVisible(true, true);
                upgradeMarker->SetLocal(at->GetWorld());
                upgradeMarker->MarkDirty();
            }
        }
    }

    // The director script's view objects go to their camera points.
    if (ape::world::ApeObj* hidden = BoundObject(script, kVar_HiddenView))
        hidden->SetVisible(false, true);

    if (ObjectVar(script, kVar_CostumeView)) {
        const LevelParams::CostumeEntry& costume = config->costumeSelect.costumes[selectedCostume];
        if (entity::Entity* cabinet = entity::FindEntity(costume.instance)) {
            ape::Matrix34 frame = cabinet->transform;
            frame.translation.y += kCostumeViewHeight;
            const float scale = g_mechanicHideoutCostumeScaleNear;
            if (ape::world::ApeObj* view = BoundObject(script, kVar_CostumeView)) {
                view->SetLocal(frame);
                view->MarkDirty();
                view->SetScale({scale, scale, scale, 0.0f}, true);
            }
            costumeView.position = frame.translation;
            costumeView.target = frame.translation;
            costumeScale = scale;
            costumeTargetScale = scale;
            costumeTime = 0.0f;
            costumeBlend = kViewBlend;
        }
    }

    if (ape::world::ApeObj* view = BoundObject(script, kVar_CharacterView); view && selectedStation < stations.Count()) {
        const Station& station = stations[selectedStation];
        const ape::Matrix34 frame = InstanceFrame(station.config->indicatorObj, station.entity->transform);
        characterView.target = frame.translation;
        characterView.position = frame.translation;
        characterBlend = kViewBlend;
        view->SetLocal(frame);
        view->MarkDirty();
        // While the current stage uses the selected character its station
        // marker shows instead.
        if (jobs->CurrentStageUsesCharacter(ape::HashNameNoCase(station.config->field_04))) {
            view->SetVisible(false, true);
            if (Station& current = stations[selectedStation]; current.marker)
                current.marker->SetVisible(true, true);
        } else {
            view->SetVisible(true, true);
        }
    }

    if (ape::world::ApeObj* view = BoundObject(script, kVar_LevelView)) {
        PlaceView(view, InstanceFrame(LevelPagePoint(levelPage), ape::world::kWorldIdentity), levelView);
        view->SetVisible(false, true);
    }
    if (ape::world::ApeObj* view = BoundObject(script, kVar_ArcadeView)) {
        PlaceView(view, InstanceFrame(kPoint_Arcade, ape::world::kWorldIdentity), arcadeView);
        view->SetVisible(false, true);
    }

    // The costume cabinets: their sound and the rotation they start from.
    for (int i = 0; i < kCostumeSlots; ++i) {
        CostumeSlot& slot = costumeSlots[i];
        slot.sound = audio::CreateSoundName(kSound_Costume, 0);
        if (entity::Entity* cabinet = entity::FindEntity(config->costumeSelect.costumes[i].instance)) {
            ape::QuatFromMatrix34(slot.rotation, cabinet->transform);
            ape::QuatFromMatrix34(slot.targetRotation, cabinet->transform);
        }
    }

    // The treasure room's two entities.
    if (config->doorLeft)
        treasureEntity = entity::FindEntity(config->doorLeft);
    if (config->doorRight)
        treasureEntity2 = entity::FindEntity(config->doorRight);
    if (treasureEntity && treasureEntity2 && script) {
        levels::SetScriptObjectVar(script, kVar_TreasureA, treasureEntity->object);
        levels::SetScriptObjectVar(script, kVar_TreasureB, treasureEntity2->object);
        SetScriptIntVar(script, kVar_TreasuresReady, 1);
    }

    GetGame()->Player(0).Pad().SetMenuHold(true);

    const bool flag24 = slyStation && bentleyStation && levelBoard && DefName(levelBoard) != kLevelBoardDef;
    flags618 = flag24 ? (flags618 | kFlag24) : (flags618 & ~kFlag24);
    if (script) {
        using IntVar = ape::ApeAnimScriptIntVar;
        if (auto* var = TypedVar<IntVar>(script, kVar_Flag24, ape::AnimScriptVarType::Int))
            var->SetInt(flag24 ? 1 : 0);
        if (auto* var = TypedVar<IntVar>(script, kVar_NoOpenJob, ape::AnimScriptVarType::Int))
            var->SetInt(!jobs->currentJob || jobs->currentJob->IsCompleted() ? 1 : 0);
        if (auto* var = TypedVar<ape::ApeAnimScriptHashVar>(script, kVar_PendingLevel, ape::AnimScriptVarType::Hash))
            var->SetHash(g_game->pendingLevelHash);
    }

    if (game::IsInJob())
        flags618 |= kFlag_OpenedInJob;
    else if (game::ProgressFlag149())
        flags618 |= kFlag_OpenedAfterJob;
    jobs->SetInJob(false);
    game::SetProgressFlag149(false);
    SetScriptIntVar(script, kVar_BoardMissing, levelBoard && DefName(levelBoard) == kLevelBoardDef ? 0 : 1);
    hubSound = audio::CreateSoundName(kSound_Hub, 0);
    // NOTE: with the SD HUD layout the console also clears byte +0x09 of
    // every camera mode of type 5 on the camera's stack (that mode class is
    // not identified).
}

// @func 0x003BB420 HideoutMinigame::CleanUp
void HideoutMinigame::CleanUp()
{
    delete subGame;
    subGame = nullptr;
    if (script)
        UnbindScriptObjects();

    for (Station& station : stations) {
        if (station.entity)
            station.entity->Release(false);
        if (station.marker) {
            station.marker->Release();
            station.marker = nullptr;
        }
    }
    stations.Clear();

    if (ape::ApeGuiObject* gui = ape::FindGuiObject("InGame.HUD.Hideout", nullptr))
        gui->SetVisible(false);
    constexpr uint32_t kHud_TreasureStatus = ape::NameHash("Ticker");  // console global 0x00F64CCC
    if (hud::HudObject* status = hud::Find(kHud_TreasureStatus))
        hud::RefreshElement(status);
    if (shownTreasure) {
        shownTreasure->SetVisible(false, false);
        shownTreasure->Release();
        shownTreasure = nullptr;
    }
    for (CostumeSlot& slot : costumeSlots)
        audio::SoundNameRelease(slot.sound);

    if (g_mechanicHideoutDOFEnable)
        g_game->dof.Start(0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, nullptr, 4, false, false, false);
    flags618 &= ~kFlags_ClearedOnClose;

    entity::GameCamera* camera = GetGame()->camera;
    if (camera && arcadeCamera) {
        camera->RemoveMode(-1.0f, arcadeCamera);
        // NOTE: with the SD HUD layout the console also sets byte +0x09 of
        // every camera mode of type 5 on the stack (class not identified).
    }
    delete arcadeCamera;
    arcadeCamera = nullptr;
    if (upgradeMarker) {
        upgradeMarker->Release();
        upgradeMarker = nullptr;
    }
    bentleyStation = nullptr;
    murrayStation = nullptr;
    slyStation = nullptr;
    GetGame()->Player(0).Pad().SetMenuHold(false);
    audio::SoundNameRelease(hubSound);
    hubSound = nullptr;
}

// @func 0x003BE554 HideoutMinigame::LatchInput
void HideoutMinigame::LatchInput(const AppPlayer& pad)
{
    const uint32_t down = pad.inputFlags & pad.inputMask;
    for (int i = kInput_0; i <= kInput_9; ++i)
        latched[i] = latched[i] || (down & kInputButtons[i]) != 0;
}

// @func 0x003C6900 HideoutMinigame::ReadInput
void HideoutMinigame::ReadInput(const AppPlayer& pad, float dt)
{
    if (inputDelay > 0.0f)
        inputDelay = std::max(inputDelay - dt, 0.0f);
    for (bool& input : pressed)
        input = false;
    if (inputDelay <= 0.0f) {
        const uint32_t down = pad.inputFlags & pad.inputMask;
        for (int i = kInput_0; i <= kInput_9; ++i)
            pressed[i] = latched[i] || (down & kInputButtons[i]) != 0;
        pressed[kInput_RawButton80] = (down & kInputButtons[kInput_RawButton80]) != 0;
        pressed[kInput_RawButton10] = (down & kInputButtons[kInput_RawButton10]) != 0;
        // The second player's inputs need the second pad.
        if (!GetGame()->Player(1).Pad().IsPadConnected()) {
            pressed[kInput_7] = false;
            pressed[kInput_RawButton10] = false;
        }
        bool any = false;
        for (int i = kInput_0; i <= kInput_8; ++i)
            any = any || (pressed[i] && i != kInput_7);  // kInput_7 does not delay the next input
        if (any)
            inputDelay = g_mechanicHideoutInputDelayTime;
    }
    for (bool& input : latched)
        input = false;
}

// @func 0x003B8980 HideoutMinigame::ApplySdFov
void HideoutMinigame::ApplySdFov(void* context, entity::Entity* owner)
{
    (void)context;
    (void)owner;
    entity::GameCamera* camera = g_game ? g_game->camera : nullptr;
    if (!camera || !IsSdHudLayout())
        return;
    camera::CameraViewState view;
    entity::CameraView current;
    camera->GetView(current);
    view.transform = current.transform;
    view.fov = current.field_40;
    view.focusDistance = current.field_44;
    view.fov = g_mechanicHideout43FOV;
    camera->SetView(view, false);
}

// @func 0x003B8AD0 HideoutMinigame::AnimateObject
bool HideoutMinigame::AnimateObject(ape::world::ApeObj* object, void* dt)
{
    ape::world::ApeRenderNode* node = object->GetRenderNode();
    if (!node)
        return true;
    ape::Matrix34 frame = ape::world::kWorldIdentity;
    if (ape::world::AnimateProcAnim(*node, *static_cast<const float*>(dt), frame)) {
        object->SetWorldTransform(frame);
        if (object->GetType() == ape::world::kObjType_GeomInstance)
            object->OnBoundsChanged();
    } else {
        object->SetLocal(frame);
        object->MarkDirty();
    }
    return true;
}

// @func 0x003BB8AC HideoutMinigame::PlaceStations
void HideoutMinigame::PlaceStations(int view, entity::Entity* except)
{
    game::JobManager* jobs = game::GetJobManager();
    const bool flag24 = (flags618 & kFlag24) != 0;
    for (Station& station : stations) {
        entity::Entity* character = station.entity;
        if (!character || character == except)
            continue;
        const bool slyOrBentley = character == slyStation || character == bentleyStation;
        const bool noOpenJob = !jobs->currentJob || jobs->currentJob->IsCompleted();
        auto pointFrame = [&](int index, const ape::Matrix34& fallback) -> ape::Matrix34 {
            return station.points[index] ? station.points[index]->GetLocal() : fallback;
        };
        const ape::Matrix34& identity = ape::world::kWorldIdentity;
        ape::Matrix34 frame = identity;
        switch (view) {
        case 0:
            frame = pointFrame(0, identity);
            break;
        case 1:
            frame = pointFrame(1, identity);
            break;
        case 2:
            if (character == murrayStation && !noOpenJob) {
                frame = this->view == kView_Arcade ? character->transform : pointFrame(0, identity);
            } else if (station.points[2]) {
                frame = station.points[2]->GetLocal();
                if (this->view == kView_Arcade && slyOrBentley && flag24)
                    frame = pointFrame(3, frame);
            }
            break;
        case 3:
            if ((character == murrayStation && noOpenJob) || (slyOrBentley && !flag24))
                frame = character->transform;
            else
                frame = pointFrame(3, identity);
            break;
        case 4:
            frame = pointFrame(4, identity);
            break;
        default:
            break;
        }
        ape::QuatFromMatrix34(station.rotation, character->transform);
        station.position = character->Position();
        ape::QuatFromMatrix34(station.targetRotation, frame);
        station.targetPosition = frame.translation;
        stationBlendTime = config->field_00;
    }
}

void HideoutMinigame::RefreshStationStates()
{
    MarkStations(Station::kState_Selectable, nullptr, true);
}

void HideoutMinigame::MarkStations(uint32_t state, entity::Entity* skip, bool needEntity)
{
    game::JobManager* jobs = game::GetJobManager();
    for (Station& station : stations) {
        if ((needEntity && !station.entity) || station.entity == skip)
            continue;
        station.state = state;
        if (jobs->currentJob == jobs->LastStartedJob() &&
            !jobs->HideoutCharacterSelectable(ape::HashNameNoCase(station.config->field_04)))
            station.state = Station::kState_Unavailable;
        station.flags |= Station::kFlag_PlayState;
    }
}

void HideoutMinigame::MarkStation(entity::Entity* character, uint32_t state)
{
    for (Station& station : stations) {
        if (station.entity == character) {
            station.state = state;
            station.flags |= Station::kFlag_PlayState;
        }
    }
}

namespace {
constexpr uint32_t kState_Arcade = ape::NameHash("Hideout_Arcade_Idle");  // NOTE: station state names unknown
constexpr uint32_t kState_Van = 0x32A3716Cu;
constexpr uint32_t kState_VanBoard = ape::NameHash("Hideout_TimeMachine_Open_NoVan");
constexpr uint32_t kPart_SlyExtra = ape::NameHash("SlyCrook");  // NOTE: a part of Sly's character
constexpr uint32_t kHud_Hint = 0x0001447Bu;

void PlayIdleClip(entity::Entity* entity)
{
    constexpr uint32_t kClip_Idle = ape::NameHash("Hideout_Idle");
    if (!entity)
        return;
    if (auto* anim = static_cast<components::AnimComponent*>(entity->GetCharacterComponent()))
        anim->PlayAnim(1.0f, 0.25f, 0.0f, 0.0f, kClip_Idle, 0, false, -1);
}

void SetPartVisible(entity::Entity* character, uint32_t part, bool visible)
{
    if (!character)
        return;
    if (entity::Entity* piece = character->FindDescendant(part))
        piece->SetVisible(visible, true, true, true);
}

bool NoOpenJob()
{
    game::Job* job = game::GetJobManager()->currentJob;
    return !job || job->IsCompleted();
}
} // namespace

// @func 0x003C5588 HideoutMinigame::LeaveThiefNetView
void HideoutMinigame::LeaveThiefNetView()
{
    PlayIdleClip(entity634);
    if (entity::GameCamera* camera = GetGame()->camera; camera && thiefNetCamera) {
        camera->RemoveMode(-1.0f, thiefNetCamera);
        delete thiefNetCamera;
        thiefNetCamera = nullptr;
    }
    if (NextView() == kView_Arcade) {
        MarkStations(kState_Arcade, nullptr, true);
        PlaceStations(kView_Arcade, nullptr);
        SetPartVisible(slyStation, kPart_SlyExtra, false);
    }
    hud::ShowByName(kHud_Hint, false, true, false);
}

// @func 0x003C5878 HideoutMinigame::LeaveArcadeView
void HideoutMinigame::LeaveArcadeView()
{
    if (entity::GameCamera* camera = GetGame()->camera; camera && arcadeCamera)
        camera->RemoveMode(-1.0f, arcadeCamera);
    delete arcadeCamera;
    arcadeCamera = nullptr;
    SetPartVisible(slyStation, kPart_SlyExtra, true);
    if (NextView() != kView_Van)
        return;
    const bool noOpenJob = NoOpenJob();
    PlaceStations(kView_Van, nullptr);
    if (noOpenJob)
        MarkStations(kState_Van, bentleyStation, false);
    if (levelBoard && DefName(levelBoard) == kLevelBoardDef)
        MarkStation(bentleyStation, kState_VanBoard);
}

// @func 0x003C5B54 HideoutMinigame::LeaveVanView
void HideoutMinigame::LeaveVanView()
{
    if (NextView() == kView_Arcade) {
        const bool noOpenJob = NoOpenJob();
        if (levelBoard && DefName(levelBoard) != kLevelBoardDef) {
            MarkStations(kState_Arcade, noOpenJob ? murrayStation : nullptr, false);
        } else {
            MarkStation(slyStation, kState_Arcade);
            if (!noOpenJob)
                MarkStation(murrayStation, kState_Arcade);
        }
        PlaceStations(kView_Arcade, nullptr);
        SetPartVisible(slyStation, kPart_SlyExtra, false);
    }
    hud::ShowByName(kHud_Hint, false, true, false);
}

// @func 0x003C5E38 HideoutMinigame::LeaveCostumeView
void HideoutMinigame::LeaveCostumeView()
{
    PlayIdleClip(entity634);
    if (NextView() != kView_Van)
        return;
    PlaceStations(kView_Van, nullptr);
    MarkStations(kState_Van, bentleyStation, false);
    if (levelBoard && DefName(levelBoard) == kLevelBoardDef)
        MarkStation(bentleyStation, kState_VanBoard);
}

// @func 0x003BC718 HideoutMinigame::ShowLevelSelect
void HideoutMinigame::ShowLevelSelect()
{
    static const uint8_t kNoTint[4] = {0, 0, 0, 0};   // 0x01164CA4
    constexpr uint32_t kHud_TreasureStatus = ape::NameHash("Ticker");  // console global 0x00F64CCC
    constexpr uint32_t kState_BoardStation = kState_Van;
    constexpr uint32_t kNotify_TimeTravelHint = 0x10u;      // NOTE: progress notification bit 4
    PlayLevelPageState(levelPage, levelPage);
    PlaceStations(view, murrayStation);
    if (levelBoard && DefName(levelBoard) != kLevelBoardDef) {
        for (Station& station : stations) {
            if (station.entity == bentleyStation) {
                station.state = kState_BoardStation;
                station.flags |= Station::kFlag_PlayState;
            }
        }
    }
    if (hud::HudObject* status = hud::Find(kHud_TreasureStatus))
        status->ShowText(-1.0f, "$HIDEOUT_AREA_EPISODE", true, false, nullptr, kNoTint);
    uint32_t& notify = g_game->progress.notifyBits;
    if (notify & kNotify_TimeTravelHint) {
        hud::ShowTextByName(3.0f, kHud_Hint, "$HUD_HINT_TIME_TRAVEL", true, false, nullptr, kNoTint);
        notify &= ~kNotify_TimeTravelHint;
    }
}

// @func 0x003BC8F0 HideoutMinigame::ShowCostumeSelect
void HideoutMinigame::ShowCostumeSelect()
{
    static const uint8_t kNoTint[4] = {0, 0, 0, 0};   // 0x01164CA4
    constexpr uint32_t kHud_TreasureStatus = ape::NameHash("Ticker");  // console global 0x00F64CCC
    constexpr uint32_t kHud_CostumePanel = ape::NameHash("CostumeMenu");
    RefreshStationStates();
    PlaceStations(view, nullptr);
    if (hud::HudObject* status = hud::Find(kHud_TreasureStatus)) {
        const bool any = game::GetJobManager()->CountFlaggedJobs() != 0;
        status->ShowText(-1.0f, any ? "$HIDEOUT_AREA_COSTUME" : "$HIDEOUT_AREA_NO_COSTUME", true, false, nullptr,
                         kNoTint);
    }
    if (hud::HudObject* panel = hud::Find(kHud_CostumePanel)) {
        const LevelParams::CostumeEntry& costume = config->costumeSelect.costumes[selectedCostume];
        panel->SetFieldText(costume.uiTitle, 0);
        panel->SetFieldText(costume.uiDesc, 1);
    }
}

// @func 0x003C1658 HideoutMinigame::RetargetLevelView
void HideoutMinigame::RetargetLevelView()
{
    ape::world::ApeObj* view = BoundObject(script, kVar_LevelView);
    if (!view)
        return;
    const uint32_t point = LevelPagePoint(levelPage);
    ape::Vec3 target = ape::world::kWorldIdentity.translation;
    if (ape::world::ApeObj* instance = ape::world::FindInstance(point, 0))
        target = instance->GetWorld().translation;
    else
        ape::TempHexString(point);   // NOTE: the console formats a "missing instance" warning
    levelView.position = view->GetLocal().translation;
    levelView.target = target;
    levelView.time = 0.0f;
}

// @func 0x003C1450 HideoutMinigame::PinHudToInstance
void HideoutMinigame::PinHudToInstance(uint32_t hudName, uint32_t instanceName)
{
    hud::HudObject* element = hud::Find(hudName);
    if (!element || !element->object)
        return;
    ape::Vec3 at{0.0f, 0.0f, 0.0f, 0.0f};
    if (ape::world::ApeObj* instance = ape::world::FindInstance(instanceName, 0))
        at = instance->GetWorld().translation;
    ape::Matrix34 frame = element->object->GetLocal();
    const float depth = frame.translation.z;
    float screen[4];
    g_game->mainView->WorldToScreen(screen, at);
    float camera[3];
    g_game->hud3dView->ScreenToWorld(camera, {screen[0], screen[1], screen[2], screen[3]});
    frame.translation = {camera[0], camera[1], depth, frame.translation.pad};
    element->object->SetLocal(frame);
    element->object->MarkDirty();
}

// @func 0x003BC6A8 HideoutMinigame::PlayLevelPageState
void HideoutMinigame::PlayLevelPageState(int previousPage, int page)
{
    (void)previousPage;
    uint32_t state = 0;
    if (page == 0)
        state = config->levelSelect.field_10[9];
    else if (page == 1)
        state = config->levelSelect.field_10[6];
    if (state && script)
        script->SetStateAndUpdate(state);
}

// @func 0x003BC538 HideoutMinigame::ShowArcadeStatus
void HideoutMinigame::ShowArcadeStatus()
{
    static const uint8_t kNoTint[4] = {0, 0, 0, 0};   // 0x01164CA4
    constexpr uint32_t kHud_TreasureStatus = ape::NameHash("Ticker");  // console global 0x00F64CCC
    if (hud::HudObject* status = hud::Find(kHud_TreasureStatus)) {
        game::Job* job = game::GetJobManager()->currentJob;
        const bool noOpenJob = !job || job->IsCompleted();
        const char* text = arcadeChoice ? "$HIDEOUT_PINGPONG"
                                     : (noOpenJob ? "$HIDEOUT_AREA_ARCADEON" : "$HIDEOUT_AREA_ARCADEOFF");
        status->ShowText(-1.0f, text, true, false, nullptr, kNoTint);
    }
    if (ape::world::ApeObj* view = BoundObject(script, kVar_ArcadeView))
        view->SetVisible(true, true);
}

// @func 0x003C3784 HideoutMinigame::ShowHint8D2C
void HideoutMinigame::ShowHint8D2C()
{
    constexpr uint32_t kHud_Hint = ape::NameHash("Prompt");
    constexpr uint32_t kState_Hint = ape::NameHash("accept");
    if (hud::HudObject* hint = hud::Find(kHud_Hint))
        hint->SetScriptState(kState_Hint);
    hud::ShowByName(kHud_Hint, false, true, false);
}


// ---------------------------------------------------------------------------
// The update (OnMessage) and the menus.

namespace {

constexpr uint32_t kHud_Prompt = ape::NameHash("Prompt");  // the prompt element (ShowHint8D2C)
constexpr uint32_t kHud_ThiefNetTitle = ape::NameHash("RightButtonSecondary");  // "$BUTTON_TRIANGLE $HIDEOUT_THIEFNET_TITLE"
constexpr uint32_t kHud_E85E = ape::NameHash("ThiefnetNewHeader");  // NOTE: hidden with the ThiefNet title
constexpr uint32_t kHud_ShopList = ape::NameHash("ThiefNetMenu");  // HudSelectionMenu: the ThiefNet shop
constexpr uint32_t kHud_EpisodeSelect = ape::NameHash("TravelMenu");  // HudEpisodeMenu
constexpr uint32_t kHud_JobList = ape::NameHash("ReplayMenu");  // HudType2000 (HudJobList)
constexpr uint32_t kHud_Buttons[2] = {ape::NameHash("LeftButtonPrimary"), ape::NameHash("RightButtonPrimary")};  // left / right switch hints
constexpr uint32_t kHud_StatusElement = ape::NameHash("Ticker");  // console global 0x00F64CCC
const uint8_t kNoTintColor[4] = {0, 0, 0, 0};            // 0x01164CA4

constexpr uint32_t kClip_Idle = ape::NameHash("Hideout_Idle");
constexpr uint32_t kClip_Talk = ape::NameHash("OPEN");  // entity 0xDBC6BC18 while dialogue plays
constexpr uint32_t kClip_StopTalk = ape::NameHash("CLOSE");
constexpr uint32_t kClip_LeaveCharacter = ape::NameHash("Hideout_Deselect");  // the selected character, leaving view 0
constexpr uint32_t kClip_BoardFlip = ape::NameHash("Camera_ReplayScreenToTimeScreen");  // the camera's clip between the board's pages

// Level sub state of the travel dialog (SlyGame layer 1).
constexpr uint8_t kSubState_TravelDialog = 7;

constexpr uint32_t kFlag_AutoLeft = 1u << 25;            // = kFlag_OpenedInJob
constexpr uint32_t kFlag_AutoRight = 1u << 26;
constexpr uint32_t kFlag_AutoRight2 = 1u << 27;          // = kFlag_OpenedAfterJob
constexpr uint32_t kFlag_Talking = 1u << 28;
constexpr uint32_t kFlag_MenuFlip = 1u << 29;            // the episode select flips to the job list
constexpr uint32_t kFlag_MenuBack = 1u << 30;            // a menu returns to the level board
constexpr uint32_t kFlag_MenuFlipBack = 1u << 31;        // the job list flips to the episode select

// Progress notification bits shown as prompts on entering the character
// select (PlayerProgress::notifyBits).
constexpr uint32_t kNotify_Replay = 0x04u;
constexpr uint32_t kNotify_TimeTravel = 0x08u;
constexpr uint32_t kNotify_ThiefNet = 0x80u;

// 0.5 * (1 - cos(pi * t)): eases a move from 0 to 1.
float EaseInOut(float t)
{
    constexpr float kPi = 3.14159265f;
    return 0.5f * (ape::FastCos(kPi * (1.0f - t)) + 1.0f);
}

ape::Vec3 Lerp(const ape::Vec3& from, const ape::Vec3& to, float t)
{
    return {from.x + (to.x - from.x) * t, from.y + (to.y - from.y) * t, from.z + (to.z - from.z) * t, 0.0f};
}

components::AnimComponent* AnimOf(entity::Entity* entity)
{
    return entity ? static_cast<components::AnimComponent*>(entity->GetCharacterComponent()) : nullptr;
}

void PlayClip(entity::Entity* entity, uint32_t clip)
{
    if (components::AnimComponent* anim = AnimOf(entity))
        anim->PlayAnim(1.0f, 0.25f, 0.0f, 0.0f, clip, 0, false, -1);
}

// A menu element is open while its scene object is visible.
bool MenuOpen(const hud::HudObject* element)
{
    return element && element->object && hud::ObjectVisible(element->object);
}

// The element shows its update or idle state (the menu takes input).
bool MenuInteractive(const hud::HudObject* element)
{
    const uint32_t state = element->animState >> 1;
    return state == 2 || state == 3;
}

// The prompt element shows `text` with the yes / no buttons and the status
// element comes up.
bool ShowPrompt(const char* text)
{
    hud::HudObject* prompt = hud::Find(kHud_Prompt);
    if (!prompt)
        return false;
    prompt->SetFieldText(text, 0);
    prompt->SetFieldText("$BUTTON_X $STR_YES $BUTTON_CIRCLE $STR_NO", 1);
    prompt->ShowText(-1.0f, nullptr, true, false, nullptr, kNoTintColor);
    if (hud::HudObject* status = hud::Find(kHud_StatusElement))
        status->Show(false, true, false);
    return true;
}

// The depth of field of the ThiefNet shop / the van's menus fades in or out.
void StartThiefNetDof(bool in)
{
    if (!g_mechanicHideoutDOFEnable)
        return;
    const float focus = g_mechanicHideoutDOFThiefnetFocalDist;
    const float range = g_mechanicHideoutDOFThiefnetFocalRange;
    // NOTE: both directions take the tunable at 0x01088A70.
    g_game->dof.Start(in ? 0.0f : 1.0f, in ? 1.0f : 0.0f, focus, focus, range, range,
                      g_mechanicHideoutDOFThiefnetFadeOutTime, nullptr, 4, false, false, true);
}

void StartVanDof(bool in)
{
    if (!g_mechanicHideoutDOFEnable)
        return;
    const float focus = g_mechanicHideoutDOFVanFocalDist;
    const float range = g_mechanicHideoutDOFVanFocalRange;
    g_game->dof.Start(in ? 0.0f : 1.0f, in ? 1.0f : 0.0f, focus, focus, range, range,
                      in ? g_mechanicHideoutDOFVanFadeInTime : g_mechanicHideoutDOFVanFadeOutTime, nullptr, 4,
                      false, false, true);
}

} // namespace

const LevelParams::StationView& HideoutMinigame::ViewConfig(int index) const
{
    switch (index) {
    case kView_Character: return config->characterSelect.view;
    case kView_Costume: return config->costumeSelect.view;
    case kView_Van: return config->levelSelect.view;
    case kView_Arcade: return config->station9AF3.view;
    default: return config->treasures.view;
    }
}

// @func 0x003C98F8 HideoutMinigame::OnMessage
bool HideoutMinigame::OnMessage(const Message& message)
{
    SlyGame* owner = GetGame();
    AppPlayer& pad = owner->Player(0).Pad();
    g_game->AddCallback(1, reinterpret_cast<void*>(&HideoutMinigame::ApplySdFov), this, nullptr);
    pad.SetMenuHold(true);

    if (message.type == kMsg_Update) {
        const float dt = message.dt;
        bool handled = false;
        switch (GetState(0)) {
        case 0:
            // The hideout opens: the episode's start movie (or the movie of
            // the job that just ended) plays once, then the camera moves to
            // the character select.
            if (game::JobManager* jobs = game::GetJobManager()) {
                static const float kBoxScale[2] = {1.0f, 1.0f};    // NOTE: console globals 0x01164AF4 /
                static const float kBoxOffset[2] = {0.0f, 0.0f};   // 0x01164AFC (float pairs (1,1) / (0,0))
                // PC: black at once, so the hideout does not show between the loading screen and the movie.
                const auto goBlack = [owner] {
                    owner->screenFade.Start(0.0f, {0, 0, 0, 0xFF}, {0, 0, 0, 0xFF}, false, true);
                };
                game::Job* episode = jobs->CurrentEpisode();
                if (episode && episode == jobs->currentJob && !episode->Flag80() && episode->startMovie[0]) {
                    owner->ShowMessageBox(episode->startMovie, kBoxScale, kBoxOffset);
                    goBlack();
                    episode->SetFlag80(true);
                } else if (game::Episode* finished = jobs->lastFinished;
                           finished && !finished->field_194 && finished->movieOnJobComplete[0]) {
                    owner->ShowMessageBox(finished->movieOnJobComplete, kBoxScale, kBoxOffset);
                    goBlack();
                    jobs->SetCompletionMovieShown(true);
                }
            }
            SetState(0, 10);
            SetState(1, 0);
            ChangeData().scriptState = config->field_08;
            ChangeData().nextView = kView_Character;
            ChangeData().reenter = true;
            return true;
        case 1:
            ReadInput(pad, dt);
            if (SwitchViews())
                return true;
            switch (view) {
            case kView_Character: UpdateCharacterView(dt); break;
            case kView_Costume: UpdateCostumeView(dt); break;
            case kView_Van: UpdateLevelView(dt); break;
            case kView_Arcade: UpdateArcadeView(dt); break;
            case kView_ThiefNet: UpdateTreasureView(dt); break;
            default: break;
            }
            break;
        case 2: ReadInput(pad, dt); handled = UpdateShop(); break;
        case 3: ReadInput(pad, dt); handled = UpdateLevelView(dt); break;
        case 4: ReadInput(pad, dt); handled = UpdateEpisodeSelect(); break;
        case 5: ReadInput(pad, dt); handled = UpdateJobList(); break;
        case 6: ReadInput(pad, dt); handled = UpdateState6(dt); break;
        case 7: ReadInput(pad, dt); handled = UpdateState7(dt); break;
        case 8: ReadInput(pad, dt); handled = UpdateCostumeView(dt); break;
        case 9: ReadInput(pad, dt); handled = UpdateTreasureView(dt); break;
        case 10: {
            // The camera moves to another view.
            if (TimeInState(1) > 0.5f)
                LatchInput(pad);
            ViewChange& change = ChangeData();
            const int step = GetState(1);
            if (step == 0) {
                if (script && change.scriptState)
                    script->SetStateAndUpdate(change.scriptState);
                inputDelay = 0.0f;
                SetState(1, 1);
                break;
            }
            if (step != 1)
                break;
            // The move lasts as long as the director script's state or the
            // camera's animation, whichever is longer.
            entity::GameCamera* camera = owner->camera;
            float duration = script && script->GetState() ? script->GetState()->GetDuration() : 0.0f;
            duration = std::max(duration, camera->GetAnimDuration(0));

            levelView.time += dt;
            if (ape::world::ApeObj* object = BoundObject(script, kVar_LevelView)) {
                ape::Matrix34 frame = ape::world::kWorldIdentity;
                frame.translation = Lerp(levelView.position, levelView.target,
                                         EaseInOut(std::min(levelView.time * 4.0f, 1.0f)));
                object->SetLocalTransform(frame);
            }

            costumeTime += dt;
            if (ape::world::ApeObj* object = BoundObject(script, kVar_CostumeView)) {
                const LevelParams::CostumeEntry& costume = config->costumeSelect.costumes[selectedCostume];
                if (entity::FindEntity(costume.instance)) {
                    ape::Matrix34 frame = object->GetLocal();
                    const float t = EaseInOut(std::min(costumeTime / costumeBlend, 1.0f));
                    frame.translation = Lerp(costumeView.position, costumeView.target, t);
                    if (t >= 1.0f) {
                        costumeView.position = costumeView.target;
                        costumeScale = costumeTargetScale;
                    }
                    object->SetLocalTransform(frame);
                    const float scale = costumeScale + (costumeTargetScale - costumeScale) * t;
                    object->SetScale({scale, scale, scale, 0.0f}, true);
                }
            }

            // The costumes turn towards their new facing.
            if (costumeTurnDuration > 0.0f) {
                for (CostumeSlot& slot : costumeSlots) {
                    if (!slot.turning || costumeTurnDuration <= 0.0f)
                        continue;
                    const float t = EaseInOut(std::min(costumeTurnTime / costumeTurnDuration, 1.0f));
                    ape::Vec4 rotation;
                    ape::QuatSlerp(rotation, slot.rotation, slot.targetRotation, t);
                    ape::Matrix34 frame;
                    ape::Matrix34FromQuat(frame, rotation, slot.turning->Position());
                    ape::Matrix34NormalizeAxes(frame);
                    slot.turning->SetTransform(frame);
                    if (costumeTurnTime >= costumeTurnDuration) {
                        slot.turning = nullptr;
                        if (slot.voice) {
                            audio::StopVoice(slot.voice, true);
                            slot.voice = 0;
                        }
                    }
                }
                if (costumeTurnTime >= costumeTurnDuration) {
                    costumeTurnTime = 0.0f;
                    costumeTurnDuration = 0.0f;
                    field_100 = 0.0f;   // console global 0x01164AFC
                    costumeSpin = 0.0f;
                }
                costumeTurnTime += dt;
            }

            if (TimeInState(1) < duration)
                break;
            if (change.action != kAction_None) {
                RunAction(change.action);
                break;
            }
            // Arrived: the new view comes up.
            view = change.nextView;
            switch (view) {
            case kView_ThiefNet: ShowTreasureView(); break;
            case kView_Arcade: ShowArcadeStatus(); break;
            case kView_Van:
                if (change.reenter)
                    PlayLevelPageState(levelPage, levelPage);
                else
                    ShowLevelSelect();
                break;
            case kView_Costume: ShowCostumeSelect(); break;
            case kView_Character:
                if (change.reenter)
                    ReenterCharacterSelect();
                else
                    ShowCharacterSelect();
                break;
            default: break;
            }
            if (script && ViewConfig(view).field_08)
                script->SetState(ViewConfig(view).field_08);
            SetState(0, 1);
            break;
        }
        default:
            break;
        }
        if (handled)
            return true;

        // Entity 0xDBC6BC18 talks while dialogue plays.
        if (entity64C) {
            const bool talking = (flags618 & kFlag_Talking) != 0;
            if (!talking && audio::IsCategoryPlaying(audio::kCategory_Dialog)) {
                PlayClip(entity64C, kClip_Talk);
                flags618 |= kFlag_Talking;
            } else if (talking && !audio::IsCategoryPlaying(audio::kCategory_Dialog)) {
                PlayClip(entity64C, kClip_StopTalk);
                flags618 &= ~kFlag_Talking;
            }
        }
        if (stationBlendTime > 0.0f)
            stationBlendTime = std::max(stationBlendTime - dt, 0.0f);
        // The station characters take their clips and stand at their
        // targets (Sly and Bentley belong to a running sub game).
        for (Station& station : stations) {
            entity::Entity* character = station.entity;
            if (subGame && (character == slyStation || character == bentleyStation))
                continue;
            if (!character || !AnimOf(character))
                continue;
            if (station.flags & Station::kFlag_PlayState) {
                if (!AnimOf(character)->PlayAnim(1.0f, 0.25f, 0.0f, 0.0f, station.state, 0, false, -1) &&
                    station.state == Station::kState_Unavailable)
                    PlayClip(character, kClip_Idle);
                station.flags &= uint8_t(~Station::kFlag_PlayState);
            }
            ape::Matrix34 frame;
            ape::Matrix34FromQuat(frame, station.targetRotation, station.targetPosition);
            character->SetTransform(frame);
        }
        // The costume view object's procedural animations.
        if (ape::world::ApeObj* object = BoundObject(script, kVar_CostumeView)) {
            float frameTime = ape::GetFrameClock().deltaTime;
            object->ForEachInHierarchy(&HideoutMinigame::AnimateObject, &frameTime, true);
        }
    }

    // Every message: the view objects and the shown treasure update their
    // world frames.
    for (uint32_t name : {kVar_ArcadeView, kVar_HiddenView, kVar_CostumeView, kVar_CharacterView}) {
        if (ape::world::ApeObj* object = BoundObject(script, name))
            object->MarkDirty();
    }
    if (shownTreasure) {
        const int type = shownTreasure->GetType();
        if (type >= 8 && type <= 0xE)
            shownTreasure->MarkDirty();
    }
    return true;
}

// Part of OnMessage (0x003C98F8): the camera came back to the character
// select from one of its menus. The switch hints show again, the selection
// is refreshed and a pending notification becomes the prompt: the arcade
// once the running job is complete, else a replay / time travel / ThiefNet
// notification (the ThiefNet one at most three times). Without a prompt
// the ThiefNet title shows (unless the hideout opened during or after a
// job); with one the title elements hide.
void HideoutMinigame::ReenterCharacterSelect()
{
    hud::ShowTextByName(0.0f, kHud_Buttons[0], "$HIDEOUT_BUTTON_LEFT", true, false, nullptr, kNoTintColor);
    hud::ShowTextByName(0.0f, kHud_Buttons[1], "$HIDEOUT_BUTTON_RIGHT", true, false, nullptr, kNoTintColor);
    SelectStation(selectedStation, selectedStation, field_84, field_84);

    uint32_t& notify = g_game->progress.notifyBits;
    const bool afterJob = (flags618 & (kFlag_AutoLeft | kFlag_AutoRight | kFlag_AutoRight2)) != 0;
    bool prompted = false;
    game::JobManager* jobs = game::GetJobManager();
    game::Job* job = jobs->currentJob;
    if (job && job->IsCompleted() && !job->Flag100()) {
        job->SetFlag100(true);
        if (ShowPrompt("$HUD_PROMPT_ARCADE_UNLOCKED")) {
            promptKind = 6;
            prompted = true;
        }
    } else if (!afterJob) {
        if (notify & kNotify_Replay) {
            if (ShowPrompt("$HUD_PROMPT_REPLAY")) {
                promptKind = 3;
                prompted = true;
            }
        } else if (notify & kNotify_TimeTravel) {
            if (ShowPrompt("$HUD_PROMPT_TIME_TRAVEL")) {
                promptKind = 4;
                prompted = true;
            }
        } else if ((notify & kNotify_ThiefNet) && game::CurrentProgress().thiefNetPrompts < 3) {
            if (ShowPrompt("$HIDEOUT_PROMPT_THIEFNET")) {
                promptKind = 2;
                prompted = true;
            }
            ++game::CurrentProgress().thiefNetPrompts;
        }
    }

    if (!prompted && !afterJob) {
        hud::ShowTextByName(0.0f, kHud_ThiefNetTitle, "$BUTTON_TRIANGLE $HIDEOUT_THIEFNET_TITLE", true, false,
                            nullptr, kNoTintColor);
    } else if (prompted && !afterJob) {
        hud::ShowByName(kHud_ThiefNetTitle, false, true, false);
        hud::ShowByName(kHud_Buttons[0], false, true, false);
        hud::ShowByName(kHud_Buttons[1], false, true, false);
    }
    notify &= ~(kNotify_Replay | kNotify_TimeTravel | kNotify_ThiefNet);
}

// @func 0x003C60C8 HideoutMinigame::SwitchViews
bool HideoutMinigame::SwitchViews()
{
    if (promptKind == 6)
        return false;
    // Opened during or after a job: the views switch by themselves until
    // the van (after a job) or the arcade (during a job) comes up.
    if (flags618 & (kFlag_AutoRight | kFlag_AutoRight2)) {
        if (view != kView_Van) {
            pressed[kInput_0] = false;
            pressed[kInput_1] = true;
        } else if (flags618 & kFlag_AutoLeft) {
            pressed[kInput_0] = true;
            pressed[kInput_1] = false;
        } else {
            return false;
        }
    } else if (flags618 & kFlag_AutoLeft) {
        if (view == kView_Arcade)
            return false;
        pressed[kInput_0] = true;
        pressed[kInput_1] = false;
    } else {
        if (!pressed[kInput_0] && !pressed[kInput_1])
            return false;
        if (view == kView_Character && promptKind != 0)
            return false;
    }

    const LevelParams::StationView& from = ViewConfig(view);
    int next;
    uint32_t transition;
    if (pressed[kInput_0]) {
        next = view == kView_Character ? kView_ThiefNet : view - 1;
        transition = from.field_00;
    } else {
        next = view == kView_ThiefNet ? kView_Character : view + 1;
        transition = from.field_04;
    }
    if (next == kView_Van && !g_mechanicHideoutVanEnable)
        return false;
    if (next == kView_Arcade && !g_mechanicHideoutArcadeEnable)
        return false;

    // Towards the character select the character view object goes to the
    // marker of the character the current stage plays (without a job: the
    // first default station).
    if (next == kView_Character) {
        if (ape::world::ApeObj* object = BoundObject(script, kVar_CharacterView)) {
            game::JobManager* jobs = game::GetJobManager();
            auto placeView = [&](const Station& station) {
                const ape::Matrix34 frame = InstanceFrame(station.config->indicatorObj, station.entity->transform);
                characterView.target = frame.translation;
                characterView.position = frame.translation;
                characterBlend = 0.25f;
                object->SetLocal(frame);
                object->MarkDirty();
                object->SetVisible(false, true);
            };
            for (Station& station : stations) {
                game::Job* job = jobs->currentJob;
                if (!job) {
                    if (station.config->startSelected) {
                        placeView(station);
                        break;
                    }
                    continue;
                }
                const uint8_t stage = job->CurrentStage();
                const uint32_t character = ape::HashNameNoCase(station.config->field_04);
                bool plays = false;
                for (uint32_t i = 0; i < job->stageCount; ++i) {
                    const game::Episode& record = job->stages[i];
                    if (record.order == stage && record.associatedDef == character) {
                        plays = true;
                        break;
                    }
                }
                if (!plays)
                    continue;
                placeView(station);
                if (station.marker)
                    station.marker->SetVisible(true, true);
            }
        }
    }

    SetState(0, 10);
    SetState(1, 0);
    ChangeData().scriptState = transition;
    ChangeData().nextView = next;
    switch (view) {
    case kView_ThiefNet: LeaveThiefNetView(); break;
    case kView_Arcade: LeaveArcadeView(); break;
    case kView_Van: LeaveVanView(); break;
    case kView_Costume: LeaveCostumeView(); break;
    case kView_Character:
        if (selectedStation < stations.Count())
            PlayClip(stations[selectedStation].entity, kClip_LeaveCharacter);
        hud::ShowByName(kHud_ThiefNetTitle, false, true, false);
        hud::ShowByName(kHud_E85E, false, true, false);
        break;
    default:
        break;
    }
    if (script && from.field_0C)
        script->SetState(from.field_0C);
    return true;
}

// @func 0x003BDD28 HideoutMinigame::RunAction
void HideoutMinigame::RunAction(int action)
{
    switch (action) {
    case kAction_Travel: {
        // The travel dialog for the level's destination, named after the
        // selected station.
        if (!levelParams->destLevel)
            return;
        const Station& station = stations[selectedStation];
        g_game->ChangeState(1, kSubState_TravelDialog);
        auto* travel = reinterpret_cast<TravelDialogData*>(g_game->StateData(1));
        travel->spawnSlot = 0;
        travel->level = levelParams->destLevel;
        if (station.config->field_04[0])
            ape::StrNCopy(travel->levelName, station.config->field_04, 0x40);
        else
            travel->levelName[0] = '\0';
        return;
    }
    case kAction_StartJob:
        game::GetJobManager()->StartJobFromHub(ChangeData().job, 0, false, false, false, false, false, true);
        return;
    case kAction_Shop:
        StartThiefNetDof(true);
        if (auto* shop = static_cast<hud::HudSelectionMenu*>(hud::FindSelectionMenu(kHud_ShopList))) {
            shop->listFlags |= hud::kE_Shown;
            shop->ShowTimed(-1.0f, false, nullptr, kNoTintColor);
        }
        SetState(0, 2);
        return;
    case kAction_LevelBoard:
        SetState(0, 3);
        return;
    case kAction_EpisodeSelect:
        StartVanDof(true);
        if (auto* episodes = static_cast<hud::HudEpisodeMenu*>(hud::FindEpisodeMenu(kHud_EpisodeSelect))) {
            episodes->listFlags |= hud::kE_Shown;
            episodes->ShowTimed(-1.0f, nullptr, false, nullptr, kNoTintColor);
        }
        SetState(0, 4);
        return;
    case kAction_JobList:
        StartVanDof(true);
        if (auto* list = static_cast<hud::HudJobList*>(hud::FindJobList(kHud_JobList))) {
            // Every stage of the started jobs of the level travelled to; the
            // ones not played yet show as unknown.
            ape::ApeTArray<game::Job*> jobs(4);
            game::GetJobManager()->CollectJobs(g_game->pendingLevelHash, jobs);
            for (game::Job* job : jobs) {
                if (job->ProgressState() <= 0)
                    continue;
                for (uint32_t i = 0; i < job->stageCount; ++i) {
                    const game::Episode& stage = job->stages[i];
                    const bool played = stage.State() == 2;
                    hud::HudJobList::Entry entry;
                    entry.jobValue = job->field_2D4;
                    entry.name = played ? stage.name : "$STR_UNKNOWN";
                    entry.description = played ? stage.desc : "$STR_UNKNOWN";
                    entry.available = played;
                    entry.episodeName = stage.nameHash;
                    list->entries.PushBack(entry);
                }
            }
            list->listFlags |= hud::HudJobList::kL_Shown;
            list->ShowTimed(-1.0f, nullptr, false, nullptr, kNoTintColor);
        }
        SetState(0, 5);
        return;
    case kAction_State6: SetState(0, 6); return;
    case kAction_State7: SetState(0, 7); return;
    case kAction_CostumeSelect: SetState(0, 8); return;
    case kAction_Treasures: SetState(0, 9); return;
    default:
        return;
    }
}

// @func 0x003C95A8 HideoutMinigame::UpdateShop
bool HideoutMinigame::UpdateShop()
{
    hud::HudObject* shop = hud::FindSelectionMenu(kHud_ShopList);
    // NOTE: unlike the van's menus, the shop counts as closed without a
    // scene object.
    const bool closed = shop && !(shop->object && hud::ObjectVisible(shop->object));
    if (pressed[kInput_8] && !closed && shop && MenuInteractive(shop)) {
        static_cast<hud::HudSelectionMenu*>(shop)->Hide(false, false);
        StartThiefNetDof(false);
    }
    if (!closed)
        return false;

    // Back at the character select.
    if (hud::HudObject* left = hud::Find(kHud_Buttons[0]))
        left->SetFieldText("$HIDEOUT_BUTTON_LEFT", 0);
    if (hud::HudObject* right = hud::Find(kHud_Buttons[1]))
        right->SetFieldText("$HIDEOUT_BUTTON_RIGHT", 0);
    SetState(0, 10);
    SetState(1, 0);
    ChangeData().scriptState = config->characterSelect.field_10[1];
    ChangeData().reenter = true;
    ChangeData().nextView = view;
    field_84 = 0;
    PlayClip(entity62C, kClip_Idle);
    hud::ShowTextByName(0.0f, kHud_ThiefNetTitle, "$BUTTON_TRIANGLE $HIDEOUT_THIEFNET_TITLE", true, false, nullptr,
                        kNoTintColor);
    return true;
}

// @func 0x003C9160 HideoutMinigame::UpdateEpisodeSelect
bool HideoutMinigame::UpdateEpisodeSelect()
{
    entity::GameCamera* camera = GetGame()->camera;
    hud::HudObject* episodes = hud::FindEpisodeMenu(kHud_EpisodeSelect);
    const bool open = MenuOpen(episodes);
    if (pressed[kInput_8] && open) {
        if (MenuInteractive(episodes)) {
            static_cast<hud::HudEpisodeMenu*>(episodes)->Hide(false, false);
            StartVanDof(false);
        }
        flags618 |= kFlag_MenuBack;
    } else if (pressed[kInput_2] && open) {
        if (MenuInteractive(episodes)) {
            static_cast<hud::HudEpisodeMenu*>(episodes)->Hide(false, false);
            StartVanDof(false);
        }
        flags618 |= kFlag_MenuFlip;
    }

    if ((flags618 & kFlag_MenuBack) && !open) {
        SetState(0, 10);
        SetState(1, 0);
        ChangeData().scriptState = config->levelSelect.field_10[5];
        ChangeData().reenter = true;
        ChangeData().action = kAction_LevelBoard;
        ChangeData().nextView = view;
        flags618 &= ~kFlag_MenuBack;
        return true;
    }
    if ((flags618 & kFlag_MenuFlip) && !open) {
        // The camera turns the board to the job list page.
        if (camera)
            camera->PlayClipByHash(1.0f, 0.0f, 0.0f, kClip_BoardFlip, 0, false, 0);
        levelPage = 0;
        RetargetLevelView();
        SetState(0, 10);
        SetState(1, 0);
        ChangeData().scriptState = 0;
        ChangeData().reenter = true;
        ChangeData().action = kAction_JobList;
        ChangeData().nextView = view;
        flags618 &= ~kFlag_MenuFlip;
        return true;
    }
    return false;
}

// @func 0x003C8CD8 HideoutMinigame::UpdateJobList
bool HideoutMinigame::UpdateJobList()
{
    entity::GameCamera* camera = GetGame()->camera;
    auto* list = static_cast<hud::HudJobList*>(hud::FindJobList(kHud_JobList));
    const bool open = MenuOpen(list);
    if (pressed[kInput_8] && open) {
        if (MenuInteractive(list)) {
            StartVanDof(false);
            list->Hide(false, false);
        }
        flags618 |= kFlag_MenuBack;
    } else if (pressed[kInput_3] && open) {
        if (MenuInteractive(list)) {
            StartVanDof(false);
            list->Hide(false, false);
        }
        flags618 |= kFlag_MenuFlipBack;
    }

    if ((flags618 & kFlag_MenuBack) && !open) {
        if (list)
            list->entries.Clear();
        SetState(0, 10);
        SetState(1, 0);
        ChangeData().scriptState = config->levelSelect.field_10[8];
        ChangeData().reenter = true;
        ChangeData().action = kAction_LevelBoard;
        ChangeData().nextView = view;
        flags618 &= ~kFlag_MenuBack;
        return true;
    }
    if ((flags618 & kFlag_MenuFlipBack) && !open) {
        if (list)
            list->entries.Clear();
        // The camera turns the board back to the episode page.
        if (camera)
            camera->PlayClipByHash(-1.0f, 0.0f, 0.0f, kClip_BoardFlip, 0, false, 0);
        levelPage = 1;
        RetargetLevelView();
        SetState(0, 10);
        SetState(1, 0);
        ChangeData().scriptState = 0;
        ChangeData().reenter = true;
        ChangeData().nextView = view;
        ChangeData().action = kAction_EpisodeSelect;
        flags618 &= ~kFlag_MenuFlipBack;
        return true;
    }
    return false;
}

// @func 0x003C3810 HideoutMinigame::UpdateCharacterView
void HideoutMinigame::UpdateCharacterView(float dt)
{
    constexpr uint32_t kDef_Sly = ape::NameHash("SlyHideout");  // Sly's entity definition
    constexpr uint32_t kCharacter_Sly = 0x00014120u;         // Sly's station name hash
    constexpr uint32_t kLevel_StartAsSly = ape::NameHash("Paris Hideout");  // NOTE: the level the "start as Sly" prompt is for
    constexpr uint32_t kNotifyFlag_StartAsSly = 14;          // shown once (PlayerProgress::notifyBits)
    constexpr uint32_t kState_PromptYes = ape::NameHash("accept");  // prompt element states
    constexpr uint32_t kState_PromptNo = ape::NameHash("Cancel");
    constexpr float kMarkerHalfTime = 0.35f;
    constexpr float kMarkerDrop = 0.1f;
    game::JobManager* jobs = game::GetJobManager();

    // The character view object eases towards its target. Over a character
    // the current stage plays it hides (fading out); the station's marker
    // shows once it arrived. Otherwise it shows, fading in.
    characterBlend += dt;
    if (ape::world::ApeObj* object = BoundObject(script, kVar_CharacterView)) {
        ape::Matrix34 frame = object->GetLocal();
        const float t = EaseInOut(std::min(characterBlend * 4.0f, 1.0f));
        frame.translation = Lerp(characterView.position, characterView.target, t);
        object->SetLocalTransform(frame);
        const Station& selected = stations[selectedStation];
        const bool isGeometry = object->GetType() == ape::world::kObjType_GeomInstance;
        if (jobs->CurrentStageUsesCharacter(ape::HashNameNoCase(selected.config->field_04))) {
            object->SetVisible(false, true);
            if (t >= 1.0f) {
                object->SetVisible(false, true);
                if (selected.marker)
                    selected.marker->SetVisible(true, true);
            } else {
                object->SetVisible(true, true);
            }
            if (isGeometry)
                object->SetOpacity(uint8_t(int((1.0f - t) * 255.0f)), true);
        } else {
            if (isGeometry && object->m_opacity < 0xFF)
                object->SetOpacity(uint8_t(int(t * 255.0f)), true);
            object->SetVisible(true, true);
        }
    }

    // The selected station's marker bobs over its point: down by 0.1 over
    // 0.35 s, then back up.
    {
        Station& station = stations[selectedStation];
        ape::world::ApeObj* point = nullptr;
        if (station.marker && station.marker->IsVisible())
            point = ape::world::FindInstance(station.config->indicatorObj, 0);
        if (point) {
            ape::Matrix34 frame = point->GetWorld();
            const float t = EaseInOut(std::clamp(station.markerTime / kMarkerHalfTime, 0.0f, 1.0f));
            if (station.markerPhase == 1)
                frame.translation.y -= (1.0f - t) * kMarkerDrop;
            else if (station.markerPhase == 0)
                frame.translation.y -= t * kMarkerDrop;
            station.marker->SetLocalTransform(frame);
            if (station.markerTime > kMarkerHalfTime) {
                station.markerPhase = station.markerPhase == 0 ? 1 : 0;
                station.markerTime = 0.0f;
            }
            station.markerTime += dt;
        }
    }

    // Prompt answers. "No" (input 8) closes the prompt and brings the hints
    // back; "yes" (input 6) acts on it.
    auto closePrompt = [&](uint32_t state) {
        if (hud::HudObject* prompt = hud::Find(kHud_Prompt))
            prompt->SetScriptState(state);
        hud::ShowByName(kHud_Prompt, false, true, false);
    };
    auto showStatus = [] {
        if (hud::HudObject* status = hud::Find(kHud_StatusElement))
            status->ShowText(-1.0f, nullptr, true, false, nullptr, kNoTintColor);
    };
    auto showSwitchHints = [] {
        hud::ShowTextByName(0.0f, kHud_Buttons[0], "$HIDEOUT_BUTTON_LEFT", true, false, nullptr, kNoTintColor);
        hud::ShowTextByName(0.0f, kHud_Buttons[1], "$HIDEOUT_BUTTON_RIGHT", true, false, nullptr, kNoTintColor);
    };
    auto showThiefNetTitle = [] {
        hud::ShowTextByName(0.0f, kHud_ThiefNetTitle, "$BUTTON_TRIANGLE $HIDEOUT_THIEFNET_TITLE", true, false,
                            nullptr, kNoTintColor);
    };
    auto answerNo = [&] {
        closePrompt(kState_PromptNo);
        showStatus();
        showSwitchHints();
        showThiefNetTitle();
        promptKind = 0;
    };
    // "Yes" to a prompt that sends the hideout on by itself (SwitchViews).
    auto answerYesAuto = [&](uint32_t flag) {
        closePrompt(kState_PromptYes);
        showStatus();
        showSwitchHints();
        promptKind = 0;
        std::fill(std::begin(pressed), std::end(pressed), false);
        flags618 = (flags618 & ~(kFlag_AutoLeft | kFlag_AutoRight | kFlag_AutoRight2)) | flag;
    };
    // The prompt element asks `text` (status and switch hints hide).
    auto ask = [&](const char* text, int32_t kind) {
        ShowPrompt(text);
        promptKind = kind;
        hud::ShowByName(kHud_Buttons[0], false, true, false);
        hud::ShowByName(kHud_Buttons[1], false, true, false);
        hud::ShowByName(kHud_ThiefNetTitle, false, true, false);
    };
    auto displayName = [](const StationConfig* cfg) { return cfg->field_86[0] ? cfg->field_86 : cfg->field_04; };

    switch (promptKind) {
    case 0:
        if (pressed[kInput_6]) {
            // X takes the selected character.
            const Station& station = stations[selectedStation];
            const StationConfig* cfg = station.config;
            const uint32_t character = ape::HashNameNoCase(cfg->field_04);
            ape::ApeBitFlags<uint32_t>& notify = reinterpret_cast<ape::ApeBitFlags<uint32_t>&>(g_game->progress.notifyBits);
            if (cfg->def != kDef_Sly && jobs->CurrentStageUsesCharacter(kCharacter_Sly) &&
                g_game->pendingLevelHash == kLevel_StartAsSly && !notify.Test(kNotifyFlag_StartAsSly)) {
                // Once: Sly has a job here, start as him?
                notify.Set(kNotifyFlag_StartAsSly, true);
                ask(ape::TempFormat("%s $HIDEOUT_PROMPT_START_AS_SLY", displayName(cfg)), 5);
                return;
            }
            if (!jobs->CurrentStageUsesCharacter(character)) {
                if (levelParams->destLevel == 0)
                    ask(ape::TempFormat("$HIDEOUT_PROMPT_NO_HUB_1 %s $HIDEOUT_PROMPT_NO_HUB_2", displayName(cfg)), 4);
                else
                    ask(ape::TempFormat("%s%s $HIDEOUT_PROMPT_JOB_AVAILABLE", cfg->field_45, displayName(cfg)), 1);
                return;
            }
            if (g_mechanicHideoutRestrictSelectionToSly && field_84 == 0 &&
                ape::StrNCmp(station.entity->def->name, "Sly", 3) != 0)
                return;
            audio::PlaySound(hubSound, nullptr, nullptr, 0, false, 0, nullptr, nullptr, nullptr, nullptr);
            LeaveWithCharacter();
            return;
        }
        break;
    case 1:   // job available: yes travels
        if (pressed[kInput_6]) {
            ShowHint8D2C();
            LeaveWithCharacter();
            return;
        }
        if (pressed[kInput_8])
            answerNo();
        break;
    case 2:   // ThiefNet: yes opens the laptop page
        if (pressed[kInput_6]) {
            closePrompt(kState_PromptYes);
            promptKind = 0;
            std::fill(std::begin(pressed), std::end(pressed), false);
            pressed[kInput_9] = true;
        } else if (pressed[kInput_8]) {
            answerNo();
        }
        break;
    case 3:   // replay: to the level board (job page)
        if (pressed[kInput_6])
            answerYesAuto(kFlag_AutoRight2);
        else if (pressed[kInput_8])
            answerNo();
        break;
    case 4:   // time travel / no hub: to the level board (episode page)
        if (pressed[kInput_6])
            answerYesAuto(kFlag_AutoRight);
        else if (pressed[kInput_8])
            answerNo();
        break;
    case 5:   // start as Sly: yes selects Sly's station and takes him
        if (pressed[kInput_6]) {
            closePrompt(kState_PromptYes);
            const uint32_t start = selectedStation;
            do {
                if (stations[selectedStation].config->def == kDef_Sly) {
                    LeaveWithCharacter();
                    return;
                }
                selectedStation = selectedStation + 1 < stations.Count() ? selectedStation + 1 : 0;
            } while (selectedStation != start);
            showSwitchHints();
            showThiefNetTitle();
            promptKind = 0;
        } else if (pressed[kInput_8]) {
            answerNo();
        }
        break;
    case 6:   // arcade unlocked: to the arcade
        if (pressed[kInput_6])
            answerYesAuto(kFlag_AutoLeft);
        else if (pressed[kInput_8])
            answerNo();
        break;
    default:
        break;
    }

    // Without a prompt: left / right move to the previous / next station
    // (during the last started job only to its selectable characters),
    // triangle turns to the ThiefNet page.
    const uint32_t from = selectedStation;
    const int32_t fromPage = int32_t(field_84);
    if (promptKind != 0 || !(pressed[kInput_2] || pressed[kInput_3] || pressed[kInput_9]))
        return;
    if (fromPage == 0) {
        auto selectable = [&](uint32_t index) {
            game::Job* job = jobs->currentJob;
            return !job || job != jobs->LastStartedJob() ||
                   jobs->HideoutCharacterSelectable(ape::HashNameNoCase(stations[index].config->field_04));
        };
        const uint32_t count = stations.Count();
        if (g_mechanicHideoutThiefNetEnable && pressed[kInput_9]) {
            field_84 = 1;
        } else if (pressed[kInput_2]) {
            do
                selectedStation = (selectedStation == 0 ? count : selectedStation) - 1;
            while (!selectable(selectedStation));
        } else if (pressed[kInput_3]) {
            do
                selectedStation = selectedStation + 1 < count ? selectedStation + 1 : 0;
            while (!selectable(selectedStation));
        }
    }
    if (selectedStation != from || int32_t(field_84) != fromPage)
        SelectStation(from, selectedStation, fromPage, field_84);
}

void HideoutMinigame::LeaveWithCharacter()
{
    for (uint32_t i = 0; i < stations.Count(); ++i) {
        if (stations[i].marker)
            stations[i].marker->SetVisible(false, true);
    }
    for (uint32_t var : {kVar_CharacterView, kVar_ArcadeView, kVar_HiddenView, kVar_CostumeView}) {
        if (ape::world::ApeObj* object = BoundObject(script, var))
            object->SetVisible(false, true);
    }
    SetState(0, 10);
    SetState(1, 0);
    ViewChange& change = ChangeData();
    change.nextView = view;
    if (field_84 != 0)
        return;
    change.scriptState = config->field_0C;
    game::JobManager* jobs = game::GetJobManager();
    const uint32_t character = ape::HashNameNoCase(stations[selectedStation].config->field_04);
    if (jobs->CurrentStageUsesCharacter(character) && jobs->HideoutCharacterFlag09(character)) {
        change.job = jobs->CurrentStageJobForCharacter(character);
        change.action = kAction_StartJob;
    } else {
        change.action = kAction_Travel;
    }
    hud::ShowByName(kHud_Buttons[0], false, true, false);
    hud::ShowByName(kHud_Buttons[1], false, true, false);
    hud::ShowByName(kHud_ThiefNetTitle, false, true, false);
    if (hud::HudObject* status = hud::Find(kHud_StatusElement))
        status->Show(false, true, false);
}
// @func 0x003C25C8 HideoutMinigame::UpdateCostumeView
bool HideoutMinigame::UpdateCostumeView(float dt)
{
    constexpr uint32_t kHud_CostumePanel = ape::NameHash("CostumeMenu");
    constexpr uint32_t kScript_Focus = ape::NameHash("Costume_Wiggle");  // the newly selected cabinet
    constexpr uint32_t kScript_Examine = ape::NameHash("Costume_Transition_In");  // the cabinet when examined
    constexpr uint32_t kScript_Release = ape::NameHash("Costume_Transition_Out");  // ... and when let go
    constexpr float kViewHeight = 2.75f;                 // the view object hovers over the cabinet
    constexpr float kPi = 3.14159265f;
    const auto& select = config->costumeSelect;
    entity::GameCamera* camera = g_game->camera;
    game::JobManager* jobs = game::GetJobManager();
    auto playCamera = [&](uint32_t clip) {
        if (camera)
            camera->PlayClipByHash(1.0f, 0.0f, 0.0f, clip, 0, false);
    };
    auto enterChange = [&] {
        SetState(0, 10);
        SetState(1, 0);
        ChangeData().nextView = view;
    };

    // The view object eases towards its target, scaling with it.
    costumeTime += dt;
    if (ape::world::ApeObj* object = BoundObject(script, kVar_CostumeView)) {
        if (entity::FindEntity(select.costumes[selectedCostume].instance)) {
            ape::Matrix34 frame = object->GetLocal();
            const float t = EaseInOut(std::min(costumeTime / costumeBlend, 1.0f));
            frame.translation = Lerp(costumeView.position, costumeView.target, t);
            if (t >= 1.0f) {
                costumeView.position = costumeView.target;
                costumeScale = costumeTargetScale;
            }
            object->SetLocalTransform(frame);
            const float scale = costumeScale + (costumeTargetScale - costumeScale) * t;
            object->SetScale({scale, scale, scale, 0.0f}, true);
        }
    }

    // Examining: the right stick turns the costume (with its turning sound).
    if (costumeMode == 1) {
        if (entity::Entity* cabinet = entity::FindEntity(select.costumes[selectedCostume].instance)) {
            CostumeSlot& slot = costumeSlots[selectedCostume];
            const float stick = FirstAppPlayer().GetAnalog(2);
            const float input = stick * std::fabs(stick);
            costumeSpin = ApproachExp(costumeSpin, input, g_mechanicHideoutCostumeRotDampening, dt);
            if (input != 0.0f) {
                if (audio::SoundNameHasDef(slot.sound) && slot.voice == 0)
                    slot.voice = audio::PlaySound(slot.sound, nullptr, nullptr, 0, false, 0, nullptr, nullptr, nullptr,
                                                  nullptr);
            } else if (slot.voice != 0) {
                audio::StopVoice(slot.voice, true);
                slot.voice = 0;
            }
            ape::Matrix34 turn;
            ape::Matrix34RotationY(costumeSpin * kPi * g_mechanicHideoutCostumeRotSpeedController, turn);
            ape::Matrix34 frame = cabinet->transform;
            ape::Matrix34MulRotationKeepTranslation(frame, cabinet->transform, turn);
            ape::Matrix34NormalizeAxes(frame);
            cabinet->SetTransform(frame);
            ape::QuatFromMatrix34(slot.rotation, frame);
        }
    }

    // Left / right.
    const uint32_t previous = selectedCostume;
    if (pressed[kInput_2] || pressed[kInput_3]) {
        if (costumeMode == 0) {
            // Cycles through the costumes, skipping to locked ones is refused.
            uint32_t next = previous;
            if (pressed[kInput_2])
                next = previous != 0 ? previous - 1 : (select.count > 0 ? select.count - 1u : 0u);
            else if (select.count > 0)
                next = (previous + 1) % select.count;
            if (jobs->IsJobValueFlagged(select.costumes[next].entityDef))
                selectedCostume = next;
        } else if (costumeMode == 1) {
            // While examining: only to a neighbour; the camera follows.
            uint32_t next = previous;
            bool left = false;
            if (pressed[kInput_2] && previous != 0) {
                next = previous - 1;
                left = true;
            } else if (!pressed[kInput_2] && pressed[kInput_3] && previous + 1 < select.count) {
                next = previous + 1;
            }
            if (next != previous && jobs->IsJobValueFlagged(select.costumes[next].entityDef)) {
                CostumeSlot& slot = costumeSlots[previous];
                if (slot.voice != 0) {
                    audio::StopVoice(slot.voice, true);
                    slot.voice = 0;
                }
                const LevelParams::CostumeEntry& from = select.costumes[previous];
                playCamera(left ? from.field_0C : from.field_10);
                enterChange();
                ViewChange& change = ChangeData();
                change.scriptState = 0;
                change.reenter = true;
                change.action = kAction_CostumeSelect;
                selectedCostume = next;
            }
        }
    }

    // A new costume: the panel names it and the view object heads for it.
    if (selectedCostume != previous) {
        const LevelParams::CostumeEntry& costume = select.costumes[selectedCostume];
        if (hud::HudObject* panel = hud::Find(kHud_CostumePanel)) {
            panel->SetFieldText(costume.uiTitle, 0);
            panel->SetFieldText(costume.uiDesc, 1);
        }
        if (ape::world::ApeObj* object = BoundObject(script, kVar_CostumeView)) {
            if (entity::Entity* cabinet = entity::FindEntity(costume.instance)) {
                ape::Vec3 target = cabinet->Position();
                target.y += kViewHeight;
                costumeView.target = target;
                costumeView.position = object->GetLocal().translation;
                costumeTime = 0.0f;
                costumeBlend = 0.25f;
                StartObjectScript(kScript_Focus, components::WorldObjectScriptRef(cabinet->object),
                                  cabinet->animController, true);
                costumeSlots[selectedCostume].turning = cabinet;
            }
        }
    }

    const LevelParams::CostumeEntry& costume = select.costumes[selectedCostume];
    if (pressed[kInput_6]) {
        // X examines an unlocked costume.
        if (costumeMode != 0 || !jobs->IsJobValueFlagged(costume.entityDef))
            return true;
        enterChange();
        playCamera(costume.field_04);
        if (hud::HudObject* status = hud::Find(kHud_StatusElement))
            status->Show(false, true, false);
        hud::ShowTextByName(-1.0f, kHud_CostumePanel, nullptr, true, false, nullptr, kNoTintColor);
        if (hud::HudObject* left = hud::Find(kHud_Buttons[0]))
            left->SetFieldText("$HIDEOUT_BUTTON_BACK", 0);
        if (hud::HudObject* right = hud::Find(kHud_Buttons[1]))
            right->SetFieldText("$RSTICK_CIRCLE_ANIM $HIDEOUT_STR_ORBIT", 0);
        ViewChange& change = ChangeData();
        change.scriptState = 0;
        change.action = kAction_CostumeSelect;
        costumeMode = 1;
        if (entity::Entity* cabinet = entity::FindEntity(costume.instance)) {
            StartObjectScript(kScript_Examine, components::WorldObjectScriptRef(cabinet->object),
                              cabinet->animController, true);
            CostumeSlot& slot = costumeSlots[selectedCostume];
            ape::QuatFromMatrix34(slot.targetRotation, cabinet->transform);
            slot.turning = cabinet;
        }
        costumeTargetScale = g_mechanicHideoutCostumeScaleNear;
        costumeTime = 0.0f;
        costumeBlend = 0.5f;
        return true;
    }
    if (!pressed[kInput_8] || costumeMode != 1)
        return false;

    // Back: the costume turns back to its facing (with its sound when it
    // was turned), the camera returns to the row.
    CostumeSlot& slot = costumeSlots[selectedCostume];
    costumeTurnDuration = 0.5f;
    costumeTargetScale = g_mechanicHideoutCostumeScaleFar;
    costumeTime = 0.0f;
    costumeBlend = 0.5f;
    constexpr float kSame = 1e-5f;
    const bool turned = std::fabs(slot.rotation.x - slot.targetRotation.x) >= kSame ||
                        std::fabs(slot.rotation.y - slot.targetRotation.y) >= kSame ||
                        std::fabs(slot.rotation.z - slot.targetRotation.z) >= kSame ||
                        std::fabs(slot.rotation.w - slot.targetRotation.w) >= kSame;
    if (turned && audio::SoundNameHasDef(slot.sound) && slot.voice == 0)
        slot.voice = audio::PlaySound(slot.sound, nullptr, nullptr, 0, false, 0, nullptr, nullptr, nullptr, nullptr);
    playCamera(costume.field_08);
    hud::ShowByName(kHud_CostumePanel, false, true, false);
    if (hud::HudObject* left = hud::Find(kHud_Buttons[0]))
        left->SetFieldText("$HIDEOUT_BUTTON_LEFT", 0);
    if (hud::HudObject* right = hud::Find(kHud_Buttons[1]))
        right->SetFieldText("$HIDEOUT_BUTTON_RIGHT", 0);
    if (entity::Entity* cabinet = entity::FindEntity(costume.instance))
        StartObjectScript(kScript_Release, components::WorldObjectScriptRef(cabinet->object),
                          cabinet->animController, true);
    enterChange();
    ChangeData().scriptState = 0;
    ChangeData().reenter = true;
    costumeMode = 0;
    return true;
}
// @func 0x003C1820 HideoutMinigame::UpdateLevelView
bool HideoutMinigame::UpdateLevelView(float dt)
{
    constexpr uint32_t kHud_PageHintA = ape::NameHash("ReplayMenuHeader");  // pinned over instance 0x18B57004
    constexpr uint32_t kHud_PageHintB = ape::NameHash("EpisodeMenuHeader");  // pinned over instance 0x21E834F7
    constexpr uint32_t kClip_BoardZoomIn = ape::NameHash("Hideout_Open"), kClip_BoardZoomOut = ape::NameHash("Hideout_shut");
    constexpr uint32_t kClip_GangZoomIn = ape::NameHash("Hideout_TimeMachine_Open"), kClip_GangZoomOut = 0x32A80D4Cu;
    constexpr uint32_t kState_PageTurn = ape::NameHash("SwitchVanSelection");
    if (!g_mechanicHideoutVanEnable)
        return true;
    const auto& select = config->levelSelect;
    levelView.time += dt;
    if (ape::world::ApeObj* object = BoundObject(script, kVar_LevelView)) {
        ape::Matrix34 frame = ape::world::kWorldIdentity;
        frame.translation = Lerp(levelView.position, levelView.target,
                                 EaseInOut(std::min(levelView.time * 4.0f, 1.0f)));
        object->SetLocal(frame);
        object->MarkDirty();
    }
    const bool boardOk = levelBoard && DefName(levelBoard) != kLevelBoardDef;
    auto playGang = [&](uint32_t boardClip, uint32_t gangClip) {
        if (boardOk) {
            PlayClip(levelBoard, boardClip);
            PlayClip(bentleyStation, gangClip);
        }
        PlayClip(murrayStation, gangClip);
    };
    auto hideView = [&] {
        if (ape::world::ApeObj* object = BoundObject(script, kVar_LevelView))
            object->SetVisible(false, true);
    };

    if (pressed[kInput_6] || (flags618 & (kFlag_AutoRight | kFlag_AutoRight2))) {
        SetState(0, 10);
        SetState(1, 0);
        ChangeData().nextView = view;
        if (boardZoomed == 0) {
            // Zoom onto the board.
            if (hud::HudObject* left = hud::Find(kHud_Buttons[0]))
                left->SetFieldText("$HIDEOUT_BUTTON_BACK", 0);
            if (hud::HudObject* right = hud::Find(kHud_Buttons[1]))
                right->SetFieldText("$HIDEOUT_BUTTON_SELECT", 0);
            if (hud::HudObject* status = hud::Find(kHud_StatusElement))
                status->Show(false, true, false);
            playGang(kClip_BoardZoomIn, kClip_GangZoomIn);
            ChangeData().action = kAction_LevelBoard;
            ChangeData().scriptState = select.field_10[1];
            boardZoomed = 1;
            RetargetLevelView();
        } else if (boardZoomed == 1) {
            // The page's menu opens.
            hideView();
            RetargetLevelView();
            hud::ShowByName(kHud_PageHintB, false, true, false);
            hud::ShowByName(kHud_PageHintA, false, true, false);
            if ((flags618 & kFlag_AutoRight) || levelPage == 1) {
                ChangeData().action = kAction_EpisodeSelect;
                ChangeData().scriptState = select.field_10[4];
                levelPage = 1;
                RetargetLevelView();
            } else if ((flags618 & kFlag_AutoRight2) || levelPage == 0) {
                ChangeData().action = kAction_JobList;
                ChangeData().scriptState = select.field_10[7];
                levelPage = 0;
                RetargetLevelView();
            }
            flags618 &= ~(kFlag_AutoRight | kFlag_AutoRight2);
        }
        return true;
    }

    if (pressed[kInput_8] && boardZoomed == 1) {
        // Back from the board.
        if (hud::HudObject* left = hud::Find(kHud_Buttons[0]))
            left->SetFieldText("$HIDEOUT_BUTTON_LEFT", 0);
        if (hud::HudObject* right = hud::Find(kHud_Buttons[1]))
            right->SetFieldText("$HIDEOUT_BUTTON_RIGHT", 0);
        if (hud::HudObject* status = hud::Find(kHud_StatusElement))
            status->ShowText(-1.0f, "$HIDEOUT_AREA_EPISODE", true, false, nullptr, kNoTintColor);
        playGang(kClip_BoardZoomOut, kClip_GangZoomOut);
        hideView();
        hud::ShowByName(kHud_PageHintB, false, true, false);
        hud::ShowByName(kHud_PageHintA, false, true, false);
        SetState(0, 10);
        SetState(1, 0);
        ChangeData().scriptState = select.field_10[2];
        ChangeData().reenter = true;
        ChangeData().nextView = view;
        boardZoomed = 0;
        return true;
    }
    if (boardZoomed != 1)
        return false;

    // On the board: left / right turn between its two pages.
    const int32_t previous = levelPage;
    if (pressed[kInput_2])
        levelPage = levelPage == 0 ? 1 : levelPage - 1;
    else if (pressed[kInput_3])
        levelPage = levelPage == 1 ? 0 : levelPage + 1;
    if (levelPage != previous) {
        RetargetLevelView();
        const uint32_t state = levelPage == 0 ? select.field_10[9] : (levelPage == 1 ? select.field_10[6] : 0u);
        if (script && state)
            script->SetStateAndUpdate(state);
        if (script)
            script->SetStateAndUpdate(kState_PageTurn);
    }
    for (uint32_t hint : {kHud_PageHintA, kHud_PageHintB}) {
        hud::HudObject* element = hud::Find(hint);
        if (element && !(element->object && hud::ObjectVisible(element->object)))
            hud::ShowTextByName(0.0f, hint, nullptr, true, false, nullptr, kNoTintColor);
    }
    PinHudToInstance(kHud_PageHintA, ape::NameHash("STATIC_ReplayBanner"));
    PinHudToInstance(kHud_PageHintB, ape::NameHash("STATIC_TravelBanner"));
    if (ape::world::ApeObj* object = BoundObject(script, kVar_LevelView))
        object->SetVisible(true, true);
    return false;
}
// @func 0x003C0CE8 HideoutMinigame::UpdateArcadeView
void HideoutMinigame::UpdateArcadeView(float dt)
{
    constexpr uint32_t kPoint_ArcadeCabinet = ape::NameHash("STATIC_IndicatorArcade");
    constexpr uint32_t kPoint_PingPong = ape::NameHash("STATIC_IndicatorPong");
    constexpr uint32_t kScript_ArcadeSwitch = ape::NameHash("Arcade_Select");  // NOTE: plays when the choice changes
    constexpr uint32_t kState_EnterArcade = ape::NameHash("ArcadeASelectIntro");  // director script states
    constexpr uint32_t kState_EnterPingPong = ape::NameHash("PingPongSelectIntro");
    if (!g_mechanicHideoutArcadeEnable)
        return;
    game::Job* job = game::GetJobManager()->currentJob;
    const bool noOpenJob = !job || job->IsCompleted();

    // The arcade view object eases towards its target.
    ape::world::ApeObj* object = BoundObject(script, kVar_ArcadeView);
    if (object) {
        ape::Matrix34 frame = ape::world::kWorldIdentity;
        frame.translation = Lerp(arcadeView.position, arcadeView.target,
                                 EaseInOut(std::min(arcadeView.time * 4.0f, 1.0f)));
        object->SetLocal(frame);
        object->MarkDirty();
    }
    arcadeView.time += dt;

    // Points the view at the cabinet or the ping pong table.
    auto choose = [&](int choice, uint32_t point) {
        arcadeChoice = choice;
        if (ape::world::ApeObj* at = ape::world::FindInstance(point, 0)) {
            if (object)
                arcadeView.position = object->GetWorld().translation;
            arcadeView.target = at->GetWorld().translation;
            arcadeView.time = 0.0f;
        }
        StartObjectScript(kScript_ArcadeSwitch, nullptr, 0, true);
    };

    if (arcadeChoice == 0) {
        if (pressed[kInput_6] || (flags618 & kFlag_OpenedInJob)) {
            // The arcade game starts (state 6).
            SetState(0, 10);
            SetState(1, 0);
            ChangeData().nextView = view;
            ChangeData().scriptState = kState_EnterArcade;
            ChangeData().action = kAction_State6;
            if (hud::HudObject* left = hud::Find(kHud_Buttons[0]))
                left->SetFieldText("$HIDEOUT_BUTTON_BACK", 0);
            if (noOpenJob) {
                if (hud::HudObject* right = hud::Find(kHud_Buttons[1]))
                    right->SetFieldText("$HIDEOUT_BUTTON_SELECT", 0);
                hud::ShowTextByName(0.0f, kHud_ThiefNetTitle, "$RSTICK_CIRCLE_ANIM $HIDEOUT_STR_ORBIT", true, false,
                                    nullptr, kNoTintColor);
            } else if (hud::HudObject* right = hud::Find(kHud_Buttons[1])) {
                right->SetFieldText("$RSTICK_CIRCLE_ANIM $HIDEOUT_STR_ORBIT", 0);
            }
            if (hud::HudObject* status = hud::Find(kHud_StatusElement))
                status->Show(false, true, false);
            // The arcade camera's orbit restarts.
            arcadePitch = 0.0f;
            arcadeYaw = 0.0f;
        } else if (pressed[kInput_3] && (flags618 & kFlag24)) {
            choose(2, kPoint_PingPong);
            if (hud::HudObject* status = hud::Find(kHud_StatusElement))
                status->ShowText(-1.0f, "$HIDEOUT_PINGPONG", true, false, nullptr, kNoTintColor);
        }
    } else if (arcadeChoice == 2) {
        if (pressed[kInput_6]) {
            // The ping pong sub game starts (state 7).
            SetState(0, 10);
            SetState(1, 0);
            ChangeData().nextView = view;
            ChangeData().action = kAction_State7;
            ChangeData().scriptState = kState_EnterPingPong;
            field_254 = 0;
            hud::ShowByName(kHud_Buttons[0], false, true, false);
            hud::ShowByName(kHud_Buttons[1], false, true, false);
            if (hud::HudObject* status = hud::Find(kHud_StatusElement))
                status->Show(false, true, false);
            if (ape::world::ApeObj* view3 = BoundObject(script, kVar_ArcadeView))
                view3->SetVisible(false, true);
        } else if (pressed[kInput_2]) {
            choose(0, kPoint_ArcadeCabinet);
            if (hud::HudObject* status = hud::Find(kHud_StatusElement))
                status->ShowText(-1.0f, noOpenJob ? "$HIDEOUT_AREA_ARCADEON" : "$HIDEOUT_AREA_ARCADEOFF", true,
                                 false, nullptr, kNoTintColor);
        }
    }
}
namespace {

constexpr uint32_t kHud_TreasurePanel = ape::NameHash("TreasureMenu");  // the treasure's title / description
constexpr uint32_t kObj_TreasureAnchor = ape::NameHash("STATIC_TreasureMenuObject");  // where the held copy goes (in the panel)
constexpr uint32_t kState_EndScript = 0x00010CBBu;

// Title and description of a treasure (or of what was in a safe) for the
// panel; the placeholders are the game's own for an entity without a record.
void TreasureTexts(const entity::Entity* treasure, const char*& title, const char*& desc)
{
    const game::CollectibleRecord* record = game::TreasureRecordOf(treasure);
    if (!record)
        record = game::SafeRecordOf(treasure);
    title = record ? record->title : "<Title not entered yet>";
    desc = record ? record->desc : "<Desc not entered yet>";
}

// Ends one of the held copy's scripts.
void EndScript(ape::ApeAnimScriptInstance*& script)
{
    if (!script)
        return;
    script->SetState(kState_EndScript);
    script->SetRemoveWhenFinished(true);
    script = nullptr;
}

// The object type is one of the render object types.
// @func 0x0077B0D8 IsRenderObject
bool IsRenderObject(const ape::world::ApeObj* object)
{
    const uint32_t type = object->GetType();
    return type >= ape::world::kObjType_GeomInstance && type < ape::world::kObjType_EndRenderable;
}

} // namespace

// @func 0x003BE768 HideoutMinigame::StepTreasureSelection
void HideoutMinigame::StepTreasureSelection(uint32_t& group, uint32_t& index) const
{
    constexpr uint32_t kGroups = Mechanic::kTreasureGroups;
    constexpr uint32_t kPerGroup = Mechanic::kTreasuresPerGroup;
    const entity::Entity* current = treasures[treasureGroup][treasureIndex];
    if (!current)
        return;
    const uint32_t startGroup = treasureGroup;
    const uint32_t startIndex = treasureIndex;
    // The closest treasure among the slots accepted by `take`.
    auto nearest = [&](auto take) {
        float best = 3.402823e38f;
        const ape::Vec3 from = current->Position();
        for (uint32_t g = 0; g < kGroups; ++g) {
            for (uint32_t i = 0; i < kPerGroup; ++i) {
                const entity::Entity* t = treasures[g][i];
                if (!t || !take(g, i))
                    continue;
                const ape::Vec3 at = t->Position();
                const float dx = at.x - from.x, dy = at.y - from.y, dz = at.z - from.z;
                const float d = std::sqrt(dx * dx + dy * dy + dz * dz);
                if (d < best) {
                    best = d;
                    group = g;
                    index = i;
                }
            }
        }
    };
    if (pressed[kInput_2]) {          // along the shelf, back
        if (startIndex == 0)
            return;
        for (index = startIndex; index-- > 0;)
            if (treasures[startGroup][index])
                return;
        index = startIndex;
        nearest([&](uint32_t g, uint32_t i) { return g != startGroup && i < startIndex; });
    } else if (pressed[kInput_3]) {   // along the shelf, on
        if (startIndex >= kPerGroup - 1)
            return;
        for (index = startIndex + 1; index < kPerGroup; ++index)
            if (treasures[startGroup][index])
                return;
        index = startIndex;
        nearest([&](uint32_t g, uint32_t i) { return g != startGroup && i > startIndex; });
    } else if (pressed[kInput_5]) {   // to the next shelf
        if (startGroup >= kGroups - 1)
            return;
        for (group = startGroup + 1; group < kGroups; ++group)
            if (treasures[group][startIndex])
                return;
        group = startGroup;
        nearest([&](uint32_t g, uint32_t) { return g > startGroup; });
    } else if (pressed[kInput_4]) {   // to the previous shelf
        if (startGroup == 0)
            return;
        for (group = startGroup; group-- > 0;)
            if (treasures[group][startIndex])
                return;
        group = startGroup;
        nearest([&](uint32_t g, uint32_t) { return g < startGroup; });
    }
}

void HideoutMinigame::MoveTreasureCamera(const entity::Entity* treasure, float duration)
{
    entity::GameCamera* camera = g_game->camera;
    treasureMode = 1;
    treasureCamFrom = camera->transform.translation;
    ape::QuatFromMatrix34(treasureCamFromRotation, camera->transform);
    const float* cameraPos = g_mechanicHideoutTreasureCameraPos.Get();
    treasureCamTo = {cameraPos[0], cameraPos[1], cameraPos[2], 0.0f};
    if (treasure) {
        // Looks at the treasure from the camera point, level with it.
        const ape::Vec3 at = treasure->Position();
        treasureCamTo.y = at.y + g_mechanicHideoutTreasureCameraOffset;
        ape::Matrix34 frame = ape::world::kWorldIdentity;
        ape::Vec3 forward;
        ape::Vec3Sub(forward, at, treasureCamTo);
        ape::Vec3Normalize(forward);
        frame.zAxis = forward;
        ape::Vec3Cross(frame.xAxis, ape::world::kWorldIdentity.yAxis, frame.zAxis);
        ape::Vec3Cross(frame.yAxis, frame.zAxis, frame.xAxis);
        ape::Matrix34NormalizeAxes(frame);
        ape::QuatFromMatrix34(treasureCamToRotation, frame);
    } else {
        treasureCamToRotation = treasureCamFromRotation;
    }
    treasureCamTime = 0.0f;
    treasureCamNextMode = 2;
    treasureCamDuration = duration;
}

// @func 0x003BEDA0 HideoutMinigame::UpdateTreasureView
bool HideoutMinigame::UpdateTreasureView(float dt)
{
    constexpr uint32_t kScript_HeldIdle = ape::NameHash("Treasure_Transition_Idle");
    constexpr uint32_t kScript_FlyIn = ape::NameHash("Treasure_Transition_In");
    constexpr uint32_t kScript_FlyBack = ape::NameHash("Treasure_Transition_Out");
    constexpr uint32_t kScript_Selected = ape::NameHash("Treasure_Wiggle");  // on the newly selected treasure
    constexpr uint32_t kScript_ZoomIn = 0xCA5F3A64u;
    constexpr uint32_t kScript_ZoomOut = ape::NameHash("Treasure_Camera_Pop");
    constexpr uint32_t kClip_Selected = ape::NameHash("HIDEOUT_SELECT");
    constexpr uint32_t kHeldLightGroups = 0xD020u;
    constexpr float kPi = 3.14159265f;
    entity::GameCamera* camera = g_game->camera;
    auto showHints = [](const char* left, const char* right) {
        if (hud::HudObject* element = hud::Find(kHud_Buttons[0]))
            element->SetFieldText(left, 0);
        if (hud::HudObject* element = hud::Find(kHud_Buttons[1]))
            element->SetFieldText(right, 0);
    };
    auto setHiddenViewVisible = [&](bool visible) {
        if (ape::world::ApeObj* object = BoundObject(script, kVar_HiddenView))
            object->SetVisible(visible, true);
    };
    auto showStatus = [](const char* text, hud::HudObject* linked) {
        if (hud::HudObject* status = hud::Find(kHud_StatusElement))
            status->ShowText(-1.0f, text, true, false, linked, kNoTintColor);
    };

    // The held copy flies between the shelf and the panel's anchor.
    hud::HudObject* panel = shownTreasure ? hud::Find(kHud_TreasurePanel) : nullptr;
    ape::world::ApeObj* anchor = panel ? FindInHierarchy(panel->object, kObj_TreasureAnchor) : nullptr;
    if (anchor && (heldState == 1 || heldState == 3)) {
        const bool flyingIn = heldState == 1;
        if (flyingIn)
            setHiddenViewVisible(false);
        ape::Vec3 toPosition;
        ape::Vec4 toRotation;
        if (flyingIn) {
            toPosition = anchor->GetWorld().translation;
            ape::QuatFromMatrix34(toRotation, anchor->GetWorld());
        } else {
            toPosition = field_4D0.translation;
            ape::QuatFromMatrix34(toRotation, field_4D0);
        }
        const float t = EaseInOut(std::min(heldTime / g_mechanicHideoutTreasureTransTime, 1.0f));
        const ape::Vec3 position = Lerp(heldFrom, toPosition, t);
        ape::Vec4 rotation;
        ape::QuatSlerp(rotation, heldFromRotation, toRotation, t);
        const float mult = g_mechanicHideoutTreasureScaleMult;
        heldCurrentScale = flyingIn ? heldScale + (mult - heldScale) * t : mult + (heldScale - mult) * t;
        ape::Matrix34 frame;
        ape::Matrix34FromQuat(frame, rotation, position);
        ape::Matrix34NormalizeAxes(frame);
        shownTreasure->SetLocalTransform(frame);
        heldTime += dt;
        if (t >= 1.0f && flyingIn) {
            heldState = 2;
            heldTime = 0.0f;
            heldIdleScript = StartObjectScript(kScript_HeldIdle, components::WorldObjectScriptRef(shownTreasure), 0, true);
            if (heldIdleScript)
                heldIdleScript->SetRemoveWhenFinished(false);
            EndScript(flyInScript);
        } else if (t >= 1.0f) {
            // Back on the shelf: the shelf treasure shows again.
            if (entity::Entity* treasure = treasures[treasureGroup][treasureIndex])
                treasure->SetVisible(true, true, true, true);
            heldState = 0;
            heldTime = 0.0f;
            if (shownTreasure) {
                shownTreasure->SetVisible(false, true);
                shownTreasure->Release();
                shownTreasure = nullptr;
            }
            showHints("$HIDEOUT_BUTTON_BACK", "$HIDEOUT_BUTTON_SELECT");
            EndScript(flyBackScript);
            setHiddenViewVisible(true);
        }
    } else if (anchor && heldState == 2) {
        // Held: back or a d-pad move sends it back; else the stick turns it.
        pendingIndex = treasureIndex;
        pendingGroup = treasureGroup;
        StepTreasureSelection(pendingGroup, pendingIndex);
        const bool moved = pendingIndex != treasureIndex || pendingGroup != treasureGroup;
        if (pressed[kInput_8] || moved) {
            if (moved)
                treasureMovePending = true;
            heldState = 3;
            heldTime = 0.0f;
            heldFrom = shownTreasure->GetLocal().translation;
            ape::QuatFromMatrix34(heldFromRotation, shownTreasure->GetLocal());
            EndScript(heldIdleScript);
            flyBackScript = StartObjectScript(kScript_FlyBack, components::WorldObjectScriptRef(shownTreasure), 0, true);
            if (flyBackScript)
                flyBackScript->SetRemoveWhenFinished(false);
            hud::ShowByName(kHud_TreasurePanel, false, true, false);
            if (!treasureMovePending && hud::Find(kHud_StatusElement)) {
                const char* title;
                const char* desc;
                TreasureTexts(treasures[treasureGroup][treasureIndex], title, desc);
                showStatus(title, hud::Find(kHud_TreasurePanel));
            }
        } else {
            const AppPlayer& pad = FirstAppPlayer();
            const float pitch = pad.GetAnalog(3);
            const float yaw = pad.GetAnalog(2);
            float input[2] = {pitch * std::fabs(pitch), yaw * std::fabs(yaw)};
            if (input[0] == 0.0f && input[1] == 0.0f)
                input[1] = g_mechanicHideoutTreasureRotSpeedDefault;   // turns slowly by itself
            for (int axis = 0; axis < 2; ++axis)
                heldSpin[axis] = ApproachExp(heldSpin[axis], input[axis], g_mechanicHideoutTreasureRotDampening, dt);
            ape::Matrix34 frame = shownTreasure->GetLocal();
            const ape::Vec3 at = anchor->GetWorld().translation;
            ape::Matrix34 turn;
            ape::Matrix34RotationY(heldSpin[1] * kPi * g_mechanicHideoutTreasureRotSpeedController, turn);
            ape::Matrix34PostMultiply(frame, turn);
            ape::Matrix34RotationX(heldSpin[0] * kPi * g_mechanicHideoutTreasureRotSpeedController, turn);
            ape::Matrix34PostMultiply(frame, turn);
            frame.translation = at;
            shownTreasure->SetLocalTransform(frame);
        }
    }

    // The hidden view object eases over the selected treasure.
    treasureView.time += dt;
    if (ape::world::ApeObj* object = BoundObject(script, kVar_HiddenView);
        object && treasures[treasureGroup][treasureIndex]) {
        ape::Matrix34 frame = ape::world::kWorldIdentity;
        frame.translation = Lerp(treasureView.position, treasureView.target,
                                 EaseInOut(std::min(treasureView.time * 4.0f, 1.0f)));
        object->SetLocalTransform(frame);
    }

    // While the camera moves, a d-pad move and X are remembered.
    if (treasureMode == 1 && heldState == 0) {
        if (!treasureMovePending) {
            pendingIndex = treasureIndex;
            pendingGroup = treasureGroup;
            StepTreasureSelection(pendingGroup, pendingIndex);
            if (pendingIndex != treasureIndex || pendingGroup != treasureGroup)
                treasureMovePending = true;
        }
        if (!selectLatched)
            selectLatched = pressed[kInput_6];
    }

    // Close to a treasure: a d-pad move (or the remembered one) selects the
    // neighbour and the camera turns to it.
    if (treasureMode == 2 && heldState == 0) {
        uint32_t index = treasureMovePending ? pendingIndex : treasureIndex;
        uint32_t group = treasureMovePending ? pendingGroup : treasureGroup;
        if (!treasureMovePending)
            StepTreasureSelection(group, index);
        if (index != treasureIndex || group != treasureGroup || treasureMovePending) {
            treasureIndex = index;
            treasureGroup = group;
            entity::Entity* treasure = treasures[group][index];
            if (treasure) {
                if (ape::world::ApeObj* object = BoundObject(script, kVar_HiddenView)) {
                    ape::Vec3 at = treasure->Position();
                    at.y += g_mechanicHideoutTreasureIconOffset;
                    treasureView.target = at;
                    treasureView.position = object->GetLocal().translation;
                    treasureView.time = 0.0f;
                }
                StartObjectScript(kScript_Selected, components::WorldObjectScriptRef(treasure->object),
                                  treasure->animController, true);
                // NOTE: slot 32 (+0x80) is called with the selected clip; the
                // port names that slot SetTimeScale.
                treasure->SetTimeScale(kClip_Selected, true);
            }
            MoveTreasureCamera(treasure, g_mechanicHideoutTreasureCameraRotTime);
            const char* title;
            const char* desc;
            TreasureTexts(treasure, title, desc);
            if (hud::HudObject* element = hud::Find(kHud_TreasurePanel)) {
                element->SetFieldText(title, 0);
                element->SetFieldText(desc, 1);
            }
            showStatus(title, nullptr);
        }
        treasureMovePending = false;
    }

    // The treasure camera's move.
    if (treasureMode == 1) {
        const float t = EaseInOut(std::min(treasureCamTime / treasureCamDuration, 1.0f));
        ape::Vec4 rotation;
        ape::QuatSlerp(rotation, treasureCamFromRotation, treasureCamToRotation, t);
        ape::Matrix34 frame;
        ape::Matrix34FromQuat(frame, rotation, Lerp(treasureCamFrom, treasureCamTo, t));
        ape::Matrix34NormalizeAxes(frame);
        if (!thiefNetCamera) {
            thiefNetCamera = new camera::FixedCameraMode(camera, frame, camera->fov, nullptr);
            camera->PushMode(-1.0f, thiefNetCamera, true);
        } else {
            static_cast<camera::FixedCameraMode*>(thiefNetCamera)->SetView(frame);
        }
        treasureCamTime += dt;
        if (t >= 1.0f) {
            treasureCamTime = 0.0f;
            treasureMode = treasureCamNextMode;
            if (treasureMode == 2)
                setHiddenViewVisible(true);
        }
    }

    if (shownTreasure && IsRenderObject(shownTreasure)) {
        shownTreasure->SetScale({heldCurrentScale, heldCurrentScale, heldCurrentScale, 0.0f}, true);
        shownTreasure->MarkDirty();
    }

    const bool selectInput = pressed[kInput_6] || (treasureMovePending && treasureMode != 1) || selectLatched;
    if (!selectInput) {
        if (!(pressed[kInput_8] && treasureMode == 2 && heldState == 0))
            return false;
        // Back: the camera returns to where it was before the treasure.
        MoveTreasureCamera(nullptr, g_mechanicHideoutTreasureCameraTransTime);
        treasureCamTo = field_560.translation;
        ape::QuatFromMatrix34(treasureCamToRotation, field_560);
        treasureCamNextMode = 0;
        setHiddenViewVisible(false);
        showStatus(game::GetJobManager()->CountJobBits() ? "$HIDEOUT_AREA_TREASURE" : "$HIDEOUT_AREA_NO_TREASURES",
                   hud::Find(kHud_TreasurePanel));
        showHints("$HIDEOUT_BUTTON_LEFT", "$HIDEOUT_BUTTON_RIGHT");
        StartObjectScript(kScript_ZoomOut, nullptr, 0, true);
        SetState(0, 1);
        return false;
    }

    if (treasureMode == 0) {
        // X: the camera moves to the selected treasure.
        entity::Entity* treasure = pressed[kInput_6] ? treasures[treasureGroup][treasureIndex] : nullptr;
        if (!treasure)
            return true;
        const char* title;
        const char* desc;
        TreasureTexts(treasure, title, desc);
        if (hud::HudObject* status = hud::Find(kHud_StatusElement))
            status->ShowTimed(-1.0f, title, false, nullptr, kNoTintColor);
        field_560 = camera->transform;
        MoveTreasureCamera(treasure, g_mechanicHideoutTreasureCameraTransTime);
        showHints("$HIDEOUT_BUTTON_BACK", "$HIDEOUT_BUTTON_SELECT");
        StartObjectScript(kScript_ZoomIn, nullptr, 0, true);
        SetState(0, 9);
        return true;
    }
    if (treasureMode != 2 || heldState != 0)
        return true;

    // Close to a treasure, X: a copy flies from the shelf into the panel.
    selectLatched = false;
    if (treasureMovePending) {
        if (pendingIndex != treasureIndex || pendingGroup != treasureGroup)
            return true;
        treasureMovePending = false;
    }
    if (hud::HudObject* status = hud::Find(kHud_StatusElement))
        status->Show(false, true, false);
    hud::ShowTextByName(-1.0f, kHud_TreasurePanel, nullptr, true, false, nullptr, kNoTintColor);
    hud::HudObject* treasurePanel = hud::Find(kHud_TreasurePanel);
    entity::Entity* treasure = treasures[treasureGroup][treasureIndex];
    ape::world::ApeObj* to = treasurePanel ? FindInHierarchy(treasurePanel->object, kObj_TreasureAnchor) : nullptr;
    if (to && treasure && treasure->object) {
        if (shownTreasure)
            shownTreasure->Release();
        shownTreasure = treasure->object->Clone(ape::world::kClone_Children | ape::world::kClone_04);
        if (shownTreasure) {
            // The copy is drawn by the HUD 3D view; its scale makes up for
            // the two views' different fields of view.
            constexpr float kRadToDeg = 57.2958f;
            const float scale =
                (g_game->hud3dView->fov * kRadToDeg - g_game->mainView->fov * kRadToDeg) / 100.0f + 1.0f;
            if (IsRenderObject(shownTreasure)) {
                auto* render = static_cast<ape::world::ApeRenderObj*>(shownTreasure);
                render->SetLightGroupMask(kHeldLightGroups);
                shownTreasure->SetScale({scale, scale, scale, 0.0f}, true);
                render->m_flags141 |= 0x02;   // dynamic
            }
            ape::world::AddToDynamicObjects(shownTreasure, true);
            // The treasure's frame as seen by the main camera, re-expressed
            // in the HUD 3D view and pushed back to match the scale.
            ape::Matrix34 frame = treasure->object->GetLocal();
            ape::Matrix34PostMultiply(frame, g_game->mainView->view);
            ape::Matrix34PostMultiply(frame, g_game->hud3dView->camera);
            const ape::Vec3 eye = g_game->hud3dView->camera.translation;
            ape::Vec3 offset;
            ape::Vec3Sub(offset, frame.translation, eye);
            const float distance = ape::Vec3Length(offset);
            ape::Vec3 dir = offset;
            ape::Vec3Normalize(dir);
            frame.translation = {eye.x + dir.x * distance * scale, eye.y + dir.y * distance * scale,
                                 eye.z + dir.z * distance * scale, 0.0f};
            shownTreasure->SetLocalTransform(frame);
            heldState = 1;
            field_4D0 = frame;
            heldFrom = frame.translation;
            ape::QuatFromMatrix34(heldFromRotation, frame);
            heldScale = scale;
            flyInScript = StartObjectScript(kScript_FlyIn, components::WorldObjectScriptRef(shownTreasure), 0, true);
            if (flyInScript)
                flyInScript->SetRemoveWhenFinished(false);
            treasure->SetVisible(false, true, true, true);
            const char* title;
            const char* desc;
            TreasureTexts(treasure, title, desc);
            treasurePanel->SetFieldText(title, 0);
            treasurePanel->SetFieldText(desc, 1);
        }
    }
    showHints("$HIDEOUT_BUTTON_BACK", "$RSTICK_CIRCLE_ANIM $HIDEOUT_STR_ORBIT");
    return true;
}
// @func 0x003C7950 HideoutMinigame::UpdateState6
// The arcade cabinet. While no prompt is open the camera orbits the cabinet
// with the right stick (a fixed camera mode placed on a circle around the
// cabinet at the camera's height, pitch and yaw clamped by the
// Mechanic.Hideout.ArcadeCamera tunables). X (or an automatic view switch)
// opens the arcade game prompt when no job is open; back returns to the
// arcade view. In the prompt X starts the arcade job, triangle (with a
// second pad) its two player job, and back closes the prompt.
bool HideoutMinigame::UpdateState6(float dt)
{
    constexpr uint32_t kState_OpenPrompt = ape::NameHash("ArcadeASelectCloseupIntro");  // director script states
    constexpr uint32_t kState_LeaveCabinet = ape::NameHash("ArcadeASelectOutro");
    constexpr float kDegToRad = 0.0174533f;
    SlyGame* owner = GetGame();
    entity::GameCamera* camera = owner->camera;
    const bool noOpenJob = NoOpenJob();
    const auto& arcade = config->station9AF3;

    // A rigid frame at `from` whose z axis looks at the orbit centre.
    auto lookAtCentre = [this](const ape::Vec3& from) {
        ape::Matrix34 frame = ape::world::kWorldIdentity;
        ape::Vec3 forward;
        ape::Vec3Sub(forward, arcadeCentre, from);
        ape::Vec3Normalize(forward);
        frame.zAxis = forward;
        ape::Vec3Cross(frame.xAxis, ape::world::kWorldIdentity.yAxis, frame.zAxis);
        ape::Vec3Cross(frame.yAxis, frame.zAxis, frame.xAxis);
        ape::Matrix34NormalizeAxes(frame);
        frame.translation = from;
        return frame;
    };
    auto removeCamera = [&] {
        if (camera && arcadeCamera)
            camera->RemoveMode(1.0f, arcadeCamera);
    };
    if (arcadeChoice == 1)
        return UpdateArcadePrompt(owner);
    if (arcadeChoice != 0)
        return false;

    if (camera) {
        if (!arcadeCamera) {
            // Start orbiting from where the camera is now.
            arcadeCameraFrom = camera->transform;
            auto* mode = new camera::FixedCameraMode(camera, camera->transform, camera->fov, nullptr);
            arcadeCamera = mode;
            if (ape::world::ApeObj* cabinet = ape::world::FindInstance(arcade.instanceName, 0)) {
                arcadeCentre = cabinet->GetWorldPosition();
                arcadeCentre.y = camera->transform.translation.y;
                ape::Vec3 offset;
                ape::Vec3Sub(offset, arcadeCentre, camera->transform.translation);
                arcadeRadius = std::sqrt(offset.x * offset.x + offset.y * offset.y + offset.z * offset.z);
            }
            // NOTE: without the cabinet instance the console only formats
            // its name (a stripped log) and orbits the last centre.
            arcadePitch = 0.0f;
            arcadeYaw = 0.0f;
            ape::Matrix34 inverseLook;
            ape::Matrix34InverseRigid(inverseLook, lookAtCentre(arcadeCameraFrom.translation));
            arcadeLookOffset = arcadeCameraFrom;
            ape::Matrix34PostMultiply(arcadeLookOffset, inverseLook);
            camera->PushMode(-1.0f, mode, true);
        } else {
            // Right stick: squared response, clamped angles.
            const AppPlayer& pad = FirstAppPlayer();
            const float pitchInput = -pad.GetAnalog(3);
            const float yawInput = pad.GetAnalog(2);
            const float speed = g_mechanicHideoutArcadeCameraRotSpeed * kDegToRad;
            const float* pitchLimits = g_mechanicHideoutArcadeCameraMaxRotX.Get();
            const float* yawLimits = g_mechanicHideoutArcadeCameraMaxRotY.Get();
            arcadePitch = std::clamp(arcadePitch + pitchInput * std::fabs(pitchInput) * speed * dt,
                                     pitchLimits[0] * kDegToRad, pitchLimits[1] * kDegToRad);
            arcadeYaw = std::clamp(arcadeYaw + yawInput * std::fabs(yawInput) * speed * dt,
                                   yawLimits[0] * kDegToRad, yawLimits[1] * kDegToRad);
            ape::Matrix34 rotation;
            ape::Matrix34 pitch;
            ape::Matrix34RotationY(arcadeYaw, rotation);
            ape::Matrix34RotationX(arcadePitch, pitch);
            ape::Matrix34PreMultiply(rotation, pitch);

            // The starting offset from the centre, turned by the orbit.
            ape::Vec3 offset;
            ape::Vec3Sub(offset, arcadeCameraFrom.translation, arcadeCentre);
            ape::Vec3Normalize(offset);
            offset.x *= arcadeRadius;
            offset.y *= arcadeRadius;
            offset.z *= arcadeRadius;
            ape::Matrix34RotateVectorInPlace(offset, rotation);
            ape::Vec3 position = arcadeCentre;
            position.x += offset.x;
            position.y += offset.y;
            position.z += offset.z;

            ape::Matrix34 frame = lookAtCentre(position);
            ape::Matrix34PreMultiply(frame, arcadeLookOffset);
            auto* mode = static_cast<camera::FixedCameraMode*>(arcadeCamera);
            mode->SetView(frame);
            if (camera->TopMode() != mode)
                camera->PushMode(-1.0f, mode, true);
        }
    }

    if (pressed[kInput_6] || (flags618 & kFlag_AutoLeft)) {
        // The arcade game prompt (only while no job is open).
        if (!noOpenJob)
            return false;
        removeCamera();
        hud::ShowByName(kHud_Buttons[0], false, true, false);
        hud::ShowByName(kHud_Buttons[1], false, true, false);
        hud::ShowByName(kHud_ThiefNetTitle, false, true, false);
        SetState(0, 10);
        SetState(1, 0);
        ViewChange& change = ChangeData();
        change.nextView = view;
        change.action = kAction_State6;
        change.scriptState = kState_OpenPrompt;
        arcadeChoice = 1;
        flags618 &= ~kFlag_AutoLeft;
        return false;
    }
    if (!pressed[kInput_8])
        return false;

    // Back to the arcade view.
    removeCamera();
    hud::ShowByName(kHud_ThiefNetTitle, false, true, false);
    SetState(0, 10);
    SetState(1, 0);
    ViewChange& change = ChangeData();
    change.reenter = true;
    change.scriptState = kState_LeaveCabinet;
    change.nextView = view;
    if (hud::HudObject* left = hud::Find(kHud_Buttons[0]))
        left->SetFieldText("$HIDEOUT_BUTTON_LEFT", 0);
    if (hud::HudObject* right = hud::Find(kHud_Buttons[1]))
        right->SetFieldText("$HIDEOUT_BUTTON_RIGHT", 0);
    if (hud::HudObject* status = hud::Find(kHud_StatusElement))
        status->ShowText(-1.0f, noOpenJob ? "$HIDEOUT_AREA_ARCADEON" : "$HIDEOUT_AREA_ARCADEOFF", true, false,
                         nullptr, kNoTintColor);
    return true;
}

// Part of 0x003C7950 (arcadeChoice 1): the arcade game prompt, shared with
// the high score table. With the level's two player job and a second pad
// the two player buttons (fields 21..23) replace fields 19 and 20.
namespace {
// Starts the episode's job at its first goal (the arcade game's job).
void StartArcadeJob(uint32_t episode)
{
    game::JobManager* jobs = game::GetJobManager();
    const uint32_t index = jobs->EpisodeIndex(episode);
    if (index == uint32_t(-1))
        return;
    jobs->SetInJob(true);
    jobs->StartJob(index);
    if (game::Goal* goal = game::PlayerGoalAt(0))
        jobs->PlayGoal(goal, true, false);
}
} // namespace

bool HideoutMinigame::UpdateArcadePrompt(SlyGame* owner)
{
    constexpr uint32_t kState_ClosePrompt = 0xAD2B0D45u;
    constexpr uint32_t kHud_ArcadePrompt = ape::NameHash("ScoreMenuHO");  // also the high score table
    const auto& arcade = config->station9AF3;
    const bool twoPads = owner->Player(1).Pad().IsPadConnected();
    hud::HudObject* prompt = hud::Find(kHud_ArcadePrompt);
    if (prompt) {
        const bool twoPlayer = arcadeHashes[3] && twoPads;
        prompt->SetFieldVisible(!twoPlayer, 19);
        prompt->SetFieldVisible(!twoPlayer, 20);
        for (uint32_t field = 21; field <= 23; ++field)
            prompt->SetFieldVisible(twoPlayer, field);
    }
    auto promptShown = [&] {
        hud::HudObject* element = hud::Find(kHud_ArcadePrompt);
        return element && element->object && element->object->IsVisible();
    };

    if (arcadePromptClosing) {
        if (promptShown())
            return false;
        arcadePromptClosing = false;
        SetState(0, 10);
        SetState(1, 0);
        ViewChange& change = ChangeData();
        change.nextView = view;
        change.scriptState = kState_ClosePrompt;
        change.action = kAction_State6;
        arcadeChoice = 0;
        arcadePitch = 0.0f;
        arcadeYaw = 0.0f;
        hud::ShowTextByName(0.0f, kHud_Buttons[0], nullptr, true, false, nullptr, kNoTintColor);
        hud::ShowTextByName(0.0f, kHud_Buttons[1], nullptr, true, false, nullptr, kNoTintColor);
        hud::ShowTextByName(0.0f, kHud_ThiefNetTitle, "$RSTICK_CIRCLE_ANIM $HIDEOUT_STR_ORBIT", true, false,
                            nullptr, kNoTintColor);
        return false;
    }

    if (!promptShown())
        hud::ShowTextByName(-1.0f, kHud_ArcadePrompt, nullptr, true, false, nullptr, kNoTintColor);
    game::JobManager* jobs = game::GetJobManager();
    if (pressed[kInput_6]) {
        if (jobs->FindJobById(arcade.field_14))
            StartArcadeJob(arcade.field_1C);
    } else if (pressed[kInput_7] && arcade.field_20) {
        StartArcadeJob(arcade.field_20);
    } else if (pressed[kInput_8]) {
        arcadePromptClosing = true;
        hud::ShowByName(kHud_ArcadePrompt, false, true, false);
    }
    return false;
}
// @func 0x003C6EA8 HideoutMinigame::UpdateState7
// The ping pong table. First the prompt offers a game against the computer
// (raw button 0x80) or, with a second pad connected, against the second
// player (raw button 0x10); back returns to the arcade view. During the
// game the sub game updates until back is pressed; then it ends, the
// stations get their clips again and the camera returns to the view.
bool HideoutMinigame::UpdateState7(float dt)
{
    constexpr uint32_t kState_ReturnToView = ape::NameHash("PingPongSelectOutro");  // director script states
    constexpr uint32_t kState_StartPingPong = ape::NameHash("PingPongInGame");
    constexpr uint32_t kState_EndPingPong = 0x1A48C476u;
    constexpr uint32_t kPromptState_Hide = ape::NameHash("accept");  // prompt element script states
    constexpr uint32_t kPromptState_Back = ape::NameHash("Cancel");
    constexpr uint32_t kStation_PingPongEnd = ape::NameHash("Hideout_Arcade_Idle");  // the stations' clip afterwards
    constexpr uint32_t kVar_Sly = 0x00014120u;
    constexpr uint32_t kVar_Bentley = ape::NameHash("Bentley");
    SlyGame* owner = GetGame();

    auto returnToView = [this] {
        SetState(0, 10);
        SetState(1, 0);
        ViewChange& change = ChangeData();
        change.scriptState = kState_ReturnToView;
        change.reenter = true;
        change.nextView = view;
        hud::ShowTextByName(0.0f, kHud_Buttons[0], "$HIDEOUT_BUTTON_LEFT", true, false, nullptr, kNoTintColor);
        hud::ShowTextByName(0.0f, kHud_Buttons[1], "$HIDEOUT_BUTTON_RIGHT", true, false, nullptr, kNoTintColor);
    };

    if (field_254 == 0) {
        hud::HudObject* prompt = hud::Find(kHud_Prompt);
        const bool twoPads = owner->Player(1).Pad().IsPadConnected();
        if (prompt && !(prompt->object && prompt->object->IsVisible())) {
            prompt->SetFieldText("$HIDEOUT_PROMPT_PINGPONG", 0);
            prompt->SetFieldText(twoPads ? "$BUTTON_X $HIDEOUT_PROMPT_PINGPONG_1P $BUTTON_TRIANGLE "
                                           "$HIDEOUT_PROMPT_PINGPONG_2P $BUTTON_CIRCLE $STR_NO"
                                         : "$BUTTON_X $HIDEOUT_PROMPT_PINGPONG_1P $BUTTON_CIRCLE $STR_NO",
                                 1);
            prompt->ShowText(-1.0f, nullptr, true, false, nullptr, kNoTintColor);
        }
        const bool onePlayer = pressed[kInput_RawButton80];
        if (onePlayer || pressed[kInput_RawButton10]) {
            SetState(0, 10);
            SetState(1, 0);
            ChangeData().nextView = view;
            ChangeData().action = kAction_State7;
            if (prompt)
                prompt->SetScriptState(kPromptState_Hide);
            hud::ShowByName(kHud_Prompt, false, true, false);
            field_254 = 1;
            auto* game = new PingPongMinigame(g_game, 0, 0, nullptr);
            subGame = game;
            game->characters[0] = slyStation;
            game->characters[1] = bentleyStation;
            game->field_244 = !onePlayer;
            game->Reset();
            game->director = script;
            if (!script)
                return false;
            if (onePlayer) {
                // The director script follows the two characters.
                if (ape::ApeAnimScriptObjectVar* var = ObjectVar(script, kVar_Sly))
                    var->SetSceneObject(slyStation->object);
                if (ape::ApeAnimScriptObjectVar* var = ObjectVar(script, kVar_Bentley))
                    var->SetSceneObject(bentleyStation->object);
            }
            script->SetStateAndUpdate(kState_StartPingPong);
            return false;
        }
        if (pressed[kInput_8]) {
            returnToView();
            arcadeChoice = 2;
            if (prompt)
                prompt->SetScriptState(kPromptState_Back);
            hud::ShowByName(kHud_Prompt, false, true, false);
            if (hud::HudObject* status = hud::Find(kHud_StatusElement))
                status->ShowText(-1.0f, "$HIDEOUT_PINGPONG", true, false, nullptr, kNoTintColor);
        }
        return false;
    }
    if (field_254 != 1)
        return false;

    auto* game = static_cast<PingPongMinigame*>(subGame);
    if (game)
        game->Update25(dt);
    if (!pressed[kInput_8])
        return false;
    game->CleanUp();
    delete game;
    subGame = nullptr;
    if (script)
        script->SetStateAndUpdate(kState_EndPingPong);
    returnToView();
    if (hud::HudObject* status = hud::Find(kHud_StatusElement)) {
        game::Job* job = game::GetJobManager()->currentJob;
        const bool noOpenJob = !job || job->IsCompleted();
        status->ShowText(-1.0f, noOpenJob ? "$HIDEOUT_AREA_ARCADEON" : "$HIDEOUT_AREA_ARCADEOFF", true, false,
                         nullptr, kNoTintColor);
    }
    arcadeChoice = 2;
    game::JobManager* jobs = game::GetJobManager();
    for (size_t i = 0; i < stations.Count(); ++i) {
        Station& station = stations[i];
        if (!station.entity)
            continue;
        station.state = kStation_PingPongEnd;
        if (jobs->currentJob == jobs->LastStartedJob() &&
            !jobs->HideoutCharacterSelectable(ape::HashNameNoCase(station.config->field_04)))
            station.state = Station::kState_Unavailable;
        station.flags |= Station::kFlag_PlayState;
    }
    PlaceStations(view, nullptr);
    return true;
}
// @func 0x003BD7D8 HideoutMinigame::ShowCharacterSelect
void HideoutMinigame::ShowCharacterSelect()
{
    // Russian puts no name after "select" (NOTE: inferred from the formats).
    const bool shortSelect = CurrentLanguage() == kLang_Russian;
    auto displayName = [](const StationConfig* cfg) {
        return cfg->field_86[0] ? cfg->field_86 : cfg->field_04;
    };
    auto selectText = [&](const StationConfig* cfg) -> const char* {
        return shortSelect ? "$HIDEOUT_SELECT" : ape::TempFormat("$HIDEOUT_SELECT %s.", displayName(cfg));
    };

    // The selection starts on the character the current stage plays (it
    // names its job), else on the default station.
    const char* text = "";
    game::JobManager* jobs = game::GetJobManager();
    for (uint32_t i = 0; i < stations.Count(); ++i) {
        const StationConfig* cfg = stations[i].config;
        const uint32_t character = ape::HashNameNoCase(cfg->field_04);
        if (!jobs->currentJob) {
            if (cfg->startSelected) {
                selectedStation = i;
                field_84 = 0;
                text = selectText(cfg);
            }
            continue;
        }
        if (!jobs->CurrentStageUsesCharacter(character))
            continue;
        selectedStation = i;
        field_84 = 0;
        const game::Episode* job = jobs->CurrentStageJobForCharacter(character);
        char title[0x100] = {};
        if (ape::StringTable* strings = ape::GetGuiStringTable())
            ape::StrPrintf(title, sizeof(title), strings->Find("STR_STRING_IN_QUOTES", "%s", false), job->name);
        else
            ape::StrNCopy(title, job->name, sizeof(title));
        if (shortSelect)
            text = ape::TempFormat("%s%s $HIDEOUT_JOB_AVAILABLE %s $HIDEOUT_SELECT", cfg->field_45, displayName(cfg),
                                   title);
        else
            text = ape::TempFormat("%s%s $HIDEOUT_JOB_AVAILABLE %s $HIDEOUT_SELECT %s.", cfg->field_45,
                                   displayName(cfg), title, displayName(cfg));
        break;
    }
    if (!text[0] && selectedStation < stations.Count())
        text = selectText(stations[selectedStation].config);

    SelectStation(selectedStation, selectedStation, field_84, field_84);
    PlaceStations(view, nullptr);
    if (hud::HudObject* status = hud::Find(kHud_StatusElement)) {
        if (field_84 != 0) {
            status->ShowText(-1.0f, text, true, false, nullptr, kNoTintColor);
        } else {
            // The text takes the selected character's colour.
            entity::Entity* character = stations[selectedStation].entity;
            const uint32_t name = character ? character->def->DefSlot4() : 0;
            const ape::xml::Color8 color = CharacterHudColor(name, ape::xml::Color8(0xFF, 0xFF, 0xFF, 0xFF));   // NOTE: fallback 0x01164CA0, assumed white
            const uint8_t tint[4] = {color.r, color.g, color.b, color.a};
            status->ShowText(-1.0f, text, true, false, nullptr, tint);
        }
    }
    hud::ShowTextByName(0.0f, kHud_Buttons[0], "$HIDEOUT_BUTTON_LEFT", true, false, nullptr, kNoTintColor);
    hud::ShowTextByName(0.0f, kHud_Buttons[1], "$HIDEOUT_BUTTON_RIGHT", true, false, nullptr, kNoTintColor);
    if (g_mechanicHideoutThiefNetEnable)
        hud::ShowTextByName(0.0f, kHud_ThiefNetTitle, "$BUTTON_TRIANGLE $HIDEOUT_THIEFNET_TITLE", true, false,
                            nullptr, kNoTintColor);
}
// @func 0x003BC0B8 HideoutMinigame::ShowTreasureView
void HideoutMinigame::ShowTreasureView()
{
    static const uint8_t kNoTint[4] = {0, 0, 0, 0};   // 0x01164CA4
    constexpr uint32_t kNotify_NewTreasure = 0x20u;
    RefreshStationStates();
    PlaceStations(view, nullptr);

    // The treasures spawned so far; the first one is shown.
    bool found = false;
    for (uint32_t group = 0; group < Mechanic::kTreasureGroups; ++group) {
        for (uint32_t index = 0; index < Mechanic::kTreasuresPerGroup; ++index) {
            entity::Entity* treasure = nullptr;
            if (Spawner* spawner = g_spawnManager->FindSpawner(config->treasures.spawners[group][index]);
                spawner && !spawner->spawned.empty())
                treasure = reinterpret_cast<entity::Entity*>(spawner->spawned.front());
            treasures[group][index] = treasure;
            if (treasure && !found) {
                treasureGroup = group;
                treasureIndex = index;
                found = true;
            }
        }
    }

    uint32_t& notify = g_game->progress.notifyBits;
    if (notify & kNotify_NewTreasure) {
        hud::ShowTextByName(3.0f, kHud_Hint, "$HUD_HINT_TREASURE_HIDEOUT_NEW", true, false, nullptr, kNoTint);
        notify &= ~kNotify_NewTreasure;
    }
    if (hud::HudObject* status = hud::Find(kHud_StatusElement)) {
        const char* text =
            game::GetJobManager()->CountJobBits() ? "$HIDEOUT_AREA_TREASURE" : "$HIDEOUT_AREA_NO_TREASURES";
        status->ShowText(-1.0f, text, true, false, nullptr, kNoTint);
    }

    // The hidden view object goes over the shown treasure.
    if (ObjectVar(script, kVar_HiddenView)) {
        if (entity::Entity* treasure = treasures[treasureGroup][treasureIndex]) {
            ape::Vec3 at = treasure->Position();
            at.y += g_mechanicHideoutTreasureIconOffset;
            ape::world::ApeObj* object = BoundObject(script, kVar_HiddenView);
            if (object) {
                ape::Matrix34 frame = ape::world::kWorldIdentity;
                frame.translation = at;
                object->SetLocal(frame);
                object->MarkDirty();
            }
            treasureView.position = at;
            treasureView.target = at;
            if (object)
                object->SetVisible(false, true);
        }
    }
    treasureViewBlend = 0.25f;
}
// @func 0x003BCB20 HideoutMinigame::SelectStation
// The character select moves from station `from` on page `fromPage` to
// station `to` on page `toPage` (page 0: the characters, page 1: the
// ThiefNet laptop of the stations that have one). Entering page 1 starts the
// shop (state 10 towards the shop with the character select's transition)
// and swaps the hints for back / buy. On page 0 the new station plays its
// selected clip, the old one its leave clip, the status element names the
// character (and the job the current stage gives it) in the character's
// colour, and the character view heads for the station's camera point.
void HideoutMinigame::SelectStation(uint32_t from, uint32_t to, int32_t fromPage, int32_t toPage)
{
    constexpr uint32_t kClip_Selected = ape::NameHash("HIDEOUT_SELECT");
    constexpr uint32_t kClip_Laptop = ape::NameHash("ThiefNet_Idle");  // page 1, stations with a laptop
    constexpr uint32_t kClip_ShopOpen = ape::NameHash("ThiefNet_Select");  // entity 0xA1B86543
    constexpr uint32_t kHud_ButtonLeft = ape::NameHash("LeftButtonPrimary");
    constexpr uint32_t kHud_ButtonRight = ape::NameHash("RightButtonPrimary");
    constexpr uint32_t kPoint_UpgradeMarker = ape::NameHash("STATIC_ThiefNetNew");
    const int32_t pageDelta = toPage - fromPage;

    if (toPage == 1) {
        if (upgradeMarker)
            upgradeMarker->SetVisible(false, true);
        SetState(0, 10);
        SetState(1, 0);
        ChangeData().scriptState = config->characterSelect.field_10[0];
        ChangeData().nextView = view;
        ChangeData().action = kAction_Shop;
        if (entity62C) {
            if (components::AnimComponent* anim = AnimOf(entity62C))
                anim->PlayAnim(1.0f, 0.25f, 0.0f, 0.0f, kClip_ShopOpen, 0, false, -1);
        }
        if (hud::HudObject* status = hud::Find(kHud_StatusElement))
            status->Show(false, true, false);
        hud::ShowByName(kHud_ThiefNetTitle, false, true, false);
        hud::ShowByName(kHud_E85E, false, true, false);
        auto showHint = [](uint32_t name, const char* text) {
            if (hud::HudObject* hint = hud::Find(name)) {
                hud::SetFieldText(hint, text, 0);
                if (!hint->object || !hint->object->IsVisible())
                    hint->ShowText(-1.0f, nullptr, true, false, nullptr, kNoTintColor);
            }
        };
        showHint(kHud_ButtonLeft, "$HIDEOUT_BUTTON_BACK");
        showHint(kHud_ButtonRight, "$BUTTON_X $HIDEOUT_BUY");
    }

    const bool shortSelect = CurrentLanguage() == kLang_Russian;
    game::JobManager* jobs = game::GetJobManager();
    uint32_t finalState = 0;
    for (uint32_t i = 0; i < stations.Count(); ++i) {
        Station& station = stations[i];
        const StationConfig* cfg = station.config;
        entity::Entity* character = station.entity;
        const bool isFrom = i == from;
        const bool isTo = i == to;
        uint32_t clip = 0;

        if (toPage == 1) {
            if (cfg->field_F9)
                clip = kClip_Laptop;
        } else if (toPage == 0) {
            if (isTo) {
                // The character view heads for the station's camera point
                // (the character itself without one).
                finalState = cfg->field_F0;
                if (ape::world::ApeObj* viewObject = BoundObject(script, kVar_CharacterView)) {
                    ape::Vec3 target = character->Position();
                    if (ape::world::ApeObj* point = ape::world::FindInstance(cfg->indicatorObj, 0))
                        target = point->GetWorld().translation;
                    else
                        ape::TempHexString(cfg->indicatorObj);   // NOTE: the console warns about the missing point
                    characterView.target = target;
                    characterView.position = viewObject->GetLocal().translation;
                    characterBlend = 0.0f;
                    if (isFrom) {
                        characterBlend = 0.25f;
                        if (!jobs->CurrentStageUsesCharacter(ape::HashNameNoCase(cfg->field_04)))
                            viewObject->SetVisible(true, true);
                    }
                }
            }
            if (pageDelta != 0) {
                if (isTo)
                    clip = kClip_Selected;
                else if (cfg->field_F9 && fromPage == 1)
                    clip = Station::kState_Selectable;
            } else if (isTo) {
                clip = kClip_Selected;
            } else if (isFrom) {
                clip = kClip_LeaveCharacter;
            }
            if (isTo)
                ShowStationText(station, shortSelect);
        }
        if (clip) {
            station.state = clip;
            station.flags |= Station::kFlag_PlayState;
        }
    }
    if (finalState && script)
        script->SetStateAndUpdate(finalState);
    (void)kPoint_UpgradeMarker;
}

// Part of 0x003BCB20: the selected station's texts. Element 0xE85E3DE6 is
// pinned over the upgrade marker's point; the status element names the
// character (with the job the current stage gives it) in its colour.
void HideoutMinigame::ShowStationText(const Station& station, bool shortSelect)
{
    constexpr uint32_t kPoint_UpgradeMarker = ape::NameHash("STATIC_ThiefNetNew");
    const StationConfig* cfg = station.config;
    if (hud::HudObject* element = hud::Find(kHud_E85E); element && element->object)
        PinHudToInstance(kHud_E85E, kPoint_UpgradeMarker);
    hud::HudObject* status = hud::Find(kHud_StatusElement);
    if (!status)
        return;
    const char* name = cfg->field_86[0] ? cfg->field_86 : cfg->field_04;
    game::JobManager* jobs = game::GetJobManager();
    const uint32_t characterHash = ape::HashNameNoCase(cfg->field_04);
    const char* text;
    if (jobs->CurrentStageUsesCharacter(characterHash)) {
        const game::Episode* job = jobs->CurrentStageJobForCharacter(characterHash);
        char title[0x100] = {};
        if (ape::StringTable* strings = ape::GetGuiStringTable())
            ape::StrPrintf(title, sizeof(title), strings->Find("STR_STRING_IN_QUOTES", "%s", false), job->name);
        else
            ape::StrNCopy(title, job->name, sizeof(title));
        text = shortSelect
                   ? ape::TempFormat("%s%s $HIDEOUT_JOB_AVAILABLE %s $HIDEOUT_SELECT", cfg->field_45, name, title)
                   : ape::TempFormat("%s%s $HIDEOUT_JOB_AVAILABLE %s $HIDEOUT_SELECT %s.", cfg->field_45, name,
                                     title, name);
    } else {
        text = shortSelect ? "$HIDEOUT_SELECT" : ape::TempFormat("$HIDEOUT_SELECT %s.", name);
    }
    const uint32_t defName = station.entity ? station.entity->def->DefSlot4() : 0;
    const ape::xml::Color8 color = CharacterHudColor(defName, ape::xml::Color8(0xFF, 0xFF, 0xFF, 0xFF));   // NOTE: fallback 0x01164CA0, assumed white
    const uint8_t tint[4] = {color.r, color.g, color.b, color.a};
    status->ShowText(-1.0f, text, true, false, nullptr, tint);
}

} // namespace gameplay
} // namespace sly

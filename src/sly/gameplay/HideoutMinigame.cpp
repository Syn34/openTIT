// openTIT - The hideout minigame: construction, set-up and shutdown (see
// HideoutMinigame.h).
#include "sly/gameplay/HideoutMinigame.h"

#include "ape/anim/ApeAnimScript.h"
#include "ape/anim/ApeAnimScriptVars.h"
#include "ape/core/ApeString.h"
#include "ape/level/ApeGui.h"
#include "ape/math/ApeMatrixOps.h"
#include "ape/world/ApeBase.h"
#include "ape/world/ApeObj.h"
#include "sly/anim/AnimController.h"
#include "sly/camera/CameraMode.h"
#include "sly/components/AnimComponent.h"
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

#include <algorithm>

namespace sly {
namespace gameplay {

namespace {

// Director script variables (NOTE: names unknown).
constexpr uint32_t kVar_Camera = 0x760CB725u;          // object: the game camera
constexpr uint32_t kVar_HiddenView = 0xBA2359E4u;      // object hidden when the hideout opens
constexpr uint32_t kVar_CostumeView = 0x81BAD6B3u;     // object: the costume view target
constexpr uint32_t kVar_CharacterView = 0xBE907220u;   // object: the character view target
constexpr uint32_t kVar_LevelView = 0xBEE2EF10u;       // object: the level select view target
constexpr uint32_t kVar_ArcadeView = 0xDB0CC563u;      // object: the arcade view target
constexpr uint32_t kVar_TreasureA = 0x03E35A5Eu;       // object
constexpr uint32_t kVar_TreasureB = 0x03E35A64u;       // object
constexpr uint32_t kVar_TreasuresReady = 0xE0A560C0u;  // int
constexpr uint32_t kVar_Flag24 = 0x0E35717Fu;          // int: flags618 bit 24
constexpr uint32_t kVar_NoOpenJob = 0x690AD399u;       // int: no job, or the job is complete
constexpr uint32_t kVar_PendingLevel = 0xD3FE7B37u;    // hash: the level travelled to
constexpr uint32_t kVar_BoardMissing = 0xFC244EE1u;    // int: the level board is not the 0x27EAE169 one

constexpr uint32_t kVar_This = 0x0027469Eu;            // "this"

constexpr uint32_t kFlag24 = 1u << 24;
constexpr uint32_t kFlag_OpenedInJob = 1u << 25;
constexpr uint32_t kFlag_OpenedAfterJob = 1u << 27;
constexpr uint32_t kFlags_ClearedOnClose = 0x1E000000u;   // bits 25..28

constexpr uint32_t kLevelBoardDef = 0x27EAE169u;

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
    var->SetField24(entity ? uint32_t(reinterpret_cast<uintptr_t>(entity->animController)) : 0u);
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
    constexpr uint32_t kPoint_LevelPage0 = 0x1D6616C5u;
    constexpr uint32_t kPoint_LevelPage1 = 0x21804DF8u;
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
    field_260 = ape::world::kWorldIdentity;
    field_4D0 = ape::world::kWorldIdentity;
    field_560 = ape::world::kWorldIdentity;
    flags618 = kFlag24;
    flags1C |= 0x2u;
}

// @func 0x0077B194 HideoutMinigame::~HideoutMinigame
// @func 0x0077E92C HideoutMinigame::~HideoutMinigame (deleting)
HideoutMinigame::~HideoutMinigame() = default;

// @func 0x003CB1BC HideoutMinigame::Slot10
void HideoutMinigame::Slot10(bool paused)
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
    constexpr uint32_t kScript_Idle = 0x16298532u;
    constexpr uint32_t kScript_NewJob = 0x8E23D919u;   // NOTE: name from use (a job waits)
    constexpr uint32_t kSignA = 0x5F0F7647u;
    constexpr uint32_t kSignB = 0xD2930C0Fu;
    constexpr uint32_t kHud_HighScores = 0x06016398u;
    constexpr int kRanks = 5;

    ape::world::ApeObj* cabinet = ape::world::FindInstance(arcade.field_10, 0);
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
            RunEntityScript(jobs->IsJobValueFlagged(costume.field_114) ? costume.unlockedScript : costume.lockedScript,
                            cabinet);
    }
    if (ape::world::ApeObj* view = BoundObject(script, kVar_CostumeView)) {
        if (!jobs->IsJobValueFlagged(config->costumeSelect.costumes[selectedCostume].field_114))
            view->SetVisible(false, true);
    }
}

// @func 0x003B94C8 HideoutMinigame::SpawnStations
void HideoutMinigame::SpawnStations(const Mechanic& mechanic, uint32_t* selected)
{
    constexpr uint32_t kName_Bentley = 0x1D8C2817u;
    constexpr uint32_t kName_Bentley2 = 0xEB11E650u;
    constexpr uint32_t kName_Murray = 0x88397820u;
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
            const uint32_t offeredName = midJob && character.field_04 ? character.field_04 : character.name;
            if (offeredName == name) {
                isOffered = true;
                break;
            }
        }
        if (!(config.field_FC && midJob) && !isOffered && job)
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
        if (config.field_C8) {
            if (ape::world::ApeObj* point = ape::world::FindObject(config.field_C8, ape::world::kObjType_PointInstance))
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
                    if (ape::world::ApeObj* at = ape::world::FindInstance(config.field_E0, 0)) {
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
        } else if (config.field_F8) {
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
    constexpr uint32_t kClip_BoardIdle = 0x7AF1EB6Cu;
    constexpr uint32_t kGeom_UpgradeMarker = 0x98A083BFu;
    constexpr uint32_t kPoint_UpgradeMarker = 0x7B7009C8u;
    constexpr uint32_t kHud_ButtonLeft = 0xFC2DCDC9u;
    constexpr uint32_t kHud_ButtonRight = 0x77C531F4u;
    constexpr uint32_t kHud_TreasureStatus = 0x937B5F0Au;   // console global 0x00F64CCC
    constexpr uint32_t kPoint_Arcade = 0x0114D3EEu;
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
        const ape::Matrix34 frame = InstanceFrame(station.config->field_E0, station.entity->transform);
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
    if (config->field_1520)
        treasureEntity = entity::FindEntity(config->field_1520);
    if (config->field_1524)
        treasureEntity2 = entity::FindEntity(config->field_1524);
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

// @func 0x003BB420 HideoutMinigame::Slot21
void HideoutMinigame::Slot21()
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
    constexpr uint32_t kHud_TreasureStatus = 0x937B5F0Au;   // console global 0x00F64CCC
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
            any = any || pressed[i];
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
constexpr uint32_t kState_Arcade = 0xBA291C90u;      // NOTE: station state names unknown
constexpr uint32_t kState_Van = 0x32A3716Cu;
constexpr uint32_t kState_VanBoard = 0xB6162705u;
constexpr uint32_t kPart_SlyExtra = 0xFE11127Cu;     // NOTE: a part of Sly's character
constexpr uint32_t kHud_Hint = 0x0001447Bu;

void PlayIdleClip(entity::Entity* entity)
{
    constexpr uint32_t kClip_Idle = 0xACC3FD87u;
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
    constexpr uint32_t kHud_TreasureStatus = 0x937B5F0Au;   // console global 0x00F64CCC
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
    constexpr uint32_t kHud_TreasureStatus = 0x937B5F0Au;   // console global 0x00F64CCC
    constexpr uint32_t kHud_CostumePanel = 0x9A5E9F1Fu;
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
    g_game->hud3dView->ClipToCamera(camera, {screen[0], screen[1], screen[2], screen[3]});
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
    constexpr uint32_t kHud_TreasureStatus = 0x937B5F0Au;   // console global 0x00F64CCC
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
    constexpr uint32_t kHud_Hint = 0x8D2C4D64u;
    constexpr uint32_t kState_Hint = 0x72BAA908u;
    if (hud::HudObject* hint = hud::Find(kHud_Hint))
        hint->SetScriptState(kState_Hint);
    hud::ShowByName(kHud_Hint, false, true, false);
}


// ---------------------------------------------------------------------------
// The update (OnMessage) and the menus.

namespace {

constexpr uint32_t kHud_Prompt = 0x8D2C4D64u;            // the prompt element (ShowHint8D2C)
constexpr uint32_t kHud_ThiefNetTitle = 0xD8535CE6u;     // "$BUTTON_TRIANGLE $HIDEOUT_THIEFNET_TITLE"
constexpr uint32_t kHud_E85E = 0xE85E3DE6u;              // NOTE: hidden with the ThiefNet title
constexpr uint32_t kHud_ShopList = 0x063A2FE6u;          // HudType800: the ThiefNet shop
constexpr uint32_t kHud_EpisodeSelect = 0x459A6379u;     // HudType1000
constexpr uint32_t kHud_JobList = 0xD4A4FDC6u;           // HudType2000 (HudJobList)
constexpr uint32_t kHud_Buttons[2] = {0xFC2DCDC9u, 0x77C531F4u};   // left / right switch hints
constexpr uint32_t kHud_StatusElement = 0x937B5F0Au;     // console global 0x00F64CCC
const uint8_t kNoTintColor[4] = {0, 0, 0, 0};            // 0x01164CA4

constexpr uint32_t kClip_Idle = 0xACC3FD87u;
constexpr uint32_t kClip_Talk = 0x00251E4Au;             // entity 0xDBC6BC18 while dialogue plays
constexpr uint32_t kClip_StopTalk = 0x03D3E5D8u;
constexpr uint32_t kClip_LeaveCharacter = 0xC181C0F0u;   // the selected character, leaving view 0
constexpr uint32_t kClip_BoardFlip = 0x83A640A1u;        // the camera's clip between the board's pages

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

// Times the ThiefNet prompt was shown (at most three).
// NOTE: on the console this is the byte +0x148 of the profile's progress
// record (PlayerProgress), which the port does not declare yet; this
// counter stands in for it and is not saved.
uint8_t& ThiefNetPromptCount()
{
    static uint8_t count = 0;
    return count;
}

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
                static const int32_t kBoxScale[2] = {1, 1};    // NOTE: console globals 0x01164AF4 /
                static const int32_t kBoxOffset[2] = {0, 0};   // 0x01164AFC (float pairs (1,1) / (0,0))
                game::Job* episode = jobs->CurrentEpisode();
                if (episode && episode == jobs->currentJob && !episode->Flag80() && episode->startMovie[0]) {
                    owner->ShowMessageBox(episode->startMovie, kBoxScale, kBoxOffset);
                    episode->SetFlag80(true);
                } else if (game::Episode* finished = jobs->lastFinished;
                           finished && !finished->field_194 && finished->movieOnJobComplete[0]) {
                    owner->ShowMessageBox(finished->movieOnJobComplete, kBoxScale, kBoxOffset);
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
                    field_100[0] = 0.0f;   // console global 0x01164AFC
                    field_100[1] = 0.0f;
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
        } else if ((notify & kNotify_ThiefNet) && ThiefNetPromptCount() < 3) {
            if (ShowPrompt("$HIDEOUT_PROMPT_THIEFNET")) {
                promptKind = 2;
                prompted = true;
            }
            ++ThiefNetPromptCount();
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
                const ape::Matrix34 frame = InstanceFrame(station.config->field_E0, station.entity->transform);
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
                    if (station.config->field_F8) {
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
        if (auto* shop = static_cast<hud::HudType800*>(hud::FindType800(kHud_ShopList))) {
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
        if (auto* episodes = static_cast<hud::HudType1000*>(hud::FindType1000(kHud_EpisodeSelect))) {
            episodes->listFlags |= hud::kE_Shown;
            episodes->ShowTimed(-1.0f, nullptr, false, nullptr, kNoTintColor);
        }
        SetState(0, 4);
        return;
    case kAction_JobList:
        StartVanDof(true);
        if (auto* list = static_cast<hud::HudJobList*>(hud::FindType2000(kHud_JobList))) {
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
    hud::HudObject* shop = hud::FindType800(kHud_ShopList);
    // NOTE: unlike the van's menus, the shop counts as closed without a
    // scene object.
    const bool closed = shop && !(shop->object && hud::ObjectVisible(shop->object));
    if (pressed[kInput_8] && !closed && shop && MenuInteractive(shop)) {
        static_cast<hud::HudType800*>(shop)->Hide(false, false);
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
    hud::HudObject* episodes = hud::FindType1000(kHud_EpisodeSelect);
    const bool open = MenuOpen(episodes);
    if (pressed[kInput_8] && open) {
        if (MenuInteractive(episodes)) {
            static_cast<hud::HudType1000*>(episodes)->Hide(false, false);
            StartVanDof(false);
        }
        flags618 |= kFlag_MenuBack;
    } else if (pressed[kInput_2] && open) {
        if (MenuInteractive(episodes)) {
            static_cast<hud::HudType1000*>(episodes)->Hide(false, false);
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
    auto* list = static_cast<hud::HudJobList*>(hud::FindType2000(kHud_JobList));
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

// TODO(0x003C3810 HideoutMinigame::UpdateCharacterView)
void HideoutMinigame::UpdateCharacterView(float dt) { (void)dt; }
// TODO(0x003C25C8 HideoutMinigame::UpdateCostumeView)
bool HideoutMinigame::UpdateCostumeView(float dt) { (void)dt; return false; }
// @func 0x003C1820 HideoutMinigame::UpdateLevelView
bool HideoutMinigame::UpdateLevelView(float dt)
{
    constexpr uint32_t kHud_PageHintA = 0xBB0CE7D3u;   // pinned over instance 0x18B57004
    constexpr uint32_t kHud_PageHintB = 0x037914C7u;   // pinned over instance 0x21E834F7
    constexpr uint32_t kClip_BoardZoomIn = 0xACC6E3FDu, kClip_BoardZoomOut = 0xACC89967u;
    constexpr uint32_t kClip_GangZoomIn = 0x32A657E2u, kClip_GangZoomOut = 0x32A80D4Cu;
    constexpr uint32_t kState_PageTurn = 0x377366FDu;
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
    PinHudToInstance(kHud_PageHintA, 0x18B57004u);
    PinHudToInstance(kHud_PageHintB, 0x21E834F7u);
    if (ape::world::ApeObj* object = BoundObject(script, kVar_LevelView))
        object->SetVisible(true, true);
    return false;
}
// @func 0x003C0CE8 HideoutMinigame::UpdateArcadeView
void HideoutMinigame::UpdateArcadeView(float dt)
{
    constexpr uint32_t kPoint_ArcadeCabinet = 0x0114D3EEu;
    constexpr uint32_t kPoint_PingPong = 0x44C18A56u;
    constexpr uint32_t kScript_ArcadeSwitch = 0x998CDB0Bu;   // NOTE: plays when the choice changes
    constexpr uint32_t kState_EnterArcade = 0x636160FFu;     // director script states
    constexpr uint32_t kState_EnterPingPong = 0x99F6FC26u;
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
            // NOTE: +0x2F4 / +0x2F8 restart (the arcade camera's orbit, by
            // the tunables of that state).
            field_2F0[1] = 0;
            field_2F0[2] = 0;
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
// TODO(0x003BEDA0 HideoutMinigame::UpdateTreasureView)
bool HideoutMinigame::UpdateTreasureView(float dt) { (void)dt; return false; }
// TODO(0x003C7950 HideoutMinigame::UpdateState6)
bool HideoutMinigame::UpdateState6(float dt) { (void)dt; return false; }
// @func 0x003C6EA8 HideoutMinigame::UpdateState7
// The ping pong table. First the prompt offers a game against the computer
// (raw button 0x80) or, with a second pad connected, against the second
// player (raw button 0x10); back returns to the arcade view. During the
// game the sub game updates until back is pressed; then it ends, the
// stations get their clips again and the camera returns to the view.
bool HideoutMinigame::UpdateState7(float dt)
{
    constexpr uint32_t kState_ReturnToView = 0x9A4EB7C5u;   // director script states
    constexpr uint32_t kState_StartPingPong = 0x27BFBB81u;
    constexpr uint32_t kState_EndPingPong = 0x1A48C476u;
    constexpr uint32_t kPromptState_Hide = 0x72BAA908u;     // prompt element script states
    constexpr uint32_t kPromptState_Back = 0x760D227Au;
    constexpr uint32_t kStation_PingPongEnd = 0xBA291C90u;  // the stations' clip afterwards
    constexpr uint32_t kVar_Sly = 0x00014120u;
    constexpr uint32_t kVar_Bentley = 0x1D8C2817u;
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
    game->Slot21();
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
            if (cfg->field_F8) {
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
    constexpr uint32_t kClip_Selected = 0x9CD94DEFu;
    constexpr uint32_t kClip_Laptop = 0xC20B1F0Cu;            // page 1, stations with a laptop
    constexpr uint32_t kClip_ShopOpen = 0x7CDE2234u;          // entity 0xA1B86543
    constexpr uint32_t kHud_ButtonLeft = 0xFC2DCDC9u;
    constexpr uint32_t kHud_ButtonRight = 0x77C531F4u;
    constexpr uint32_t kPoint_UpgradeMarker = 0x7B7009C8u;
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
                    if (ape::world::ApeObj* point = ape::world::FindInstance(cfg->field_E0, 0))
                        target = point->GetWorld().translation;
                    else
                        ape::TempHexString(cfg->field_E0);   // NOTE: the console warns about the missing point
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
    constexpr uint32_t kPoint_UpgradeMarker = 0x7B7009C8u;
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

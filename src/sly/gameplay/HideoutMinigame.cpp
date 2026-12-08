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
#include "sly/gameplay/BvpTuning.h"
#include "sly/levels/script/ScriptVars.h"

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

// Puts a view object at `frame` and records the frame's position as the
// view's current and target position.
void PlaceView(ape::world::ApeObj* object, const ape::Matrix34& frame, HideoutMinigame::ViewTarget& view)
{
    view.target = frame.translation;
    view.position = frame.translation;
    view.field_20 = 0;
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
    constexpr uint32_t kPoint_LevelPage0 = 0x1D6616C5u;
    constexpr uint32_t kPoint_LevelPage1 = 0x21804DF8u;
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
    for (Station& station : stations) {
        if (!station.entity)
            continue;
        station.state = Station::kState_Selectable;
        if (jobs->currentJob == jobs->LastStartedJob() &&
            !jobs->HideoutCharacterSelectable(ape::HashNameNoCase(station.config->field_04)))
            station.state = Station::kState_Unavailable;
        station.flags |= Station::kFlag_Active;
    }
    field_B8 = 0;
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
            field_F8 = 0;
            costumeBlend = kViewBlend;
        }
    }

    if (ape::world::ApeObj* view = BoundObject(script, kVar_CharacterView)) {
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
        const uint32_t point = levelPage == 0 ? kPoint_LevelPage0 : (levelPage == 1 ? kPoint_LevelPage1 : 0u);
        PlaceView(view, InstanceFrame(point, ape::world::kWorldIdentity), levelView);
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

} // namespace gameplay
} // namespace sly

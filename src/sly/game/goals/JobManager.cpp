// openTIT - Job manager lookups and progress accessors.
#include "sly/game/goals/JobManager.h"
#include "sly/game/Upgrades.h"
#include "sly/entity/Character.h"
#include "sly/components/Binocucom.h"
#include "sly/components/RadarComponent.h"

#include "sly/entity/Awards.h"
#include "sly/entity/Entity.h"
#include "sly/entity/EntityHooks.h"
#include "sly/entity/GameEntityHooks.h"
#include "sly/game/GameScripts.h"
#include "sly/game/SlyGame.h"
#include "sly/game/GameShellHooks.h"
#include "ape/anim/ApeAnimScript.h"
#include "ape/core/ApeString.h"
#include "sly/game/goals/Goal.h"
#include "sly/game/goals/GoalHooks.h"
#include "sly/game/hud/HudManager.h"
#include "sly/game/GameEvent.h"
#include "sly/gameplay/Minigame.h"
#include "sly/tuning/GoalTuning.h"
#include "ape/level/ApeGui.h"
#include "ape/world/ApeObj.h"
#include "sly/camera/CameraMode.h"
#include "sly/entity/GameCamera.h"
#include "sly/game/LevelParams.h"
#include "sly/game/SlyGameStateData.h"
#include "sly/game/hud/HudHideoutMenu.h"

#include <chrono>
#include <thread>
#include <cstdio>
#include <vector>
#include <cstring>

namespace sly {
namespace game {

namespace {
PlayerProgress g_progressStandIn;
constexpr uint32_t kNoIndex = 0xFFFFFFFFu;
} // namespace

// The game world keeps the profile's record in its save data.
PlayerProgress& CurrentProgress() { return g_game ? g_game->progress : g_progressStandIn; }
PlayerProgress& ProfileProgress(uint8_t) { return CurrentProgress(); }
uint32_t PlayerGoalCount() { return g_game ? g_game->Player(0).goals.Count() : 0; }
Goal* PlayerGoalListAt(uint32_t index) { return index < PlayerGoalCount() ? g_game->Player(0).goals[index] : nullptr; }
uint32_t LiveJobId() { return g_game ? g_game->pendingLevelHash : 0; }
int GameWorldState(int layer) { return g_game ? int(g_game->GetState(uint32_t(layer))) : 0; }
void PlayerResetJobState(int player)
{
    if (g_game)
        g_game->Player(player).ClearEventLogs();
}
void GameWorldShowPlayerMessage(uint32_t player, const char* message, const char* buttons)
{
    if (g_game)
        g_game->ShowPrompt(g_game->PlayerCharacter(int(player)), message, buttons, nullptr, nullptr, nullptr,
                           nullptr, true, false);
}
int g_debugOpenSafes = 0;
void GameWorldRestartState()
{
    if (g_game)
        g_game->RestartLevelState();
}
int PlayerCharacterSlot() { return g_game ? g_game->Player(0).field_02 : 0; }
entity::Entity* PlayerEntity() { return g_game ? g_game->PlayerCharacter(0) : nullptr; }
ape::Matrix34& PlayerSpawnTransform()
{
    static ape::Matrix34 transform{};
    return g_game ? g_game->Player(0).spawnTransform : transform;
}
entity::Entity* PlayableCharacter(int slot) { return g_game ? g_game->pausedEntities[slot] : nullptr; }
void DefaultSpawnTransform(int slot, ape::Matrix34* out) { sly::DefaultSpawnTransform(slot, out); }
bool PointInstanceTransform(uint32_t name, ape::Matrix34* out)
{
    const ape::world::ApeObj* point = ape::world::FindObject(name, ape::world::kObjType_PointInstance);
    if (!point)
        return false;
    *out = point->GetLocal();   // without the point's scale
    return true;
}
bool TakeRespawnOverride(ape::Matrix34* out, bool* wasSet)
{
    const uint32_t point = g_game ? g_game->field_128160 : 0;
    *wasSet = point != 0;
    if (point == 0)
        return false;
    g_game->field_128160 = 0;
    return PointInstanceTransform(point, out);
}
void CharacterSnapToGround(entity::Entity* character)
{
    static_cast<entity::Character*>(character)->SettleAfterTeleport();
}
void CharacterAttachToWall(entity::Entity* character)
{
    static_cast<entity::Character*>(character)->AttachToWall();
}
void GameCameraReset()
{
    camera::CameraMode* mode = g_game && g_game->camera ? g_game->camera->TopMode() : nullptr;
    if (mode)
        mode->Activate();
}
void GameWorldUseAssociatedPlayer(Goal* goal)
{
    if (g_game)
        g_game->UseGoalCharacters(goal);
}
void GameWorldSwitchPlayerCharacter(uint32_t def)
{
    // The goal selection passes the block's spawn transform and asks for the
    // contextual marker refresh.
    if (g_game) {
        GamePlayer& player = g_game->Player(0);
        g_game->SwitchPlayerCharacter(player, def, &player.spawnTransform, false, false, false, false, true);
    }
}
void GameWorldRespawnPlayer(const ape::Matrix34& transform)
{
    if (g_game)
        g_game->PlacePlayer(0u, transform);
}
uint32_t RunningLevel() { return g_game ? g_game->pendingLevelHash : 0; }
uint8_t PlayerBlockProfile(int player) { return g_game ? g_game->Player(player).index : 0; }
entity::Entity* PlayerEntityOf(int player) { return g_game ? g_game->PlayerCharacter(player) : nullptr; }
bool GadgetAllowsStop(entity::EntityComponent* gadget)
{
    return !gadget || static_cast<components::BinocucomComponent*>(gadget)->IsPutAway();
}
void TargetingClearTargets(entity::EntityComponent* targeting)
{
    if (targeting)
        static_cast<components::RadarComponent*>(targeting)->ClearTargets();
}
uint8_t& ProfilePendingCount(uint8_t profile)
{
    static uint8_t counts[8] = {};
    return g_game ? g_game->pendingCounts[profile & 7] : counts[profile & 7];
}
uint8_t* ProfileNotifyPair(uint8_t profile)
{
    static uint8_t none[2] = {};
    const size_t at = 1 + size_t(profile) * 2;
    return g_game && at + 1 < sizeof(g_game->pendingCounts) ? &g_game->pendingCounts[at] : none;
}
void GameWorldReloadLevel() { sly::RequestLevelRestart(); }
void GameWorldSetActivePlayer(uint8_t player)
{
    if (g_game)
        g_game->SetActivePlayer(player);
}
void GameWorldPostEvent(uint32_t event)
{
    if (g_game)
        g_game->OpenMenu(int(event));
}
void HudMenuTransition(hud::HudObject* element)
{
    if (element)
        static_cast<hud::HudHideoutMenu*>(element)->PlayTransition();
}
void GameWorldSetState(int layer, int state)
{
    if (g_game)
        g_game->ChangeState(uint32_t(layer), uint8_t(state));
}
void GameWorldSetStateData(const char* message, uint32_t player)
{
    uint8_t* block = g_game ? g_game->StateData(1) : nullptr;
    if (!block)
        return;
    auto* data = reinterpret_cast<FailScreenData*>(block);
    data->message = message;
    data->player = player;
}
bool CurrentLevelJobValue(uint32_t* value)
{
    const LevelParams* level = g_game ? g_game->levelParams : nullptr;
    if (!level || (level->flags & LevelParams::kFlag_FreeRoam))
        return false;
    *value = level->hash15A4;
    return true;
}
void TargetingSetEnabled(void* targeting, bool enabled)
{
    if (targeting)
        static_cast<components::RadarComponent*>(targeting)->RequestRefresh(enabled);
}
int SafeSourceState(const void* source)
{
    return static_cast<const entity::InteractionComponent*>(source)->state & 7;
}

// @func 0x002E1220 JobManager::FindEpisode
Episode* JobManager::FindEpisode(uint32_t nameHash) const
{
    if (nameHash == 0)
        return nullptr;
    for (uint32_t i = 0; i < episodeCount; ++i) {
        if (episodes[i].nameHash == nameHash)
            return &episodes[i];
    }
    return nullptr;
}

// @func 0x002E1278 JobManager::EpisodeIndex
uint32_t JobManager::EpisodeIndex(uint32_t nameHash) const
{
    for (uint32_t i = 0; i < episodeCount; ++i) {
        if (episodes[i].nameHash == nameHash)
            return i;
    }
    return kNoIndex;
}

// @func 0x002E11D8 JobManager::NotifyTrackedGoalLoaded
void JobManager::NotifyTrackedGoalLoaded()
{
    if (trackedGoal)
        trackedGoal->OnLevelLoaded();
}

// @func 0x002E207C JobManager::TrackedGoalDescription
const char* JobManager::TrackedGoalDescription() const
{
    return trackedGoal ? trackedGoal->GetDescription() : nullptr;
}

// @func 0x002E2214 JobManager::GoalAfterTracked
Goal* JobManager::GoalAfterTracked() const
{
    if (!trackedGoal)
        return nullptr;
    const uint32_t count = PlayerGoalCount();
    for (uint32_t i = 0; i < count; ++i) {
        if (PlayerGoalListAt(i) == trackedGoal)
            return i + 1 < count ? PlayerGoalListAt(i + 1) : nullptr;
    }
    return nullptr;
}

// @func 0x002E23AC JobManager::LastStartedJob
Job* JobManager::LastStartedJob() const
{
    const PlayerProgress& progress = CurrentProgress();
    for (uint32_t i = jobCount; i > 0; --i) {
        Job& job = jobs[i - 1];
        if (job.active && ((progress.episodes[job.episode].flags >> 3) & 3) != 0)
            return &job;
    }
    return nullptr;
}

// @func 0x002E3130 JobManager::HasJob
bool JobManager::HasJob(uint32_t nameHash) const
{
    for (uint32_t i = 0; i < jobCount; ++i) {
        if (jobs[i].nameHash == nameHash)
            return true;
    }
    return false;
}

// @func 0x002E5034 JobManager::TrackedGoalHasFlag40
bool JobManager::TrackedGoalHasFlag40() const
{
    return trackedGoal && (trackedGoal->flags & 0x40u);
}

// @func 0x002E6DC4 JobManager::SetInJob
void JobManager::SetInJob(bool inJob)
{
    PlayerProgress& progress = CurrentProgress();
    progress.inJob = inJob ? 1 : 0;
    progress.currentJobValue = (inJob && currentJob) ? currentJob->field_2D4 : 0;
}

// @func 0x002E2104 JobManager::IsGoalLive
bool JobManager::IsGoalLive(const Goal* goal) const
{
    if (!goal || goal->index < 0 || static_cast<uint32_t>(goal->index) >= PlayerGoalCount())
        return false;
    Goal* listed = PlayerGoalListAt(static_cast<uint32_t>(goal->index));
    if (!listed || listed->Field960() == 0)
        return false;
    const uint32_t live = LiveJobId();
    return live != 0 && live == listed->Field960();
}

// @func 0x002E26A8 JobManager::SetCurrentEpisodeFlag
void JobManager::SetCurrentEpisodeFlag(bool on)
{
    if (!currentJob)
        return;
    PlayerProgress& progress = CurrentProgress();
    uint16_t& flags = progress.episodes[currentJob->episode].flags;
    flags = on ? static_cast<uint16_t>(flags | 0x20u) : static_cast<uint16_t>(flags & ~0x20u);
    progress.disguiseDef = currentJob->disguiseDef;
}

// @func 0x002E2A98 JobManager::CountFlaggedJobs
int JobManager::CountFlaggedJobs() const
{
    const PlayerProgress& progress = CurrentProgress();
    int count = 0;
    for (uint32_t i = 0; i < jobCount; ++i) {
        if ((progress.episodes[jobs[i].episode].flags & 0x20u) && jobs[i].disguiseDef != 0)
            ++count;
    }
    return count;
}

// @func 0x002E6270 JobManager::CountJobBits
int JobManager::CountJobBits() const
{
    const PlayerProgress& progress = CurrentProgress();
    int count = 0;
    for (uint32_t i = 0; i < jobCount; ++i) {
        if (jobs[i].bitGroup == 0xFF)
            continue;
        for (uint32_t bits = progress.jobBits[jobs[i].bitGroup]; bits != 0; bits &= bits - 1)
            ++count;
    }
    return count;
}

// @func 0x002E619C JobManager::CheckEpisodeTrophies
void JobManager::CheckEpisodeTrophies() const
{
    constexpr uint32_t kTrophy_FirstEpisode = ape::NameHash("ArcadeFirst");  // NOTE: award names unknown
    constexpr uint32_t kTrophy_SixEpisodes = ape::NameHash("ArcadeAll");
    if (jobCount == 0)
        return;
    const PlayerProgress& progress = CurrentProgress();
    uint32_t finished = 0;
    for (uint32_t i = 0; i < jobCount; ++i) {
        if (jobs[i].episode != 0xFF && (progress.episodes[jobs[i].episode].flags & 0x40u))
            ++finished;
    }
    if (finished == 1)
        AwardTrophyByName(kTrophy_FirstEpisode);
    else if (finished > 5)
        AwardTrophyByName(kTrophy_SixEpisodes);
}

// @func 0x002E2E78 JobManager::FlushPendingRequest
// @func 0x002E2FD4 JobManager::FlushPendingRequest (copy 2)
void JobManager::FlushPendingRequest()
{
    constexpr uint32_t kPending = 1u << 29;
    if (!(flags & kPending))
        return;
    if (GameWorldState(0) == 1 && GameWorldState(1) != 10) {
        if (GameWorldState(1) != 5) {
            GameWorldSetState(1, 10);
            GameWorldSetState(2, 0);
        }
        GameWorldSetStateData(failMessage, failPlayer);
    }
    failMessage = nullptr;
    failPlayer = 0;
    flags &= ~kPending;
}

void JobManager::ResetRunningJob()
{
    constexpr uint32_t kSharedScriptLibrary = 0x7719A548u;
    ClearGoals();
    if (ape::ApeAnimScriptLibrary* library = ape::ApeAnimScriptLibrary::Get(kSharedScriptLibrary))
        library->Clear();
    instance = nullptr;
    trackedGoal = nullptr;
    field_30 = 0;
    const int players = g_game ? g_game->localPlayerCount : 0;
    for (int i = 0; i < players; ++i)
        PlayerResetJobState(i);
}

// @func 0x002E0860 JobManager::EndJob
void JobManager::EndJob(bool keepCurrent)
{
    ResetRunningJob();
    if (!keepCurrent)
        currentJob = nullptr;
}

// @func 0x002E22A0 JobManager::SelectJobByValue
void JobManager::SelectJobByValue(uint32_t value)
{
    for (uint32_t i = 0; i < jobCount; ++i) {
        if (jobs[i].field_2D4 == value) {
            ResetRunningJob();
            currentJob = &jobs[i];
            return;
        }
    }
}

// @func 0x002E2D7C JobManager::CollectJobs
void JobManager::CollectJobs(uint32_t nameHash, ape::ApeTArray<Job*>& out) const
{
    if (nameHash == 0)
        return;
    for (uint32_t i = 0; i < jobCount; ++i) {
        if (jobs[i].nameHash == nameHash)
            out.PushBack(&jobs[i]);
    }
}

// @func 0x002E5060 JobManager::FinishJobInstance
void JobManager::FinishJobInstance()
{
    if (!instance)
        return;
    uint16_t& episodeFlags = CurrentProgress().episodes[currentJob->episode].flags;
    if (!(episodeFlags & 0x20u)) {
        // NOTE: the flag is only ever set here (the clearing branch leaves it 0).
        if (instance->field_1F7 == 0)
            episodeFlags = static_cast<uint16_t>(episodeFlags | 0x20u);
    }
    ResetRunningJob();
}

// @func 0x002E2740 JobManager::IsJobValueFlagged
bool JobManager::IsJobValueFlagged(uint32_t value) const
{
    const PlayerProgress& progress = CurrentProgress();
    if (value == 0)
        return (progress.episodes[currentJob->episode].flags & 0x20u) != 0;
    uint32_t levelValue = 0;
    if (CurrentLevelJobValue(&levelValue) && levelValue == value)
        return true;
    for (uint32_t i = 0; i < jobCount; ++i) {
        if (jobs[i].disguiseDef == value)
            return (progress.episodes[jobs[i].episode].flags & 0x20u) != 0;
    }
    return false;
}

// @func 0x002E6FC0 CollectUnlockables
void CollectUnlockables(uint32_t group, ape::ApeTArray<Unlockable*>& out)
{
    const uint32_t count = UnlockableCount();
    for (uint32_t i = 0; i < count; ++i) {
        if (UnlockableGroup(i) == group)
            out.PushBack(UnlockableAt(i));
    }
}

// @func 0x002E2874 UnlockByKey
void UnlockByKey(uint32_t key)
{
    const uint32_t count = UnlockableCount();
    for (uint32_t i = 0; i < count; ++i) {
        if (UnlockableKey(i) == key) {
            CurrentProgress().unlockBits[i >> 5] |= 1u << (i & 31);
            return;
        }
    }
    // The console formats the key for a (compiled out) warning.
    (void)ape::TempHexString(key);
}

// @func 0x002E4A0C SetPlayersTargeting
void SetPlayersTargeting(bool enabled)
{
    const int players = g_game ? g_game->localPlayerCount : 0;
    for (int i = 0; i < players; ++i) {
        entity::Entity* player = entity::PlayerEntity(i);
        if (!player)
            continue;
        if (entity::EntityComponent* targeting = entity::EntityTargeting(player))
            TargetingSetEnabled(targeting, enabled);
    }
}

// @func 0x002E2950 IsUnlocked
bool IsUnlocked(uint32_t bit)
{
    if (bit >= 40)
        return false;
    return (CurrentProgress().unlockBits[bit >> 5] & (1u << (bit & 31))) != 0;
}

// @func 0x002E3A70 TrophyCompletion
float TrophyCompletion()
{
    const int total = TotalTrophyPoints();
    if (total < 1)
        return 0.0f;
    return static_cast<float>(EarnedTrophyPoints()) / static_cast<float>(total);
}

// @func 0x002E5394 IsInJob
bool IsInJob()
{
    return CurrentProgress().inJob == 1;
}

// @func 0x002E53D4 ProgressFlag149
bool ProgressFlag149()
{
    return CurrentProgress().field_149 == 1;
}

// @func 0x002E6D30 SetProgressFlag149
void SetProgressFlag149(bool on)
{
    CurrentProgress().field_149 = on ? 1 : 0;
}

// @func 0x002E6D6C SetProgressField14C
void SetProgressField14C(uint32_t value)
{
    CurrentProgress().field_14C = value;
}

// @func 0x002E6D98 ProgressField14C
uint32_t ProgressField14C()
{
    return CurrentProgress().field_14C;
}

// @func 0x002E6E28 CurrentJobValue
uint32_t CurrentJobValue()
{
    return CurrentProgress().currentJobValue;
}

// @func 0x002E6A3C PlayerGoalAt
Goal* PlayerGoalAt(uint32_t index)
{
    if (index == kNoIndex || index >= PlayerGoalCount())
        return nullptr;
    return PlayerGoalListAt(index);
}

// @func 0x002DDAB0 JobManager::ClearGoals
void JobManager::ClearGoals()
{
    constexpr uint32_t kFlag_ClearingGoals = 1u << 30;
    flags |= kFlag_ClearingGoals;
    if (g_game) {
        ape::ApeTArray<Goal*>& list = g_game->Player(0).goals;
        while (list.Count() != 0) {
            Goal* goal = list[0];
            goals::GoalProgress progress;
            if (goal->GetStatus() == goals::kGoal_Active && goal->GetProgress(&progress))
                hud::ShowByName(progress.name, true, true, false);
            goal->ResetHints(true);
            delete goal;
            // The list keeps its order: later goals move up one place.
            for (uint32_t i = 1; i < list.Count(); ++i)
                list[i - 1] = list[i];
            list.PopBack();
        }
        list.Clear();
        g_game->Player(0).jobStateBits &= 0x000FFFFFu;
    }
    flags &= ~kFlag_ClearingGoals;
    trackedGoal = nullptr;
}

// @func 0x002E12D0 JobManager::StartEpisode
bool JobManager::StartEpisode(Job* job, bool stayInLevel)
{
    if (!job)
        return false;
    ResetRunningJob();
    currentJob = job;
    job->Start();
    job->SetFlag80(false);
    if (job->nameHash != 0 && !stayInLevel)
        GameWorldRequestLevel(job->nameHash);
    return true;
}

// @func 0x002E142C JobManager::StartEpisodeById
bool JobManager::StartEpisodeById(uint32_t id)
{
    Job* job = FindJobById(id);
    return job ? StartEpisode(job, false) : false;
}

// @func 0x002E15BC JobManager::RestartEpisodeById
bool JobManager::RestartEpisodeById(uint32_t id)
{
    Job* job = FindJobById(id);
    if (!job)
        return false;
    ResetRunningJob();
    currentJob = job;
    GameWorldRestartState();
    return true;
}

// @func 0x002E1F44 JobManager::StartJob
bool JobManager::StartJob(uint32_t index)
{
    if (index >= episodeCount)
        return false;
    Episode* job = &episodes[index];
    ResetRunningJob();
    currentJob = nullptr;
    if (!job->ParseGoals())
        return false;
    if (g_game)
        job->MoveGoalsTo(g_game->Player(0).goals);
    instance = job;
    currentJob = &jobs[job->episode];
    return true;
}

// @func 0x002E20CC JobManager::FindGoalToTrack
Goal* JobManager::FindGoalToTrack() const
{
    return PlayerFindGoal(trackedGoalId);
}

// @func 0x002E1E98 JobManager::RequestJobStart
void JobManager::RequestJobStart(entity::Entity* entity, Episode* job, uint32_t value, bool optionA, bool optionB)
{
    constexpr uint64_t kClass_JobStarter = 0x20000;   // NOTE: Entity::classBits bit 17
    if (pendingJob)
        pendingJob->ReleaseStreams();
    pendingKind = 1;
    pendingEntity = entity;
    pendingJob = job;
    pendingValue = value;
    streamFlags = (optionA ? 1u << 31 : 0u) | (optionB ? 1u << 30 : 0u) | (1u << 29);
    if (entity)
        entity->classBits |= kClass_JobStarter;
}

// @func 0x002E4D64 JobManager::CancelPendingStart
void JobManager::CancelPendingStart()
{
    if (!(streamFlags & (1u << 29))) {
        if (instance) {
            for (uint32_t i = 0; i < PlayerGoalCount(); ++i)
                PlayerGoalListAt(i)->ResetHints(true);
        }
        return;
    }
    if (pendingJob)
        pendingJob->ReleaseStreams();
    pendingKind = 0;
    pendingEntity = nullptr;
    pendingJob = nullptr;
    pendingValue = 0;
    streamFlags = 0;
    ClearGoals();
    ResetRunningJob();
    currentJob = nullptr;
}

namespace {
constexpr int kCompanionSlots = 9;
constexpr uint32_t kGoalFlag_HasAssociatedPlayer = 0x20;
constexpr uint32_t kGoalFlag_LockMask = 0x7;
constexpr uint32_t kCharacter_Sly = 0x00014120u;
constexpr uint32_t kManager_ClearingGoals = 1u << 30;
constexpr uint32_t kManager_RestorePending = 1u << 31;
constexpr uint32_t kManager_Bit28 = 1u << 28;

// The checkpoint transform of slot `index` of `goal`: its point instance,
// else the default spawn transform of the slot.
void CheckpointTransform(Goal* goal, int index, ape::Matrix34* out)
{
    const uint32_t point = goal->Field8F4(index);
    if (!point || !PointInstanceTransform(point, out))
        DefaultSpawnTransform(index, out);
}

void ResetCharacterControl(entity::Entity* character)
{
    if (entity::EntityComponent* control = entity::EntityComponent03(character))
        control->ResetState();
}
} // namespace

// @func 0x002DE41C JobManager::PlacePlayerForGoal
void JobManager::PlacePlayerForGoal(Goal* goal)
{
    entity::Entity* player = PlayerEntity();
    int index = goal ? goal->CheckpointIndexOf(player) : -1;
    if (index == -1)
        index = PlayerCharacterSlot();
    ape::Matrix34& spawn = PlayerSpawnTransform();
    bool teleported = false;
    if (goal && goal->Field8F4(index)) {
        CheckpointTransform(goal, index, &spawn);
    } else {
        bool overrideSet = false;
        teleported = TakeRespawnOverride(&spawn, &overrideSet);
        if (!teleported)
            DefaultSpawnTransform(index, &spawn);
    }
    if (player) {
        player->SetTransform(spawn);
        ResetCharacterControl(player);
        if (teleported && (player->typeBits[0] & 0x8u))
            CharacterSnapToGround(player);
        GameCameraReset();
    }
}

// @func 0x002DE794 JobManager::PlaceCompanionsForGoal
void JobManager::PlaceCompanionsForGoal(Goal* goal)
{
    if (!goal)
        return;
    for (int slot = 0; slot < kCompanionSlots; ++slot) {
        entity::Entity* character = PlayableCharacter(slot);
        if (slot == PlayerCharacterSlot() || !character)
            continue;
        int index = goal->CheckpointIndexOf(character);
        if (index == -1)
            index = slot;
        ape::Matrix34 transform{};
        CheckpointTransform(goal, index, &transform);
        character->SetTransform(transform);
        ResetCharacterControl(character);
    }
}

// @func 0x002DEA50 JobManager::SelectGoal
void JobManager::SelectGoal(Goal* goal, bool keepPlayers, bool requestLevel)
{
    if (!goal)
        return;
    flags |= kManager_ClearingGoals;
    if (!keepPlayers) {
        if (goal->checkpoints[0] != 0 && (goal->flags & kGoalFlag_HasAssociatedPlayer))
            GameWorldUseAssociatedPlayer(goal);
        PlaceCompanionsForGoal(goal);
    }
    for (uint32_t i = 0; i < PlayerGoalCount(); ++i) {
        Goal* candidate = PlayerGoalListAt(i);
        if (candidate != goal) {
            // Every goal before the selected one counts as completed.
            candidate->Reset(true, goals::kGoal_Complete);
            const uint32_t word = goals::JobGoalSaveWord(candidate->job, candidate->saveSlot);
            goals::JobSetGoalSaveWord(candidate->job, candidate->saveSlot, word & ~0x0C000000u);
            continue;
        }
        goal->SetFlags(goal->flags & ~kGoalFlag_LockMask);
        trackedGoal = goal;
        if (resumePlayersSave) {
            goal->MarkOpened();
            resumePlayersSave = false;
        }
        goal->Reset(true, -1);
        if (keepPlayers)
            break;
        PlacePlayerForGoal(goal);
        if (!(goal->flags & kGoalFlag_HasAssociatedPlayer)) {
            uint32_t character = goal->associatedDef;
            if (character == 0 && instance)
                character = instance->associatedDef;
            entity::Entity* player = PlayerEntity();
            if (character != 0 && player) {
                const uint32_t playerDef = player->def ? player->def->nameHash : 0;
                const bool isSly = character == kCharacter_Sly &&
                                   (goals::EntityIsSlyClass(player) ||
                                    (goals::EntityIsCharacter(player) && goals::EntityGroupField_C0(player) == kCharacter_Sly));
                if (playerDef != character && !isSly) {
                    GameWorldSwitchPlayerCharacter(character);
                    break;
                }
            }
        }
        GameWorldRespawnPlayer(PlayerSpawnTransform());
        break;
    }
    flags &= ~kManager_ClearingGoals;
    const uint32_t level = trackedGoal ? trackedGoal->Field960() : 0;
    if (level != 0 && requestLevel && RunningLevel() != level)
        GameWorldRequestLevel(level);
}

// @func 0x002DEDB4 JobManager::RestoreGoals
void JobManager::RestoreGoals(bool fromSave, bool restoreFlags)
{
    if (!instance)
        return;
    if (fromSave && (flags & kManager_RestorePending)) {
        flags &= ~kManager_RestorePending;
        if (trackedGoalId != 0) {
            SelectGoal(PlayerFindGoal(trackedGoalId), false, false);
            trackedGoalId = 0;
        }
    } else {
        bool anyActive = false;
        uint32_t lastComplete = 0xFFFFFFFFu;
        const uint32_t count = PlayerGoalCount();
        for (uint32_t i = 0; i < count; ++i) {
            Goal* goal = PlayerGoalListAt(i);
            if (restoreFlags)
                goal->flags = goal->initialFlags;
            goal->Reset(fromSave, -1);
            if (fromSave) {
                if (goal->GetStatus() == goals::kGoal_Complete)
                    lastComplete = i;
                if (!anyActive && goal->GetStatus() == goals::kGoal_Active)
                    anyActive = true;
            }
        }
        if (!anyActive && lastComplete != 0xFFFFFFFFu && lastComplete + 1 < count) {
            Goal* next = PlayerGoalListAt(lastComplete + 1);
            next->SetFlags(next->flags & ~kGoalFlag_LockMask);
            next->Reset(fromSave, -1);
            trackedGoal = next;
        }
    }
    flags &= ~kManager_Bit28;
}

// @func 0x002E0008 JobManager::ApplyJobStart
void JobManager::ApplyJobStart(Episode* job)
{
    if (!job)
        return;
    PlayerProgress& progress = CurrentProgress();
    const bool episodeActive = jobs[job->episode].active != 0;
    for (uint32_t i = 0; i < jobCount; ++i) {
        Job& episode = jobs[i];
        const bool before = i < job->episode && episodeActive;
        bool markRunning = false;   // flag 0x20
        bool markLater = false;     // flag 0x80
        for (uint8_t s = 0; s < episode.stageCount; ++s) {
            Episode& stage = episode.stages[s];
            uint8_t& state = progress.jobStates[stage.index];
            if (before || state == kJobState_Complete) {
                state = kJobState_Complete;
                UnlockJobRewards(stage.nameHash);
                if (stage.field_1F7 == 0)
                    markRunning = true;
            }
            if (&stage == job && s != 0)
                markLater = true;
        }
        uint16_t& flags = progress.episodes[episode.episode].flags;
        if (before)
            flags = static_cast<uint16_t>((flags & ~0x18) | 0x10);
        if (markLater)
            flags |= 0x80;
        if (markRunning) {
            flags |= 0x20;
            progress.disguiseDef = episode.disguiseDef;
        }
    }

    Job& episode = jobs[job->episode];
    EpisodeProgress& record = progress.episodes[episode.episode];
    if (progress.jobStates[job->index] != kJobState_Complete)
        record.stage = job->order;
    if (((record.flags >> 3) & 3) != 2)
        record.flags = static_cast<uint16_t>((record.flags & ~0x18) | 0x08);
    if (!(record.flags & 0x20))
        record.flags = job->field_1F7 == 0 ? static_cast<uint16_t>(record.flags | 0x20)
                                           : static_cast<uint16_t>(record.flags & ~0x20);
    if (record.flags & 0x20)
        progress.disguiseDef = episode.disguiseDef;
    episode.UpdateJobStates();
}

// @func 0x002E0498 JobManager::PlayGoal
void JobManager::PlayGoal(Goal* goal, bool forceReload, bool levelRequestFlag)
{
    constexpr uint32_t kSharedScriptLibrary = 0x7719A548u;
    if (!goal)
        return;
    const int players = g_game ? g_game->localPlayerCount : 0;
    for (int i = 0; i < players; ++i)
        PlayerResetJobState(i);
    ApplyJobStart(instance);

    auto reloadScripts = [this]() {
        if (!instance)
            return;
        if (ape::ApeAnimScriptLibrary* library = ape::ApeAnimScriptLibrary::Get(kSharedScriptLibrary)) {
            library->Clear();
            LoadJobScripts();
        }
    };
    const uint32_t level = goal->Field960();
    if (level == 0 || (!forceReload && RunningLevel() == level)) {
        reloadScripts();
        SelectGoal(goal, false, false);
        return;
    }
    RestoreGoals(false, true);
    if (RunningLevel() == level) {
        GameWorldReloadLevel();
        reloadScripts();
    } else {
        // NOTE: the console passes `levelRequestFlag` along with the level.
        (void)levelRequestFlag;
        GameWorldRequestLevel(level);
    }
    flags |= 1u << 31;
    trackedGoalId = goal->nameHash;
}

// @func 0x002E06D8 JobManager::BuildRunningJobGoals
bool JobManager::BuildRunningJobGoals(bool forceReload, bool levelRequestFlag, bool track)
{
    bool built = false;
    Episode* job = instance;
    if (job && job->ParseGoals()) {
        built = true;
        if (g_game)
            job->MoveGoalsTo(g_game->Player(0).goals);
        instance = job;
        currentJob = &jobs[job->episode];
        if (track) {
            Goal* goal = nullptr;
            if (field_30 != 0) {
                for (uint32_t i = 0; i < PlayerGoalCount() && !goal; ++i) {
                    if (PlayerGoalListAt(i)->nameHash == field_30)
                        goal = PlayerGoalListAt(i);
                }
            }
            if (!goal)
                goal = PlayerGoalCount() ? PlayerGoalListAt(0) : nullptr;
            if (goal)
                PlayGoal(goal, forceReload, levelRequestFlag);
            else
                built = false;
        }
    }
    field_30 = 0;
    return built;
}

// @func 0x002E56F4 JobManager::SelectGoalByName
void JobManager::SelectGoalByName(uint32_t nameHash, bool keepPlayers, bool requestLevel)
{
    Goal* goal = nullptr;
    if (nameHash != 0) {
        for (uint32_t i = 0; i < PlayerGoalCount() && !goal; ++i) {
            if (PlayerGoalListAt(i)->nameHash == nameHash)
                goal = PlayerGoalListAt(i);
        }
    }
    SelectGoal(goal, keepPlayers, requestLevel);
}

// @func 0x002E74C8 JobManager::CanOpenSafe
bool JobManager::CanOpenSafe(uint32_t player) const
{
    if (g_debugOpenSafes == 1)
        return true;
    if (g_defaultBottleCount != 0 && uint32_t(g_defaultBottleCount) <= collectedBottles)
        return true;
    GameWorldShowPlayerMessage(player, "$SAFE_MESSAGE01", "$BUTTON_X $STR_CONTINUE");
    return false;
}

// @func 0x002E7588 JobManager::StoreSafeState
void JobManager::StoreSafeState(int state)
{
    if (Job* episode = CurrentEpisode()) {
        EpisodeProgress& progress = episode->Progress();
        progress.flags = uint16_t((progress.flags & ~7u) | (uint32_t(state) & 7u));
    }
}

// @func 0x002E7694 JobManager::OnSafeSessionEnded
void JobManager::OnSafeSessionEnded(entity::Entity* player)
{
    constexpr uint32_t kEvent_SafeClosed = 0x0D;   // NOTE: event name unknown
    GameWorldSetActivePlayer(uint8_t(player->flags >> 24));
    GameWorldPostEvent(kEvent_SafeClosed);
    HudMenuTransition(hud::FindActiveMenu());
}

namespace {

int CountBits32(uint32_t bits)
{
    int count = 0;
    for (; bits; bits &= bits - 1)
        ++count;
    return count;
}

// Hides the timer element (0x00F64CD0, "Timer") while it shows, then puts a
// notice in the "Tip" element for six seconds.
void ShowBottleNotice(const char* text)
{
    constexpr uint32_t kHud_Timer = ape::NameHash("Timer");
    constexpr uint32_t kHud_Tip = ape::NameHash("Tip");
    static const uint8_t kNoTint[4] = {0, 0, 0, 0};   // 0x01164CA4
    if (hud::HudObject* timer = hud::Find(kHud_Timer)) {
        if (timer->object && hud::ObjectVisible(timer->object))
            timer->Show(false, true, false);
    }
    hud::ShowTextByName(6.0f, kHud_Tip, text, true, false, nullptr, kNoTint);
}

} // namespace

// @func 0x002E70B8 JobManager::OnBottleCollected
void JobManager::OnBottleCollected(uint32_t bottle)
{
    constexpr uint32_t kNotify_FirstBottle = 0x200;
    Job* episode = CurrentEpisode();
    if (!episode || episode->bottleSlot == 0xFF)
        return;
    PlayerProgress& progress = CurrentProgress();
    const uint8_t slot = episode->bottleSlot;
    if (slot >= PlayerProgress::kEpisodeSlots) {
        std::printf("Episode Index is out of bounds '%i'! Range is [0 - %i]!\n", slot, PlayerProgress::kEpisodeSlots);
        collectedBottles = 0;
    } else {
        if (bottle < 32)
            progress.bottleBits[slot] |= 1u << bottle;
        collectedBottles = uint32_t(CountBits32(progress.bottleBits[slot]));
    }
    if (g_defaultBottleCount != 0 && uint32_t(g_defaultBottleCount) <= collectedBottles) {
        // Every bottle found: the safe's state is copied into the record.
        if (safeSource) {
            EpisodeProgress& record = progress.episodes[episode->episode];
            record.flags = uint16_t((record.flags & ~7u) | (uint32_t(SafeSourceState(safeSource)) & 7u));
        }
        if (entity::Entity* player = PlayerEntity()) {
            if (entity::EntityComponent* targeting = entity::EntityTargeting(player))
                TargetingSetEnabled(targeting, false);
        }
        ShowBottleNotice("$STR_NOTIFY_LAST_BOTTLE");
    }
    UpdateBottleHud(true);
    if (!(progress.notifyBits & kNotify_FirstBottle)) {
        progress.notifyBits |= kNotify_FirstBottle;
        ShowBottleNotice("$STR_NOTIFY_FIRST_BOTTLE");
    }
}

// @func 0x002E1DB0 JobManager::StartJobFromHubByName
bool JobManager::StartJobFromHubByName(uint32_t jobName, uint32_t goalName, bool toHub, bool toHideout,
                                       bool forceReload, bool levelRequestFlag, bool skipBookkeeping)
{
    Episode* job = jobName ? FindEpisode(jobName) : nullptr;
    return StartJobFromHub(job, goalName, toHub, toHideout, forceReload, levelRequestFlag, skipBookkeeping, true);
}

// @func 0x002E0930 JobManager::StartJobFromHub
bool JobManager::StartJobFromHub(Episode* job, uint32_t goalName, bool toHub, bool toHideout, bool forceReload,
                                 bool levelRequestFlag, bool skipBookkeeping, bool track)
{
    constexpr uint32_t kLevel_Dummy = ape::NameHash("Dummy");
    constexpr uint32_t kScript_InitJob = ape::NameHash("INITJOB");
    constexpr float kFirstUpdateStep = 0.0167f;
    const uint8_t profile = PlayerBlockProfile(0);
    PlayerProgress& record = ProfileProgress(profile);
    record.AddPendingCount(ProfilePendingCount(profile));
    record.GetNotifyPair(ProfileNotifyPair(profile));
    if (!job)
        return false;
    ResetRunningJob();
    currentJob = nullptr;
    if (instance)
        return false;

    if (!skipBookkeeping)
        ApplyJobStart(job);
    Job& episode = jobs[job->episode];
    uint32_t level = 0;
    if (toHub && episode.levelHub != 0 && episode.levelHub != kLevel_Dummy)
        level = episode.levelHub;
    else if (toHideout && episode.nameHash != 0)
        level = episode.nameHash;
    currentJob = &episode;
    if (level != 0 && RunningLevel() != level) {
        GameWorldRequestLevel(level);
    } else if (level == 0) {
        instance = job;
        field_30 = goalName;
        BuildRunningJobGoals(forceReload, levelRequestFlag, track);
    }
    if (ape::ApeAnimScriptInstance* script = StartObjectScript(kScript_InitJob, nullptr, 0, true))
        script->Update(kFirstUpdateStep);
    return true;
}

// @func 0x002E5414 JobManager::CompleteRunningJob
uint32_t JobManager::CompleteRunningJob()
{
    constexpr uint32_t kState_JobEnded = ape::NameHash("JobComplete");  // NOTE: state name unknown
    PlayerProgress& progress = CurrentProgress();
    const bool replay = progress.field_149 == 1 || progress.inJob == 1;
    uint32_t nextLevel = currentJob ? currentJob->field_2D8 : 0;
    if (!instance || !currentJob)
        return nextLevel;

    if (replay && currentJob->nameHash != 0)
        nextLevel = currentJob->nameHash;
    else if (instance->field_1DC != 0)
        nextLevel = instance->field_1DC;
    progress.jobStates[instance->index] = kJobState_Complete;
    UnlockJobRewards(instance->nameHash);

    if (!replay) {
        // Notification flags: the second job of episode 1, then finishing
        // episode 1 and the later episodes.
        if (currentJob->episode == 1 && instance->index == 1)
            progress.notifyBits |= 0x4;
        if (currentJob->IsStageComplete()) {
            EpisodeProgress& record = progress.episodes[currentJob->episode];
            ++record.stage;
            if (!currentJob->UpdateJobStates()) {
                record.flags = static_cast<uint16_t>((record.flags & ~0x18) | 0x10);
                if (currentJob->episode == 1)
                    progress.notifyBits |= 0x8;
                if (currentJob->episode > 1)
                    progress.notifyBits |= 0x10;
            }
        }
    }
    lastFinished = instance;
    ResetRunningJob();
    if (field_44) {
        if (auto* script = static_cast<ape::ApeAnimScriptInstance*>(field_44->GetAnimScript()))
            script->SetStateAndUpdate(kState_JobEnded);
    }
    return nextLevel;
}

// @func 0x002E0C38 JobManager::UpdatePendingStart
void JobManager::UpdatePendingStart()
{
    using Clock = std::chrono::steady_clock;
    constexpr auto kShowLoadingAfter = std::chrono::milliseconds(1500);
    constexpr auto kLoadStep = std::chrono::milliseconds(8);   // spent on the files per frame at most
    constexpr uint32_t kHud_Loading = ape::NameHash("TipLoading");  // NOTE: element name unknown
    constexpr uint64_t kClass_JobStarter = 0x20000;
    static Clock::time_point pendingSince;
    auto goalToPlay = [this]() -> Goal* {
        if (trackedGoal)
            return trackedGoal;
        if (field_30 != 0) {
            for (uint32_t i = 0; i < PlayerGoalCount(); ++i) {
                if (PlayerGoalListAt(i)->nameHash == field_30)
                    return PlayerGoalListAt(i);
            }
        }
        return PlayerGoalCount() ? PlayerGoalListAt(0) : nullptr;
    };

    if (streamFlags & (1u << 29)) {
        // PC: the console waits for its loading element to be up before it goes on, and advances one file a
        // frame. Here the files are there almost at once, so the job starts right away, and the element only
        // comes up if it takes longer after all.
        if (pendingKind == 1) {
            pendingSince = Clock::now();
            pendingKind = 2;
        }
        if (Clock::now() - pendingSince > kShowLoadingAfter) {
            const hud::HudObject* loading = hud::Find(kHud_Loading);
            if (loading && (!loading->object || !hud::ObjectVisible(loading->object)))
                hud::ShowTextByName(-1.0f, kHud_Loading, nullptr, true);
        }
        if (pendingKind == 2) {
            if (pendingJob->loadState == Episode::kLoad_None)
                pendingJob->StartLoading();
            for (const auto start = Clock::now(); pendingJob->loadState == Episode::kLoad_Loading;) {
                pendingJob->UpdateLoading();
                if (pendingJob->loadState != Episode::kLoad_Loading || Clock::now() - start > kLoadStep)
                    break;
                std::this_thread::yield();
            }
            if (pendingJob->loadState != Episode::kLoad_Loading) {
                StartJobFromHub(pendingJob, pendingValue, (streamFlags & (1u << 31)) != 0,
                                (streamFlags & (1u << 30)) != 0, false, false, false, false);
                if (Goal* goal = goalToPlay()) {
                    for (int slot = 0; slot < goals::kScriptSlotCount; ++slot)
                        goal->PrepareScriptSlot(slot);
                }
                pendingKind = 3;
            }
        }
        if (pendingKind == 3) {
            Goal* goal = goalToPlay();
            bool streamed = true;
            if (goal) {
                for (int slot = 0; slot < goals::kScriptSlotCount && streamed; ++slot)
                    streamed = goal->ScriptSlotStreamed(slot);
            }
            if (streamed) {
                if (goal)
                    PlayGoal(goal, false, false);
                field_30 = 0;
                if (instance) {
                    for (uint32_t i = 0; i < PlayerGoalCount(); ++i) {
                        if (Goal* each = PlayerGoalListAt(i)) {
                            each->PrepareScripts();
                            each->ReapplyHints(nullptr);
                        }
                    }
                }
                pendingJob->ReleaseStreams();
                flags |= 1u << 28;
                if (pendingEntity) {
                    if (entity::EntityComponent* targeting = entity::EntityTargeting(pendingEntity)) {
                        targeting->SetOption(true);
                        TargetingSetEnabled(targeting, false);
                    }
                }
                hud::ShowByName(kHud_Loading, false, true, false);
                if (pendingEntity)
                    pendingEntity->classBits &= ~kClass_JobStarter;
                if (pendingJob)
                    pendingJob->ReleaseStreams();
                pendingKind = 0;
                pendingEntity = nullptr;
                pendingJob = nullptr;
                pendingValue = 0;
                streamFlags = 0;
            }
        }
    }
    if (failingGoal)
        failingGoal->RunScriptSlot(goals::kScripts_Failed);
}

// @func 0x002E3AEC JobManager::RespawnForGoal
void JobManager::RespawnForGoal(Goal* goal, int player)
{
    (void)player;
    entity::Entity* playerEntity = PlayerEntity();
    const uint32_t level = goal->Field960();
    if (level == 0 || level == RunningLevel()) {
        const uint32_t character = goal->associatedDef;
        bool switched = false;
        if (character != 0 && playerEntity) {
            const uint32_t playerDef = playerEntity->def ? playerEntity->def->nameHash : 0;
            const bool isSly = character == kCharacter_Sly &&
                               (goals::EntityIsSlyClass(playerEntity) ||
                                (goals::EntityIsCharacter(playerEntity) &&
                                 goals::EntityGroupField_C0(playerEntity) == kCharacter_Sly));
            if (playerDef != character && !isSly) {
                if (!goal->Field96C())
                    GameWorldSwitchPlayerCharacter(character);
                switched = true;
            }
        }
        if (!switched && goal->checkpoints[0] != 0 && (goal->flags & kGoalFlag_HasAssociatedPlayer) &&
            !goal->Field96C())
            GameWorldUseAssociatedPlayer(goal);
    } else {
        GameWorldRequestLevel(level);
    }

    int index = goal->CheckpointIndexOf(playerEntity);
    if (index == -1)
        index = PlayerCharacterSlot();
    const uint8_t bit = static_cast<uint8_t>(1u << (index & 7));
    const goals::GoalBlob& teleport = goal->blobs[2];      // "teleportToCheckPoint"
    const goals::GoalBlob& attachToPath = goal->blobs[1];  // "attachToSplineAtCheckPoint"
    if (!teleport.data || !(teleport.data[index >> 3] & bit))
        return;
    const uint32_t point = goal->Field8F4(index);
    ape::Matrix34 transform{};
    if (!point || !PointInstanceTransform(point, &transform))
        return;
    GameWorldRespawnPlayer(transform);
    if (attachToPath.data && (attachToPath.data[index >> 3] & bit))
        CharacterSnapToGround(playerEntity);
}

// @func 0x002E5DD8 JobManager::OnGoalFailed
void JobManager::OnGoalFailed(Goal* goal, uint8_t player)
{
    constexpr uint32_t kFlag_FailPending = 1u << 29;
    constexpr uint32_t kEvent_GoalFailed = 0x9A986484u;   // NOTE: event name unknown
    constexpr uint32_t kType_IgnoresFail = 0x400000u;     // Entity::typeBits[0] bit 22
    constexpr uint64_t kClass_Controllable = 0x100;       // NOTE: Entity::classBits bit 8
    constexpr int kState_FailScreen = 10;
    if ((flags & kFlag_FailPending) || !goal || goal->field_49C[0] == '\0')
        return;
    const int state = GameWorldState(1);
    if (state == kState_FailScreen || state == 6 || state == 5)
        return;
    const char* message = goal->field_49C;
    entity::Entity* notified = lastEventEntity;
    if (goals::GameHudLockCount(g_game) == 0 && notified && !(notified->typeBits[0] & kType_IgnoresFail)) {
        entity::EntitySendGameEvent(nullptr, notified, kEvent_GoalFailed, 0, true);
        failMessage = message;
        failPlayer = player;
        flags |= kFlag_FailPending;
        if (entity::Entity* playerEntity = PlayerEntityOf(player)) {
            entity::EntityComponent* gadget = entity::EntityGadget(playerEntity);
            if (!gadget || GadgetAllowsStop(gadget))
                playerEntity->ResetState();
            playerEntity->classBits &= ~kClass_Controllable;
            if (entity::EntityComponent* targeting = entity::EntityTargeting(playerEntity)) {
                targeting->SetOption(false);
                TargetingClearTargets(targeting);
            }
            for (entity::EntityComponent* driver = playerEntity->GetComponent(0x17, nullptr); driver;
                 driver = playerEntity->GetComponent(0x17, driver)) {
                if (entity::FxCurrentMode(driver) == 7)
                    entity::FxSetMode(driver, 0);  // end slow time
            }
        }
    } else if (GameWorldState(0) == 1 && GameWorldState(1) != kState_FailScreen) {
        if (GameWorldState(1) != 5) {
            GameWorldSetState(1, kState_FailScreen);
            GameWorldSetState(2, 0);
        }
        GameWorldSetStateData(message, player);
    }
    lastEventEntity = nullptr;
    failingGoal = goal;
}

// @func 0x002E4750 JobManager::CheckJobEnd
void JobManager::CheckJobEnd()
{
    constexpr uint32_t kVar_Player = ape::NameHash("Player");  // NOTE: variable name unknown
    constexpr uint32_t kVar_OutroValue = ape::NameHash("SpawnPT");  // NOTE: variable name unknown
    constexpr uint32_t kTypeBit_Character = 3;

    GamePlayer& player = g_game->Player(0);
    const uint32_t goalCount = player.goals.Count();
    uint32_t complete = 0;
    for (uint32_t i = 0; i < goalCount; ++i) {
        uint32_t word = 0;
        word = player.goalSaveWords[player.goals[i]->saveSlot];
        if ((word >> 28) == goals::kGoal_Complete)
            ++complete;
    }
    if ((player.flags & GamePlayer::kFlag_80) || goalCount == 0 || complete != goalCount)
        return;

    // The running job's own outro settings win over its episode's.
    uint32_t cutscene = currentJob ? currentJob->field_2DC : 0;
    if (instance->field_1E0)
        cutscene = instance->field_1E0;
    uint32_t outroValue = currentJob ? currentJob->field_2E0 : 0;
    if (instance->field_1E4)
        outroValue = instance->field_1E4;
    instance->field_194 = 0;

    std::vector<TextField> bindings;
    bindings.reserve(2);
    AddEntityBinding(bindings, kVar_Player, reinterpret_cast<WorldObject*>(player.character));
    AddUIntBinding(bindings, kVar_OutroValue, outroValue);
    g_game->StopReturnTreasure(true);

    entity::Entity* character = player.character;
    if (character && character->HasTypeBit(kTypeBit_Character)) {
        auto* carrier = static_cast<entity::Character*>(character);
        if (entity::Entity* carried = carrier->carried) {
            carrier->SetCarried(nullptr, nullptr, nullptr, nullptr, true);
            carried->Release(true);
        }
    }
    g_game->QueueCutscene(cutscene, 0, false, bindings.data(), bindings.size(), int32_t(outroValue), nullptr, true,
                          instance->field_1F9 != 0, false);
    player.flags |= GamePlayer::kFlag_80;
    g_game->ChangeState(1, 11);
    g_game->ChangeState(2, 0);
}

// @func 0x002E4AAC JobManager::UpdateGoalHud
void JobManager::UpdateGoalHud()
{
    constexpr uint32_t kGoalTicker = ape::NameHash("Ticker");  // console global 0x00F64CCC. NOTE: name unknown
    constexpr uint32_t kSave_Announce = 0x08000000u;       // goal save word bit 27
    static const uint8_t kNoTint[4] = {0, 0, 0, 0};   // console colour 0x01164CA4

    ape::ApeGuiObject* gui = ape::FindGuiObject("InGame.HUD", nullptr);
    if (!gui)
        return;
    GamePlayer& player = g_game->Player(0);
    for (uint32_t i = 0; i < player.goals.Count(); ++i) {
        Goal* goal = player.goals[i];
        uint32_t* slot = &player.goalSaveWords[goal->saveSlot];
        uint32_t word = 0;
        std::memcpy(&word, slot, sizeof(word));
        if (!(word & kSave_Announce) || !IsGoalLive(goal))
            continue;
        if (goal->status == goals::kGoal_Active) {
            if (hud::HudObject* ticker = hud::Find(kGoalTicker)) {
                if (!goal->showDescription) {
                    hud::SetFieldText(ticker, "", 0);
                    ticker->Show(true, true, false);
                } else {
                    const char* text = goal->GetDescription();
                    if (text && text[0])
                        ticker->ShowText(g_goalTickerDisplayTime, ape::TempFormat("%s", text), true, false, nullptr,
                                         kNoTint);
                }
            }
            if (goal->showDescription) {
                for (uint32_t p = 0; p < g_game->localPlayerCount; ++p) {
                    entity::Entity* character = g_game->Player(int(p)).character;
                    if (!character)
                        continue;
                    if (auto* radar = static_cast<components::RadarComponent*>(entity::EntityTargeting(character)))
                        radar->RequestRefresh(false);
                }
            }
        }
        word &= ~kSave_Announce;
        std::memcpy(slot, &word, sizeof(word));
    }
    gui->SetVisible(g_game->timeSource == nullptr);
}

namespace {

constexpr uint32_t kSave_StatusChanged = 0x04000000u;   // goal save word bit 26
constexpr uint32_t kSave_Announce = 0x08000000u;        // goal save word bit 27
constexpr uint32_t kGoalFlag_AutoStart = 0x08u;          // NOTE: name assumed
constexpr uint32_t kJobFlag_ShowCounters = 1u << 27;    // see SetGoalCountersSuppressed. NOTE: polarity unclear
constexpr uint32_t kJobFlag_GoalStarted = 1u << 28;
const uint8_t kCounterNoTint[4] = {0, 0, 0, 0};   // console colour 0x01164CA4

uint32_t ReadSaveWord(const uint32_t* slot) { return *slot; }

// The goal's progress counter element shows "done" or "done/total" (a
// two-field element takes the total in its second field).
void ShowGoalCounter(Goal* goal)
{
    goals::GoalProgress progress;
    if (goal->status != goals::kGoal_Active || !goal->GetProgress(&progress) || !progress.name)
        return;
    hud::HudObject** found = hud::Hud().objects.Find(progress.name);
    hud::HudObject* counter = found ? *found : nullptr;
    if (!counter || !(counter->typeFlags & hud::kHud_Object))
        return;
    const char* text;
    const char* second = nullptr;
    if (progress.total == 0) {
        text = ape::TempFormat("%d", progress.done);
    } else if (counter->def && counter->def->textFieldCount > 1) {
        text = ape::TempFormat("%d", progress.done);
        second = ape::TempFormat("%d", progress.total);
    } else {
        (void)ape::TempHexString(counter->RegisteredName());   // compiled-out warning
        text = ape::TempFormat("%d/%d", progress.done, progress.total);
    }
    if (counter->stateFlags & hud::HudObject::kState_Shown)
        hud::SetFieldText(counter, text, 0);
    else
        counter->ShowText(-1.0f, text, true, false, nullptr, kCounterNoTint);
    if (second)
        counter->SetFieldText(second, 1);
}

// The goal's prerequisites (up to four goal names) are complete; names not
// in the list do not hold it back.
bool PrerequisitesComplete(const ape::ApeTArray<Goal*>& list, const Goal* goal)
{
    for (uint32_t name : goal->field_8E4) {
        if (!name)
            break;
        for (uint32_t i = 0; i < list.Count(); ++i) {
            if (list[i]->nameHash == name) {
                if (list[i]->status != goals::kGoal_Complete)
                    return false;
                break;
            }
        }
    }
    return true;
}

} // namespace

// @func 0x002E4040 JobManager::UpdateGoals
void JobManager::UpdateGoals(float dt)
{
    GamePlayer& player = g_game->Player(0);
    bool started = false;
    for (uint32_t i = 0; i < player.goals.Count(); ++i) {
        Goal* goal = player.goals[i];
        uint32_t* slot = &player.goalSaveWords[goal->saveSlot];
        const uint32_t word = ReadSaveWord(slot);

        if (!started && ((word >> 28) == goals::kGoal_Active || (word & kSave_StatusChanged))) {
            components::BinocucomComponent* gadget =
                player.character ? static_cast<components::BinocucomComponent*>(entity::EntityGadget(player.character))
                                 : nullptr;
            if ((flags & kJobFlag_ShowCounters) && (!gadget || gadget->IsPutAway()))
                ShowGoalCounter(goal);
            GameEvent frame;
            InitEvent06(frame, dt, reinterpret_cast<WorldObject*>(player.character));
            goal->Update(0, frame);
        }

        uint32_t current = ReadSaveWord(slot);
        if (g_game->cutsceneQueue.Count() != 0 || !(current & kSave_StatusChanged))
            continue;
        current = (current & ~kSave_StatusChanged) | kSave_Announce;
        std::memcpy(slot, &current, sizeof(current));
        if (goal->status != goals::kGoal_Complete)
            continue;

        goals::GoalProgress progress;
        if (goal->GetProgress(&progress))
            hud::ShowByName(progress.name, true, true, false);
        if (started)
            continue;

        // Start the first waiting goal whose prerequisites are now done.
        for (uint32_t j = 0; j < player.goals.Count(); ++j) {
            Goal* next = player.goals[j];
            if (next->status >= goals::kGoal_Active || !(next->flags & kGoalFlag_AutoStart) ||
                !PrerequisitesComplete(player.goals, next))
                continue;
            // A goal of the level being played starts here; one in another
            // level is left for the level change.
            if (!next->Field960() || next->Field960() == g_game->pendingLevelHash) {
                next->SetFlags(next->flags & ~0x7u);
                next->Reset(false, -1);
                next->ReapplyHints(nullptr);
            }
            trackedGoal = next;
            started = true;
            RespawnForGoal(next, 0);
            flags |= kJobFlag_GoalStarted;
            // NOTE: the console reads the progress record of the player's
            // profile (index +0x00) into its pending pair; the port keeps one record.
            g_game->progress.GetNotifyPair(&g_game->pendingCounts[1]);
            if (g_game->minigame)
                g_game->minigame->StoreProgress();
            break;
        }
    }

    if (flags & kJobFlag_GoalStarted) {
        if ((g_game->stateFlags & 0x80) && g_game->subState == 0)
            g_game->subState = 2;
        flags &= ~kJobFlag_GoalStarted;
    }
}

} // namespace game
} // namespace sly

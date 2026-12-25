// openTIT - Job manager (console pointer 0x00F64C20): the episodes and jobs
// of the game and the goal the player is tracking. Only the lookups and the
// small accessors are ported (0x002E11D8-0x002E6E28); the per-player
// progress record they read is modelled as far as these use it.
#pragma once

#include "ape/core/ApeString.h"
#include "ape/container/ApeTSortedMap.h"
#include "ape/memory/ApeTArray.h"
#include "sly/game/Upgrades.h"

#include <cstddef>
#include <cstdint>

namespace ape { class ApeAllocator; struct Matrix34; }

namespace sly { namespace hud { class HudObject; } }
namespace sly {
class Spawner;
struct GameEvent;
namespace goals { class Goal; }
namespace entity { class Entity; class EntityComponent; }

namespace game {
using goals::Goal;
class StreamDiskFile;

// Progress record of the current profile (game world +0x50, one 0xFD8-byte
// record per profile, indexed by the profile byte at +0x1070). NOTE: only the
// fields the job manager touches are named; offsets are record-relative.
struct EpisodeProgress {
    uint16_t flags = 0;              // bits 0-2 safe state (3 = opened), bits 3-4 started (1) /
                                     // finished (2), bit 5 NOTE: set while its job runs, bit 6
                                     // completed, bits 7-8 NOTE: meaning unknown
    uint8_t stage = 0xFF;            // +0x02 job order being played, 0xFF = none
    uint8_t pad_03 = 0;
};
// Job states (record +0x1D0, one byte per job, indexed by Episode::index).
enum JobState : uint8_t {
    kJobState_Locked = 0,
    kJobState_Available = 1,
    kJobState_Complete = 2,
};
struct PlayerProgress {
    static constexpr int kEpisodeSlots = 12;
    static constexpr int kCostumeSlots = 6;
    static constexpr int kArcadeTables = 64;
    static constexpr int kUnlockEntries = 64;

    // True for an episode slot inside the per-episode arrays; out of range
    // slots are reported ("Episode Index is out of bounds").
    static bool ValidEpisodeSlot(uint32_t slot);

    // Fresh record of a new profile: everything cleared, the costume slots
    // named, the unlock entries keyed and the arcade tables filled with the
    // default scores (0x000ADE04).
    void Reset();
    // Adds a pending count to the counter at +0x144 and clears the pending
    // value (0x000AE3FC).
    void AddPendingCount(uint8_t& pending);
    // Notification flags 15 and 16 as a pair of booleans (0x000AE418 reads
    // them, 0x000AE454 writes them; a byte of 1 sets a flag).
    void GetNotifyPair(uint8_t out[2]) const;
    // Clears the extras states (0x000AE2A8).
    void ClearExtras();
    void SetNotifyPair(const uint8_t in[2]);

    uint8_t field_000 = 0;           // +0x000 NOTE: from 0x010B1804 at reset
    uint8_t field_001 = 0;           // +0x001 NOTE: from 0x00F65BF4 (1) at reset
    uint16_t field_002 = 0;          // +0x002 NOTE: from 0x00F65BF5 (1) at reset
    uint8_t pad_004[0x1C] = {};
    uint32_t coins = 0;              // +0x020 money (second value of the save details text)
    uint32_t lastJobId = 0;          // +0x024 id of the 0x35C-byte record last played (save subtitle)
    uint32_t lastLevel = 0;          // +0x028 NOTE: level of the last save point (asked for on load)
    uint32_t lastEpisodeName = 0;    // +0x02C name hash of the 0x218-byte record last played
    uint32_t lastGoalName = 0;       // +0x030 NOTE: goal it was started at
    uint32_t bottleBits[kEpisodeSlots] = {};  // +0x034 one bit per clue bottle (Job::bottleSlot)
    uint16_t maskBits[kEpisodeSlots] = {};    // +0x064 one bit per mask (Job::maskSlot)
    uint16_t jobBits[kEpisodeSlots] = {};     // +0x07C one bit per treasure (Job::bitGroup)
    uint8_t entityBits[kEpisodeSlots] = {};   // +0x094 per episode: entities of the index table found
    uint32_t disguiseDef = 0;        // +0x0A0 value of the running job (job +0x32C)
    static constexpr int kAbilityPromptSlots = 107;   // entity::kAbilityCount
    // +0x0A4 how often each ability's HUD prompt has been shown (one byte per
    // ability; Character::UpdateAbilityPrompts stops at the ability's limit).
    uint8_t abilityPromptCounts[kAbilityPromptSlots] = {};
    uint8_t pad_10F[0x15] = {};
    // +0x124 damage type of the cane chosen on the extras page (the wrench
    // 0xCBEBC6C2 or the amp 0x635FB09F, extras 7 and 8; 0: the cane's own).
    uint32_t caneDamageType = 0;
    // +0x128..+0x130: the entry chosen on the Murray, Bentley and fourth
    // item wheels.
    uint32_t wheelChoice[3] = {};
    uint32_t field_134 = 0;          // +0x134
    uint64_t field_138 = 0;          // +0x138
    uint16_t field_140 = 0;          // +0x140
    // +0x142 radar activations counted for the "Compass" trophy (-1 once
    // awarded; RadarComponent::Update).
    int16_t radarActivations = 0;
    uint8_t field_144 = 0;           // +0x144 NOTE: a counter fed by AddPendingCount
    uint8_t field_145 = 0;           // +0x145
    uint8_t field_146 = 0;           // +0x146
    uint8_t penguinsShot = 0;        // +0x147 penguins Carmelita shot (stops at 0xFF)
    uint8_t thiefNetPrompts = 0;     // +0x148 times the ThiefNet prompt was shown (at most three)
    uint8_t field_149 = 0;           // +0x149 NOTE: a yes/no option
    uint32_t field_14C = 0;          // +0x14C
    uint8_t inJob = 0;               // +0x150 1 while a job runs
    uint32_t currentJobValue = 0;    // +0x154 job record +0x2D4 of the running job
    uint8_t field_158 = 0;           // +0x158
    uint32_t notifyBits = 0;         // +0x15C named notification flags (sly/levels PlayerNotifyFlags)
    // Costume choice per slot ("Head", "Body", "hands", ...): slot name and
    // the chosen option (read by the CustomModel component).
    struct CostumeChoice {
        uint32_t slot = 0;
        uint32_t option = 0;
    };
    CostumeChoice costume[kCostumeSlots];   // +0x160
    uint32_t pad_190[4] = {};
    EpisodeProgress episodes[kEpisodeSlots];  // +0x1A0
    uint8_t jobStates[0x90] = {};    // +0x1D0 JobState by Episode::index (144 jobs)
    // Arcade high score tables (0x2C bytes each): five scores with the
    // initials of who made them, and whether a top score was reached.
    struct ArcadeScores {
        int32_t scores[5] = {};
        char initials[5][4] = {};
        uint8_t beaten = 0;          // +0x28
        uint8_t pad[3] = {};
    };
    ArcadeScores arcade[kArcadeTables];   // +0x260
    // Unlockable entries keyed by name (table 0x00F64494).
    struct UnlockEntry {
        uint32_t name = 0;
        uint32_t state = 0;
    };
    UnlockEntry unlocks[kUnlockEntries];  // +0xD60
    uint32_t field_F60 = 0;
    uint32_t unlockBits[2] = {};     // +0xF64 40 unlock flags
    // Upgrade shop state per upgrade record (Upgrades.h UpgradeState bits).
    // NOTE: on the console the bytes run from +0xF6C into the ability words
    // at +0xFB0 when the table has more than 0x44 upgrades; here the ability
    // words sit in the record's unused tail instead.
    uint8_t upgradeStates[0x54] = {};    // +0xF6C
    // Extras (bonus items of the extras table, SlyGame.h kExtraCount): bit 1
    // is cleared again on load for an extra not earned yet.
    uint8_t extraStates[8] = {};     // +0xFC0
    // Console +0xFB0: two bits per ability (see PlayerAbilities.h).
    uint32_t abilityBits[4] = {};
};
// The save system copies the record as a block of this size.
static_assert(sizeof(PlayerProgress) == 0xFD8);
static_assert(offsetof(PlayerProgress, coins) == 0x20 && offsetof(PlayerProgress, disguiseDef) == 0xA0 &&
              offsetof(PlayerProgress, caneDamageType) == 0x124 && offsetof(PlayerProgress, notifyBits) == 0x15C &&
              offsetof(PlayerProgress, jobStates) == 0x1D0 && offsetof(PlayerProgress, unlocks) == 0xD60 &&
              offsetof(PlayerProgress, extraStates) == 0xFC0);
// The current profile's record (a scratch record before the game exists).
PlayerProgress& CurrentProgress();
// The record of profile 'profile'.
PlayerProgress& ProfileProgress(uint8_t profile);

// NOTE: the console's own terms are the other way round: the 0x35C-byte
// records ("Job" here) are its episodes (<Episode>: timePeriod, start and end
// movies, a hub and a hideout level) and the 0x218-byte records ("Episode"
// here) its jobs (<Job>: jobScript, movieOnJobComplete). The port keeps the
// names the job manager was first written with.
struct Episode;

// Job record (0x35C bytes, console constructor 0x002DA734).
struct Job {
    Job();

    char name[0x41];                 // +0x000
    char desc[0x41];                 // +0x041
    char timePeriod[0x41];           // +0x082
    char startMovie[0x81];           // +0x0C3
    char endMovie[0x81];             // +0x144
    char endMovie2[0x81];            // +0x1C5
    char endMovie3[0x81];            // +0x246
    char abbrev[5];                  // +0x2C7
    Episode* stages = nullptr;       // +0x2CC first of its 0x218-byte records
    uint8_t stageCount = 0;          // +0x2D0
    uint32_t field_2D4 = 0;          // +0x2D4 id; copied to the progress record when it starts
    uint32_t field_2D8 = 0;          // +0x2D8 NOTE: attribute 0xC9F8B7B3
    uint32_t field_2DC = 0;          // +0x2DC NOTE: attribute 0xA3A3941F
    uint32_t field_2E0 = 0;          // +0x2E0 NOTE: attribute 0x41299858
    uint32_t levelHub = 0;           // +0x2E4
    uint32_t nameHash = 0;           // +0x2E8 (attribute "levelHideout")
    uint32_t levels[16] = {};        // +0x2EC <Level name=...> children
    uint32_t disguiseDef = 0;        // +0x32C
    float hintChance = -1.0f;        // +0x330 NOTE: attribute "HintChance"
    uint8_t levelCount = 0;          // +0x334
    uint8_t numBottles = 0;          // +0x335
    uint8_t episode = 0;             // +0x336 own index (the progress record's episode slot)
    uint8_t bottleSlot = 0xFF;       // +0x337 index into PlayerProgress::bottleBits
    uint8_t maskSlot = 0xFF;         // +0x338 index into PlayerProgress::maskBits
    uint8_t bitGroup = 0xFF;         // +0x339 index into PlayerProgress::jobBits (treasures), 0xFF = none
    uint8_t isDebugEpisode = 0;      // +0x33A
    uint8_t field_33B = 0;           // +0x33B NOTE: bool attribute 0xE587C810
    uint8_t active = 1;              // +0x33C
    uint8_t field_33D = 0;           // +0x33D NOTE: bool attribute "HasMasks" (gives a mask slot)
    float episodeWeight = 0.0f;      // +0x340 share in the game's completion
    float jobWeight = 0.0f;          // +0x344 completion formula weights
    float maskWeight = 0.0f;         // +0x348
    float bottleWeight = 0.0f;       // +0x34C
    float treasureWeight = 0.0f;     // +0x350
    float safeWeight = 0.0f;         // +0x354
    uint32_t field_358 = 0;          // +0x358 NOTE: attribute 0xEED7AB50

    // Progress of this episode in the current profile's record.
    EpisodeProgress& Progress() const;
    // Started (1) / finished (2) state, bits 3-4 (0x002DA85C).
    int ProgressState() const;
    // Completed flag 0x40 (0x002DA89C).
    bool IsCompleted() const;
    // Progress flag 0x100 (0x002DA8E8 / 0x002DA944). NOTE: meaning unknown.
    void SetFlag100(bool on);
    bool Flag100() const;
    // Progress flag 0x80 (0x002DAFA0 / 0x002DAF54). NOTE: meaning unknown.
    void SetFlag80(bool on);
    bool Flag80() const;
    // Safe state, bits 0-2; 3 is opened (0x002DA990).
    int SafeState() const;
    // Job order being played, 0xFF for none (0x002DAFFC).
    uint8_t CurrentStage() const;
    // Treasures collected / placed in this episode (0x002DA9D0 / 0x002DAA54).
    int CollectedTreasures() const;
    int TreasureCount() const;
    // Clue bottles collected (0x002DAB04).
    int CollectedBottles() const;
    // Masks collected in `progress` / the current record (0x002DAC24 /
    // 0x002DAE5C), and the masks that belong to the episode (0x002DAEA0).
    int CollectedMasks(const PlayerProgress& progress) const;
    int CollectedMasks() const;
    int MaskCount() const;
    // Completion in percent from the weighted jobs, masks, bottles,
    // treasures and safe (0x002DB040 / 0x002DB5D4).
    float Completion(const PlayerProgress& progress) const;
    float Completion() const;
    // Every job of the current stage is complete (0x002DB618).
    bool IsStageComplete() const;
    // Makes the current stage's jobs available and completes the earlier
    // ones; true if any job belongs to the current stage (0x002DB70C).
    bool UpdateJobStates() const;
    // Starts the episode unless it is finished: state 1, stage 0 (0x002DB8B0).
    void Start();
};

// Episode record (0x218 bytes, console constructor 0x002D9740). The job
// manager's running instance (+0x28) points at one.
struct Episode {
    Episode();

    // A <HideoutCharacter> entry (0xC bytes, 0xB copied).
    struct HideoutCharacter {
        uint32_t name = 0;
        uint32_t originalName = 0;   // NOTE: attribute "OriginalName"
        bool selectable = true;
        bool field_09 = false;       // NOTE: attribute 0xABB46BE6
        bool jobComplete = false;    // NOTE: attribute "JobComplete"
    };
    struct ScriptPath {
        char path[0x81];
    };

    // State of the job in the current profile's record (0x002D98A4).
    uint8_t State() const;
    // Replaces the stored copy of the text with the same id by `text`'s
    // string and marks it changed (0x002D98DC).
    void StoreText(const TextField& text);
    // Copies the stored text with `text`'s id over `text`; false if there is
    // none (0x002D9994).
    bool LoadText(TextField& text) const;

    char name[0x41];                 // +0x000
    char desc[0x41];                 // +0x041
    char jobScript[0x81];            // +0x082
    char movieOnJobComplete[0x81];   // +0x103
    char abbrev[0x10];               // +0x184
    uint8_t field_194 = 0;           // +0x194
    ape::ApeTArray<ScriptPath> scriptPaths;          // +0x198
    ape::ApeTArray<TextField> texts;                 // +0x1AC
    ape::ApeTArray<HideoutCharacter> characters;     // +0x1C0
    uint32_t nameHash = 0;           // +0x1D4 id
    uint32_t field_1D8 = 0;          // +0x1D8 NOTE: attribute 0x53B55808
    uint32_t field_1DC = 0;          // +0x1DC NOTE: attribute 0xC9F8B7B3
    uint32_t field_1E0 = 0;          // +0x1E0 NOTE: attribute 0xA3A3941F
    uint32_t field_1E4 = 0;          // +0x1E4 NOTE: attribute 0x41299858
    uint32_t markerDef = ape::NameHash("SlyMarker");  // +0x1E8 NOTE: attribute "MarkerDef"
    uint32_t associatedDef = 0;      // +0x1EC
    float hintChance = -1.0f;        // +0x1F0 NOTE: attribute "HintChance"
    uint8_t episode = 0;             // +0x1F4 index of its 0x35C-byte record
    uint8_t order = 0;               // +0x1F5 stage it belongs to
    uint8_t index = 0;               // +0x1F6 PlayerProgress::jobStates slot
    uint8_t field_1F7 = 0;           // +0x1F7 attribute "disguiseLocked"
    uint8_t field_1F8 = 0;           // +0x1F8 NOTE: bool attribute 0xE587C810
    uint8_t field_1F9 = 1;           // +0x1F9 NOTE: bool attribute 0x6AAB7C29
    uint8_t field_1FA = 0;           // +0x1FA NOTE: int attribute "NumHints"
    // Streaming of the job's goal file and script files (0x002D9A14-
    // 0x002DA718).
    enum LoadState : int32_t { kLoad_None = 0, kLoad_Loading = 1, kLoad_Loaded = 2 };
    // One file being streamed (0x10 bytes): the request and, once loaded,
    // the data it handed over (freed through `allocator`).
    struct FileLoad {
        StreamDiskFile* file = nullptr;          // +0x00
        ape::ApeAllocator* allocator = nullptr;  // +0x04
        void* data = nullptr;                    // +0x08
        uint32_t size = 0;                       // +0x0C
    };
    // Drops every request, loaded file and parsed goal (0x002D9A14).
    void ReleaseStreams();
    // Starts streaming the goal file and every script file (0x002DA2A4).
    void StartLoading();
    // Advances the streams; all files read: loaded (0x002DA438). FinishLoading
    // blocks on the first file still busy (0x002DA5E0).
    void UpdateLoading();
    void FinishLoading();
    // Builds the job's goals from its goal file (the streamed copy, else the
    // file on disk); false when there are none (0x002D9CC0).
    bool ParseGoals();
    // Hands the parsed goals over to `owner`'s goal list (0x002DA04C).
    void MoveGoalsTo(ape::ApeTArray<Goal*>& goalList);

    int32_t loadState = kLoad_None;  // +0x1FC LoadState
    FileLoad script;                 // +0x200 the goal file (jobScript)
    ape::ApeTArray<FileLoad*>* packages = nullptr;   // +0x210 one per script path
    ape::ApeTArray<Goal*>* goals = nullptr;          // +0x214 parsed, not yet handed over
};
using JobInstance = Episode;

// Collectible records of the mask (0x0106819C), treasure (0x01068184) and
// safe (0x010681B4) tables, keyed by the name hash of the spawner (a mask
// with an id by that id). JobManager::LoadEpisode makes them.
// NOTE: the console has three record types; the numbers of the mask record
// (0x10 bytes) are given here. A treasure record (0x42 bytes) and a safe
// record (0x41 bytes, without the bit) hold the two texts right behind.
struct CollectibleRecord {
    uint8_t episode = 0xFF;          // +0x00 index of the 0x35C-byte record it belongs to
    uint8_t bit = 0xFF;              // +0x01 bit in that record's mask / treasure word
    uint8_t pad_02[2] = {};
    uint32_t key = 0;                // +0x04 spawner name (masks)
    uint32_t field_08 = 0;           // +0x08 id of a mask that is won, not found (attribute 0x04A3F4CE)
    uint32_t foundIn = 0;            // +0x0C where such a mask is won (attribute 0x6C47B608)
    char title[0x20] = {};           // treasure +0x02, safe +0x01
    char desc[0x20] = {};            // treasure +0x22, safe +0x21
};
ape::ApeTSortedMap<CollectibleRecord*>& MaskTable();
ape::ApeTSortedMap<CollectibleRecord*>& TreasureTable();
// Safe records (0x010681B4), keyed by the safe spawner's name.
ape::ApeTSortedMap<CollectibleRecord*>& SafeTable();
// Default clue bottle count of an episode (0x00F64C24, 30).
extern int g_defaultBottleCount;
// Debug switch: every safe opens without the clue bottles (0x010682F0 == 1).
extern int g_debugOpenSafes;
// The game world tells a player something (0x00489A60 with a message and its
// button text).
void GameWorldShowPlayerMessage(uint32_t player, const char* message, const char* buttons);
// 0x0049E038: sets the unlock flags tied to a completed job (outside this
// range).
void UnlockJobRewards(uint32_t jobId);

class JobManager {
public:
    // Registers itself as the job manager, makes room for 12 episode and
    // 144 job records and loads "Scripts/Episodes.xml" (0x002DD4FC).
    JobManager();
    // Frees the collectible tables and the records (0x002DD604).
    ~JobManager();
    JobManager(const JobManager&) = delete;
    JobManager& operator=(const JobManager&) = delete;

    static constexpr uint32_t kMaxJobs = 12;       // 0x2850 bytes
    static constexpr uint32_t kMaxEpisodes = 144;  // 0x12D80 bytes

    // Reads the episode list: movie unlockables, movie entries, the
    // entity index table and every <Episode file=...> (0x002DCDD0).
    void Load(const char* path);
    // Reads one episode file into the next record; the slot counters hand
    // out the bottle, mask and treasure word indices (0x002DB968).
    void LoadEpisode(const char* path, uint8_t* bottleSlot, uint8_t* maskSlot, uint8_t* treasureSlot,
                     bool active);
    // Loads the running job's script files into the shared job library
    // unless it already holds scripts (0x002DD898); 0x002DDA54 empties the
    // library first.
    void LoadJobScripts();
    void ReloadJobScripts();
    // Called by SlyGame::Begin before the start request when no profile is
    // loaded; empty on the console. NOTE: name assumed.
    // @func 0x002DD890 JobManager::PrepareStart
    void PrepareStart() {}
    // Level start: counts the collected bottles and masks, picks the goal
    // to track, clears the per-level state and, when the tracked goal
    // belongs to another level, asks for that level (0x002DDDCC).
    void OnLevelStart();
    // Links the job library's scripts, then OnLevelStart (0x002DE198).
    void OnLevelLoaded();
    // Activates a mask spawner unless its mask is collected in `maskBits`
    // (one word per episode slot); warns about spawners missing from the
    // mask table (0x002DF010).
    void ActivateMaskSpawner(class Spawner* spawner, const uint16_t* maskBits) const;
    // Activates a treasure spawner: outside the hideout while its treasure
    // is still missing; in the hideout (`inHideout`) once it is collected,
    // or always when no episode is current (0x002DFAA0).
    void ActivateTreasureSpawner(class Spawner* spawner, const uint16_t* treasureBits, bool inHideout) const;
    // Fires the level's treasure spawners (spawn group 0xFB673D64) and the
    // safe spawners (group 0x5E69B571) of opened safes (0x002DFC2C).
    void SpawnCollectibles() const;
    // Lets every goal of the player prepare its scripts and reapply its
    // hints while a job runs (0x002DFEFC).
    void PrepareGoalScripts() const;
    // Level start of the goals (0x002DF198): the players go to the
    // checkpoints of their first open goal, the current episode's clue
    // bottle and mask spawners fire for what is still missing, a hub's
    // entities of the index table that were found play their "found"
    // state, the goals are restored, the player is attached to the tracked
    // goal's checkpoint (path or wall), the coin counter shows, the safe
    // and the job-end entity are found and bound, and the bottle counter
    // and the follow element are refreshed.
    void StartLevelGoals();
    // Stores the running job's value in the profile record (0x002DFFDC).
    void SetRunningJobValue(uint32_t value) const;
    // Masks collected over every active record (0x002DDC5C).
    int CountCollectedMasks() const;
    // The current record, else the first non-debug record that lists the
    // running level (0x002DDD24).
    Job* CurrentEpisode() const;
    // The current episode's hideout level, 0 without an episode.
    // @func 0x00787534 JobManager::CurrentHideoutLevel
    uint32_t CurrentHideoutLevel() const
    {
        const Job* episode = CurrentEpisode();
        return episode ? episode->nameHash : 0;
    }
    // 0x35C-byte record whose id (+0x2D4) is `id`, or null (0x002DABCC).
    Job* FindJobById(uint32_t id) const;
    // Its index, or -1.
    uint32_t JobIndexById(uint32_t id) const;
    // Episode by name hash, or null / its index, or -1 (0x002E1220 / 0x002E1278).
    Episode* FindEpisode(uint32_t nameHash) const;
    uint32_t EpisodeIndex(uint32_t nameHash) const;
    // Tells the tracked goal the level was loaded (0x002E11D8).
    void NotifyTrackedGoalLoaded();
    // Description of the tracked goal, or null (0x002E207C).
    const char* TrackedGoalDescription() const;
    // The goal after the tracked one in the player's goal list (0x002E2214).
    Goal* GoalAfterTracked() const;
    // Last active job whose episode has been started (0x002E23AC).
    Job* LastStartedJob() const;
    // A job with this name exists (0x002E3130).
    bool HasJob(uint32_t nameHash) const;
    // The tracked goal has flag 0x40 (0x002E5034).
    bool TrackedGoalHasFlag40() const;
    // Marks the progress record as inside (or outside) a job (0x002E6DC4).
    void SetInJob(bool inJob);
    // The goal at `goal`'s list position belongs to the job running now
    // (0x002E2104).
    bool IsGoalLive(const Goal* goal) const;
    // Sets or clears flag 0x20 of the running job's episode and records the
    // job's value (0x002E26A8).
    void SetCurrentEpisodeFlag(bool on);
    // Jobs whose episode has flag 0x20 and that have a value (0x002E2A98).
    int CountFlaggedJobs() const;
    // Collected bits over all jobs (0x002E6270).
    int CountJobBits() const;
    // Awards the trophies for finishing the first and the sixth episode
    // (counts episodes with flag 0x40) (0x002E619C).
    void CheckEpisodeTrophies() const;
    // Hands a pending level request to the game world: unless the game is
    // already restarting (state layer 1 at 10) it switches layer 1 to 10 and
    // layer 2 to 0, then passes the request's two words as the state data
    // (0x002E2E78; 0x002E2FD4 is an identical copy).
    void FlushPendingRequest();
    // Ends the running job: cleans it up, empties the shared anim script
    // library and resets the players' job state; the current job is kept
    // only with `keepCurrent` (0x002E0860).
    void EndJob(bool keepCurrent);
    // Makes the job whose value (+0x2D4) is `value` the current one, ending
    // the running job (0x002E22A0).
    void SelectJobByValue(uint32_t value);
    // Appends every job named `nameHash` to `out` (0x002E2D7C).
    void CollectJobs(uint32_t nameHash, ape::ApeTArray<Job*>& out) const;
    // The current episode's stage has an unfinished job whose character
    // (+0x1EC) is `character` (a character also matches its variant, e.g.
    // Sly / Sly in disguise) (0x002E16E8); 0x002E1900 returns that job.
    bool CurrentStageUsesCharacter(uint32_t character) const;
    Episode* CurrentStageJobForCharacter(uint32_t character) const;
    // A hideout character of the current stage's jobs can be selected
    // (0x002E1B1C; true without an episode) / has flag +0x09 (0x002E1C88).
    bool HideoutCharacterSelectable(uint32_t name) const;
    bool HideoutCharacterFlag09(uint32_t name) const;
    // The hideout characters offered by the last started episode: those of
    // its latest unlocked job, the +0x0A ones only once that job is
    // complete (0x002E2438).
    void CollectHideoutCharacters(ape::ApeTArray<Episode::HideoutCharacter>& out) const;
    // Records that entity `entity` of the index table was found in the
    // current episode; the first one found anywhere awards a trophy
    // (0x002E2B34).
    void MarkEpisodeEntityFound(uint32_t entity) const;
    // Completion of the whole game in percent: every episode's completion
    // weighted by its episode weight (0x002E3188).
    float GameCompletion(const PlayerProgress* progress) const;
    // Collected share in percent over all episodes: clue bottles
    // (0x002E32D8), masks of the active episodes (0x002E34A8), treasures
    // (0x002E3698) and opened safes of the episodes with treasures
    // (0x002E3898). A null record means the current profile.
    float BottlePercent(const PlayerProgress* progress) const;
    float MaskPercent(const PlayerProgress* progress) const;
    float TreasurePercent(const PlayerProgress* progress) const;
    float SafePercent(const PlayerProgress* progress) const;
    // Masks of every active episode (0x002E57A8).
    int TotalMaskCount() const;
    // `entity` (alive) is the character `job` is played with (Sly also
    // matches entities with class bit 5) (0x002E4ED0).
    bool IsJobCharacter(const entity::Entity* entity, const Episode* job) const;
    // Passes a game event to the active goals of the running job (unless the
    // goals are being cleared) and counts the penguins Carmelita shoots for
    // the trophy (0x002E5180).
    void OnGameEvent(int player, const GameEvent& e);
    // Records a score of `rank` on arcade table `table`: a top score (rank
    // below the award index) marks the table; the first and the sixth tables
    // marked award trophies (0x002E6A88).
    void RecordArcadeScore(int table, int rank) const;
    // After a treasure was collected: marks the episode (flag 0x40) once all
    // its treasures are found, awards the treasure trophy, marks every
    // episode once all treasures of the game are found, then checks the
    // episode trophies (0x002E6320).
    void OnTreasureCollected(Job* job) const;
    // The mask placed by `spawner` is still to be found by profile
    // `profile`; false (with a warning) for spawners missing from the mask
    // table (0x002E6B8C).
    bool MaskSpawnerAvailable(const Spawner* spawner, uint8_t profile) const;
    // Flag bit 27 of +0x64; switching it off hands the progress counter of
    // every active goal to the HUD (0x002E6E54). NOTE: name from use by the
    // minigame goals.
    void SetGoalCountersSuppressed(bool suppressed);
    // A player picked up `treasure`: its bit is set in the collector's
    // profile (notification flag 5 too), the treasure bookkeeping runs and
    // the treasure's spawner is deactivated (0x002E66F4).
    void CollectTreasure(entity::Entity* treasure, entity::Entity* collector) const;
    // Ends the running job and starts episode `job`: stage 0, flag 0x80
    // cleared and (unless `stayInLevel`) a request for its hideout level
    // (0x002E12D0); 0x002E142C finds the episode by its id first.
    bool StartEpisode(Job* job, bool stayInLevel);
    bool StartEpisodeById(uint32_t id);
    // Ends the running job, makes the episode with id `id` current and
    // restarts the game world state (0x002E15BC).
    bool RestartEpisodeById(uint32_t id);
    // Ends the running job and runs job `index`: its goals are built from
    // its goal file and handed to the players (0x002E1F44).
    bool StartJob(uint32_t index);
    // The player's goal with the id to track after loading (0x002E20CC).
    Goal* FindGoalToTrack() const;
    // Queues the start of `job` (its files are streamed meanwhile) for
    // `entity` (0x002E1E98).
    void RequestJobStart(entity::Entity* entity, Episode* job, uint32_t value, bool optionA, bool optionB);
    // Without a pending start, lets every goal reset its hints; with one,
    // drops it and ends the running job and episode (0x002E4D64).
    void CancelPendingStart();
    // Places the local player at the checkpoint of `goal` that belongs to
    // the player's character (default spawn point without one, or a
    // pending respawn override without a goal) and resets the camera
    // (0x002DE41C).
    void PlacePlayerForGoal(Goal* goal);
    // Places the other playable characters at their checkpoints of `goal`
    // (0x002DE794).
    void PlaceCompanionsForGoal(Goal* goal);
    // Makes `goal` the tracked goal: the goals before it are completed, the
    // players are placed (unless `keepPlayers`), the player switches to the
    // goal's character and, with `requestLevel`, the goal's level is asked
    // for (0x002DEA50).
    void SelectGoal(Goal* goal, bool keepPlayers, bool requestLevel);
    // Resets every goal of the running job (from the save words with
    // `fromSave`, restoring the initial flags with `restoreFlags`) and
    // tracks the goal after the last completed one; a pending goal id is
    // selected instead (0x002DEDB4).
    void RestoreGoals(bool fromSave, bool restoreFlags);
    // Records in the profile that `job` starts: earlier episodes (when the
    // job's episode is active) and their jobs count as finished, the job's
    // episode is started at the job's stage and its job states updated
    // (0x002E0008).
    void ApplyJobStart(Episode* job);
    // Makes `goal` the one to play: in its level (now, unless `forceReload`
    // asks to load it again) it is selected at once; otherwise the goals are
    // reset and the level is (re)loaded with the goal selected afterwards
    // (0x002E0498).
    void PlayGoal(Goal* goal, bool forceReload, bool levelRequestFlag);
    // Builds the running job's goals and, with `track`, plays the goal named
    // by the pending id (else the first goal) (0x002E06D8).
    bool BuildRunningJobGoals(bool forceReload, bool levelRequestFlag, bool track);
    // Selects the goal whose name hash is `nameHash` (null for 0)
    // (0x002E56F4).
    void SelectGoalByName(uint32_t nameHash, bool keepPlayers, bool requestLevel);
    // Starts `job` from the hub: the profile's pending counters are taken
    // over, the running job ends, the start is recorded (unless
    // `skipBookkeeping`) and either the episode's hub / hideout level is
    // asked for or the job's goals are built right away (tracking
    // `goalName`); the "INITJOB" script runs afterwards (0x002E0930).
    // Completes the running job: its state and rewards, the episode's next
    // stage (or the episode itself) unless it is a replay, then ends it.
    // Returns the level to go to next (0x002E5414).
    uint32_t CompleteRunningJob();
    // Advances a pending job start: streams the job's files (showing the
    // loading element), starts the job and prepares the scripts of the goal
    // to play, then plays it once its sequences are streamed (0x002E0C38).
    void UpdatePendingStart();
    // Respawns the player for `goal`: in the goal's level the player takes
    // the goal's character (or associated player), otherwise the level is
    // asked for; a checkpoint with "teleportToCheckPoint" moves the player
    // there (0x002E3AEC). NOTE: only the local player's block is modelled.
    void RespawnForGoal(Goal* goal, int player);
    // A goal failed: when it has a fail message and no fail screen is up,
    // either the entity of the last event 3 is told and the message waits
    // for FlushPendingRequest (the player loses control meanwhile), or the
    // fail screen state starts right away. The goal's fail scripts then run
    // every update (0x002E5DD8).
    void OnGoalFailed(Goal* goal, uint8_t player);
    bool StartJobFromHub(Episode* job, uint32_t goalName, bool toHub, bool toHideout, bool forceReload,
                         bool levelRequestFlag, bool skipBookkeeping, bool track);
    // Safe callbacks. The console hands them the safe's cracking session
    // (player +0x08, state +0x44) and the job manager.
    // The safe may be opened: enough clue bottles of the current episode (or
    // the debug switch); otherwise player `player` is told so (0x002E74C8).
    bool CanOpenSafe(uint32_t player) const;
    // Keeps the safe state (bits 0-2, 3 = opened) in the current episode's
    // progress (0x002E7588).
    void StoreSafeState(int state);
    // The safe cracking of `player`'s entity ended: control returns to that
    // player, the world posts event 0xD and the active type-0x200 HUD
    // element plays its leave transition (0x002E7694).
    static void OnSafeSessionEnded(entity::Entity* player);
    // A mask pickup was collected (0x002E58C8): its bit goes into the
    // profile (mask table entry of its spawner's placed object), the spawner
    // is switched off, the mask trophies are checked and the first mask ever
    // asks the player whether to open the hideout menu.
    void CollectMask(entity::Entity* pickup);
    // 0x002E70B8: a clue bottle of the current episode was picked up: its
    // bit goes into the profile, the count is refreshed, the counter shown,
    // and the first and last bottles of an episode get a notice. NOTE: the
    // console callback receives (context, bottle index, job manager).
    void OnBottleCollected(uint32_t bottle);
    // StartJobFromHub for the job named `jobName` (none for 0 or an unknown
    // name), always tracked (0x002E1DB0). Returns StartJobFromHub's result.
    bool StartJobFromHubByName(uint32_t jobName, uint32_t goalName, bool toHub, bool toHideout, bool forceReload,
                               bool levelRequestFlag, bool skipBookkeeping);
    // Ends the running job instance, first updating its episode's flag 0x20
    // (0x002E5060).
    void FinishJobInstance();
    // Once every goal of the local player is complete (and the end was not
    // handled yet, player flag 0x80): the job's outro cutscene is queued
    // with the player character and the outro value bound, a carried
    // entity is dropped and removed, and the game world switches to the
    // job end state (layer 1 to 11, layer 2 to 0) (0x002E4750).
    void CheckJobEnd();
    // Announces the local player's goals whose save word asks for it (bit
    // 27, cleared here) and that belong to the running job: an active goal
    // shows its description on the goal ticker (or an empty ticker) and,
    // when it has a description, refreshes the players' radar paths. The
    // in-game HUD is hidden while a time source drives the view
    // (0x002E4AAC).
    void UpdateGoalHud();
    // Per-frame goal update (0x002E4040): every goal that is active or has
    // a status change pending (save word bit 26) gets a frame event (event
    // 6 with `dt`) and, while flag bit 27 is set, refreshes its progress
    // counter on the HUD. A pending change is turned into an announcement
    // (bit 27, see UpdateGoalHud); a goal that just completed shows its
    // counter and, unless another goal was started this frame, starts the
    // first waiting goal with flag 0x08 whose prerequisites are complete:
    // it becomes the tracked goal and the player respawns for it.
    void UpdateGoals(float dt);
    // The job with value `value` (0: the current job) has its episode's
    // flag 0x20; the running level's own job counts as flagged (0x002E2740).
    bool IsJobValueFlagged(uint32_t value) const;

    // 0x002DE258: shows the collected clue bottles on the bottle counter
    // HUD element (state "all found" once the default count is reached;
    // `pickup` selects the pickup flavour of that state).
    void UpdateBottleHud(bool pickup);
    // Shows the collected masks on a counter element: "n" without a total,
    // "n/total" on a one-field element, else the total in the second field
    // (0x002E5C68).
    void ShowMaskCount(hud::HudObject* counter) const;

    int32_t pendingKind = 0;         // +0x00 1: a job start is pending
    entity::Entity* pendingEntity = nullptr;   // +0x04 the entity that asked (class bit 17 set)
    Episode* pendingJob = nullptr;   // +0x08 job whose files are streamed for the start
    uint32_t pendingValue = 0;       // +0x0C
    Job* jobs = nullptr;             // +0x14
    uint32_t jobCount = 0;           // +0x18
    Episode* episodes = nullptr;     // +0x1C
    uint32_t episodeCount = 0;       // +0x20
    Job* currentJob = nullptr;       // +0x24
    Episode* instance = nullptr;     // +0x28 the running job
    uint32_t streamFlags = 0;        // +0x10 bit 29: a start is pending; bits 31/30 its two options
    Episode* lastFinished = nullptr; // +0x2C the job that ended last
    // Marks whether the last finished job's completion movie was shown.
    // @func 0x0077B180 JobManager::SetCompletionMovieShown
    void SetCompletionMovieShown(bool shown) { if (lastFinished) lastFinished->field_194 = shown; }
    uint32_t field_30 = 0;           // +0x30
    uint32_t collectedBottles = 0;   // +0x38 of the current episode, counted at level start
    uint32_t collectedMasks = 0;     // +0x3C over every active episode
    // +0x40 NOTE: an object whose word +0x44 (bits 0-2) is a safe state;
    // copied into the episode record once every clue bottle is found.
    void* safeSource = nullptr;
    entity::Entity* field_44 = nullptr;   // +0x44 NOTE: an entity whose script is told when a job ends
    Goal* trackedGoal = nullptr;     // +0x48
    Goal* failingGoal = nullptr;     // +0x4C goal whose fail scripts run every update
    // +0x50 the running countdown goal (GoalTimer sets it while active);
    // time pickups and scripts change its remaining time.
    Goal* timerGoal = nullptr;
    entity::Entity* lastEventEntity = nullptr;   // +0x54 source of the event 3 being dispatched
    const char* failMessage = nullptr;   // +0x58 message of a failed goal waiting for the fail screen
    uint32_t failPlayer = 0;         // +0x5C player that failed it
    uint32_t trackedGoalId = 0;      // +0x60 goal to track after loading, 0 = first open goal
    // PC: the job goes on from a save of the player's: its goal starts as it does when the level restarts from
    // the last checkpoint, without the scenes that open it (they would carry him off the checkpoint).
    bool resumePlayersSave = false;
    uint32_t flags = 0;              // +0x64 bit 29: a request is pending, bit 30: goals being cleared

    // Removes and deletes every goal of the player's goal list (hiding the
    // HUD counter of an active goal that shows one) and drops the tracked
    // goal (0x002DDAB0).
    void ClearGoals();

private:
    void ResetRunningJob();
};

// 0x0045C7A8 on a local player's block (game world +0x1070 + i * 0x20C80).
void PlayerResetJobState(int player);

// The job manager (0x00F64C20).
JobManager* GetJobManager();
void SetJobManager(JobManager* manager);

// Unlock flag `bit` (< 40) of the current profile (0x002E2950).
bool IsUnlocked(uint32_t bit);
// Earned share of the trophy points, 0..1 (0x002E3A70).
float TrophyCompletion();
// Progress record accessors (0x002E5394, 0x002E53D4, 0x002E6D30,
// 0x002E6D6C, 0x002E6D98, 0x002E6E28).
bool IsInJob();
bool ProgressFlag149();
void SetProgressFlag149(bool on);
void SetProgressField14C(uint32_t value);
uint32_t ProgressField14C();
uint32_t CurrentJobValue();
// The player's goal with id `id` (0x00465F30 on the players block), or null.
Goal* PlayerFindGoal(uint32_t id);
// Asks the game world for level `levelName` (0x004674C4).
void GameWorldRequestLevel(uint32_t levelName);
// Puts the game world's state machine into state 3 (0x00488D68).
void GameWorldRestartState();
// The local player's block (game world +0x1070): character slot (+0x02),
// controlled entity (+0x08) and its spawn transform (+0x10).
int PlayerCharacterSlot();
entity::Entity* PlayerEntity();
ape::Matrix34& PlayerSpawnTransform();
// The playable character entities by slot (game world +0x1280F0, nine).
entity::Entity* PlayableCharacter(int slot);
// Default spawn transform of character slot `slot` (0x00486460).
void DefaultSpawnTransform(int slot, ape::Matrix34* out);
// World transform of a placed point instance; false if there is none.
bool PointInstanceWorldTransform(uint32_t name, ape::Matrix34* out);
// A one-shot respawn point set by scripts (game world +0x128160); taking it
// clears it. False if none is set or the point is missing.
bool TakeRespawnOverride(ape::Matrix34* out, bool* wasSet);
// Character entity is put on its path after a teleport (0x0012BF70).
// NOTE: used for the checkpoints' "attachToSpline" option.
void CharacterSnapToGround(entity::Entity* character);
// Character entity holds on to the wall at its position (0x001662F4, used
// for the checkpoints' "attachToWallAtCheckPoint" option). NOTE: not
// ported by the character module yet.
void CharacterAttachToWall(entity::Entity* character);
// The active game camera resets behind the player (game world +0x1281E0,
// camera of slot +0x159, virtual slot 7).
void GameCameraReset();
// Game world helpers of the goal selection: the player switches to the
// goal's associated player (0x00487670), to the character of definition
// `def` (0x00484BE0), or respawns as it is (0x00488178).
void GameWorldUseAssociatedPlayer(Goal* goal);
void GameWorldSwitchPlayerCharacter(uint32_t def);
void GameWorldRespawnPlayer(const ape::Matrix34& transform);
// Profile byte of player `player`'s block (game world +0x1070 + player *
// 0x20C80).
uint8_t PlayerBlockProfile(int player);
// The entity of local player `player` (game world +0x1078 + player * 0x20C80).
entity::Entity* PlayerEntityOf(int player);
// The gadget component lets the player be stopped (0x0029A40C).
bool GadgetAllowsStop(entity::EntityComponent* gadget);
// Drops every target of a targeting component (0x0029F26C).
void TargetingClearTargets(entity::EntityComponent* targeting);
// Per-profile values the game world keeps for the profile record: a
// pending count (+0x1028 + profile) and a pair of flags (+0x1029 +
// profile * 2).
uint8_t& ProfilePendingCount(uint8_t profile);
uint8_t* ProfileNotifyPair(uint8_t profile);
// Clear one profile's pending count / notification pair (the game world
// does both when the profile record is reset and when the counters are
// committed).
void ClearPendingCount(uint8_t& pending);
void ClearNotifyPair(uint8_t pair[2]);
// Running level (game world +0x128114).
uint32_t RunningLevel();
// Reloads the running level (0x004896F8 with 0).
void GameWorldReloadLevel();
// Makes `player` the active player (0x0048A0E4: game world byte +0x1E, the
// previous one kept in +0x33, the type-0x200 element told, event 4).
void GameWorldSetActivePlayer(uint8_t player);
// Posts a game world event without data (0x00472208 -> 0x00470750).
void GameWorldPostEvent(uint32_t event);
// The type-0x200 HUD element plays its transition to the idle state
// (0x00371968).
void HudMenuTransition(hud::HudObject* element);
// Goal `index` of the player's goal list (game world +0x10C0, count
// +0x10C8), null for -1 or out of range (0x002E6A3C).
Goal* PlayerGoalAt(uint32_t index);

// Sets the unlock flag of the unlockable whose key is `key` (0x002E2874).
void UnlockByKey(uint32_t key);
// Movie unlockable (<MovieUnlockable>, 0x70 bytes).
struct Unlockable {
    char movieName[0x20] = {};       // +0x00
    char movieFile[0x40] = {};       // +0x20
    uint32_t key = 0;                // +0x60 movieFile hash
    bool defaultUnlocked = false;    // +0x64
    uint32_t group = 0;              // +0x68 0 cinematic, 1 NOTE: hash 0xF9AB1627
    int32_t index = -1;              // +0x6C load order
};
// Movie entry (element 0x5B5D34CD, 0x28 bytes) keyed by movieFile hash:
// the subtitle text a movie shows between two of its frames (the modal box
// runs "Default_Init"/"Default_Shutdown" of the subtitle GUI on them).
// NOTE: the element and attribute names are not known.
struct MovieEntry {
    int32_t startFrame = 0;          // NOTE: attribute "startFrame"; first frame of the subtitle
    int32_t endFrame = 0;            // NOTE: attribute "EndFrame"; last frame of the subtitle
    char text[0x20] = {};            // +0x08
};
ape::ApeTSortedMap<MovieEntry*>& MovieEntries();     // 0x010681E4
// Treasure / safe record of the spawner that placed `entity` (its spawn
// point's key), or null (0x002E696C / 0x002E69D4).
CollectibleRecord* TreasureRecordOf(const entity::Entity* entity);
CollectibleRecord* SafeRecordOf(const entity::Entity* entity);
// Movie entry of a movie file name hash, or null (0x002E2D44).
MovieEntry* FindMovieEntry(uint32_t key);
// Job value of the running level: the level's own, else (while the
// current episode runs a job) the episode's +0x32C; with no level, the
// profile's running job value or the default (0x002E29B0).
uint32_t RunningLevelJobValue();
// Index of each entity named by the element 0x9A5AAD6E (load order).
ape::ApeTSortedMap<uint8_t*>& EpisodeEntityIndices(); // 0x010681CC
// Unlockables (array 0x010681FC, count 0x01068204; key at record +0x60).
uint32_t UnlockableCount();
uint32_t UnlockableKey(uint32_t index);
Unlockable* UnlockableAt(uint32_t index);
uint32_t UnlockableGroup(uint32_t index);   // record +0x68
// Appends the unlockables of `group` to `out` (0x002E6FC0).
void CollectUnlockables(uint32_t group, ape::ApeTArray<Unlockable*>& out);
// Job value of the running level (game world +0x128164 level object +0x15A4,
// unless its +0x15C4 bit 27 is set); false when there is none.
bool CurrentLevelJobValue(uint32_t* value);

// Enables or disables the targeting component of every local player
// (0x002E4A0C).
void SetPlayersTargeting(bool enabled);

// Player goal list (game world +0x10C0 / +0x10C8).
uint32_t PlayerGoalCount();
Goal* PlayerGoalListAt(uint32_t index);
// Game world state machine (slot 8 GetState, 0x004665C0 SetState) and the
// data word pair of its current state (+0x14 buffer, +0x06 offset).
int GameWorldState(int layer);
void GameWorldSetState(int layer, int state);
// The state data of the fail screen state: the message and the player.
void GameWorldSetStateData(const char* message, uint32_t player);
// Game world +0x128114: id of the job that is running (0 = none).
uint32_t LiveJobId();
// 0x0029D838 on a targeting component.
void TargetingSetEnabled(void* targeting, bool enabled);
// State of the job manager's safe (+0x40, the safe entity's interaction
// component: its state word +0x44, bits 0-2).
int SafeSourceState(const void* source);

} // namespace game
} // namespace sly

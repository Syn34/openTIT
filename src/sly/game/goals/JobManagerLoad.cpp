// openTIT - Job manager construction and the episode list loader
// (0x002DB968-0x002DDD24).
#include "sly/game/goals/JobManager.h"
#include "ape/core/ApeShift.h"
#include "sly/game/SlyGame.h"

#include "ape/file/ApeFile.h"
#include "sly/game/FileStreaming.h"

#include "ape/anim/ApeAnimScript.h"
#include "ape/core/ApeString.h"
#include "ape/xml/ApeXml.h"
#include "sly/game/SpawnManager.h"
#include "sly/game/WorldInterface.h"
#include "sly/game/goals/Goal.h"
#include "sly/game/PlayerAbilities.h"
#include "sly/game/hud/HudManager.h"
#include "sly/game/hud/HudType8000.h"
#include "sly/components/ComponentHooks.h"
#include "sly/entity/Entity.h"
#include "sly/levels/GameServices.h"

#include <vector>

namespace sly {
namespace game {

namespace {

using ape::xml::XmlDocument;
using ape::xml::XmlElement;

JobManager* g_jobManager = nullptr;  // 0x00F64C20

ape::ApeTSortedMap<MovieEntry*> g_movieEntries(0x10);     // 0x010681E4
ape::ApeTSortedMap<uint8_t*> g_entityIndices(0x10);       // 0x010681CC
std::vector<Unlockable*> g_unlockables;                   // 0x010681FC

constexpr uint32_t kSharedScriptLibrary = 0x7719A548u;

// Elements and attributes of Scripts/Episodes.xml and the episode files.
constexpr uint32_t kHash_EpisodeList = ape::NameHash("MasterEpisodes");      // root
constexpr uint32_t kHash_MovieEntry = 0x5B5D34CDu;       // NOTE: name unknown
constexpr uint32_t kHash_MovieUnlockable = ape::NameHash("MovieUnlockable");
constexpr uint32_t kHash_Episode = ape::NameHash("Episode");
constexpr uint32_t kHash_EntityIndex = 0x9A5AAD6Eu;      // NOTE: name unknown
constexpr uint32_t kHash_Level = ape::NameHash("Level");
constexpr uint32_t kHash_Job = 0x00011F9Du;
constexpr uint32_t kHash_Mask = ape::NameHash("mask");
constexpr uint32_t kHash_Treasure = ape::NameHash("Treasure");
constexpr uint32_t kHash_SafeTreasure = ape::NameHash("safeTreasure");
static_assert(kHash_Mask == 0x0023FEECu && kHash_Treasure == 0x811B12AFu && kHash_SafeTreasure == 0x904BED3Cu);
constexpr uint32_t kHash_ScriptFile = ape::NameHash("dirScript");
constexpr uint32_t kHash_HideoutCharacter = ape::NameHash("HideoutCharacter");

constexpr uint32_t kAttr_Id = ape::NameHash("id");
constexpr uint32_t kAttr_Name = ape::NameHash("name");
constexpr uint32_t kAttr_Text = ape::NameHash("text");
constexpr uint32_t kAttr_MovieFile = ape::NameHash("MovieFile");
constexpr uint32_t kAttr_MovieName = ape::NameHash("MovieName");
constexpr uint32_t kAttr_DefaultUnlocked = ape::NameHash("DefaultUnlocked");
constexpr uint32_t kAttr_Type = ape::NameHash("type");
constexpr uint32_t kAttr_EntityName = ape::NameHash("entityName");
constexpr uint32_t kAttr_SpawnerName = ape::NameHash("SpawnerName");
static_assert(kAttr_SpawnerName == 0x288C27D3u);
constexpr uint32_t kAttr_MaskId = 0x04A3F4CEu;           // NOTE: name unknown
constexpr uint32_t kAttr_MaskFoundIn = 0x6C47B608u;      // NOTE: name unknown
constexpr uint32_t kAttr_Active = 0xC53AF420u;           // NOTE: name unknown
constexpr uint32_t kAttr_NumBottles = ape::NameHash("NumBottles");
constexpr uint32_t kAttr_IsDebugEpisode = ape::NameHash("IsDebugEpisode");
constexpr uint32_t kAttr_EpisodeWeight = ape::NameHash("EpisodeWeight");
constexpr uint32_t kAttr_JobWeight = ape::NameHash("JobWeight");
constexpr uint32_t kAttr_MaskWeight = ape::NameHash("MaskWeight");
constexpr uint32_t kAttr_BottleWeight = ape::NameHash("BottleWeight");
constexpr uint32_t kAttr_TreasureWeight = ape::NameHash("TreasureWeight");
constexpr uint32_t kAttr_SafeWeight = ape::NameHash("SafeWeight");
constexpr uint32_t kAttr_LevelHub = ape::NameHash("LevelHub");
constexpr uint32_t kAttr_LevelHideout = ape::NameHash("LevelHideout");
constexpr uint32_t kAttr_AssociatedDef = ape::NameHash("associatedDef");
constexpr uint32_t kAttr_UnlockGroup = ape::NameHash("UnlockGroup");
constexpr uint32_t kAttr_DisguiseLocked = ape::NameHash("DisguiseLocked");
constexpr uint32_t kAttr_Selectable = ape::NameHash("Selectable");

constexpr uint32_t kMovieTypes[2] = { ape::NameHash("Cinematic") /* Cinematic */, ape::NameHash("ChalkTalk") };

// Copies a non-empty string attribute into `out` (at most `count` chars).
void CopyString(XmlElement* element, const char* attribute, char* out, size_t count)
{
    const char* value = element->GetString(attribute);
    if (value && *value)
        ape::StrNCopy(out, value, count);
}

void LoadJob(Episode& job, XmlElement* element)
{
    CopyString(element, "name", job.name, 0x40);
    CopyString(element, "desc", job.desc, 0x40);
    CopyString(element, "jobScript", job.jobScript, 0x80);
    element->GetHash(kAttr_Id, &job.nameHash, 0);
    element->GetHash(0x53B55808u, &job.field_1D8, 0);
    element->GetHash(0xC9F8B7B3u, &job.field_1DC, 0);
    element->GetHash(0xA3A3941Fu, &job.field_1E0, 0);
    element->GetHash(0x41299858u, &job.field_1E4, 0);
    CopyString(element, "movieOnJobComplete", job.movieOnJobComplete, 0x80);
    if (const char* abbrev = element->GetString("abbrev"); abbrev && *abbrev)
        ape::StrCopyBounded(job.abbrev, abbrev, sizeof(job.abbrev));
    element->GetHash(ape::NameHash("MarkerDef"), &job.markerDef, job.markerDef);
    element->GetHash(kAttr_AssociatedDef, &job.associatedDef, job.associatedDef);
    element->GetFloat(ape::NameHash("HintChance"), &job.hintChance, job.hintChance);

    int32_t unlockGroup = -1;
    element->GetInt(kAttr_UnlockGroup, &unlockGroup, -1);
    job.order = static_cast<uint8_t>(unlockGroup);

    bool flag = job.field_1F7 != 0;
    element->GetBool(kAttr_DisguiseLocked, &flag, flag);
    job.field_1F7 = flag;
    flag = job.field_1F8 != 0;
    element->GetBool(0xE587C810u, &flag, flag);
    job.field_1F8 = flag;
    flag = job.field_1F9 != 0;
    element->GetBool(0x6AAB7C29u, &flag, flag);
    job.field_1F9 = flag;

    int32_t value = job.field_1FA;
    element->GetInt(ape::NameHash("NumHints"), &value, value);
    job.field_1FA = static_cast<uint8_t>(value > 0xFF ? 0xFF : (value < 0 ? 0 : value));

    // Text messages: every child the text parser accepts, while there is room.
    for (XmlElement* child = element->FirstChildElement(); child; child = child->NextSiblingElement()) {
        TextField text;
        if (!levels::TextFieldParse(child, &text))
            continue;
        if (job.texts.Count() >= job.texts.Capacity())
            break;
        job.texts.PushBack(text);
    }

    for (XmlElement* file = element->FirstChildElement(kHash_ScriptFile); file;
         file = file->NextSiblingElement(kHash_ScriptFile)) {
        const char* path = file->GetString("path");
        if (!path || !*path)
            continue;
        Episode::ScriptPath entry{};
        ape::StrNCopy(entry.path, path, 0x80);
        job.scriptPaths.PushBack(entry);
    }

    for (XmlElement* character = element->FirstChildElement(kHash_HideoutCharacter); character;
         character = character->NextSiblingElement(kHash_HideoutCharacter)) {
        Episode::HideoutCharacter entry;
        if (character->GetHash(kAttr_Name, &entry.name, 0) != 0)
            continue;
        character->GetHash(ape::NameHash("OriginalName"), &entry.originalName, 0);
        character->GetBool(kAttr_Selectable, &entry.selectable, true);
        character->GetBool(0xABB46BE6u, &entry.field_09, false);
        character->GetBool(ape::NameHash("JobComplete"), &entry.jobComplete, false);
        job.characters.PushBack(entry);
    }
}

template <class V>
void FreeValues(ape::ApeTSortedMap<V*>& map)
{
    auto* entries = map.Data();
    for (uint16_t i = 0; i < map.Count(); ++i)
        delete entries[i].value;
    map.Clear();
}

} // namespace

JobManager* GetJobManager() { return g_jobManager; }
void SetJobManager(JobManager* manager) { g_jobManager = manager; }

ape::ApeTSortedMap<MovieEntry*>& MovieEntries() { return g_movieEntries; }

// @func 0x002E2D44 FindMovieEntry
MovieEntry* FindMovieEntry(uint32_t key)
{
    MovieEntry** entry = g_movieEntries.Find(key);
    return entry ? *entry : nullptr;
}
ape::ApeTSortedMap<uint8_t*>& EpisodeEntityIndices() { return g_entityIndices; }
uint32_t UnlockableCount() { return static_cast<uint32_t>(g_unlockables.size()); }
Unlockable* UnlockableAt(uint32_t index) { return index < g_unlockables.size() ? g_unlockables[index] : nullptr; }
uint32_t UnlockableKey(uint32_t index) { return UnlockableAt(index) ? g_unlockables[index]->key : 0; }
uint32_t UnlockableGroup(uint32_t index) { return UnlockableAt(index) ? g_unlockables[index]->group : 0; }

// @func 0x002DB968 JobManager::LoadEpisode
void JobManager::LoadEpisode(const char* path, uint8_t* bottleSlot, uint8_t* maskSlot, uint8_t* treasureSlot,
                             bool active)
{
    XmlDocument document(path);
    if (!document.LoadFile(0))
        return;
    XmlElement* root = document.FirstChildElement(kHash_Episode);
    if (!root || jobCount >= kMaxJobs)
        return;

    Job& episode = jobs[jobCount++];
    episode = Job();
    episode.active = active;
    CopyString(root, "name", episode.name, 0x40);
    CopyString(root, "desc", episode.desc, 0x40);
    CopyString(root, "timePeriod", episode.timePeriod, 0x40);
    CopyString(root, "startMovie", episode.startMovie, 0x40);
    CopyString(root, "endMovie", episode.endMovie, 0x40);
    CopyString(root, "endMovie2", episode.endMovie2, 0x40);
    CopyString(root, "endMovie3", episode.endMovie3, 0x40);
    if (const char* abbrev = root->GetString("abbrev"); abbrev && *abbrev)
        ape::StrCopyBounded(episode.abbrev, abbrev, 4);
    root->GetHash(kAttr_Id, &episode.field_2D4, 0);
    root->GetHash(0xC9F8B7B3u, &episode.field_2D8, 0);
    root->GetHash(0xA3A3941Fu, &episode.field_2DC, 0);
    root->GetHash(0x41299858u, &episode.field_2E0, 0);
    root->GetHash(kAttr_LevelHub, &episode.levelHub, 0);
    root->GetHash(kAttr_LevelHideout, &episode.nameHash, 0);
    root->GetHash(ape::NameHash("DisguiseDef"), &episode.disguiseDef, 0);
    root->GetFloat(ape::NameHash("HintChance"), &episode.hintChance, 0.0f);

    int32_t bottles = g_defaultBottleCount;
    root->GetInt(kAttr_NumBottles, &bottles, g_defaultBottleCount);
    if (bottles < 0 || bottles > 0xFE)
        bottles = g_defaultBottleCount;
    episode.numBottles = static_cast<uint8_t>(bottles);

    bool flag = episode.isDebugEpisode != 0;
    root->GetBool(kAttr_IsDebugEpisode, &flag, flag);
    episode.isDebugEpisode = flag;
    flag = episode.field_33B != 0;
    root->GetBool(0xE587C810u, &flag, flag);
    episode.field_33B = flag;
    root->GetBool(ape::NameHash("HasMasks"), &flag, false);
    episode.field_33D = flag;
    root->GetFloat(kAttr_EpisodeWeight, &episode.episodeWeight, 0.0f);
    root->GetFloat(kAttr_JobWeight, &episode.jobWeight, episode.jobWeight);
    root->GetFloat(kAttr_MaskWeight, &episode.maskWeight, episode.maskWeight);
    root->GetFloat(kAttr_BottleWeight, &episode.bottleWeight, episode.bottleWeight);
    root->GetFloat(kAttr_TreasureWeight, &episode.treasureWeight, episode.treasureWeight);
    root->GetFloat(kAttr_SafeWeight, &episode.safeWeight, episode.safeWeight);
    root->GetHash(0xEED7AB50u, &episode.field_358, 0);
    episode.episode = static_cast<uint8_t>(jobCount - 1);

    // Debug episodes get no collectible words.
    if (!episode.isDebugEpisode) {
        if (episode.levelHub != 0)
            episode.bottleSlot = (*bottleSlot)++;
        if (episode.levelHub != 0 || episode.field_33D)
            episode.maskSlot = (*maskSlot)++;
        if (episode.nameHash != 0)
            episode.bitGroup = (*treasureSlot)++;
    }

    // Masks and treasures count their bits from 0 in every episode file.
    uint8_t maskBit = 0;
    uint8_t treasureBit = 0;
    for (XmlElement* child = root->FirstChildElement(); child; child = child->NextSiblingElement()) {
        const uint32_t type = child->GetNameHash();
        if (type == kHash_Level) {
            if (episode.levelCount < 16)
                child->GetHash(kAttr_Name, &episode.levels[episode.levelCount++], 0);
        } else if (type == kHash_Job) {
            if (episodeCount >= kMaxEpisodes)
                continue;
            Episode& job = episodes[episodeCount++];
            if (!episode.stages)
                episode.stages = &job;
            ++episode.stageCount;
            LoadJob(job, child);
            job.episode = static_cast<uint8_t>(jobCount - 1);
            job.index = static_cast<uint8_t>(episodeCount - 1);
        } else if (type == kHash_Mask || type == kHash_Treasure || type == kHash_SafeTreasure) {
            uint32_t spawner = 0;
            if (child->GetHash(kAttr_SpawnerName, &spawner, 0) != ape::xml::kQuery_Ok || spawner == 0)
                continue;
            uint32_t key = spawner;
            uint32_t maskId = 0;
            if (type == kHash_Mask && child->GetHash(kAttr_MaskId, &maskId, 0) == ape::xml::kQuery_Ok && maskId != 0)
                key = maskId;
            auto& table = type == kHash_Mask ? MaskTable() : type == kHash_Treasure ? TreasureTable() : SafeTable();
            if (*table.Find(key)) {
                child->GetDocumentPath();  // the release build's warning prints nothing
                continue;
            }
            auto* record = new CollectibleRecord();
            record->episode = static_cast<uint8_t>(jobCount - 1);
            if (type == kHash_Mask) {
                record->bit = maskBit++;
                record->key = spawner;
                if (maskId != 0) {
                    record->field_08 = maskId;
                    child->GetHash(kAttr_MaskFoundIn, &record->foundIn, record->foundIn);
                    if (record->foundIn == 0)
                        child->GetDocumentPath();  // the release build's warning prints nothing
                }
            } else {
                if (type == kHash_Treasure)
                    record->bit = treasureBit++;
                if (const char* title = child->GetString("title"))
                    ape::StrCopyBounded(record->title, title, sizeof(record->title));
                if (const char* desc = child->GetString("desc"))
                    ape::StrCopyBounded(record->desc, desc, sizeof(record->desc));
            }
            table.Add(key, record);
        }
    }
}

// @func 0x002DCDD0 JobManager::Load
void JobManager::Load(const char* path)
{
    XmlDocument document(path);
    if (!document.LoadFile(0))
        return;
    XmlElement* root = document.FirstChildElement(kHash_EpisodeList);
    if (!root)
        return;

    uint8_t bottleSlot = 0;
    uint8_t maskSlot = 0;
    uint8_t treasureSlot = 0;
    uint8_t entityIndex = 0;
    int32_t movieIndex = 0;
    for (XmlElement* child = root->FirstChildElement(); child; child = child->NextSiblingElement()) {
        const uint32_t type = child->GetNameHash();
        if (type == kHash_MovieEntry) {
            uint32_t key = 0;
            child->GetHash(kAttr_MovieFile, &key, 0);
            if (key == 0 || *g_movieEntries.Find(key))
                continue;
            auto* entry = new MovieEntry();
            if (const char* text = child->GetString(kAttr_Text))
                ape::StrNCopy(entry->text, text, 0x1F);
            child->GetInt(ape::NameHash("startFrame"), &entry->startFrame, 0);
            child->GetInt(ape::NameHash("EndFrame"), &entry->endFrame, 0);
            g_movieEntries.Add(key, entry);
        } else if (type == kHash_MovieUnlockable) {
            uint32_t key = 0;
            child->GetHash(kAttr_MovieFile, &key, 0);
            if (key == 0)
                continue;
            bool known = false;
            for (const Unlockable* unlockable : g_unlockables)
                known = known || unlockable->key == key;
            if (known)
                continue;
            auto* unlockable = new Unlockable();
            unlockable->key = key;
            if (const char* name = child->GetString(kAttr_MovieName))
                ape::StrNCopy(unlockable->movieName, name, 0x1F);
            if (const char* file = child->GetString(kAttr_MovieFile))
                ape::StrNCopy(unlockable->movieFile, file, 0x3F);
            child->GetBool(kAttr_DefaultUnlocked, &unlockable->defaultUnlocked, unlockable->defaultUnlocked);
            uint32_t movieType = kMovieTypes[0];
            child->GetHash(kAttr_Type, &movieType, kMovieTypes[0]);
            for (uint32_t i = 0; i < 2; ++i) {
                if (kMovieTypes[i] == movieType) {
                    unlockable->group = i;
                    break;
                }
            }
            unlockable->index = movieIndex++;
            g_unlockables.push_back(unlockable);
        } else if (type == kHash_Episode) {
            bool active = true;
            child->GetBool(kAttr_Active, &active, true);
            const char* file = child->GetString("file");
            if (file)
                LoadEpisode(file, &bottleSlot, &maskSlot, &treasureSlot, active);
        } else if (type == kHash_EntityIndex) {
            uint32_t name = 0;
            if (child->GetHash(kAttr_EntityName, &name, 0) != 0 || name == 0)
                continue;
            if (*g_entityIndices.Find(name)) {
                child->GetDocumentPath();  // the release build's warning prints nothing
                continue;
            }
            g_entityIndices.Add(name, new uint8_t(entityIndex++));
        }
    }
}

// @func 0x002DD4FC JobManager::JobManager
JobManager::JobManager()
{
    flags = 0x08000000u;
    g_jobManager = this;
    jobs = new Job[kMaxJobs];
    episodes = new Episode[kMaxEpisodes];
    Load("Scripts/Episodes.xml");
}

// @func 0x002DD604 JobManager::~JobManager
// A start that is still streaming its episode in is dropped too.
JobManager::~JobManager()
{
    g_jobManager = nullptr;
    if (pendingJob)
        pendingJob->ReleaseStreams();
    pendingJob = nullptr;
    FreeValues(TreasureTable());
    FreeValues(MaskTable());
    FreeValues(SafeTable());
    FreeValues(g_entityIndices);
    FreeValues(g_movieEntries);
    for (Unlockable* unlockable : g_unlockables)
        delete unlockable;
    g_unlockables.clear();
    delete[] jobs;
    delete[] episodes;
    jobs = nullptr;
    episodes = nullptr;
    jobCount = 0;
    episodeCount = 0;
}

// @func 0x002DD898 JobManager::LoadJobScripts
void JobManager::LoadJobScripts()
{
    if (!instance)
        return;
    ape::ApeAnimScriptLibrary* library = ape::ApeAnimScriptLibrary::Get(kSharedScriptLibrary);
    if (!library || library->Scripts().Count() > 0)
        return;
    // A streamed job reads its scripts from the loaded copies (a file that
    // failed to load is skipped); otherwise from the files on disk.
    if (instance->loadState == Episode::kLoad_Loading)
        instance->FinishLoading();
    for (uint32_t i = 0; i < instance->scriptPaths.Count(); ++i) {
        const char* path = instance->scriptPaths[i].path;
        if (instance->loadState == Episode::kLoad_None) {
            library->LoadFile(path);
            continue;
        }
        const Episode::FileLoad* load =
            instance->packages && i < instance->packages->Count() ? (*instance->packages)[i] : nullptr;
        if (!load || (load->file && load->file->state == StreamDiskFile::kFailed))
            continue;
        if (ape::file::File* file = ape::file::CreateMemoryFile(load->data, load->size, path)) {
            library->LoadFromStream(*file);
            file->Close();
        }
    }
}

// @func 0x002DDA54 JobManager::ReloadJobScripts
// @func 0x002DE1F4 JobManager::ReloadJobScripts (copy 2)
void JobManager::ReloadJobScripts()
{
    if (!instance)
        return;
    if (ape::ApeAnimScriptLibrary* library = ape::ApeAnimScriptLibrary::Get(kSharedScriptLibrary)) {
        library->Clear();
        LoadJobScripts();
    }
}

Goal* PlayerFindGoal(uint32_t id) { return g_game ? g_game->Player(0).FindGoal(id) : nullptr; }
void GameWorldRequestLevel(uint32_t level)
{
    if (g_game)
        g_game->RequestLevel(level, false);
}

// @func 0x002DDDCC JobManager::OnLevelStart
void JobManager::OnLevelStart()
{
    if (Job* episode = CurrentEpisode()) {
        collectedBottles = static_cast<uint32_t>(episode->CollectedBottles());
        collectedMasks = static_cast<uint32_t>(CountCollectedMasks());
    } else {
        collectedBottles = 0;
        collectedMasks = 0;
    }

    Goal* goal = nullptr;
    if (trackedGoalId != 0) {
        goal = PlayerFindGoal(trackedGoalId);
    } else if (instance) {
        for (uint32_t i = 0; i < PlayerGoalCount(); ++i) {
            Goal* candidate = PlayerGoalListAt(i);
            if (candidate && candidate->status != goals::kGoal_Complete) {
                goal = candidate;
                break;
            }
        }
    }
    trackedGoal = goal;
    failingGoal = nullptr;
    timerGoal = nullptr;
    safeSource = nullptr;
    field_44 = nullptr;
    failMessage = nullptr;
    failPlayer = 0;
    lastEventEntity = nullptr;
    flags &= ~0x30000000u;

    if (streamFlags & (1u << 29)) {
        // A start that was still streaming its episode in is dropped.
        if (pendingJob)
            pendingJob->ReleaseStreams();
        pendingKind = 0;
        pendingEntity = nullptr;
        pendingJob = nullptr;
        pendingValue = 0;
        streamFlags = 0;
        ClearGoals();
    }

    if (trackedGoal) {
        const uint32_t level = trackedGoal->Field960();
        if (level != 0 && level != LiveJobId())
            GameWorldRequestLevel(level);
    }
}

// @func 0x002DE198 JobManager::OnLevelLoaded
void JobManager::OnLevelLoaded()
{
    if (instance) {
        if (ape::ApeAnimScriptLibrary* library = ape::ApeAnimScriptLibrary::Get(kSharedScriptLibrary))
            library->LinkAll();
    }
    OnLevelStart();
}

// @func 0x002DF010 JobManager::ActivateMaskSpawner
void JobManager::ActivateMaskSpawner(Spawner* spawner, const uint16_t* maskBits) const
{
    if (!spawner || !maskBits)
        return;
    const uint32_t name = WorldObjectKey(spawner->spawnPoint);
    if (name != 0) {
        const CollectibleRecord* mask = *MaskTable().Find(name);
        if (mask && (mask->field_08 == 0 || mask->foundIn == 0)) {
            const uint8_t slot = jobs[mask->episode].maskSlot;
            if (slot == 0xFF)
                return;
            if (slot >= PlayerProgress::kEpisodeSlots) {
                ape::TempFormat("Episode Index is out of bounds '%i'! Range is [0 - %i]! Have an engineer "
                                "increase the size of the array.",
                                slot, PlayerProgress::kEpisodeSlots);
                return;
            }
            if ((maskBits[slot] & ape::BitMask(mask->bit & 0x3F)) == 0)
                spawner->Activate();
            return;
        }
    }
    ape::TempFormat("Couldn't find mask spawner '%s' in the mask info map! Please have an engineer check.",
                    WorldObjectName(spawner->spawnPoint));
}

// @func 0x002DFAA0 JobManager::ActivateTreasureSpawner
void JobManager::ActivateTreasureSpawner(Spawner* spawner, const uint16_t* treasureBits, bool inHideout) const
{
    if (!spawner || !treasureBits)
        return;
    const uint32_t name = WorldObjectKey(spawner->spawnPoint);
    const CollectibleRecord* treasure = name != 0 ? *TreasureTable().Find(name) : nullptr;
    if (!treasure) {
        ape::TempFormat("Couldn't find treasure spawner '%s' in the treasure info map! Please have an engineer "
                        "check.",
                        WorldObjectName(spawner->spawnPoint));
        return;
    }
    const uint8_t slot = jobs[treasure->episode].bitGroup;
    if (slot == 0xFF)
        return;
    if (slot >= PlayerProgress::kEpisodeSlots) {
        ape::TempFormat("Episode Index is out of bounds '%i'! Range is [0 - %i]! Have an engineer increase the "
                        "size of the array.",
                        slot, PlayerProgress::kEpisodeSlots);
        return;
    }
    const bool missing = (treasureBits[slot] & ape::BitMask(treasure->bit & 0x3F)) == 0;
    const bool activate = inHideout ? !(currentJob && missing) : missing;
    if (activate)
        spawner->Activate();
}

// @func 0x002DFC2C JobManager::SpawnCollectibles
void JobManager::SpawnCollectibles() const
{
    constexpr uint32_t kTreasureGroup = ape::NameHash("SSpawnerGroup_Treasure");  // NOTE: group names unknown
    constexpr uint32_t kSafeGroup = ape::NameHash("SSpawnerGroup_SafeTreasure");
    if (!g_spawnManager)
        return;
    const Job* episode = CurrentEpisode();
    PlayerProgress& progress = CurrentProgress();

    if (SpawnGroup* group = g_spawnManager->FindGroup(kTreasureGroup); group && episode) {
        const bool inHideout = episode->nameHash != 0 && episode->nameHash == LiveJobId();
        for (Spawner* spawner = group->firstSpawner; spawner; spawner = spawner->nextInGroup)
            ActivateTreasureSpawner(spawner, progress.jobBits, inHideout);
    }

    if (SpawnGroup* group = g_spawnManager->FindGroup(kSafeGroup)) {
        for (Spawner* spawner = group->firstSpawner; spawner; spawner = spawner->nextInGroup) {
            const uint32_t name = WorldObjectKey(spawner->spawnPoint);
            if (name == 0)
                continue;
            const CollectibleRecord* safe = *SafeTable().Find(name);
            if (!safe)
                continue;
            const Job& owner = jobs[safe->episode];
            if (!owner.isDebugEpisode && (progress.episodes[owner.episode].flags & 7) == 3)
                spawner->Activate();
        }
    }
}

// @func 0x002DFEFC JobManager::PrepareGoalScripts
void JobManager::PrepareGoalScripts() const
{
    if (!instance)
        return;
    for (uint32_t i = 0; i < PlayerGoalCount(); ++i) {
        if (Goal* goal = PlayerGoalListAt(i)) {
            goal->PrepareScripts();
            goal->ReapplyHints(nullptr);
        }
    }
}

namespace {

// 0x01068420: while set, the hub's found entities do not play their
// "found" state. NOTE: a debug byte; nothing in the port sets it.
bool g_hubEntitiesIgnoreFound = false;

// Callbacks bound at level start. The bottle group reports the index of
// the spawner whose bottle was picked up (0x002E70B8); the safe asks
// whether it may open (0x002E74C8) and stores its state when the
// interaction ends (0x002E7588).
void BottleCollectedCallback(Spawner*, int32_t spawnerIndex, void* context)
{
    static_cast<JobManager*>(context)->OnBottleCollected(uint32_t(spawnerIndex));
}
bool SafeCanStartCallback(entity::InteractionComponent*, void* context)
{
    // NOTE: the console hands the safe's owner entity to the prompt; the
    // port's prompt goes to the local player.
    return static_cast<JobManager*>(context)->CanOpenSafe(0);
}
void SafeEndedCallback(entity::InteractionComponent* safe, void* context)
{
    static_cast<JobManager*>(context)->StoreSafeState(safe->state);
}

} // namespace

// @func 0x002DF198 JobManager::StartLevelGoals
void JobManager::StartLevelGoals()
{
    constexpr uint32_t kGroup_Bottles = ape::NameHash("SSpawnerGroup_Bottle");  // NOTE: group names unknown
    constexpr uint32_t kGroup_Masks = ape::NameHash("SSpawnerGroup_Mask");
    constexpr uint32_t kEntity_Safe = ape::NameHash("INST_Safe1");  // NOTE: entity names unknown
    constexpr uint32_t kEntity_JobEnd = ape::NameHash("STeleporter_Hideout");
    constexpr uint32_t kState_Found = ape::NameHash("DoorOpened");  // NOTE: state names unknown
    constexpr uint32_t kState_JobRunning = ape::NameHash("IsInJob");
    constexpr uint32_t kHud_CoinCounter = ape::NameHash("CoinCounter");  // "CoinCounter" (0x00F64CDC)
    constexpr uint32_t kGoalFlag_HasAssociatedPlayer = 0x20;
    constexpr uint32_t kTypeBit_Climber = 3;             // Entity::typeBits[0] bit 3
    constexpr uint32_t kTypeBit_JobEndListener = 65;     // Entity::typeBits[2] bit 1
    constexpr uint32_t kDisplay_FollowElement = 0x02000000u;   // GameSettings display bit 25
    static const uint8_t kNoTint[4] = {0, 0, 0, 0};      // 0x01164CA4

    // Players start at the checkpoints of their first open goal.
    // NOTE: the console does this for every local player block; the port
    // models the local player's goal list only.
    if (trackedGoal && (trackedGoal->flags & kGoalFlag_HasAssociatedPlayer))
        GameWorldUseAssociatedPlayer(trackedGoal);
    Goal* firstOpen = nullptr;
    for (uint32_t i = 0; i < PlayerGoalCount() && !firstOpen; ++i) {
        Goal* goal = PlayerGoalListAt(i);
        if (goal->GetStatus() != goals::kGoal_Complete)
            firstOpen = goal;
    }
    PlacePlayerForGoal(firstOpen);
    PlaceCompanionsForGoal(firstOpen);

    PlayerProgress& progress = CurrentProgress();
    Job* episode = CurrentEpisode();

    // Clue bottles still missing in the current episode.
    SpawnGroup* bottles = g_spawnManager ? g_spawnManager->FindGroup(kGroup_Bottles) : nullptr;
    if (bottles && episode && episode->bottleSlot != 0xFF) {
        bottles->onSpawnData = this;
        bottles->onSpawn = &BottleCollectedCallback;
        const uint8_t slot = episode->bottleSlot;
        if (slot >= PlayerProgress::kEpisodeSlots) {
            ape::TempFormat("Episode Index is out of bounds '%i'! Range is [0 - %i]! Have an engineer increase if "
                            "needed!",
                            slot, PlayerProgress::kEpisodeSlots);
        } else {
            const uint32_t found = progress.bottleBits[slot];
            for (int32_t i = 0; i < g_defaultBottleCount && i < bottles->spawnerCount; ++i) {
                if (!(found & (1u << i)))
                    bottles->ActivateSpawner(i);
            }
        }
    }

    // Masks still missing.
    SpawnGroup* masks = g_spawnManager ? g_spawnManager->FindGroup(kGroup_Masks) : nullptr;
    if (masks && episode) {
        for (Spawner* spawner = masks->firstSpawner; spawner; spawner = spawner->nextInGroup)
            ActivateMaskSpawner(spawner, progress.maskBits);
    }

    // In the episode's hub, the entities of the index table already found
    // in this episode play their "found" state.
    if (episode && episode->levelHub != 0 && episode->levelHub == RunningLevel()) {
        const uint8_t foundBits = progress.entityBits[episode->episode];
        ape::ApeTSortedMap<uint8_t*>& indices = EpisodeEntityIndices();
        const auto* entries = indices.Data();
        for (uint16_t i = 0; i < indices.Count(); ++i) {
            const bool found = (foundBits & (1u << *entries[i].value)) && !g_hubEntitiesIgnoreFound;
            entity::Entity* hubEntity = entity::FindEntity(entries[i].key);
            if (hubEntity && found)
                hubEntity->SetScriptState(kState_Found);
        }
    }

    RestoreGoals(true, false);

    // The player is put on a path or a wall at the tracked goal's checkpoint
    // when the goal asks for it; otherwise a climbing character leaves its
    // states.
    entity::Entity* player = PlayerEntity();
    if (player && player->HasTypeBit(kTypeBit_Climber) && trackedGoal) {
        int index = trackedGoal->CheckpointIndexOf(player);
        if (index == -1)
            index = PlayerCharacterSlot();
        const uint8_t bit = uint8_t(1u << (index & 7));
        const goals::GoalBlob& attachToPath = trackedGoal->blobs[1];   // "attachToSplineAtCheckPoint"
        const goals::GoalBlob& attachToWall = trackedGoal->blobs[3];   // "attachToWallAtCheckPoint"
        if (attachToPath.data && (attachToPath.data[index >> 3] & bit)) {
            CharacterSnapToGround(player);
        } else if (attachToWall.data && (attachToWall.data[index >> 3] & bit)) {
            CharacterAttachToWall(player);
        } else if (player->GetState(0) != 0 || player->GetState(1) == 10) {
            player->SetState(0, 0);
            player->SetState(1, 0);
        }
    }

    if (!components::HudCoinCounterLocked()) {
        if (hud::HudObject* coins = hud::Find(kHud_CoinCounter)) {
            const PlayerProfileRef profile{PlayerBlockProfile(0)};
            coins->ShowText(-1.0f, ape::TempFormat("%d", profile.GetCoins()), true, false, nullptr, kNoTint);
        }
    }

    // The safe: its interaction asks the job manager whether it may open
    // and reports its state back. Its state follows the debug switch or
    // the episode's record, and the record takes the result.
    safeSource = nullptr;
    if (entity::Entity* safeEntity = entity::FindEntity(kEntity_Safe)) {
        auto* safe = static_cast<entity::InteractionComponent*>(entity::EntityInteraction(safeEntity));
        safeSource = safe;
        if (safe) {
            safe->canStart = &SafeCanStartCallback;
            safe->canStartContext = this;
            safe->onEnded = &SafeEndedCallback;
            safe->onEndedContext = this;
            bool opened;
            if (g_debugOpenSafes == 1)
                opened = false;
            else if (g_debugOpenSafes > 1)
                opened = true;
            else
                opened = episode && (progress.episodes[episode->episode].flags & 7) == 3;
            if (g_debugOpenSafes > 0 || episode) {
                if (opened) {
                    safe->interactFlags |= entity::InteractionComponent::kFlag_Withdrawn;
                    safe->SetState(entity::InteractionComponent::kState_Disabled);
                } else {
                    safe->SetState(entity::InteractionComponent::kState_Available);
                }
                if (episode) {
                    EpisodeProgress& record = progress.episodes[episode->episode];
                    record.flags = uint16_t((record.flags & ~7u) | (uint32_t(safe->state) & 7u));
                }
            }
        }
    }

    // The entity told when a job ends knows a job is running.
    field_44 = nullptr;
    if (entity::Entity* listener = entity::FindEntity(kEntity_JobEnd)) {
        if (listener->HasTypeBit(kTypeBit_JobEndListener))
            field_44 = listener;
    }
    if (field_44 && instance)
        field_44->SetScriptState(kState_JobRunning);

    UpdateBottleHud(false);
    if (hud::HudType8000* follow = hud::HudType8000::FollowElement()) {
        follow->stateWord &= ~uint32_t(hud::HudType8000::kF_Suppressed);
        if (g_game && (g_game->settings.flags & kDisplay_FollowElement))
            hud::HudType8000::ShowElement(follow);
    }
}

// @func 0x002DFFDC JobManager::SetRunningJobValue
void JobManager::SetRunningJobValue(uint32_t value) const
{
    CurrentProgress().disguiseDef = value;
}

// @func 0x002DDC5C JobManager::CountCollectedMasks
int JobManager::CountCollectedMasks() const
{
    int count = 0;
    for (uint32_t i = 0; i < jobCount; ++i) {
        if (jobs[i].active)
            count += jobs[i].CollectedMasks(CurrentProgress());
    }
    return count;
}

// @func 0x002DDD24 JobManager::CurrentEpisode
Job* JobManager::CurrentEpisode() const
{
    if (currentJob)
        return currentJob;
    const uint32_t level = LiveJobId();
    for (uint32_t i = 0; i < jobCount; ++i) {
        const Job& episode = jobs[i];
        if (episode.isDebugEpisode)
            continue;
        for (uint8_t l = 0; l < episode.levelCount; ++l) {
            if (episode.levels[l] == level)
                return &jobs[i];
        }
    }
    return nullptr;
}

} // namespace game
} // namespace sly

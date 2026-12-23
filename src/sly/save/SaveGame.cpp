// openTIT - Save games and settings.
#include "sly/save/SaveGame.h"

#include "ape/core/ApeString.h"
#include "ape/level/ApeGui.h"
#include "ape/xml/ApeStringTable.h"
#include "platform/Platform.h"
#include "sly/game/SystemMessages.h"
#include "sly/game/goals/JobManager.h"
#include "sly/save/GameSettings.h"
#include "sly/trophy/TrophyManager.h"
#include "platform/UserFiles.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <string>
#include <system_error>
#include <thread>
#include <vector>

namespace sly {

namespace {

namespace fs = std::filesystem;
using game::JobManager;
using game::Job;
using game::Episode;
using game::PlayerProgress;
using game::GetJobManager;

const char* const kSavePrefix    = "BCUS98247_SAVE_";
const char* const kSaveSlotName  = "BCUS98247_SAVE_SLOT_";
const char* const kSettingsDir   = "BCUS98247_SETTINGS";
const char* const kGameFile      = "FIELD";
const char* const kSettingsFile  = "CONFIG";
const char* const kParamFile     = "PARAM.TXT";

std::atomic<int32_t> g_state{ kSave_Idle };          // 0x00F9D1A8
std::atomic<int32_t> g_requiredSpace{ -2 };          // 0x00F645B0
std::atomic<bool> g_spaceQueryRunning{ false };      // 0x00F645B4
std::atomic<bool> g_saveInProgress{ false };         // 0x00F64538
std::atomic<bool> g_savedThisSession{ false };       // 0x01012788
SaveFailReason g_failReason = kSaveFail_None;        // 0x00F9D1B8

uint8_t g_buffer[kSaveGameSize];                     // 0x010127A0
char g_currentFolder[0x40];                          // 0x00F9D705
// Save description shown by the system browser (title / subtitle / details).
char g_title[0x80];                                  // 0x00F9D1C5
char g_subtitle[0x80];                               // 0x00F9D245
char g_details[0x400];                               // 0x00F9D2C5

fs::path SaveRoot()
{
    return plat::HostPath(plat::ToWritablePath("savedata"));
}

// Writes a new file next to `path` and puts it in its place once it is
// complete, so an interrupted save leaves the old one intact.
bool WriteFile(const fs::path& path, const void* data, size_t size)
{
    std::error_code ec;
    fs::create_directories(path.parent_path(), ec);
    fs::path fresh = path;
    fresh += ".new";
    FILE* f = plat::OpenHostFile(plat::ToUtf8(fresh), "wb");
    if (!f)
        return false;
    bool ok = std::fwrite(data, 1, size, f) == size;
    ok = std::fclose(f) == 0 && ok;
    if (ok)
        fs::rename(fresh, path, ec);
    if (ok && !ec)
        return true;
    fs::remove(fresh, ec);
    return false;
}

// The console's save utility protects the files with its own check values;
// on the PC the data file ends with the CRC-32 of the data. Files without
// it (the first PC builds) are accepted as they are.
constexpr uint32_t kCheckTag = 0x4B434853u;   // "SHCK"
struct CheckValue {
    uint32_t tag = kCheckTag;
    uint32_t crc = 0;
};

uint32_t DataCrc(const uint8_t* data, size_t size)
{
    uint32_t crc = 0xFFFFFFFFu;
    for (size_t i = 0; i < size; ++i) {
        crc ^= data[i];
        for (int bit = 0; bit < 8; ++bit)
            crc = (crc >> 1) ^ ((crc & 1) ? 0xEDB88320u : 0u);
    }
    return ~crc;
}

// Returns false if the file is missing (no fail reason: kSaveFail_NoData
// means another user's data to the callers) or short (corrupt).
bool ReadFile(const fs::path& path, void* out, size_t size)
{
    FILE* f = plat::OpenHostFile(plat::ToUtf8(path), "rb");
    if (!f)
        return false;
    bool ok = std::fread(out, 1, size, f) == size;
    CheckValue check;
    if (ok && std::fread(&check, 1, sizeof(check), f) == sizeof(check))
        ok = check.tag == kCheckTag && check.crc == DataCrc(static_cast<const uint8_t*>(out), size);
    std::fclose(f);
    if (!ok)
        g_failReason = kSaveFail_Corrupt;
    return ok;
}

bool WriteSave(const char* folder, const char* fileName, const void* data, size_t size)
{
    const fs::path dir = SaveRoot() / folder;
    const std::string param = std::string(g_title) + "\n" + g_subtitle + "\n" + g_details + "\n";
    CheckValue check;
    check.crc = DataCrc(static_cast<const uint8_t*>(data), size);
    std::vector<uint8_t> file(size + sizeof(check));
    std::memcpy(file.data(), data, size);
    std::memcpy(file.data() + size, &check, sizeof(check));
    return WriteFile(dir / fileName, file.data(), file.size()) &&
           WriteFile(dir / kParamFile, param.data(), param.size());
}

// Starts `worker` on its own thread unless an operation is already running.
// Afterwards translates the shared state into this call's result.
template <class Start>
int32_t PollOperation(Start start)
{
    int32_t state = g_state.load();
    if (state == kSave_Idle) {
        g_state = kSave_Busy;
        start();
        return g_state.load();
    }
    if (state == kSave_Success) {
        g_state = kSave_Idle;
        return kSave_Success;
    }
    if (state == kSave_Failed) {
        g_state = kSave_Idle;
        return kSave_Failed;
    }
    return state;
}

void RunWorker(void (*worker)())
{
    std::thread(worker).detach();
}

// Whole percent of a completion figure (the console floors the float).
int32_t WholePercent(float value)
{
    return static_cast<int32_t>(std::floor(value));
}

// Fills the title, subtitle and details the system save browser shows for
// `progress`: the game name, the episode (and job) last played, and the
// completion figures. Without a string table every line gets a placeholder.
// @func 0x000AE78C BuildSaveDescription
void BuildSaveDescription(const PlayerProgress* progress)
{
    const ape::StringTable* strings = ape::GetGuiStringTable();
    if (!strings || !progress) {
        ape::StrCopyBounded(g_title, "[Missing Title String]", sizeof(g_title));
        ape::StrCopyBounded(g_subtitle, "[Missing Subtitle String]", sizeof(g_subtitle));
        ape::StrCopyBounded(g_details, "[Missing Details String]", sizeof(g_details));
        // NOTE: the console also fills a fourth "save text" line here; the PC
        // save folder has no use for it.
        return;
    }

    ape::StrCopyBounded(g_title, strings->Find("SYSTEM_GAMENAME", "[Missing Title String]", false),
                        sizeof(g_title));

    JobManager* jobs = GetJobManager();
    const Job* episode = nullptr;
    if (progress->lastJobId)
        episode = jobs->FindJobById(progress->lastJobId);
    if (!episode)
        episode = jobs->LastStartedJob();
    if (!episode)
        episode = jobs->jobs;

    if (!episode) {
        ape::StrCopyBounded(g_subtitle, strings->Find("UnknownTitleName", "[Missing Location String]", false),
                            sizeof(g_subtitle));
    } else {
        // Record names carry a one-character prefix in front of the string id.
        const char* episodeName = strings->Find(episode->name + 1, episode->name, episode->field_33B != 0);
        const Episode* job = progress->lastEpisodeName ? jobs->FindEpisode(progress->lastEpisodeName) : nullptr;
        if (job) {
            const char* jobName = strings->Find(job->name + 1, job->name, job->field_1F8 != 0);
            ape::StrPrintf(g_subtitle, sizeof(g_subtitle), "%s - %s", episodeName, jobName);
        } else {
            ape::StrCopyBounded(g_subtitle, episodeName, sizeof(g_subtitle));
        }
    }

    const char* format = strings->Find("STR_SAVE_DETAILS", "[Missing Details String]", false);
    const int32_t completion = WholePercent(jobs->GameCompletion(progress));
    const int32_t bottles = WholePercent(jobs->BottlePercent(progress));
    const int32_t treasures = WholePercent(jobs->TreasurePercent(progress));
    const int32_t safes = WholePercent(jobs->SafePercent(progress));
    // NOTE: the console also evaluates the mask percentage but does not pass
    // it to the format.
    (void)jobs->MaskPercent(progress);
    ape::StrPrintf(g_details, sizeof(g_details), format, completion, progress->coins, bottles, treasures,
                   safes);
}

// -- save-data utility steps ---------------------------------------------------
//
// The console drives each operation through the system save-data utility,
// which calls back into the game three times: a list step (pick the folder
// from the saves on the media), a status step (check the folder and fill
// its browser description) and a file step (read or write the data file,
// then the icon). The PC workers run the same steps against folders under
// <data>/savedata/.

struct SaveFolderEntry {
    std::string name;
    fs::file_time_type modified;
    uint64_t bytes = 0;  // total size of the folder's files
};

// Save folders of this game, newest first (the order the console lists them).
std::vector<SaveFolderEntry> ListSaveFolders()
{
    std::vector<SaveFolderEntry> list;
    std::error_code ec;
    for (const fs::directory_entry& e : fs::directory_iterator(SaveRoot(), ec)) {
        if (!e.is_directory(ec))
            continue;
        SaveFolderEntry entry;
        entry.name = e.path().filename().string();
        if (entry.name.compare(0, std::strlen(kSavePrefix), kSavePrefix) != 0 &&
            entry.name != kSettingsDir)
            continue;
        // The date of the data file: a folder's own date need not change when
        // a file in it is replaced.
        entry.modified = fs::last_write_time(e.path() / (entry.name == kSettingsDir ? kSettingsFile : kGameFile), ec);
        if (ec)
            entry.modified = e.last_write_time(ec);
        for (const fs::directory_entry& f : fs::directory_iterator(e.path(), ec))
            if (f.is_regular_file(ec))
                entry.bytes += f.file_size(ec);
        list.push_back(std::move(entry));
    }
    std::sort(list.begin(), list.end(),
              [](const SaveFolderEntry& a, const SaveFolderEntry& b) { return a.modified > b.modified; });
    return list;
}

// State shared by the steps of one operation (the console keeps it in the
// worker's stack block, 0x00F64584).
struct SaveStepState {
    std::string folder;        // folder chosen by the list step
    size_t fileSize = 0;       // size of the data file
    bool corrupt = false;      // the status step found a damaged folder
    int newSlotNumber = 0;     // slot number a new folder gets
};
SaveStepState g_step;

// Folder picked in the chooser below (empty: the newest).
std::string g_chosenFolder;

// A game save with its data file.
bool IsLoadableSave(const SaveFolderEntry& entry)
{
    std::error_code ec;
    return entry.name.compare(0, std::strlen(kSavePrefix), kSavePrefix) == 0 &&
           fs::exists(SaveRoot() / entry.name / kGameFile, ec);
}

// @func 0x000B1310 SelectLoadFolder
// List step of "load": the newest game save. Also records whether the
// player has any save at all.
// (the player's choice when there are several, see SaveChooser).
bool SelectLoadFolder(const std::vector<SaveFolderEntry>& list)
{
    if (!g_chosenFolder.empty()) {
        g_step.folder = g_chosenFolder;
        g_savedThisSession = true;
        return true;
    }
    for (const SaveFolderEntry& entry : list) {
        if (IsLoadableSave(entry)) {
            g_step.folder = entry.name;
            g_savedThisSession = true;
            return true;
        }
    }
    g_step.folder.clear();
    g_savedThisSession = false;
    return false;
}

// Status step shared by the loads: remembers the folder and the expected
// data size, and flags a folder whose data file is missing or the wrong
// size (the console's "broken data" status bits).
bool CheckLoadFolder(const std::string& folder, const char* fileName, size_t size)
{
    ape::StrCopyBounded(g_currentFolder, folder.c_str(), sizeof(g_currentFolder));
    g_step.fileSize = size;
    std::error_code ec;
    const fs::path file = SaveRoot() / folder / fileName;
    const bool exists = fs::exists(file, ec);
    const uintmax_t length = exists ? fs::file_size(file, ec) : 0;
    g_step.corrupt = exists && length != size && length != size + sizeof(CheckValue);
    if (g_step.corrupt)
        g_failReason = kSaveFail_Corrupt;
    return !g_step.corrupt;
}

// @func 0x000B1440 CheckGameLoadStatus
bool CheckGameLoadStatus(const std::string& folder)
{
    return CheckLoadFolder(folder, kGameFile, kSaveGameSize);
}

// @func 0x000B1518 CheckSettingsLoadStatus
bool CheckSettingsLoadStatus(const std::string& folder)
{
    return CheckLoadFolder(folder, kSettingsFile, kSettingsSize);
}

// @func 0x000B15F4 LoadFileStep
// File step of every load: reads the data file into the shared buffer.
bool LoadFileStep(const char* fileName)
{
    std::memset(g_buffer, 0, sizeof(g_buffer));
    return ReadFile(SaveRoot() / g_step.folder / fileName, g_buffer, g_step.fileSize);
}

// @func 0x000B16E0 SelectContinueFolder
// List step of "continue": the folder used last, which must still exist.
bool SelectContinueFolder(const std::vector<SaveFolderEntry>& list)
{
    for (const SaveFolderEntry& entry : list) {
        if (entry.name == g_currentFolder) {
            g_step.folder = entry.name;
            return true;
        }
    }
    return false;
}

int SlotNumber(const std::string& folder)
{
    const size_t prefix = std::strlen(kSaveSlotName);
    if (folder.compare(0, prefix, kSaveSlotName) != 0)
        return -1;
    return static_cast<int>(std::strtoul(folder.c_str() + prefix, nullptr, 10));
}

// @func 0x000B17C8 SelectSaveFolder
// List step of "save": the current folder, or a new slot numbered one past
// the highest existing slot ("BCUS98247_SAVE_SLOT_00003").
void SelectSaveFolder(const std::vector<SaveFolderEntry>& list)
{
    int highest = -1;
    for (const SaveFolderEntry& entry : list)
        highest = std::max(highest, SlotNumber(entry.name));
    g_step.newSlotNumber = highest + 1;
    if (g_currentFolder[0]) {
        g_step.folder = g_currentFolder;
        return;
    }
    char name[0x40];
    ape::StrPrintf(name, sizeof(name), "%s%05d", kSaveSlotName, g_step.newSlotNumber);
    g_step.folder = name;
}

// @func 0x000B1A88 PrepareSaveFolder
// Status step of the saves: checks there is room for `size` bytes and
// fills the browser description (game saves get " - <slot>" appended to
// the subtitle so the slots can be told apart).
bool PrepareSaveFolder(size_t size, bool numbered)
{
    std::error_code ec;
    fs::create_directories(SaveRoot(), ec);
    const fs::space_info space = fs::space(SaveRoot(), ec);
    if (!ec && space.available < size + 0x10000) {
        g_failReason = kSaveFail_None;
        return false;
    }
    g_step.fileSize = size;
    if (numbered) {
        int slot = SlotNumber(g_step.folder);
        if (slot < 0)
            slot = g_step.newSlotNumber;
        char subtitle[sizeof(g_subtitle)];
        ape::StrPrintf(subtitle, sizeof(subtitle), "%s - %d", g_subtitle, slot + 1);
        ape::StrCopyBounded(g_subtitle, subtitle, sizeof(g_subtitle));
    }
    return true;
}

// @func 0x000B1C94 PrepareGameSave
bool PrepareGameSave()
{
    return PrepareSaveFolder(kSaveGameSize, true);
}

// @func 0x000B1CC4 PrepareSettingsSave
bool PrepareSettingsSave()
{
    return PrepareSaveFolder(kSettingsSize, false);
}

// @func 0x000B1CF4 SaveFileStep
// File step of every save: the data file and its description, then the icon.
bool SaveFileStep(const char* fileName)
{
    if (!WriteSave(g_step.folder.c_str(), fileName, g_buffer, g_step.fileSize))
        return false;
    uint32_t iconSize = 0;
    if (const void* icon = SaveIcon(&iconSize))
        WriteFile(SaveRoot() / g_step.folder / "ICON0.PNG", icon, iconSize);
    ape::StrCopyBounded(g_currentFolder, g_step.folder.c_str(), sizeof(g_currentFolder));
    return true;
}

// Space (KiB) one game save and the settings save take, measured by the
// status step of the space query (console 0x00F645B8 / 0x00F645BC).
int32_t g_settingsKiB = 0;
int32_t g_gameKiB = 0;
constexpr int kMaxGameSaves = 8;

int32_t KiB(uint64_t bytes)
{
    return static_cast<int32_t>((bytes + 1023) / 1024);
}

// @func 0x000B1E44 MeasureSaveSizes
// Status step of the space query: the size of each kind of save, data file
// plus description and icon.
void MeasureSaveSizes()
{
    uint32_t iconSize = 0;
    SaveIcon(&iconSize);
    const uint64_t overhead = iconSize + 0x800;
    g_settingsKiB = KiB(kSettingsSize + overhead);
    g_gameKiB = KiB(kSaveGameSize + overhead);
}

// @func 0x000B1E6C ComputeRequiredSpace
// List step of the space query: what the settings save plus eight game
// saves need, minus the saves that already exist (never below zero).
int32_t ComputeRequiredSpace(const std::vector<SaveFolderEntry>& list)
{
    int32_t needed = g_settingsKiB + kMaxGameSaves * g_gameKiB;
    for (const SaveFolderEntry& entry : list) {
        if (needed <= 0)
            break;
        needed -= entry.name == kSettingsDir ? g_settingsKiB : g_gameKiB;
    }
    return std::max(needed, 0);
}

// -- workers -------------------------------------------------------------------

// The console's save browser lets the player pick the save to load or to
// delete. The PC asks for one save after the other, the newest first, with
// the description stored next to it. Runs on the game's thread, polled.
class SaveChooser {
public:
    enum Result { kPending, kChosen, kCancelled };

    bool Active() const { return m_active; }
    // Starts asking; false when there is nothing to ask (`minimum` saves are
    // needed) or no dialog can be shown. Without any save the player is told
    // so, as the console's browser does.
    bool Begin(const char* question, size_t minimum)
    {
        m_question = question;
        m_folders.clear();
        m_index = 0;
        for (const SaveFolderEntry& entry : ListSaveFolders()) {
            if (IsLoadableSave(entry))
                m_folders.push_back(entry.name);
        }
        if (m_folders.empty())
            m_active = ShowSystemMessage("There is no saved data.", kMessage_Ok);
        else
            m_active = m_folders.size() >= minimum && Ask();
        return m_active;
    }
    Result Poll()
    {
        const int answer = PollSystemMessage();
        if (answer == kSystemMessage_Open)
            return kPending;
        if (answer == kSystemMessage_Yes && m_index < m_folders.size()) {
            g_chosenFolder = m_folders[m_index];
            m_active = false;
            return kChosen;
        }
        if (++m_index < m_folders.size() && Ask())
            return kPending;
        m_active = false;
        return kCancelled;
    }

private:
    bool Ask() const
    {
        std::string text;
        if (FILE* f = plat::OpenHostFile(plat::ToUtf8(SaveRoot() / m_folders[m_index] / kParamFile), "rb")) {
            char buffer[0x500];
            text.assign(buffer, std::fread(buffer, 1, sizeof(buffer), f));
            std::fclose(f);
        }
        text += "\n";
        text += m_question;
        if (m_folders.size() > 1)
            text += " (" + std::to_string(m_index + 1) + "/" + std::to_string(m_folders.size()) + ")";
        return ShowSystemMessage(text.c_str(), kMessage_YesNo);
    }

    std::vector<std::string> m_folders;
    size_t m_index = 0;
    const char* m_question = "";
    bool m_active = false;
};
SaveChooser g_chooser;

// Runs the chooser in front of an operation. True while it holds the call
// back, with the call's result in `result`; the operation starts otherwise.
bool ChooseSave(const char* question, size_t minimum, int32_t& result)
{
    if (!g_chooser.Active()) {
        if (g_state != kSave_Idle)
            return false;
        g_chosenFolder.clear();
        if (!g_chooser.Begin(question, minimum))
            return false;
        g_state = kSave_Busy;
        result = kSave_Busy;
        return true;
    }
    result = kSave_Busy;
    const SaveChooser::Result choice = g_chooser.Poll();
    if (choice == SaveChooser::kPending)
        return true;
    g_state = kSave_Idle;
    if (choice == SaveChooser::kChosen)
        return false;
    g_failReason = kSaveFail_None;
    result = kSave_Failed;
    return true;
}

// @func 0x000B01F4 ListLoadWorker
void ListLoadWorker()
{
    std::memset(g_buffer, 0, sizeof(g_buffer));
    if (!SelectLoadFolder(ListSaveFolders())) {
        g_state = kSave_Failed;
        return;
    }
    const bool ok = CheckGameLoadStatus(g_step.folder) && LoadFileStep(kGameFile);
    g_state = ok ? kSave_Success : kSave_Failed;
}

// @func 0x000B0828 ListSaveWorker
// Saves into the current folder, or a new slot if nothing was loaded/saved yet.
void ListSaveWorker()
{
    SelectSaveFolder(ListSaveFolders());
    if (PrepareGameSave() && SaveFileStep(kGameFile)) {
        g_savedThisSession = true;
        g_state = kSave_Success;
    } else {
        g_state = kSave_Failed;
    }
}

// @func 0x000B0A04 AutoSaveWorker
void AutoSaveWorker()
{
    bool ok = false;
    if (g_currentFolder[0]) {
        g_step.folder = g_currentFolder;
        ok = PrepareGameSave() && SaveFileStep(kGameFile);
    }
    g_state = ok ? kSave_Success : kSave_Failed;
}

// @func 0x000B0B84 DeleteWorker
// The console opens the system delete dialog; on PC the save picked in the
// chooser is removed.
void DeleteWorker()
{
    if (!g_chosenFolder.empty()) {
        std::error_code ec;
        fs::remove_all(SaveRoot() / g_chosenFolder, ec);
        if (g_chosenFolder == g_currentFolder)
            g_currentFolder[0] = '\0';
        g_chosenFolder.clear();
    }
    g_state = kSave_Success;
}

// @func 0x000B0BCC ContinueWorker
void ContinueWorker()
{
    std::memset(g_buffer, 0, sizeof(g_buffer));
    const bool ok = g_currentFolder[0] && SelectContinueFolder(ListSaveFolders()) &&
                    CheckGameLoadStatus(g_step.folder) && LoadFileStep(kGameFile);
    g_state = ok ? kSave_Success : kSave_Failed;
}

// @func 0x000B03E0 SettingsLoadWorker
void SettingsLoadWorker()
{
    std::memset(g_buffer, 0, sizeof(g_buffer));
    // Give a running free-space query a moment to finish first (the console
    // waits for it with a timeout because both use the save utility).
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(2);
    while (g_spaceQueryRunning && std::chrono::steady_clock::now() < deadline)
        std::this_thread::sleep_for(std::chrono::milliseconds(10));

    g_step.folder = kSettingsDir;
    const bool ok = CheckSettingsLoadStatus(g_step.folder) && LoadFileStep(kSettingsFile);
    g_state = ok ? kSave_Success : kSave_Failed;
}

// @func 0x000B06A0 SettingsSaveWorker
void SettingsSaveWorker()
{
    g_step.folder = kSettingsDir;
    const bool ok = PrepareSettingsSave() && SaveFileStep(kSettingsFile);
    g_state = ok ? kSave_Success : kSave_Failed;
}

// @func 0x000B1F74 RequiredSpaceWorker
// The space a full set of saves still needs on top of the existing ones.
void RequiredSpaceWorker()
{
    g_spaceQueryRunning = true;
    g_requiredSpace = -1;
    MeasureSaveSizes();
    g_requiredSpace = ComputeRequiredSpace(ListSaveFolders());
    g_spaceQueryRunning = false;
}


// -- cross-save (cloud) ----------------------------------------------------------

// Cloud transfer state (console 0x00F9D1AC): same values as SaveResult.
std::atomic<int32_t> g_cloudState{ kSave_Idle };
// Connection steps before a transfer starts (console 0x00F9D1B4).
enum CloudConnectStep : int32_t {
    kCloud_Failed       = -1,  // report failure and reset
    kCloud_Start        = 0,   // open the network start dialog
    kCloud_DialogClosed = 1,   // the dialog finished: check its result
    kCloud_CheckSignIn  = 2,   // check the account is signed in
    kCloud_StartWorker  = 3,   // start the transfer thread
    kCloud_Waiting      = 4,   // dialog open or transfer running
};
std::atomic<int32_t> g_cloudConnect{ kCloud_Start };
std::atomic<bool> g_cloudBusy{ false };              // 0x00F9D1C4
int32_t g_cloudError = 0;                            // 0x00F9D1BC console error code

const char* const kCloudDir = "BCUS98247_CLOUD";
constexpr int kCloudTrophyCount = 50;

// The console stores the uploading account's online id (+0x0C) and a bit
// set of the trophies it had (+0xFC8, two words) inside the progress block.
// The port's progress block does not reserve those bytes, so the PC file
// carries them in a header in front of the block.
struct CloudHeader {
    char ownerId[0x14];
    uint32_t trophyBits[2];
};

// NOTE: the console uses the PSN online id of the signed-in user. The PC
// version has a single local profile.
const char* LocalOnlineId()
{
    return "local";
}

fs::path CloudFile()
{
    return SaveRoot() / kCloudDir / kGameFile;
}

// The console converts the progress block between its own big-endian layout
// and the Vita's little-endian one around every transfer (one swap per
// field, 0x000AF8E4). The PC block is stored in host order and the cloud
// file is written and read by the same build, so there is nothing to swap.
// ConvertCloudByteOrder (0x000AF8E4) is not needed on the PC, see docs/not_needed_on_pc.tsv.
void ConvertCloudByteOrder(void* /*block*/)
{
}

// System event listener registered while connecting: the network start
// dialog finishing moves the connection on to checking its result.
// @func 0x000B0D34 CloudSystemEvent
void CloudSystemEvent(uint32_t event, uint32_t /*param*/, void* /*userdata*/)
{
    constexpr uint32_t kNetStartDialogFinished = 0x802;
    if (event == kNetStartDialogFinished)
        g_cloudConnect = kCloud_DialogClosed;
}

void CloudFail(SaveFailReason reason, int32_t code)
{
    g_failReason = reason;
    g_cloudError = code;
    g_cloudConnect = kCloud_Failed;
}

// @func 0x000B0D4C CloudUploadWorker
// Stores the block with the owner's id and the trophies unlocked so far.
void CloudUploadWorker()
{
    CloudHeader header{};
    ape::StrCopyBounded(header.ownerId, LocalOnlineId(), sizeof(header.ownerId));
    if (const TrophyManager* trophies = TrophyManager::Instance()) {
        for (int i = 0; i < kCloudTrophyCount; ++i) {
            if (trophies->IsUnlocked(static_cast<uint32_t>(i)))
                header.trophyBits[i / 32] |= 1u << (i % 32);
        }
    }
    std::vector<uint8_t> file(sizeof(header) + kSaveGameSize);
    std::memcpy(file.data(), &header, sizeof(header));
    std::memcpy(file.data() + sizeof(header), g_buffer, kSaveGameSize);
    g_cloudState = WriteFile(CloudFile(), file.data(), file.size()) ? kSave_Success : kSave_Failed;
}

// @func 0x000B0FF8 CloudDownloadWorker
// Fetches the stored block; it is only accepted from the same account.
// Trophies the stored copy had but this profile lacks are unlocked.
void CloudDownloadWorker()
{
    std::vector<uint8_t> file(sizeof(CloudHeader) + kSaveGameSize);
    FILE* f = plat::OpenHostFile(plat::ToUtf8(CloudFile()), "rb");
    if (!f) {
        g_failReason = kSaveFail_NoCloudData;
        g_cloudState = kSave_Failed;
        return;
    }
    const bool complete = std::fread(file.data(), 1, file.size(), f) == file.size();
    std::fclose(f);

    CloudHeader header;
    std::memcpy(&header, file.data(), sizeof(header));
    header.ownerId[sizeof(header.ownerId) - 1] = '\0';
    if (!complete || std::strcmp(header.ownerId, LocalOnlineId()) != 0) {
        g_cloudState = kSave_Failed;
        return;
    }
    std::memcpy(g_buffer, file.data() + sizeof(header), kSaveGameSize);

    if (TrophyManager* trophies = TrophyManager::Instance()) {
        for (int i = 0; i < kCloudTrophyCount; ++i) {
            if ((header.trophyBits[i / 32] & (1u << (i % 32))) && !trophies->IsUnlocked(static_cast<uint32_t>(i)))
                trophies->RequestUnlock(i);
        }
    }
    g_cloudState = kSave_Success;
}

// Steps the connection a transfer needs: network start dialog, sign-in
// check, then the transfer thread. Called every poll while a transfer is busy.
// NOTE: the PC version has no network start dialog and its local profile is
// always signed in, so it goes straight to starting the worker.
// @func 0x000AF5FC CloudConnectStep
void CloudConnectStep(bool upload)
{
    switch (g_cloudConnect.load()) {
    case kCloud_Failed:
        g_cloudConnect = kCloud_Start;
        g_cloudState = kSave_Failed;
        break;
    case kCloud_Start:
        if (!plat::RegisterSystemCallback(3, CloudSystemEvent, nullptr)) {
            CloudFail(kSaveFail_NoData, 0);
            break;
        }
        g_cloudConnect = kCloud_CheckSignIn;
        break;
    case kCloud_DialogClosed:
        // The dialog cannot be cancelled on PC: carry on to the sign-in check.
        g_cloudConnect = kCloud_CheckSignIn;
        break;
    case kCloud_CheckSignIn:
        g_cloudConnect = kCloud_StartWorker;
        break;
    case kCloud_StartWorker:
        RunWorker(upload ? CloudUploadWorker : CloudDownloadWorker);
        g_cloudConnect = kCloud_Waiting;
        break;
    default:
        break;
    }
}

// Starts a transfer: clears the connection state and marks it busy.
void BeginCloudTransfer()
{
    g_cloudConnect = kCloud_Start;
    g_failReason = kSaveFail_None;
    g_cloudState = kSave_Busy;
    g_cloudBusy = true;
}

} // namespace

// @func 0x000AFE94 CloudUploadSave
int32_t CloudUploadSave(const void* data, size_t size)
{
    if (!SaveSystemAvailable())
        return kSave_Failed;
    const int32_t state = g_cloudState.load();
    switch (state) {
    case kSave_Idle:
        BeginCloudTransfer();
        g_saveInProgress = true;
        std::memcpy(g_buffer, data, size < kSaveGameSize ? size : kSaveGameSize);
        ConvertCloudByteOrder(g_buffer);
        CloudConnectStep(true);
        return kSave_Busy;
    case kSave_Busy:
        CloudConnectStep(true);
        return kSave_Busy;
    case kSave_Success:
    case kSave_Failed:
        g_cloudState = kSave_Idle;
        g_cloudBusy = false;
        g_saveInProgress = false;
        return state;
    default:
        return state;
    }
}

// @func 0x000AFFD0 CloudDownloadSave
int32_t CloudDownloadSave(void* out, size_t size)
{
    if (!SaveSystemAvailable())
        return kSave_Failed;
    const int32_t state = g_cloudState.load();
    switch (state) {
    case kSave_Idle:
        BeginCloudTransfer();
        CloudConnectStep(false);
        return kSave_Busy;
    case kSave_Busy:
        CloudConnectStep(false);
        return kSave_Busy;
    case kSave_Success:
        ConvertCloudByteOrder(g_buffer);
        std::memcpy(out, g_buffer, size < kSaveGameSize ? size : kSaveGameSize);
        g_cloudBusy = false;
        g_cloudState = kSave_Idle;
        return kSave_Success;
    case kSave_Failed:
        g_cloudState = kSave_Idle;
        g_cloudBusy = false;
        return kSave_Failed;
    default:
        return state;
    }
}

namespace {
} // namespace

// @func 0x000AED78 SaveGameToList
int32_t SaveGameToList(const void* data, size_t size)
{
    const int32_t state = g_state.load();
    if (state == kSave_Idle && !data)
        return kSave_Failed;
    if (state == kSave_Success || state == kSave_Failed)
        g_saveInProgress = false;
    return PollOperation([&] {
        g_saveInProgress = true;
        std::memcpy(g_buffer, data, size < kSaveGameSize ? size : kSaveGameSize);
        BuildSaveDescription(static_cast<const PlayerProgress*>(data));
        RunWorker(ListSaveWorker);
    });
}

// @func 0x000AEEC0 LoadGameFromList
int32_t LoadGameFromList(void* out)
{
    int32_t result = kSave_Busy;
    if (ChooseSave("Load this saved game?", 2, result))
        return result;
    const int32_t state = g_state.load();
    if (state == kSave_Success)
        std::memcpy(out, g_buffer, kSaveGameSize);
    return PollOperation([] {
        g_failReason = kSaveFail_None;
        RunWorker(ListLoadWorker);
    });
}

// @func 0x000AEF98 AutoSaveGame
int32_t AutoSaveGame(const void* data, size_t size)
{
    const int32_t state = g_state.load();
    if (state == kSave_Idle && !data)
        return kSave_Failed;
    if (state == kSave_Success || state == kSave_Failed)
        g_saveInProgress = false;
    return PollOperation([&] {
        g_saveInProgress = true;
        std::memcpy(g_buffer, data, size < kSaveGameSize ? size : kSaveGameSize);
        BuildSaveDescription(static_cast<const PlayerProgress*>(data));
        RunWorker(AutoSaveWorker);
    });
}

// @func 0x000AF0E4 DeleteGame
int32_t DeleteGame()
{
    int32_t result = kSave_Busy;
    if (ChooseSave("Delete this saved game?", 1, result))
        return result;
    return PollOperation([] {
        g_savedThisSession = false;
        RunWorker(DeleteWorker);
    });
}

// @func 0x000AF1A8 ContinueGame
int32_t ContinueGame(void* out)
{
    if (g_state.load() == kSave_Success)
        std::memcpy(out, g_buffer, kSaveGameSize);
    return PollOperation([] {
        g_failReason = kSaveFail_None;
        RunWorker(ContinueWorker);
    });
}

// @func 0x000AF274 ContinueSaveAvailable
bool ContinueSaveAvailable()
{
    return false;
}

// @func 0x000AF27C RequiredSpace
int32_t RequiredSpace()
{
    if (g_requiredSpace == -2) {
        g_requiredSpace = -1;
        RunWorker(RequiredSpaceWorker);
    }
    return g_requiredSpace;
}

// @func 0x000AF2E8 SaveSettings
int32_t SaveSettings(const void* data)
{
    const int32_t state = g_state.load();
    if (state == kSave_Success || state == kSave_Failed)
        g_saveInProgress = false;
    return PollOperation([&] {
        g_failReason = kSaveFail_None;
        g_saveInProgress = true;
        std::memcpy(g_buffer, data, kSettingsSize);
        const ape::StringTable* strings = ape::GetGuiStringTable();
        ape::StrCopyBounded(g_title,
                            strings ? strings->Find("SYSTEM_GAMENAME", "Sly Cooper Thieves in Time", false)
                                    : "[Missing Title String]",
                            sizeof(g_title));
        ape::StrCopyBounded(g_subtitle,
                            strings ? strings->Find("SYSTEM_SETTINGS", "Game Settings", false)
                                    : "[Missing Subtitle String]",
                            sizeof(g_subtitle));
        ape::StrCopyBounded(g_details,
                            strings ? strings->Find("SYSTEM_SETTINGSINFO", "Player configuration and preferences.",
                                                    false)
                                    : "[Missing Details String]",
                            sizeof(g_details));
        RunWorker(SettingsSaveWorker);
    });
}

// @func 0x000AF530 LoadSettings
int32_t LoadSettings(void* out)
{
    if (g_state.load() == kSave_Success)
        std::memcpy(out, g_buffer, kSettingsSize);
    return PollOperation([] {
        // NOTE: the console keeps the previous operation's reason here.
        g_failReason = kSaveFail_None;
        RunWorker(SettingsLoadWorker);
    });
}

void StartNewSaveSlot()
{
    if (g_state.load() != kSave_Busy)
        g_currentFolder[0] = '\0';
}

void WaitForSaveWorker()
{
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    while ((g_state == kSave_Busy || g_cloudState == kSave_Busy) && std::chrono::steady_clock::now() < deadline)
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
}

SaveFailReason GetLastSaveFailReason() { return g_failReason; }
bool IsSaveInProgress() { return g_saveInProgress; }
bool IsCloudTransferBusy() { return g_cloudBusy; }
int32_t SaveSystemState() { return g_state.load(); }
bool HasSavedThisSession() { return g_savedThisSession; }
const char* GetCurrentSaveFolder() { return g_currentFolder; }

} // namespace sly

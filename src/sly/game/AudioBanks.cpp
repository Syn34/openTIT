// openTIT - Sound bank files: the IFF chunks that load a bank image into the
// sound library and describe its sounds (distance model, music states), and
// freeing banks again (0x00440CD8-0x004415D8, 0x0044E4A8-0x0044F6A8,
// 0x00446EE4, 0x00449244).
#include "sly/game/AudioSystem.h"

#include "sly/game/AudioTuning.h"
#include "sly/game/IffChunkHandlers.h"

#include "ape/core/ApeString.h"
#include "ape/file/ApeFile.h"
#include "ape/sys/ApeIff.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <vector>

namespace sly {
namespace audio {

using ape::iff::IffReader;
using ape::iff::MakeId;

namespace {

constexpr uint32_t kDefaultParamsHash = 0x86DF6221u;   // "Default"
constexpr int kVoiceGroups = 31;

// Bank being loaded (0x00F65B38), its name hash (0x010AC8E0) and name
// (0x00F65B34).
SoundBankDefs* g_loadingBank = nullptr;
uint32_t g_loadingBankHash = 0;
const char* g_loadingBankName = nullptr;

void ClearLoadingState()
{
    g_loadingBankHash = 0;
    g_loadingBankName = nullptr;
    g_loadingBank = nullptr;
}

} // namespace

void ClearSoundBankLoadingState()
{
    ClearLoadingState();
}

namespace {

SoundBankDefs* NewBank(const char* name)
{
    auto* bank = new SoundBankDefs();
    ape::StrNCopy(bank->name, name ? name : "", sizeof(bank->name));
    bank->name[sizeof(bank->name) - 1] = '\0';
    return bank;
}

// Parameters sounds without their own record start from: the bank's
// "Default" record, else these (0x010AFAD0, set up by the audio start-up).
const SoundDef& BuiltInDefaultParams()
{
    static const SoundDef s_defaults = [] {
        SoundDef def;
        def.nameHash = kDefaultParamsHash;
        def.minDistance = 40.0f;
        def.maxDistance = 60.0f;
        def.minLowPass = g_audioGlobalLpfMaxFrequency;
        def.distanceStep = 1.0f;
        def.cullDistance = 60.0f;
        for (int i = 0; i < 3; ++i) {
            def.boxMin[i] = 20.0f;
            def.boxMax[i] = 20.0f;
        }
        return def;
    }();
    return s_defaults;
}

float Length(const float v[3])
{
    return std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
}

// Record of a freshly allocated sound (0x00441178): no distance falloff.
SoundDef* NewSoundParams()
{
    auto* def = new SoundDef();
    def->minDistance = 0.0f;
    def->maxDistance = 0.0f;
    def->distanceStep = 0.0f;
    def->soundIndex = -1;
    def->cullDistance = std::max(std::max(Length(def->boxMin), Length(def->boxMax)), 1.0f);
    return def;
}

// "Audio.DefaultGroupPriorities.*" / "Audio.GroupTimeScale.*" of the 31
// voice groups (0x010B0180 / 0x010B0104): SFX, Music, Dialog, User01..28.
struct GroupTuning {
    ape::TuningInt* priority[kVoiceGroups] = {};
    ape::TuningBool* timeScale[kVoiceGroups] = {};
    GroupTuning()
    {
        static const char* const kNames[3] = { "SFX", "Music", "Dialog" };
        static const int32_t kPriorities[3] = { 0, 1, 1 };
        static const bool kTimeScaled[3] = { true, false, false };
        for (int g = 0; g < kVoiceGroups; ++g) {
            const bool named = g < 3;
            const char* scaleName = named ? ape::TempFormat("Audio.GroupTimeScale.%s", kNames[g])
                                          : ape::TempFormat("Audio.GroupTimeScale.User%02d", g - 2);
            timeScale[g] = new ape::TuningBool(scaleName, named ? kTimeScaled[g] : true);
            const char* priorityName = named ? ape::TempFormat("Audio.DefaultGroupPriorities.%s", kNames[g])
                                             : ape::TempFormat("Audio.DefaultGroupPriorities.User%02d", g - 2);
            priority[g] = new ape::TuningInt(priorityName, named ? kPriorities[g] : 0);
        }
    }
};

GroupTuning& Groups()
{
    static GroupTuning s_groups;
    return s_groups;
}

} // namespace

int32_t DefaultGroupPriority(int group)
{
    return (group >= 0 && group < kVoiceGroups) ? Groups().priority[group]->Get() : 0;
}

bool GroupTimeScaled(int group)
{
    return (group >= 0 && group < kVoiceGroups) && Groups().timeScale[group]->Get();
}

void ReadSoundParamsRecord(SoundDef* out, IffReader* reader, int version);
void ReadSoundParamsList(std::vector<std::pair<uint32_t, SoundDef*>>& out, IffReader* reader);
void ReadMusicStateList(std::vector<std::pair<uint32_t, MusicStateTable*>>& out, IffReader* reader);
void ReadVoiceOverList(std::vector<std::pair<uint32_t, char*>>& out, IffReader* reader);

// @func 0x00440CD8 ReadSoundParamsRecord
// One sound parameter record of a bank's SPMD chunk, in the layout of bank
// format 'version'. The distances are scaled by "Audio.Optimization.
// CullDistScalar"; the cull distance is the largest extent of the falloff,
// stretched by the reverb ratio when that exceeds 1.
void ReadSoundParamsRecord(SoundDef* out, IffReader* reader, int version)
{
    uint32_t nameHash = 0;
    float innerRadius = 0.0f, outerRadius = 0.0f;
    float dryExponent = 1.0f, wetRatio = 1.0f, wetExponent = 1.0f;
    float minLowPass = 23999.0f, lowPassExponent = 1.0f, distanceStep = 1.0f;
    float boxMin[3] = {}, boxMax[3] = {};
    uint8_t restrictToZone = 0, debug = 0, excludeFromHighPass = 0, fadeCurve = 0;

    reader->ReadU32(&nameHash);
    if (version < 6) {
        uint8_t name[32];   // older banks store the name as well
        for (uint8_t& c : name)
            reader->ReadU8(&c);
    }
    if (version < 3) {
        float volume;
        reader->ReadFloat(&volume);
    }
    reader->ReadFloat(&innerRadius);
    reader->ReadFloat(&outerRadius);
    reader->ReadVec3(boxMin);
    reader->ReadVec3(boxMax);
    if (version < 2) {
        float duckingVolume;
        reader->ReadFloat(&duckingVolume);
    }
    reader->ReadU8(&restrictToZone);
    reader->ReadU8(&debug);
    if (version >= 1)
        reader->ReadU8(&fadeCurve);
    if (version >= 4) {
        reader->ReadFloat(&outerRadius);
        reader->ReadFloat(&dryExponent);
        reader->ReadFloat(&wetRatio);
        reader->ReadFloat(&wetExponent);
        reader->ReadFloat(&minLowPass);
        reader->ReadFloat(&lowPassExponent);
        reader->ReadU8(&excludeFromHighPass);
        reader->ReadFloat(&distanceStep);
    } else {
        // Older banks pick one exponent for both curves from a preset.
        if (fadeCurve == 1)
            dryExponent = 2.0f;
        else if (fadeCurve == 2)
            dryExponent = 0.5f;
        wetExponent = dryExponent;
    }
    if (!out)
        return;

    const float scale = g_audioCullDistScalar;
    out->nameHash = nameHash;
    out->dryExponent = dryExponent;
    out->wetRange = version >= 5 ? wetRatio : 1.0f;
    out->wetExponent = wetExponent;
    out->minLowPass = minLowPass;
    out->lowPassExponent = lowPassExponent;
    for (int i = 0; i < 3; ++i) {
        out->boxMin[i] = boxMin[i] * scale;
        out->boxMax[i] = boxMax[i] * scale;
    }
    out->distanceStep = distanceStep;
    out->zoned = restrictToZone != 0;
    out->debug = debug != 0;
    out->excludeFromHighPass = excludeFromHighPass != 0;
    out->maxDistance = outerRadius * scale;
    out->minDistance = innerRadius * scale;
    float extent = std::max(Length(out->boxMin), Length(out->boxMax));
    extent = std::max(extent, out->maxDistance);
    out->cullDistance = out->wetRange > 1.0f ? extent * out->wetRange : extent;
}

// @func 0x00441178 ReadSoundParamsList
void ReadSoundParamsList(std::vector<std::pair<uint32_t, SoundDef*>>& out, IffReader* reader)
{
    uint32_t count = 0;
    reader->ReadU32(&count);
    for (uint32_t i = 0; i < count; ++i) {
        SoundDef* def = NewSoundParams();
        ReadSoundParamsRecord(def, reader, static_cast<int>(AudioBankVersion()));
        out.emplace_back(def->nameHash, def);
    }
}

// @func 0x004413A4 ReadMusicStateList
void ReadMusicStateList(std::vector<std::pair<uint32_t, MusicStateTable*>>& out, IffReader* reader)
{
    uint32_t count = 0;
    reader->ReadU32(&count);
    for (uint32_t i = 0; i < count; ++i) {
        auto* table = new MusicStateTable();
        uint32_t soundHash = 0;
        reader->ReadU32(&soundHash);
        for (auto& state : table->rows) {
            for (MusicStateTable::Row& row : state) {
                for (MusicStateTable::Step& step : row.registers) {
                    uint8_t target = 0;
                    reader->ReadU8(&target);
                    reader->ReadFloat(&step.fadeDuration);
                    step.target = static_cast<int8_t>(target);
                }
            }
        }
        out.emplace_back(soundHash, table);
    }
}

// @func 0x004415D8 ReadVoiceOverList
// Voice-over file names by sound: "<VO stream root>/<name>".
void ReadVoiceOverList(std::vector<std::pair<uint32_t, char*>>& out, IffReader* reader)
{
    uint32_t count = 0;
    reader->ReadU32(&count);
    for (uint32_t i = 0; i < count; ++i) {
        char* path = new char[0x101]();
        uint32_t soundHash = 0;
        reader->ReadU32(&soundHash);
        uint8_t length = 0;
        reader->ReadU8(&length);
        char name[0x100];
        for (int c = 0; c < length; ++c)
            reader->ReadU8(reinterpret_cast<uint8_t*>(&name[c]));
        if (AudioEnabled()) {
            name[length] = '\0';
            ape::StrNCopy(path, ape::TempFormat("%s/%s", Backend().StreamRoot(2), name), 0x100);
        }
        out.emplace_back(soundHash, path);
    }
}

namespace {

// @func 0x0044E4A8 SoundBankHeaderChunk
// SBKH: the bank's name (hashed) and file path. A bank that is not loaded
// yet gets its record.
int SoundBankHeaderChunk(IffReader* reader, void*)
{
    static char s_name[0x20 + 1];
    static char s_path[0x40 + 1];
    uint8_t unused = 0;
    reader->ReadU8(&unused);
    for (int i = 0; i < 0x20; ++i)
        reader->ReadU8(reinterpret_cast<uint8_t*>(&s_name[i]));
    for (int i = 0; i < 0x40; ++i)
        reader->ReadU8(reinterpret_cast<uint8_t*>(&s_path[i]));
    g_loadingBankHash = ape::HashNameNoCase(s_name);
    g_loadingBankName = s_path;
    if (!FindSoundBank(g_loadingBankHash))
        g_loadingBank = NewBank(g_loadingBankName);
    return 1;
}

// @func 0x0044E784 SoundBankDataChunk
// SBKD: parses the bank's chunks; a bank whose image loaded is registered,
// otherwise its record is dropped.
int SoundBankDataChunk(IffReader* reader, void*)
{
    const uint32_t size = reader->GetChunkSize();
    if (size != 0) {
        reader->ParseChunks(nullptr);
        if (SoundBankDefs* bank = g_loadingBank) {
            if (bank->bankData)
                RegisterSoundBank(g_loadingBankHash, bank);
            else
                delete bank;
        }
    }
    ClearLoadingState();
    return size != 0;
}

// @func 0x0044E984 SoundListChunk
// SBXF: one record per sound of the loaded library bank. Sounds without a
// parameter record get a copy of the bank's "Default" record; the stream
// count, priority (else the group's default priority), looping and voice
// group come from the library.
int SoundListChunk(IffReader* reader, void*)
{
    reader->ParseChunks(nullptr);
    SoundBankDefs* bank = g_loadingBank;
    if (!bank || bank->libraryBank == 0)
        return 1;
    const uint32_t library = bank->libraryBank;
    const int count = Backend().BankSoundCount(library);
    auto found = bank->defs.find(kDefaultParamsHash);
    const SoundDef& defaults = found != bank->defs.end() && found->second ? *found->second
                                                                         : BuiltInDefaultParams();
    for (int index = 0; index < count; ++index) {
        char name[0x80];
        if (!Backend().BankSoundName(library, index, name, sizeof(name)))
            continue;
        const uint32_t hash = ape::HashNameNoCase(name);
        SoundDef*& def = bank->defs[hash];
        if (!def) {
            def = new SoundDef(defaults);
            def->bank = bank;
            def->nameHash = hash;
        }
        def->soundIndex = static_cast<int16_t>(index);
        int streams = 0, priority = 0;
        if (Backend().BankSoundInfo(library, index, &streams, &priority)) {
            if (streams > 0)
                def->variantCount = streams;
            def->priority = priority;
        }
        if (def->variantCount == 0)
            def->variantCount = Backend().BankSoundStreams(library, index);
        def->persistent = Backend().BankSoundLoops(library, index);
        if (def->priority == 0)
            def->priority = DefaultGroupPriority(Backend().BankSoundGroup(library, index));
        def->category = static_cast<SoundCategory>(Backend().BankSoundGroup(library, index));
    }
    return 1;
}

// @func 0x0044ED98 SoundBankImageChunk
// SBXD: the library bank image, read into the audio heap and handed to the
// sound library. Images of banks that are not being loaded are dropped.
int SoundBankImageChunk(IffReader* reader, void*)
{
    const uint32_t size = reader->GetChunkSize();
    if (size == 0)
        return 0;
    void* data = AudioHeapAlloc(size);
    if (!data)
        return 0;
    reader->Read(data, size);
    SoundBankDefs* bank = g_loadingBank;
    if (!bank || bank->libraryBank != 0) {
        AudioHeapFree(data);
        return 1;
    }
    if (AudioEnabled()) {
        if (const uint32_t library = Backend().LoadBank(data)) {
            bank->bankData = data;
            bank->libraryBank = library;
            return 1;
        }
    }
    AudioHeapFree(data);
    // NOTE: with audio on the console reports "snd_BankLoadFromMemEx failed".
    return 0;
}

// @func 0x0044F0C0 SoundParamsChunk
// SPMD: the sound parameter records join the bank (records read while no
// bank is loading are leaked, as on the console).
int SoundParamsChunk(IffReader* reader, void*)
{
    std::vector<std::pair<uint32_t, SoundDef*>> records;
    records.reserve(0x20);
    ReadSoundParamsList(records, reader);
    if (SoundBankDefs* bank = g_loadingBank) {
        for (auto& [hash, def] : records) {
            bank->defs.emplace(hash, def);   // NOTE: the console keeps duplicates
            def->bank = bank;
        }
        ResetAudioBankVersion();
    }
    return 1;
}

// @func 0x0044F3BC MusicStatesChunk
int MusicStatesChunk(IffReader* reader, void*)
{
    std::vector<std::pair<uint32_t, MusicStateTable*>> tables;
    tables.reserve(0x20);
    ReadMusicStateList(tables, reader);
    if (SoundBankDefs* bank = g_loadingBank) {
        for (auto& [hash, table] : tables)
            bank->musicStates.emplace(hash, table);
    }
    return 1;
}

// @func 0x0044F6A8 VoiceOverChunk
// SVOD: the voice-over names are read and discarded.
int VoiceOverChunk(IffReader* reader, void*)
{
    std::vector<std::pair<uint32_t, char*>> names;
    names.reserve(0x20);
    ReadVoiceOverList(names, reader);
    for (auto& entry : names)
        delete[] entry.second;
    return 1;
}

int ContainerChunk(IffReader* reader, void*) { return ParseAudioContainerChunk(reader); }
int SkipA(IffReader* reader, void*) { return SkipVersionChunkA(reader); }
int SkipB(IffReader* reader, void*) { return SkipVersionChunkB(reader); }
int SkipC(IffReader* reader, void*) { return SkipVersionChunkC(reader); }
int VersionChunk(IffReader* reader, void*) { return AudioBankVersionChunk(reader); }

} // namespace

void RegisterSoundBankChunks()
{
    using ape::iff::RegisterChunkHandler;
    RegisterChunkHandler(MakeId('S', 'B', 'K', 'F'), ContainerChunk, 0, nullptr, 0);
    RegisterChunkHandler(MakeId('S', 'B', 'K', 'H'), SoundBankHeaderChunk, 0, nullptr, 0);
    RegisterChunkHandler(MakeId('S', 'B', 'K', 'D'), SoundBankDataChunk, 0, nullptr, 0);
    RegisterChunkHandler(MakeId('S', 'B', 'X', 'F'), SoundListChunk, 0, nullptr, 0);
    RegisterChunkHandler(MakeId('S', 'B', 'X', 'H'), SkipA, 0, nullptr, 0);
    RegisterChunkHandler(MakeId('S', 'B', 'X', 'D'), SoundBankImageChunk, 0, nullptr, 0);
    RegisterChunkHandler(MakeId('S', 'P', 'M', 'H'), VersionChunk, 0, nullptr, 0);
    RegisterChunkHandler(MakeId('S', 'P', 'M', 'D'), SoundParamsChunk, 0, nullptr, 0);
    RegisterChunkHandler(MakeId('S', 'N', 'E', 'H'), SkipB, 0, nullptr, 0);
    RegisterChunkHandler(MakeId('S', 'N', 'E', 'D'), MusicStatesChunk, 0, nullptr, 0);
    RegisterChunkHandler(MakeId('S', 'V', 'O', 'H'), SkipC, 0, nullptr, 0);
    RegisterChunkHandler(MakeId('S', 'V', 'O', 'D'), VoiceOverChunk, 0, nullptr, 0);
}

// @func 0x00446EE4 LoadSoundBankFile
bool LoadSoundBankFile(uint32_t bankHash, const char* name, void* data, uint32_t size, bool makeDefault)
{
    g_loadingBank = nullptr;
    g_loadingBankName = name;
    g_loadingBankHash = bankHash;
    const SoundBankDefs* existing = (DefaultSoundBank() && bankHash == DefaultSoundBankHash())
                                        ? DefaultSoundBank()
                                        : FindSoundBank(bankHash);
    if (!existing) {
        SoundBankDefs* bank = NewBank(name);
        bank->loaded = true;
        g_loadingBank = bank;
        if (ape::file::File* file = ape::file::CreateMemoryFile(data, size, name)) {
            IffReader reader;
            reader.Init();
            reader.Parse(file, nullptr);
            file->Close();
            reader.Destroy();
        }
        bank = g_loadingBank;
        if (bank && bank->libraryBank != 0) {
            if (makeDefault)
                SetDefaultSoundBank(DefaultSoundBankHash(), bank);
            else
                RegisterSoundBank(g_loadingBankHash, bank);
            ClearLoadingState();
            return true;
        }
        // NOTE: the console frees only the record's tables here; records
        // read into it are leaked.
        delete bank;
    }
    ClearLoadingState();
    return false;
}

// @func 0x0044D9E0 LoadSoundBankFromPath
// A bank loaded straight from a library bank file (no IFF wrapper).
SoundBankDefs* LoadSoundBankFromPath(const char* path)
{
    SoundBankDefs* bank = NewBank(nullptr);
    bank->bankData = ape::file::LoadFile(path, nullptr);
    bank->imageFromFile = true;
    bank->libraryBank = Backend().LoadBank(bank->bankData);
    return bank;
}

// @func 0x0044BD4C LoadSoundBank
bool LoadSoundBank(uint32_t bankHash, const char* name, void* data, uint32_t size)
{
    return LoadSoundBankFile(bankHash, name, data, size, false);
}

// @func 0x00449244 FreeSoundBank
void FreeSoundBank(SoundBankDefs* bank)
{
    if (!bank)
        return;
    for (auto& entry : bank->defs)
        delete entry.second;
    bank->defs.clear();
    for (auto& entry : bank->musicStates)
        delete entry.second;
    bank->musicStates.clear();
    Backend().UnloadBank(bank->libraryBank);
    if (bank->imageFromFile)
        ape::file::FreeFileData(bank->bankData);
    else
        AudioHeapFree(bank->bankData);
    bank->bankData = nullptr;
    delete bank;
}

} // namespace audio
} // namespace sly

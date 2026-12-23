// openTIT - Multistate music: the music voice's three registers follow the
// game's tension (calm, "sneak", "excite") through the sound's music state
// table, and queued music replaces the current one (0x0044A3D4, 0x0044A970)
// - plus the level audio resets that put it back to the calm state
// (0x0044A0C0, 0x004495D8).
#include "sly/game/AudioSystem.h"
#include "ape/core/ApeString.h"
#include "sly/game/AudioVoices.h"

#include "sly/game/AudioTuning.h"
#include "sly/game/SlyGame.h"
#include "sly/game/SoundZones.h"

#include "sly/entity/Entity.h"
#include "sly/levels/ai/AIController.h"

#include "ape/tuning/ApeTuning.h"

#include <algorithm>
#include <cmath>

namespace sly {
namespace audio {

// "Audio.MultistateMusic.*" (static initialiser 0x00450748).
ape::TuningFloat g_musicSneakIncrement("Audio.MultistateMusic.SneakStateValueIncrement", 100.0f);
ape::TuningFloat g_musicSneakDecay("Audio.MultistateMusic.SneakStateValueDecay", 20.0f);
ape::TuningFloat g_musicSneakOn("Audio.MultistateMusic.SneakStateTurnOnThreshold", 65.0f);
ape::TuningFloat g_musicSneakOff("Audio.MultistateMusic.SneakStateTurnOffThreshold", 35.0f);
ape::TuningFloat g_musicExciteIncrement("Audio.MultistateMusic.ExciteStateValueIncrement", 100.0f);
ape::TuningFloat g_musicExciteDecay("Audio.MultistateMusic.ExciteStateValueDecay", 20.0f);
ape::TuningFloat g_musicExciteOn("Audio.MultistateMusic.ExciteStateTurnOnThreshold", 65.0f);
ape::TuningFloat g_musicExciteOff("Audio.MultistateMusic.ExciteStateTurnOffThreshold", 35.0f);

namespace {

enum MusicState : int32_t {
    kMusic_Calm = 0,
    kMusic_Sneak = 1,
    kMusic_Excite = 2,
};

constexpr int kRegisters = 3;
constexpr uint32_t kDefaultTableHash = ape::NameHash("Default");
constexpr int kMaxStreamsToSwitch = 4;

// Built-in table (0x00AE43D8): every change sets the registers to 127.
const MusicStateTable& DefaultMusicTable()
{
    static const MusicStateTable s_table = [] {
        MusicStateTable table;
        for (auto& from : table.rows)
            for (MusicStateTable::Row& row : from) {
                row.registers[0] = { 127, 0.0f };
                row.registers[1] = { 127, 0.0f };
                row.registers[2] = { 127, 1.0f };
                row.pad = 0x01000000;
            }
        return table;
    }();
    return s_table;
}

MusicStateTable g_table = DefaultMusicTable();   // 0x010AF0C0
int32_t g_state = kMusic_Calm;                    // 0x010AF098
bool g_statesEnabled = false;                     // 0x010AF1BC
// Tension levels 0..100 (0x010AF08C): [0] stays 100, [1] sneak, [2] excite.
float g_levels[3] = { 100.0f, 0.0f, 0.0f };
float g_startDelay = 0.0f;                        // 0x010AFEAC
bool g_waitForStreams = false;                    // 0x010AFEAA

void MoveRegister(MusicRegister& reg, const MusicStateTable::Step& step)
{
    reg.target = static_cast<float>(step.target);
    if (std::fabs(step.fadeDuration) < 1e-5f || step.fadeDuration <= 0.0f) {
        reg.current = reg.target;
        reg.rate = 0.0f;
    } else {
        reg.rate = (reg.target - reg.current) / step.fadeDuration;
    }
}

// Calm state with the registers at the table's calm values.
void ResetMusicState()
{
    g_state = kMusic_Calm;
    MusicRegister* regs = MusicRegisters();
    for (int i = 0; i < kRegisters; ++i) {
        regs[i].rate = 0.0f;
        regs[i].current = regs[i].target = static_cast<float>(g_table.rows[0][0].registers[i].target);
    }
    g_statesEnabled = true;
    g_levels[0] = 100.0f;
    g_levels[1] = 0.0f;
    g_levels[2] = 0.0f;
}

const MusicStateTable& TableFor(const SoundDef* def)
{
    if (def && def->bank) {
        const auto& tables = def->bank->musicStates;
        auto it = tables.find(def->nameHash);
        if (it == tables.end() || !it->second)
            it = tables.find(kDefaultTableHash);
        if (it != tables.end() && it->second)
            return *it->second;
    }
    return DefaultMusicTable();
}

int32_t NextState(int32_t state)
{
    const float sneak = g_levels[1];
    const float excite = g_levels[2];
    if (state != kMusic_Excite) {
        if (excite >= g_musicExciteOn)
            return kMusic_Excite;
    } else if (excite > g_musicExciteOff) {
        return kMusic_Excite;
    } else {
        state = kMusic_Calm;
    }
    if (state == kMusic_Sneak)
        return sneak <= g_musicSneakOff ? kMusic_Calm : kMusic_Sneak;
    return sneak >= g_musicSneakOn ? kMusic_Sneak : kMusic_Calm;
}

} // namespace

void SetMusicStatesEnabled(bool enabled) { g_statesEnabled = enabled; }

void ResetMusicSwitch()
{
    g_waitForStreams = false;
    g_startDelay = 0.0f;
}

// @func 0x0044A3D4 StartPendingMusic
// The queued music becomes the current music: its state table is loaded,
// the registers start at the calm values and the voice starts with them.
void StartPendingMusic()
{
    SoundName* name = TakePendingMusic();
    const SoundDef* def = name ? name->def : nullptr;
    g_table = TableFor(def);
    ResetMusicState();

    SoundParams params;
    const MusicRegister* regs = MusicRegisters();
    for (int i = 0; i < kRegisters; ++i) {
        params.registers[i] = static_cast<int8_t>(static_cast<int>(regs[i].current));
        params.flags |= kPlay_Register0 << i;
    }
    const VoiceId voice = (name && def) ? StartVoice(name->def, &params) : 0;
    SetMusicVoice(voice, name);
    SoundNameRelease(name);   // the music keeps the queue's reference
    SetRequestBusA(params, nullptr);
    SetRequestBusB(params, nullptr);
}

// @func 0x0044A970 UpdateMusic
// The levels rise while their condition holds (sneak: the player
// sneaks; excite: the AI is alerted) and fall otherwise; crossing the
// thresholds changes state and starts the table's register fades. Queued
// music waits until the current music no longer streams more than four
// streams, then replaces it.
void UpdateMusic(float dt)
{
    if (g_statesEnabled) {
        const entity::Entity* player = g_game ? g_game->PlayerCharacter(0) : nullptr;
        const levels::ai::AIManager* ai = levels::ai::GetAIManager();
        const bool raised[3] = { true, player && (player->classBits & entity::kClass_Sneaking),
                                 ai && ai->alert };
        const float increment[3] = { 0.0f, g_musicSneakIncrement, g_musicExciteIncrement };
        const float decay[3] = { 0.0f, g_musicSneakDecay, g_musicExciteDecay };
        for (int i = 1; i < 3; ++i) {
            if (raised[i])
                g_levels[i] = std::min(g_levels[i] + increment[i] * dt, 100.0f);
            else
                g_levels[i] = std::max(g_levels[i] - decay[i] * dt, 0.0f);
        }
        const int32_t next = NextState(g_state);
        if (next != g_state) {
            const MusicStateTable::Row& row = g_table.rows[g_state][next];
            MusicRegister* regs = MusicRegisters();
            for (int i = 0; i < kRegisters; ++i)
                MoveRegister(regs[i], row.registers[i]);
            g_state = next;
        }
    }

    MusicRegister* regs = MusicRegisters();
    for (int i = 0; i < kRegisters; ++i) {
        MusicRegister& reg = regs[i];
        if (std::fabs(reg.current - reg.target) < 1e-5f)
            continue;
        const float moved = reg.current + reg.rate * dt;
        reg.current = reg.current < reg.target ? std::min(moved, reg.target) : std::max(moved, reg.target);
    }
    for (int i = 0; i < kRegisters; ++i)
        SetVoiceRegister(MusicVoice(), i + 1, static_cast<int8_t>(static_cast<int>(regs[i].current)));

    SoundName* pending = PendingMusic();
    if (!pending)
        return;
    if (g_startDelay > 0.0f) {
        g_startDelay -= dt;
        if (g_startDelay <= 0.0f) {
            StartPendingMusic();
            g_startDelay = 0.0f;
        }
        return;
    }
    if (g_waitForStreams) {
        if (!IsVoiceValid(MusicVoice())) {
            g_startDelay = 0.1f;
            g_waitForStreams = false;
        }
        return;
    }
    if (!PendingMusicRestarts() && SoundNameDef(MusicName()) == pending->def) {
        DropPendingMusic();
        return;
    }
    if (const Voice* voice = AudioEnabled() ? Voices().Find(MusicVoice()) : nullptr) {
        int streams = 0;
        const int count = Backend().SubVoiceCount(voice->handle);
        for (int i = 0; i < count; ++i) {
            if (const uint32_t sub = Backend().SubVoice(voice->handle, i)) {
                streams += Backend().SubVoiceStreams(sub);
                if (streams > kMaxStreamsToSwitch) {
                    g_waitForStreams = true;
                    break;
                }
            }
        }
    }
    StopVoice(MusicVoice(), PendingMusicReleasesCurrent());
    if (!g_waitForStreams)
        StartPendingMusic();
}

// @func 0x0044A0C0 ResetLevelAudio
// Between levels: sounds of other banks stop, sound zones, reverb and mix
// states are cleared and the music returns to its calm state.
void ResetLevelAudio()
{
    StopForeignSounds();
    ClearActiveSoundZones();
    UpdateReverbZones(0.0f);
    ClearMixStates();
    if (AudioEnabled())
        RecomputeMix(0.0f);
    ResetMusicState();
}

// @func 0x004495D8 ShutdownLevelAudio
// Like ResetLevelAudio, and the registered banks and the sized audio heap
// are freed.
void ShutdownLevelAudio()
{
    if (!AudioEnabled())
        return;
    StopForeignSounds();
    ClearTrackedVoices();
    ClearActiveSoundZones();
    UpdateReverbZones(0.0f);
    ClearMixStates();
    RecomputeMix(0.0f);
    for (SoundBankDefs* bank : RegisteredSoundBanks())
        FreeSoundBank(bank);
    ClearSoundBankRegistry();
    ResetMusicState();
    SetAudioHeapSize(0);
}

} // namespace audio
} // namespace sly

// ---------------------------------------------------------------------------
// Start-up
// ---------------------------------------------------------------------------
#include "sly/SlyApp.h"
#include "ape/core/ApeString.h"
#include "ape/file/ApeFile.h"
#include "ape/sys/ApePlatform.h"

namespace sly {
namespace audio {

// @func 0x00448C10 StartAudioSystem
bool StartAudioSystem()
{
    RegisterSoundBankChunks();
    // NOTE: the console creates the main audio heap here; the port creates
    // it with the first bank image (AudioHeapAlloc).
    // NOTE: SlyApp +0x09 also keeps audio off; its switch is not known.
    if (!g_audioEnabledTuning || g_app.field_09)
        return false;

    ClearActiveSoundZones();
    UpdateReverbZones(0.0f);
    ClearMixStates();
    if (AudioEnabled())
        RecomputeMix(0.0f);

    constexpr uint16_t kAudioSysModule = 0x11;
    SetAudioEnabled(ape::LoadSysModule(kAudioSysModule) && AudioInit());
    ForgetMusic();
    ResetMusicSwitch();
    if (AudioEnabled()) {
        g_volumeSettings.musicScale = 1.0f;
        g_volumeSettings.sfxScale = 1.0f;
        g_volumeSettings.voiceScale = 1.0f;
        g_volumeSettings.musicFade = 1.0f;
        ClearActiveSoundZones();
        UpdateReverbZones(0.0f);
        if (!g_audioDisableReverb)
            Backend().CreateReverbSlots(3);
    }
    ResetReverbSlots();

    const char* musicBank = g_audioPersistMusicBank.Get();
    if (musicBank[0] != '\0') {
        const uint32_t hash = ape::HashNameNoCase(musicBank);
        SetDefaultSoundBank(hash, nullptr);
        uint32_t size = 0;
        void* data = ape::file::LoadFile(musicBank, &size);
        LoadSoundBankFile(hash, musicBank, data, size, true);
    }
    ResetCounters();
    return AudioEnabled();
}

} // namespace audio
} // namespace sly

namespace sly {
namespace audio {

// @func 0x00449A98 StopAudioSystem
void StopAudioSystem()
{
    if (!AudioEnabled())
        return;
    for (VoiceId id : Voices().Ids())
        StopVoice(id, false);
    ClearTrackedVoices();
    ShutdownLevelAudio();
    // NOTE: the console frees the default bank without clearing its pointer.
    FreeSoundBank(const_cast<SoundBankDefs*>(DefaultSoundBank()));
    SetDefaultSoundBank(DefaultSoundBankHash(), nullptr);
    Backend().DestroyReverbSlots();
    FreeSoundZones();
    ClearActiveSoundZones();
    UpdateReverbZones(0.0f);
    ClearMixStates();
    RecomputeMix(0.0f);
    FreeMixStates();
    // NOTE: the console also unloads the audio system module (0x11).
    Backend().StopLibrary();
    FreeMainAudioHeap();
    SetAudioEnabled(false);
}

} // namespace audio
} // namespace sly

// openTIT - The audio front end's connection to the sound library (989snd/SCREAM on the
// Boomrang mixer, MultiStream): the library calls the console's front end makes directly.
#include "sly/game/AudioSystem.h"

#include "middleware/audio/SndApi.h"
#include "middleware/audio/SndBank.h"
#include "middleware/audio/SndBankImage.h"
#include "middleware/audio/SndDriver.h"
#include "middleware/audio/SndGlobals.h"
#include "middleware/audio/SndHandles.h"
#include "middleware/audio/SndLog.h"
#include "middleware/audio/SndModules.h"
#include "middleware/audio/SndRound16.h"
#include "middleware/audio/SndRound26.h"
#include "middleware/audio/SndRound8.h"
#include "middleware/audio/SndSession.h"
#include "middleware/audio/SndSmall2.h"
#include "middleware/audio/SndSmall3.h"
#include "middleware/audio/SndStreamEx.h"
#include "middleware/audio/SndValloc.h"
#include "middleware/audio/SndVoiceMemory.h"
#include "middleware/audio/SndVoices.h"
#include "platform/Platform.h"
#include "sly/game/AudioTuning.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <map>

namespace sly {
namespace audio {

namespace {

// Outputs a sound can be sent to (the library's voice output argument).
constexpr uint32_t kOutputOfGroup = 0xFFFFFFFEu;   // the output set for its voice group
constexpr uint32_t kOutputMaster = 0xFFFFFFFFu;

constexpr uint32_t kParamBlockBytes = 0xDC;
constexpr uint32_t kSpeakerBus = 0;                // the bus with the loudspeaker effect

snd::hand::SoundParams ToLibrary(const LibraryVoiceParams& in)
{
    snd::hand::SoundParams out{};
    out.field_0 = kParamBlockBytes;
    out.mask = in.changed;
    out.flags = in.options;
    out.volume = in.volume;
    out.field_14 = in.azimuth;
    out.field_18 = in.spread;
    out.field_1C = in.pitch;
    out.field_20 = in.rate;
    std::copy(std::begin(in.registers), std::end(in.registers), out.registers);

    snd::PositionalParams& mix = out.positional;
    mix.mask = in.mixChanged;
    snd::TaggedVec3* const filters[3] = {&mix.vec_14, &mix.vec_24, &mix.vec_34};
    for (int i = 0; i < 3; ++i) {
        const LibraryFilter& filter = in.filters[i];
        *filters[i] = {filter.type, filter.mix, filter.cutoff, filter.resonance};
        mix.floats_50[i] = in.sendLevel[i];
        mix.ints_5C[i] = in.sendBus[i];
    }
    mix.gain_68 = in.dryLevelA;
    mix.field_7C = in.dryLevelB;
    return out;
}

class LibraryBackend final : public AudioBackend {
public:
    bool StartLibrary(const void* busData, uint32_t busSize) override
    {
        snd::synth::SoundSystemConfig config{};
        {
            snd::api::InitParams defaults{};
            defaults.SetDefaults();
            config.flags_0 = uint32_t(defaults.field_0);
            config.maxActiveLfos_8 = defaults.field_8;
            config.lfoRate_C = defaults.tickSeconds_C;
            config.duckerRate_10 = defaults.frameSeconds_10;
            config.groupMixerRate_14 = defaults.frameSeconds_14;
            config.stealAge_18 = defaults.scale_18;
            config.bankSlots_5C = uint32_t(defaults.field_5C);
            config.gmxMaxActive_64 = uint32_t(defaults.field_64);
        }
        config.speakerMode_4 = m_speakerMode;
        config.alloc_1C = &AudioAlloc;
        config.free_20 = &AudioFree;
        snd::synth::SynthConfig& synth = config.synth_28;
        synth.field_0 = 100;
        // The mixer needs no SPUs; the library only checks that it was given some.
        static uint64_t s_noSpurs = 0;
        synth.spurs_4 = reinterpret_cast<snd::wws::SpursHost*>(&s_noSpurs);
        synth.spu_8 = -1;
        synth.priority_9 = 1;
        // ADPCM, PCM, MP3 mono, MP3 stereo and MP3 surround voices.
        static constexpr uint32_t kVoices[5] = {128, 0, 32, 32, 8};
        std::copy(std::begin(kVoices), std::end(kVoices), synth.voicesPerType_C);
        synth.outputBuses_20 = 1;
        config.voiceCount_60 = 128;
        config.bfgData_6C = static_cast<const uint8_t*>(busData);
        config.bfgSize_70 = busSize;
        if (const int32_t error = snd::synth::StartSoundSystem(&config)) {
            plat::Log(plat::LogLevel::Warning, "Sound library did not start (%d)\n", error);
            return false;
        }

        constexpr uint32_t kStreams = 18, kStreamBufferBytes = 0x17000;
        snd::r26::StreamSystemConfig streams{};
        {
            snd::small3::OpenParams defaults{};
            defaults.size = sizeof(defaults);
            snd::small3::InitOpenParams(&defaults);
            static_assert(sizeof(defaults) == sizeof(streams), "two views of the stream settings");
            std::memcpy(&streams, &defaults, sizeof(streams));
        }
        streams.midiBufferCount_C = 12;
        streams.midiBufferSize_10 = 0x8000;
        streams.extraStreams_24 = kStreams;
        if (const int32_t error = snd::r26::StreamInitialize(kStreams, kStreamBufferBytes, &streams))
            plat::Log(plat::LogLevel::Warning, "Sound streams did not start (%d)\n", error);
        m_started = true;
        return true;
    }

    bool OpenOutput(int maxChannels) override
    {
        // The speaker layout follows the device: 2 stereo, 3 5.1, 4 7.1.
        const auto& device = snd::driver::g_outputDevice;
        int channels = device.maxChannels ? device.maxChannels(snd::driver::OutputCoding::Pcm) : 2;
        channels = std::min(channels, maxChannels);
        m_speakerMode = channels >= 8 ? 4 : channels >= 6 ? 3 : 2;
        return true;
    }

    void StopLibrary() override
    {
        if (!m_started)
            return;
        snd::r26::StreamShutdown();
        snd::synth::StopSoundSystem();
        m_started = false;
    }

    void SetStreamRoot(int index, const char* path) override
    {
        if (index < 0 || index >= kStreamRoots)
            return;
        // The library keeps the pointer.
        std::snprintf(m_streamRoots[index], sizeof(m_streamRoots[index]), "%s", path);
        snd::hand::RegisterApiHandler(uint32_t(index), m_streamRoots[index]);
    }
    const char* StreamRoot(int index) override
    {
        const auto* root = static_cast<const char*>(snd::r8::GetApiHandler(uint32_t(index)));
        return root ? root : "";
    }

    // Loudspeaker dialogue has its own bus with a hard compressor.
    void SetMasterParams(int speakerGroup) override
    {
        snd::api::SetGroupParam(speakerGroup, int32_t(kSpeakerBus));
        snd::mod::SetBusModule3158(kSpeakerBus, 1, 0, 0, 0, 0.0f);
        snd::mod::SetBusDynamicsA(kSpeakerBus, g_audioFrsCompressorThresholdDb, g_audioFrsCompressorRatio,
                                  g_audioFrsCompressorAttackTimeMs, g_audioFrsCompressorReleaseTimeMs,
                                  g_audioFrsCompressorMakeUpGainDb, g_audioFrsCompressorPassThruGainDb);
    }

    int SpeakerMode() override { return snd::GetOutputMode(); }

    // ---- banks ----
    uint32_t LoadBank(const void* image) override
    {
        // The library works in the caller's memory, which the front end hands over for it.
        void* const file = const_cast<void*>(image);
        if (!m_started || !snd::PrepareBankImage(file))
            return 0;
        snd::voicemem::Register(file, snd::BankImageSize(file));
        snd::SoundBank* bank = snd::SndBankLoadFromMem(file);
        if (!bank) {
            snd::voicemem::Unregister(file);
            return 0;
        }
        const uint32_t handle = ++m_lastBank;
        m_banks[handle] = {bank, file};
        return handle;
    }
    void UnloadBank(uint32_t handle) override
    {
        auto it = m_banks.find(handle);
        if (it == m_banks.end())
            return;
        // Waits until the synth has let go of the bank: its memory is freed next.
        snd::api::SndUnloadBankApi(it->second.bank, 1);
        snd::voicemem::Unregister(it->second.image);
        m_banks.erase(it);
    }
    int BankSoundCount(uint32_t bank) override
    {
        snd::SoundBank* b = Find(bank);
        return b ? snd::api::GetBankSoundCount(b) : 0;
    }
    bool BankSoundName(uint32_t bank, int index, char* name, size_t size) override
    {
        char buffer[0x80];
        snd::SoundBank* b = Find(bank);
        if (!b || size == 0 || !snd::api::GetSoundName(b, int16_t(index), buffer))
            return false;
        std::snprintf(name, size, "%s", buffer);
        return true;
    }
    bool BankSoundInfo(uint32_t bank, int index, int* streams, int* priority) override
    {
        snd::SoundBank* b = Find(bank);
        const void* record = b ? snd::api::GetSoundExtraRecord(b, int16_t(index)) : nullptr;
        if (!record)
            return false;
        int32_t words[2];
        std::memcpy(words, record, sizeof(words));
        *streams = words[0];
        *priority = words[1];
        return true;
    }
    int BankSoundStreams(uint32_t bank, int index) override
    {
        snd::SoundBank* b = Find(bank);
        return b && snd::api::SoundHasGrain2D(b, int16_t(index)) ? 1 : 0;
    }
    bool BankSoundLoops(uint32_t bank, int index) override
    {
        snd::SoundBank* b = Find(bank);
        return b && snd::api::GetSoundFlag(b, int16_t(index)) != 0;
    }
    int BankSoundGroup(uint32_t bank, int index) override
    {
        snd::SoundBank* b = Find(bank);
        return b ? snd::api::GetSoundByte1(b, int16_t(index)) : 0;
    }

    // ---- sounds ----
    SoundHandle PlaySound(uint32_t bank, int soundIndex, const LibraryVoiceParams& params) override
    {
        snd::SoundBank* b = Find(bank);
        if (!b)
            return 0;
        const snd::hand::SoundParams block = ToLibrary(params);
        return snd::api::SndPlaySoundByIndexEx(b, int16_t(soundIndex), &block, kOutputOfGroup);
    }
    void StartStream(uint32_t bank, uint32_t) override
    {
        // NOTE: the console passes its caller's parameter block on; nothing calls this with one.
        if (snd::SoundBank* b = Find(bank)) {
            const snd::hand::SoundParams block = ToLibrary(LibraryVoiceParams());
            snd::api::SndPlaySoundByIndexEx(b, 0, &block, kOutputMaster);
        }
    }
    void UpdateSound(SoundHandle h, const LibraryVoiceParams& params) override
    {
        const snd::hand::SoundParams block = ToLibrary(params);
        snd::api::SndSetSoundParams(h, &block);
    }
    bool IsPlaying(SoundHandle h) override { return h != 0 && m_started && snd::hand::SoundIsStillPlaying(h) != 0; }
    void Stop(SoundHandle h, bool release) override { snd::r26::StopSoundHandle(h, release ? 0 : 1); }
    // Holding a sound pauses it. NOTE: library option 2 at the start does the same.
    void SetHold(SoundHandle h, bool hold) override
    {
        if (hold)
            snd::hand::PauseSound(h);
        else
            snd::hand::ContinueSound(h);
    }
    void SetVoiceRegister(SoundHandle h, int reg, int8_t value) override
    {
        snd::api::SetLocalRegister(h, reg, value);
    }
    void SetGlobalRegister(int reg, int8_t value) override { snd::api::SetGlobalRegister(reg, value); }

    // ---- voice groups ----
    void PauseGroups(uint32_t mask) override { snd::api::PauseGroups(mask); }
    void ResumeGroups(uint32_t mask) override { snd::api::ContinueGroups(mask); }
    bool IsGroupActive(uint32_t group) override { return snd::r8::GetGroupActiveCountChecked(int32_t(group)) > 0; }
    void SetGroupVolume(int group, float volume) override
    {
        if (m_started)
            snd::voice::SetGroupVolume(group, volume);
    }
    void SetGroupPlaybackRate(int group, float rate) override
    {
        snd::r8::ApiSynthLock();
        snd::valloc::g_groupPitch[group] = rate;
        snd::valloc::g_groupPitchFlags[group] = 1;
        snd::valloc::g_pitchUpdateAll = 1;
        snd::r8::ApiSynthUnlock();
    }

    // ---- streams a sound plays ----
    int SubVoiceCount(SoundHandle h) override { return int(snd::api::SndGetStreamCount(h)); }
    uint32_t SubVoice(SoundHandle h, int index) override { return snd::api::SndGetStreamHandle(h, int16_t(index)); }
    // NOTE: the console asks for the stream's length in both cases.
    float SubVoiceLevel(uint32_t stream) override { return SubVoiceDuration(stream); }
    float SubVoiceDuration(uint32_t stream) override
    {
        float seconds = 0.0f;
        snd::streamex::GetDuration(stream, &seconds, nullptr);
        return seconds;
    }
    bool SubVoiceStarted(uint32_t stream) override
    {
        int32_t ready = 0;
        snd::streamex::GetFormat(stream, &ready, nullptr, nullptr, nullptr);
        return ready != 0;
    }
    int SubVoiceStreams(uint32_t stream) override
    {
        int32_t ready = 0, second = 0;
        snd::streamex::GetFormat(stream, &ready, &second, nullptr, nullptr);
        return ready;
    }
    bool SubVoiceStreamPosition(uint32_t stream, float* seconds) override
    {
        return snd::streamex::GetPlayTime(stream, seconds, nullptr) != 0;
    }
    bool SubVoiceStreamLoops(uint32_t stream, int32_t* loops) override
    {
        uint32_t total = 0, done = 0;
        int32_t context = 0;
        if (!snd::streamex::GetBufferInfo(stream, &total, &done, &context))
            return false;
        *loops = int32_t(done);
        return true;
    }

    // ---- reverbs: one per slot, on the aux bus of the same number ----
    void CreateReverbSlots(int count) override
    {
        if (!m_started)
            return;
        m_reverbCount = std::min(count, kMaxReverbs);
        for (int i = 0; i < m_reverbCount; ++i) {
            m_reverbs[i] = snd::r16::SynthLr1CreateApi(false);
            snd::r16::SynthLr1InsertApi(m_reverbs[i], uint32_t(i));
        }
    }
    void DestroyReverbSlots() override
    {
        for (int i = 0; i < m_reverbCount; ++i) {
            snd::r16::SynthLr1DetachApi(m_reverbs[i]);
            snd::r16::SynthLr1DestroyApi(m_reverbs[i], true);
            m_reverbs[i] = 0;
        }
        m_reverbCount = 0;
    }
    void SetReverbPreset(int slot, const char* preset) override
    {
        snd::small2::SndBfgApplyBussPreset(preset, uint32_t(slot));
    }
    void SetReverbLevel(int slot, float level) override
    {
        // One tap from all around.
        if (slot < m_reverbCount)
            snd::r16::ApiSynthLr1SetTap(m_reverbs[slot], level, 0, 0, 0, 360, 0, 0, 1.0f);
    }

private:
    static constexpr int kStreamRoots = 3;
    static constexpr int kMaxReverbs = 3;

    struct Bank {
        snd::SoundBank* bank;
        void* image;
    };
    snd::SoundBank* Find(uint32_t handle)
    {
        auto it = m_banks.find(handle);
        return it == m_banks.end() ? nullptr : it->second.bank;
    }

    bool m_started = false;
    int32_t m_speakerMode = 2;
    std::map<uint32_t, Bank> m_banks;
    uint32_t m_lastBank = 0;
    char m_streamRoots[kStreamRoots][0x101] = {};
    uint32_t m_reverbs[kMaxReverbs] = {};
    int m_reverbCount = 0;
};

} // namespace

AudioBackend& SoundLibraryBackend()
{
    static LibraryBackend s_backend;
    return s_backend;
}

} // namespace audio
} // namespace sly

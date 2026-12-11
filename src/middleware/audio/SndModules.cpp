// brbVoice module data access. See SndModules.h.
#include "middleware/audio/SndModules.h"

#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <initializer_list>

#include "middleware/audio/SndLog.h"

namespace snd::mod {

LogListener g_logListeners[4] = {};
int32_t g_logLevel = 1;
int32_t g_logCounts[4] = {};

// @func 0x0070B13C BrbLog
int32_t BrbLog(int32_t severity, const char* fmt, ...) {
    if (severity < 4) ++g_logCounts[severity];
    if (g_logLevel < severity) return 1;
    char text[0x400];
    va_list args;
    va_start(args, fmt);
    std::vsnprintf(text, sizeof text, fmt, args);
    va_end(args);
    for (LogListener listener : g_logListeners)
        if (listener) listener(text, severity);
    return 1;
}

namespace {
// The data area of a block starts after the header and per-instance prefix; the instance
// index (always made odd) selects an 8-byte prefix slot. NOTE: mirrors the SPU layout.
uint8_t* DataBase(std::atomic<uint64_t>* block, const ModuleLayout* layout, uint32_t headerBytes) {
    return reinterpret_cast<uint8_t*>(block) + headerBytes + (layout->instance_244 | 1) * 8;
}
}  // namespace

// @func 0x0071078C FindModuleData
void* FindModuleData(ModuleHost* host, const uint32_t* id, uint32_t* wordCount, bool params) {
    ModuleVoice* voice = host->voice_18;
    ModuleLayout* layout = voice->layout_18;
    const uint32_t slot = *id >> 24;
    const uint32_t* ids = params ? layout->paramIds_128 : layout->stateIds_1A4;
    const uint32_t* otherIds = params ? layout->stateIds_1A4 : layout->paramIds_128;
    const uint32_t* offsets = params ? layout->paramOffsets_28 : layout->stateOffsets_A8;

    if (ids[slot] == *id) {
        *wordCount = (offsets[slot + 1] - offsets[slot]) / 4 - 1;
        return params ? DataBase(host->params_10, layout, 0x18) + offsets[slot]
                      : DataBase(host->states_14, layout, 0x28) + offsets[slot];
    }
    const uint32_t actual = ids[slot];
    const char* kind = params ? "Params" : "States";
    if (otherIds[slot] == *id) {
        BrbLog(1, "brbVoice::FindModuleData(): [%s ('%s')] %s requested @ slot index %d but module ID provided was for %s!",
               layout->name_8, voice->name_1C, kind, slot, params ? "states" : "params");
        return nullptr;
    }
    const uint32_t wantGuid = (*id >> 16) & 0xFF, haveGuid = (actual >> 16) & 0xFF;
    if (wantGuid != haveGuid)
        BrbLog(1, "brbVoice::FindModuleData(): [%s ('%s')] %s GUID mismatch @ slot index %d (requested GUID = 0x%0x, actual GUID = 0x%0x)!",
               layout->name_8, voice->name_1C, kind, slot, wantGuid, haveGuid);
    const uint32_t wantVersion = *id & 0xFFFF, haveVersion = actual & 0xFFFF;
    if (wantVersion != haveVersion)
        BrbLog(1, "brbVoice::FindModuleData(): [%s ('%s')] %s version mismatch @ slot index %d (requested version = %d, actual version = %d)!",
               layout->name_8, voice->name_1C, kind, slot, wantVersion, haveVersion);
    return nullptr;
}

// @func 0x00710CEC GetModuleStates
int32_t GetModuleStates(ModuleHost* host, const uint32_t* id, void** out) {
    uint32_t words;
    *out = FindModuleData(host, id, &words, false);
    return *out ? 0 : -2;
}

// @func 0x00710A84 ReserveModuleParams
int32_t ReserveModuleParams(ModuleHost* host, const uint32_t* id, void** out) {
    uint32_t words;
    void* data = FindModuleData(host, id, &words, true);
    if (!data) {
        *out = nullptr;
        return -2;
    }
    constexpr uint64_t kBusyMask = 0xFC000000u;
    const uint64_t busy = (uint64_t(*id >> 24) << 26) + (uint64_t(1) << 26);
    std::atomic<uint64_t>& header = *host->params_10;
    uint64_t cur = header.load();
    for (;;) {
        if (cur & kBusyMask) {  // another writer holds a slot: wait for it
            cur = header.load();
            continue;
        }
        if (header.compare_exchange_weak(cur, cur | busy)) break;
    }
    *out = data;
    return 0;
}

void MarkModuleChanged(ModuleHost* host, uint32_t id) {
    // Same operation as small2::AtomicFlags10::MarkChannel (0x00710B40).
    const uint64_t bit = uint64_t(1) << (32 + (id >> 24));
    std::atomic<uint64_t>& header = *host->params_10;
    uint64_t cur = header.load();
    while (!header.compare_exchange_weak(cur, (cur | bit) & ~uint64_t(0xFC000000))) {
    }
}

ModuleHost* g_busHosts[16] = {};
ModuleHost* g_masterHost = nullptr;
ModuleHost* g_headsetHost = nullptr;

namespace {
// Typed view of a module's parameter words.
class Params {
public:
    explicit Params(void* data) : words_(static_cast<uint32_t*>(data)) {}
    void Int(int i, uint32_t v) { words_[i] = v; }
    void Float(int i, float v) { std::memcpy(&words_[i], &v, 4); }
    uint32_t Get(int i) const { return words_[i]; }

private:
    uint32_t* words_;
};

template <typename Fill>
void WriteModule(ModuleHost* host, uint32_t id, Fill fill) {
    void* data;
    if (ReserveModuleParams(host, &id, &data) < 0) return;
    Params p(data);
    fill(p);
    MarkModuleChanged(host, id);
}

void Floats(Params& p, std::initializer_list<float> values) {
    int i = 0;
    for (float v : values) p.Float(i++, v);
}

constexpr float kTwoPi = 6.28318530718f;
}  // namespace

// @func 0x006F4674 SetBusPreAmpGain
void SetBusPreAmpGain(int32_t bus, float gain) {
    WriteModule(g_busHosts[bus], 0x0001C5E0, [&](Params& p) { p.Float(0, gain); });
}
// @func 0x006F4718 SetBusEqBand
void SetBusEqBand(int32_t bus, int32_t band, int32_t type, float a, float b, float c) {
    WriteModule(g_busHosts[bus], 0x0101BA4C, [&](Params& p) {
        p.Int(band * 4, static_cast<uint32_t>(type));
        p.Float(band * 4 + 1, a);
        p.Float(band * 4 + 2, b);
        p.Float(band * 4 + 3, c);
    });
}
// @func 0x006F4814 SetBusModule3158
void SetBusModule3158(int32_t bus, uint8_t a, int32_t, uint8_t b, uint8_t c, float d) {
    WriteModule(g_busHosts[bus], 0x02013158, [&](Params& p) {
        p.Int(0, a);
        p.Int(1, b);
        p.Int(2, c);
        p.Float(3, d);
    });
}
// @func 0x006F48E8 SetBusDynamicsA
void SetBusDynamicsA(int32_t bus, float p0, float p1, float p2, float p3, float p4, float p5) {
    WriteModule(g_busHosts[bus], 0x0301EAF5, [&](Params& p) { Floats(p, {p0, p1, p2, p3, p4, p5}); });
}
// @func 0x006F49DC SetBusDynamicsB
void SetBusDynamicsB(int32_t bus, float p0, float p1, float p2, float p3, float p4, float p5) {
    WriteModule(g_busHosts[bus], 0x0401EAF5, [&](Params& p) { Floats(p, {p0, p1, p2, p3, p4, p5}); });
}
// @func 0x006F4AD4 SetBusModeCF11
void SetBusModeCF11(int32_t bus, uint8_t mode) {
    WriteModule(g_busHosts[bus], 0x0A01CF11, [&](Params& p) { p.Int(0, mode); });
}
// @func 0x006F4B78 SetBusModule409F
void SetBusModule409F(int32_t bus, float a, float b) {
    WriteModule(g_busHosts[bus], 0x0B01409F, [&](Params& p) { Floats(p, {a, b}); });
}
// @func 0x006F4C28 SetBusOscillator
void SetBusOscillator(int32_t bus, float a, float b) {
    WriteModule(g_busHosts[bus], 0x0D013992, [&](Params& p) { Floats(p, {0.0f, kTwoPi, a, b}); });
}
// @func 0x006F4CE8 SetBusFinalVolume
void SetBusFinalVolume(int32_t bus, float volume) {
    WriteModule(g_busHosts[bus], 0x1001B58A, [&](Params& p) { p.Float(0, volume); });
}

// @func 0x006F4F00 SetMasterModule030A
void SetMasterModule030A(int32_t value, float f) {
    WriteModule(g_masterHost, 0x0001030A, [&](Params& p) {
        p.Float(0, f);
        p.Int(1, static_cast<uint32_t>(value));
    });
}
// @func 0x006F4D8C SetMasterPreAmpGain
void SetMasterPreAmpGain(float gain) {
    WriteModule(g_masterHost, 0x0201C5E0, [&](Params& p) { p.Float(0, gain); });
}
// @func 0x006F4E14 SetMasterModuleCA2B
void SetMasterModuleCA2B(float f, bool flag0, bool flag1) {
    WriteModule(g_masterHost, 0x0101CA2B, [&](Params& p) {
        p.Float(0, f);
        uint32_t flags = p.Get(1) & ~3u;
        if (flag0) flags |= 1;
        if (flag1) flags |= 2;
        p.Int(1, flags);
    });
}
// @func 0x006F4F98 SetMasterEqBand
void SetMasterEqBand(int32_t band, int32_t type, float a, float b, float c) {
    WriteModule(g_masterHost, 0x0301BA4C, [&](Params& p) {
        p.Int(band * 4, static_cast<uint32_t>(type));
        p.Float(band * 4 + 1, a);
        p.Float(band * 4 + 2, b);
        p.Float(band * 4 + 3, c);
    });
}
// @func 0x006F507C SetMasterModule3158
void SetMasterModule3158(uint8_t a, int32_t, uint8_t c, float d) {
    WriteModule(g_masterHost, 0x04013158, [&](Params& p) {
        p.Int(0, a);
        p.Int(1, 0);
        p.Int(2, c);
        p.Float(3, d);
    });
}
// @func 0x006F512C SetMasterDynamicsA
void SetMasterDynamicsA(float p0, float p1, float p2, float p3, float p4, float p5) {
    WriteModule(g_masterHost, 0x0501EAF5, [&](Params& p) { Floats(p, {p0, p1, p2, p3, p4, p5}); });
}
// @func 0x006F5204 SetMasterDynamicsB
void SetMasterDynamicsB(float p0, float p1, float p2, float p3, float p4, float p5) {
    WriteModule(g_masterHost, 0x0601EAF5, [&](Params& p) { Floats(p, {p0, p1, p2, p3, p4, p5}); });
}
// @func 0x006F52DC SetMasterModeD5BB
void SetMasterModeD5BB(uint8_t mode) {
    WriteModule(g_masterHost, 0x1001D5BB, [&](Params& p) { p.Int(0, mode); });
}
// @func 0x006F5364 SetMasterMixMatrix
void SetMasterMixMatrix(const float* values24) {
    WriteModule(g_masterHost, 0x1101A850, [&](Params& p) {
        for (int i = 0; i < 24; ++i) p.Float(i, values24[i]);
    });
}
// @func 0x006F5438 SetupMasterUltraMaximizer
void SetupMasterUltraMaximizer(uint8_t a, uint8_t b) {
    WriteModule(g_masterHost, 0x0701B9BB, [&](Params& p) {
        p.Int(0, a);
        p.Int(1, b);
    });
}
// @func 0x006F54D0 SetMasterUltraMaximizerParamsA
void SetMasterUltraMaximizerParamsA(float a, float b, float c) {
    WriteModule(g_masterHost, 0x08013117, [&](Params& p) { Floats(p, {a, b, c}); });
}
// @func 0x006F5578 SetMasterUltraMaximizerParamsB
void SetMasterUltraMaximizerParamsB(float a, float b, float c) {
    WriteModule(g_masterHost, 0x09013117, [&](Params& p) { Floats(p, {a, b, c}); });
}
// @func 0x006F5620 SetMasterModeCF11
void SetMasterModeCF11(uint8_t mode) {
    WriteModule(g_masterHost, 0x0A01CF11, [&](Params& p) { p.Int(0, mode); });
}
// @func 0x006F56A8 SetMasterModule409F
void SetMasterModule409F(float a, float b) {
    WriteModule(g_masterHost, 0x0B01409F, [&](Params& p) { Floats(p, {a, b}); });
}
// @func 0x006F5740 SetMasterOscillator
void SetMasterOscillator(float a, float b) {
    WriteModule(g_masterHost, 0x0D013992, [&](Params& p) { Floats(p, {0.0f, kTwoPi, a, b}); });
}

namespace {
bool HeadsetReady(const char* api) {
    if (g_headsetHost) return true;
    ErrorPrintf("%s(): Master headset voice not initialized!\n", api);
    return false;
}
}  // namespace

// @func 0x006F57EC snd_SynthMasterHeadsetSetPreAmpGain
void MasterHeadsetSetPreAmpGain(float gain) {
    if (!HeadsetReady("snd_SynthMasterHeadsetSetPreAmpGain")) return;
    WriteModule(g_headsetHost, 0x0201C5E0, [&](Params& p) { p.Float(0, gain); });
}
// @func 0x006F5898 snd_SynthMasterHeadsetSetupUltraMaximizer
void MasterHeadsetSetupUltraMaximizer(uint8_t a, uint8_t b) {
    if (!HeadsetReady("snd_SynthMasterHeadsetSetupUltraMaximizer")) return;
    WriteModule(g_headsetHost, 0x0001B9BB, [&](Params& p) {
        p.Int(0, a);
        p.Int(1, b);
    });
}
// @func 0x006F5954 snd_SynthMasterHeadsetSetUltraMaximizerParams
void MasterHeadsetSetUltraMaximizerParams(float a, float b, float c) {
    if (!HeadsetReady("snd_SynthMasterHeadsetSetUltraMaximizerParams")) return;
    WriteModule(g_headsetHost, 0x01013117, [&](Params& p) { Floats(p, {a, b, c}); });
}
// @func 0x006F5A24 snd_SynthMasterHeadsetSetFinalVolume
void MasterHeadsetSetFinalVolume(float volume) {
    if (!HeadsetReady("snd_SynthMasterHeadsetSetFinalVolume")) return;
    WriteModule(g_headsetHost, 0x0D01B58A, [&](Params& p) { p.Float(0, volume); });
}

}  // namespace snd::mod

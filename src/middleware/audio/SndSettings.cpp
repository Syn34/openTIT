// See SndSettings.h.
#include "middleware/audio/SndSettings.h"

#include <cstring>

#include "middleware/audio/SndApi.h"
#include "middleware/audio/SndLog.h"
#include "middleware/audio/SndModules.h"
#include "middleware/audio/SndRound16.h"
#include "middleware/audio/SndRound13.h"
#include "middleware/audio/SndRound22.h"

namespace snd::settings {

namespace {
uint32_t RawValue(const RecordHeader* group) {
    // NOTE: record words are read in host order, like the rest of the BXL2 walker.
    uint32_t value;
    std::memcpy(&value, reinterpret_cast<const uint8_t*>(small2::FirstChildType4(group)) + 4, sizeof value);
    return value;
}

// Walks the sibling value groups of a settings group in order.
class Reader {
public:
    explicit Reader(const RecordHeader* first) : cur_(first) {}
    const RecordHeader* Next() {
        const RecordHeader* r = cur_;
        cur_ = small2::NextSiblingGroup(cur_);
        return r;
    }
    int32_t Int() { return IntValue(Next()); }
    float Float() { return FloatValue(Next()); }
    bool Flag() { return FlagValue(Next()); }
    float Gain() { return DbToGain(Float()); }
    // Children of the next group.
    Reader Children() { return Reader(small2::FirstChildGroup(Next())); }

private:
    const RecordHeader* cur_;
};

struct Six {
    float v[6];
    void Read(Reader r) {
        for (float& f : v) f = r.Float();
    }
};
}  // namespace

int32_t IntValue(const RecordHeader* group) { return static_cast<int32_t>(RawValue(group)); }
float FloatValue(const RecordHeader* group) {
    const uint32_t bits = RawValue(group);
    float f;
    std::memcpy(&f, &bits, sizeof f);
    return f;
}
bool FlagValue(const RecordHeader* group) { return RawValue(group) != 0; }
float DbToGain(float db) { return r13::PowF(10.0f, db / 20.0f); }

// @func 0x006DA918 ApplyBusSettings
int32_t ApplyBusSettings(const RecordHeader* group, int32_t bus) {
    Reader r(small2::FirstChildGroup(group));
    const int32_t storedBus = r.Int();
    if (bus < 0) bus = storedBus;

    const float oscA = r.Gain();
    const float oscB = r.Gain();
    mod::SetBusOscillator(bus, oscA, oscB);
    mod::SetBusFinalVolume(bus, r.Gain());
    mod::SetBusPreAmpGain(bus, r.Gain());

    {
        Reader m = r.Children();
        const bool mode = m.Flag();
        const float a = m.Float();
        const float b = m.Float();
        mod::SetBusModeCF11(bus, mode);
        mod::SetBusModule409F(bus, a, b);
    }

    {
        Reader d = r.Children();
        const bool enable = d.Flag();
        const bool flagB = d.Flag();
        const bool routed = d.Flag();
        const int32_t routeTo = d.Int();
        const float level = d.Float();
        Six stageA, stageB;
        stageA.Read(d.Children());
        stageB.Read(d.Children());
        mod::SetBusModule3158(bus, enable, 0, routed, flagB, level);
        mod::SetBusDynamicsA(bus, stageA.v[0], stageA.v[1], stageA.v[2], stageA.v[3], stageA.v[4], stageA.v[5]);
        mod::SetBusDynamicsB(bus, stageB.v[0], stageB.v[1], stageB.v[2], stageB.v[3] * 1000.0f, stageB.v[4],
                             stageB.v[5]);
        if (routed) r22::ConnectHostsByIndex(bus, routeTo);
    }

    for (int32_t band = 0; band < 4; ++band) {
        Reader b = r.Children();  // the EQ bands follow the dynamics group
        const int32_t type = b.Int();
        const float gain = b.Gain();
        const float freq = b.Float();
        const float q = b.Float();
        mod::SetBusEqBand(bus, band, type, gain, freq, q);
    }
    return 1;
}

// @func 0x006D9F90 ApplyMasterSettings
int32_t ApplyMasterSettings(const RecordHeader* group) {
    Reader r(small2::FirstChildGroup(group));
    const float oscA = r.Float();
    const float oscB = r.Float();
    const float preAmp = r.Float();
    mod::SetMasterOscillator(oscA, oscB);
    mod::SetMasterPreAmpGain(preAmp);
    {
        Reader m = r.Children();
        const bool mode = m.Flag();
        const float a = m.Float();
        const float b = m.Float();
        mod::SetMasterModeCF11(mode);
        mod::SetMasterModule409F(a, b);
    }
    {
        Reader m = r.Children();
        const bool flag0 = m.Flag();
        const bool flag1 = m.Flag();
        const float f = m.Float();
        const int32_t value = m.Int();
        const float g = m.Float();
        mod::SetMasterModuleCA2B(f, flag0, flag1);
        mod::SetMasterModule030A(value, g);
    }
    {
        Reader m = r.Children();
        const bool a = m.Flag();
        const bool b = m.Flag();
        float p[6];
        for (float& v : p) v = m.Float();
        mod::SetupMasterUltraMaximizer(a, b);
        mod::SetMasterUltraMaximizerParamsA(p[0], p[1], p[2]);
        mod::SetMasterUltraMaximizerParamsB(p[3], p[4], p[5]);
    }
    {
        Reader d = r.Children();
        const bool enable = d.Flag();
        const bool flag = d.Flag();
        const float level = d.Float();
        Six stageA, stageB;
        stageA.Read(d.Children());
        stageB.Read(d.Children());
        mod::SetMasterModule3158(enable, 0, flag, level);
        mod::SetMasterDynamicsA(stageA.v[0], stageA.v[1], stageA.v[2], stageA.v[3] * 1000.0f, stageA.v[4],
                                stageA.v[5]);
        mod::SetMasterDynamicsB(stageB.v[0], stageB.v[1], stageB.v[2], stageB.v[3], stageB.v[4], stageB.v[5]);
    }
    for (int32_t band = 0; band < 4; ++band) {
        Reader b = r.Children();
        const int32_t type = b.Int();
        const float x = b.Float();
        const float y = b.Float();
        const float z = b.Float();
        mod::SetMasterEqBand(band, type, x, y, z);
    }
    {
        Reader m = r.Children();
        mod::SetMasterModeD5BB(m.Flag());
        float matrix[24];
        for (float& v : matrix) v = m.Float();
        mod::SetMasterMixMatrix(matrix);
    }
    return 1;
}

// @func 0x006DAFD8 ApplyLr1Preset
int32_t ApplyLr1Preset(const RecordHeader* group, int32_t apiBus, const char* name) {
    Reader r(small2::FirstChildGroup(group));
    const int32_t dataBus = r.Int();
    const bool hasDataBus = r.Flag();
    const int32_t output = r.Int();
    float v[12];
    {
        Reader s = r.Children();
        for (float& f : v) f = s.Float();
    }
    Reader t = r.Children();
    const bool tapEnabled = t.Flag();
    const bool tapFlag0 = t.Flag();
    const bool tapFlag1 = t.Flag();
    const float tapLevel = t.Float();
    const float tapSpread = t.Float();
    const int32_t tapAzimuth = t.Int();
    const int32_t tapElevation = t.Int();
    r16::FilterParams filter;
    filter.type_0 = t.Int();
    filter.value_4 = t.Gain();
    filter.value_8 = t.Float();
    filter.value_C = t.Float();
    const uint8_t channels = *(reinterpret_cast<const uint8_t*>(small2::FirstChildType4(t.Next())) + 4);  // 'M', 'S'
    const uint32_t channelMode = channels == 'M' ? 2 : channels == 'S' ? 3 : 1;

    r16::Lr1Settings settings;
    settings.mode = 0;
    settings.values[0] = DbToGain(v[0]);
    settings.values[1] = v[2] * 0.001f;
    settings.values[2] = v[3];
    settings.values[3] = DbToGain(v[1]);
    settings.values[4] = v[4];
    settings.values[5] = v[5] / 20000.0f;
    settings.values[6] = v[6] * 0.001f;
    settings.values[7] = DbToGain(v[7]);
    settings.values[8] = v[8] / 20000.0f;
    settings.values[9] = v[9];
    settings.values[10] = v[10] / 20000.0f;
    settings.values[11] = v[11] / 20000.0f;

    uint32_t handle = 0;
    if (hasDataBus && apiBus == -1) {
        handle = api::GetVoiceHandle(static_cast<uint32_t>(dataBus));
        if (!handle)
            ErrorPrintf("snd_bfgPresetHandler_LR1(): Unable to apply preset '%s'.  Buss index in buss config data "
                        "(%d) is invalid or has no reverb instance!", name, dataBus);
    } else if (apiBus >= 0) {
        handle = api::GetVoiceHandle(static_cast<uint32_t>(apiBus));
        if (!handle)
            ErrorPrintf("snd_bfgPresetHandler_LR1(): Unable to apply preset '%s'.  Buss index specified by API "
                        "(%d) is invalid or has no reverb instance!", name, apiBus);
    } else {
        ErrorPrintf("snd_bfgPresetHandler_LR1(): Unable to apply preset '%s'. No buss index provided in data or "
                    "by API!\n", name);
    }
    if (!handle) return 0;

    r16::SynthLr1SetSettings(handle, &settings);
    r16::ApiSynthLr1SetOutput(handle, output);
    if (tapEnabled) {
        const uint32_t flags = (tapFlag0 ? 1u : 0u) | (tapFlag1 ? 2u : 0u);
        r16::ApiSynthLr1SetTap(handle, tapLevel, 0, 0, static_cast<uint32_t>(tapAzimuth),
                               static_cast<uint32_t>(tapElevation), channelMode, flags, tapSpread);
        r16::SetLr1FilterApi(handle, &filter);
    }
    return 1;
}

}  // namespace snd::settings

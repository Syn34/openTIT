// See SndMixer.h.
#include "middleware/audio/SndMixer.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstring>
#include <memory>
#include <vector>

#include "middleware/audio/SndAdsr.h"
#include "middleware/audio/SndLog.h"
#include "middleware/audio/SndModules.h"
#include "middleware/audio/SndNativePlugins.h"
#include "middleware/audio/SndRound16.h"
#include "middleware/audio/SndSampleSource.h"
#include "middleware/audio/SndSpeakers.h"
#include "middleware/audio/SndValloc.h"

namespace snd::mix {

namespace {

constexpr float kPi = 3.14159265f;
constexpr float kTwoPi = 2.0f * kPi;
constexpr float kSampleRate = 48000.0f;
constexpr int kSlots = 8;          // output slots of a speaker bus
constexpr int kCentre = 0, kFrontLeft = 1, kSideLeft = 2, kBackLeft = 3, kBackRight = 4, kSideRight = 5,
              kFrontRight = 6, kLfe = 7;
constexpr uint32_t kMaxFrames = 512;  // the driver's largest block

float DbToGain(float db) { return std::pow(10.0f, db / 20.0f); }

using SlotGains = std::array<float, kSlots>;

// ---- parameter modules shared by the classes ---------------------------------------------

// Output mixer pan (module 13992): one tap of a sound.
struct PanTap {
    float azimuth;  // radians, counterclockwise from the front
    float spread;   // width of the arc the sound covers; 2 pi = every speaker
    float level;
    float lfe;      // level sent to the LFE channel
};
// Output mixer setup (module 1D43C).
struct OutMixerSetup {
    uint32_t mainChannels, lfeChannels, field_8, routing;
};
struct CompressorParams {  // module 1EAF5
    float thresholdDb, ratio, attackMs, releaseMs, makeUpGainDb, passThruGainDb;
};
struct LimiterParams {  // module 13117
    float field_0, ceilingDb, field_8;
};

struct PremasterParams {
    float preGain_0;
    r16::FilterParams eq_4[4];
    uint32_t compressorOn_44[2];  // NOTE: which switch belongs to which compressor is a guess
    uint32_t field_4C;
    float field_50;
    CompressorParams compressors_54[2];
    uint32_t field_84;
    float field_88[2];
    OutMixerSetup setup_90;
    PanTap pan_A0;
    uint32_t bypass_B0;
    uint32_t field_B4[2];
    float headsetLevel_BC;
};
static_assert(offsetof(PremasterParams, headsetLevel_BC) == 0xBC, "class layout");

struct MasterParams {
    float field_0;                 // NOTE: 120.0, likely the LFE cross-over in Hz
    uint32_t field_4;
    float lfeGain_8;               // NOTE: module 1CA2B, inferred
    uint32_t lfeFlags_C;
    float preGain_10;
    r16::FilterParams eq_14[4];
    uint32_t compressorOn_54[2];
    uint32_t field_5C;
    float field_60;
    CompressorParams compressors_64[2];
    uint32_t limiterOn_94[2];
    LimiterParams limiters_9C[2];
    uint32_t field_B4;
    float field_B8[2];
    OutMixerSetup setup_C0;
    PanTap pan_D0;
};
static_assert(offsetof(MasterParams, pan_D0) == 0xD0, "class layout");

struct ReverbParams {
    float level_0;
    uint32_t field_4, field_8;
    uint32_t mode_C;
    // The room, as its preset sets it (gains linear, frequencies / 20 kHz). NOTE: the names
    // follow from the values of the game's presets (closet, city, church, ...).
    float gain_10, preDelay_14, earlySize_18, earlyGain_1C, earlyDiffusion_20, earlyLowPass_24;
    float decaySeconds_28, lateGain_2C, damping_30, lateDiffusion_34, lowPass_38, highPass_3C;
    uint32_t tapCount_40, field_44;
    float field_48[3];
    r16::FilterParams filter_54;
    OutMixerSetup setup_64;
    PanTap taps_74[4];
};
static_assert(offsetof(ReverbParams, taps_74) == 0x74, "class layout");

// ---- signal blocks -------------------------------------------------------------------------

// Second-order filter over up to eight channels.
class Biquad {
public:
    // Filter types: 1 low-pass, 2 high-pass, 4 band-pass (width in octaves). NOTE: the others
    // (3 notch, 5 peak, 6 low shelf, 7 high shelf) follow the usual order and are not
    // confirmed; the gain only matters to them.
    void Set(const r16::FilterParams& p) {
        m_active = p.type_0 >= 1 && p.type_0 <= 7;
        if (!m_active) return;
        const float hz = std::clamp(p.value_8, 10.0f, kSampleRate * 0.49f);
        if ((p.type_0 == 1 && p.value_8 >= 23990.0f) || (p.type_0 == 2 && p.value_8 <= 0.0f)) {
            m_active = false;  // fully open
            return;
        }
        const float w = kTwoPi * hz / kSampleRate;
        const float sine = std::sin(w), cosine = std::cos(w);
        const float amplitude = std::sqrt(std::max(p.value_4, 1.0e-4f));
        float alpha;
        if (p.type_0 == 4 || p.type_0 == 5) {
            const float octaves = std::clamp(p.value_C, 0.05f, 14.55f);
            alpha = sine * std::sinh(0.34657359f * octaves * w / sine);
        } else {
            // NOTE: the game's resonances (0.1 .. 1.5) read as decibels over a flat response.
            alpha = sine / (2.0f * 0.70710678f * DbToGain(std::clamp(p.value_C, -20.0f, 24.0f)));
        }
        float b0, b1, b2, a0 = 1.0f + alpha, a1 = -2.0f * cosine, a2 = 1.0f - alpha;
        switch (p.type_0) {
        case 1: b1 = 1.0f - cosine; b0 = b2 = b1 * 0.5f; break;
        case 2: b1 = -(1.0f + cosine); b0 = b2 = -b1 * 0.5f; break;
        case 3: b0 = b2 = 1.0f; b1 = a1; break;
        case 4: b0 = alpha; b1 = 0.0f; b2 = -alpha; break;
        case 5:
            b0 = 1.0f + alpha * amplitude; b1 = a1; b2 = 1.0f - alpha * amplitude;
            a0 = 1.0f + alpha / amplitude; a2 = 1.0f - alpha / amplitude;
            break;
        default: {
            const float sign = p.type_0 == 6 ? 1.0f : -1.0f;  // low / high shelf
            const float root = 2.0f * std::sqrt(amplitude) * alpha;
            const float plus = amplitude + 1.0f, minus = (amplitude - 1.0f) * sign;
            b0 = amplitude * (plus - minus * cosine + root);
            b1 = 2.0f * amplitude * (minus - plus * cosine);
            b2 = amplitude * (plus - minus * cosine - root);
            a0 = plus + minus * cosine + root;
            a1 = -2.0f * (minus + plus * cosine);
            a2 = plus + minus * cosine - root;
            break;
        }
        }
        const float inverse = 1.0f / a0;
        m_b0 = b0 * inverse; m_b1 = b1 * inverse; m_b2 = b2 * inverse;
        m_a1 = a1 * inverse; m_a2 = a2 * inverse;
    }
    void Clear() { m_last = {}; }
    void Process(float* samples, uint32_t frames, uint32_t channels) {
        if (frames == 0) return;
        for (uint32_t c = 0; c < channels; ++c) {
            History h = m_last[c];
            if (!m_active) {
                // Open: the sound passes, but the filter remembers it for the moment it closes.
                h = {samples[(frames - 1) * channels + c], frames > 1 ? samples[(frames - 2) * channels + c] : h.in1};
                h.out1 = h.in1;
                h.out2 = h.in2;
                m_last[c] = h;
                continue;
            }
            for (uint32_t i = 0; i < frames; ++i) {
                float& sample = samples[i * channels + c];
                const float in = sample;
                const float out = m_b0 * in + m_b1 * h.in1 + m_b2 * h.in2 - m_a1 * h.out1 - m_a2 * h.out2;
                h = {in, h.in1, out, h.out1};
                sample = out;
            }
            // Decayed tails are cut before they turn into denormals.
            if (std::fabs(h.out1) < 1.0e-15f) h.out1 = 0.0f;
            if (std::fabs(h.out2) < 1.0e-15f) h.out2 = 0.0f;
            m_last[c] = h;
        }
    }

private:
    bool m_active = false;
    float m_b0 = 1.0f, m_b1 = 0.0f, m_b2 = 0.0f, m_a1 = 0.0f, m_a2 = 0.0f;
    // The last two samples in and out. They stay true when the settings change from one block to the
    // next (sounds are muffled bit by bit), which the sums of the shorter filter forms do not: those
    // ring for a moment at every change.
    struct History {
        float in1 = 0.0f, in2 = 0.0f, out1 = 0.0f, out2 = 0.0f;
    };
    std::array<History, kSlots> m_last{};
};

// Plays an envelope: segments ramp from the level reached so far to their target; each one
// names the segment that follows it (itself: hold), and the last is the release.
class EnvelopePlayer {
public:
    void Start() { m_segment = 0; m_time = 0.0f; m_from = m_level = 0.0f; m_done = false; }
    void KeyOff(const adsr::Envelope& e) { if (e.count_0 > 0) Enter(std::min(e.count_0, 4) - 1); }
    bool Done() const { return m_done; }
    float Level() const { return m_level; }
    void Advance(const adsr::Envelope& e, float seconds) {
        const int count = std::clamp(e.count_0, 0, 4);
        for (int steps = 0; steps < 8 && !m_done; ++steps) {
            if (m_segment >= count) {
                m_done = true;
                m_level = 0.0f;
                return;
            }
            const adsr::Segment& s = e.segments_4[m_segment];
            const float left = s.seconds_8 - m_time;
            if (seconds < left) {
                m_time += seconds;
                m_level = m_from + (s.target_0 - m_from) * Bend(m_time / s.seconds_8, s.shape_4);
                return;
            }
            seconds -= std::max(left, 0.0f);
            m_level = s.target_0;
            if (s.kind_C == m_segment) {  // holds here until key-off
                m_from = m_level;
                m_time = s.seconds_8;
                return;
            }
            Enter(s.kind_C);
        }
    }

private:
    void Enter(int segment) { m_segment = segment; m_time = 0.0f; m_from = m_level; }
    // 0..1 over the segment; a negative shape moves fast first, a positive one last.
    static float Bend(float t, float shape) {
        if (std::fabs(shape) < 1.0e-3f) return t;
        return (1.0f - std::exp(shape * t)) / (1.0f - std::exp(shape));
    }
    int m_segment = 0;
    float m_time = 0.0f, m_from = 0.0f, m_level = 0.0f;
    bool m_done = false;
};

// Peak compressor, the same gain for every channel.
class Compressor {
public:
    void Process(const CompressorParams& p, float* samples, uint32_t frames, uint32_t channels) {
        const float attack = Coefficient(p.attackMs), release = Coefficient(p.releaseMs);
        const float slope = 1.0f - 1.0f / std::max(p.ratio, 1.0f);
        const float passThru = p.passThruGainDb <= -100.0f ? 0.0f : DbToGain(p.passThruGainDb);
        for (uint32_t i = 0; i < frames; ++i) {
            float* frame = samples + size_t(i) * channels;
            float peak = 0.0f;
            for (uint32_t c = 0; c < channels; ++c) peak = std::max(peak, std::fabs(frame[c]));
            m_envelope += (peak - m_envelope) * (peak > m_envelope ? attack : release);
            const float over = 20.0f * std::log10(std::max(m_envelope, 1.0e-6f)) - p.thresholdDb;
            const float gain = DbToGain(p.makeUpGainDb - std::max(over, 0.0f) * slope) + passThru;
            for (uint32_t c = 0; c < channels; ++c) frame[c] *= gain;
        }
    }

private:
    static float Coefficient(float ms) { return ms <= 0.0f ? 1.0f : 1.0f - std::exp(-1000.0f / (ms * kSampleRate)); }
    float m_envelope = 0.0f;
};

// Peak limiter: cuts at once, recovers over about 50 ms.
class Limiter {
public:
    void Process(float ceiling, float* samples, uint32_t frames, uint32_t channels) {
        constexpr float kRecover = 1.0f / (0.05f * kSampleRate);
        for (uint32_t i = 0; i < frames; ++i) {
            float* frame = samples + size_t(i) * channels;
            float peak = 0.0f;
            for (uint32_t c = 0; c < channels; ++c) peak = std::max(peak, std::fabs(frame[c]));
            const float wanted = peak > ceiling ? ceiling / peak : 1.0f;
            m_gain = std::min(wanted, m_gain + (1.0f - m_gain) * kRecover);
            for (uint32_t c = 0; c < channels; ++c) frame[c] *= m_gain;
        }
    }

private:
    float m_gain = 1.0f;
};

// First-order low-pass; the high-pass is what it takes away.
class OnePole {
public:
    void SetCutoff(float hz) { m_keep = hz >= 19900.0f ? 0.0f : std::exp(-kTwoPi * std::max(hz, 1.0f) / kSampleRate); }
    float LowPass(float in) { return m_state = in + (m_state - in) * m_keep; }

private:
    float m_keep = 0.0f, m_state = 0.0f;
};

// Delay line that smears a click into a run of small ones without colouring the sound.
class Diffuser {
public:
    explicit Diffuser(uint32_t length) : m_line(length) {}
    float Process(float in, float amount) {
        const float delayed = m_line[m_at];
        const float out = delayed - in * amount;
        m_line[m_at] = in + out * amount;
        m_at = (m_at + 1) % uint32_t(m_line.size());
        return out;
    }

private:
    std::vector<float> m_line;
    uint32_t m_at = 0;
};

// The room behind the LR1 class: after the pre-delay a group of early reflections spread over
// the room's size, and a dense tail that dies away over the decay time; the room's low-pass
// and high-pass shape both. NOTE: the console's network is unknown; the times, gains and
// frequencies are its parameters.
class Reverb {
public:
    void Set(const ReverbParams& p) {
        const float decay = std::clamp(p.decaySeconds_28, 0.05f, 30.0f);
        float energy = 0.0f;
        for (int i = 0; i < kLines; ++i) {
            m_feedback[i] = std::pow(10.0f, -3.0f * float(kLengths[i]) / (decay * kSampleRate));
            energy += 1.0f / (1.0f - m_feedback[i] * m_feedback[i]) / kLines;
        }
        // The tail is as loud for a long decay as for a short one.
        // NOTE: assumed; the presets give long rooms no lower late gain than short ones.
        m_late = p.lateGain_2C / std::sqrt(energy);
        m_gain = p.gain_10;
        m_early = p.earlyGain_1C;
        m_preDelay = Frames(p.preDelay_14, kPreDelay - 1);
        for (int side = 0; side < 2; ++side)
            for (int i = 0; i < kReflections; ++i)
                m_reflections[side][i] =
                    m_preDelay + Frames(kReflectionTimes[side][i] * p.earlySize_18, kPreDelay - 1 - m_preDelay);
        m_earlyDiffusion = std::clamp(p.earlyDiffusion_20, 0.0f, 0.75f);
        m_lateDiffusion = std::clamp(p.lateDiffusion_34, 0.0f, 1.0f) * 0.7f;
        for (OnePole& filter : m_damping) filter.SetCutoff(p.damping_30 * 20000.0f);
        for (int side = 0; side < 2; ++side) {
            m_earlyLowPass[side].SetCutoff(p.earlyLowPass_24 * 20000.0f);
            m_lowPass[side].SetCutoff(p.lowPass_38 * 20000.0f);
            m_highPass[side].SetCutoff(p.highPass_3C * 20000.0f);
        }
        m_highPassOn = p.highPass_3C > 0.0f;
    }

    // Two decorrelated outputs, for the left and right half of the room.
    void Process(const float* in, float* left, float* right, uint32_t frames) {
        for (uint32_t i = 0; i < frames; ++i) {
            m_pre[m_at] = in[i] * m_gain + 1.0e-20f;
            float out[2];
            for (int side = 0; side < 2; ++side) {
                float sum = 0.0f;
                for (int r = 0; r < kReflections; ++r) sum += Delayed(m_reflections[side][r]) * kReflectionGains[r];
                sum = m_earlyLowPass[side].LowPass(sum);
                for (Diffuser& diffuser : m_earlyDiffusers[side]) sum = diffuser.Process(sum, m_earlyDiffusion);
                out[side] = sum * m_early;
            }

            float feed = Delayed(m_preDelay);
            for (Diffuser& diffuser : m_lateDiffusers) feed = diffuser.Process(feed, m_lateDiffusion);
            float taps[kLines];
            float sum = 0.0f;
            for (int l = 0; l < kLines; ++l) {
                taps[l] = m_damping[l].LowPass(m_lines[l][m_lineAt[l]]) * m_feedback[l];
                sum += taps[l];
            }
            sum *= 2.0f / kLines;  // Householder feedback matrix
            for (int l = 0; l < kLines; ++l) {
                m_lines[l][m_lineAt[l]] = taps[l] - sum + feed;
                m_lineAt[l] = (m_lineAt[l] + 1) % kLengths[l];
            }
            out[0] += (taps[0] - taps[2] + taps[4] - taps[6]) * 0.5f * m_late;
            out[1] += (taps[1] - taps[3] + taps[5] - taps[7]) * 0.5f * m_late;

            for (int side = 0; side < 2; ++side) {
                out[side] = m_lowPass[side].LowPass(out[side]);
                if (m_highPassOn) out[side] -= m_highPass[side].LowPass(out[side]);
            }
            left[i] = out[0];
            right[i] = out[1];
            m_at = (m_at + 1) % kPreDelay;
        }
    }

private:
    static constexpr int kLines = 8, kReflections = 8;
    static constexpr uint32_t kPreDelay = 65536;
    static constexpr uint32_t kLengths[kLines] = {1433, 1601, 1867, 2053, 2251, 2399, 2617, 2797};
    // Where the reflections of the two sides come within the room's size (denser towards the
    // end) and how strong they are (together as loud as one).
    static constexpr float kReflectionTimes[2][kReflections] = {
        {0.0f, 0.171f, 0.317f, 0.453f, 0.587f, 0.719f, 0.853f, 0.967f},
        {0.0f, 0.139f, 0.281f, 0.421f, 0.547f, 0.683f, 0.811f, 1.0f}};
    static constexpr float kReflectionGains[kReflections] = {0.52f,  0.46f,  -0.41f, 0.36f,
                                                             -0.32f, 0.27f, 0.22f,  -0.17f};

    static uint32_t Frames(float seconds, uint32_t most) {
        return std::min(uint32_t(std::max(seconds, 0.0f) * kSampleRate), most);
    }
    float Delayed(uint32_t frames) const { return m_pre[(m_at + kPreDelay - frames) % kPreDelay]; }

    std::vector<float> m_pre = std::vector<float>(kPreDelay);
    uint32_t m_at = 0, m_preDelay = 0;
    uint32_t m_reflections[2][kReflections] = {};
    Diffuser m_earlyDiffusers[2][2] = {{Diffuser(241), Diffuser(83)}, {Diffuser(263), Diffuser(71)}};
    Diffuser m_lateDiffusers[4] = {Diffuser(142), Diffuser(107), Diffuser(379), Diffuser(277)};
    std::array<std::vector<float>, kLines> m_lines = [] {
        std::array<std::vector<float>, kLines> lines;
        for (int i = 0; i < kLines; ++i) lines[i].resize(kLengths[i]);
        return lines;
    }();
    std::array<uint32_t, kLines> m_lineAt{};
    std::array<float, kLines> m_feedback{};
    std::array<OnePole, kLines> m_damping;
    OnePole m_earlyLowPass[2], m_lowPass[2], m_highPass[2];
    bool m_highPassOn = false;
    float m_gain = 1.0f, m_early = 0.0f, m_late = 1.0f, m_earlyDiffusion = 0.0f, m_lateDiffusion = 0.0f;
};

// ---- speakers --------------------------------------------------------------------------------

uint32_t MainSpeakers() {
    const spk::Speakers& speakers = spk::GlobalSpeakers();
    return speakers.channelMaps_820[speakers.mode_0 % spk::kChannelMapCount].mainChannels_4;
}

float Wrap(float angle) {
    angle = std::fmod(angle, kTwoPi);
    return angle < 0.0f ? angle + kTwoPi : angle;
}

// Adds the power of a point source at `angle` to the two speakers around it.
void AddPoint(const spk::LayoutAngles& layout, float angle, float power, SlotGains& powers) {
    for (int from = 0; from < spk::kAngleSlots; ++from) {
        const float span = layout.spanNext_20[from];
        if (span <= 0.0f) continue;
        const float along = Wrap(angle - layout.angle_0[from]);
        if (along >= span) continue;
        int to = from;
        float best = kTwoPi;
        for (int slot = 0; slot < spk::kAngleSlots; ++slot) {
            if (layout.spanNext_20[slot] <= 0.0f || slot == from) continue;
            const float distance = std::fabs(Wrap(layout.angle_0[slot] - layout.angle_0[from]) - span);
            if (distance < best) {
                best = distance;
                to = slot;
            }
        }
        const float share = std::sin(along / span * kPi * 0.5f);
        powers[from] += power * (1.0f - share * share);
        powers[to] += power * share * share;
        return;
    }
}

SlotGains PanGains(const PanTap& tap) {
    SlotGains gains{};
    if (tap.level != 0.0f) {
        const uint32_t main = std::clamp<uint32_t>(MainSpeakers(), 2, 7);
        const spk::Speakers& speakers = spk::GlobalSpeakers();
        const spk::LayoutAngles& layout = speakers.active_4[main - 2];
        const int points = tap.spread < 0.05f ? 1 : tap.spread >= kTwoPi - 0.05f ? 0 : 9;
        if (points == 0) {
            int active = 0;
            for (int s = 0; s < spk::kAngleSlots; ++s) active += layout.spanNext_20[s] > 0.0f;
            for (int s = 0; s < spk::kAngleSlots; ++s)
                if (layout.spanNext_20[s] > 0.0f) gains[s] = 1.0f / float(active);
        } else {
            for (int i = 0; i < points; ++i) {
                const float offset = points == 1 ? 0.0f : (float(i) / float(points - 1) - 0.5f) * tap.spread;
                AddPoint(layout, tap.azimuth + offset, 1.0f / float(points), gains);
            }
        }
        for (float& gain : gains) gain = std::sqrt(gain) * tap.level;
    }
    gains[kLfe] = tap.lfe;
    return gains;
}

}  // namespace

// ---- voices -------------------------------------------------------------------------------------

// What the mixer keeps for a voice between blocks (the console: its states block).
struct VoiceDsp {
    alignas(16) uint8_t params[0x200] = {};
    bool playing = false;
    bool paused = false;
    bool stale = true;             // parameters changed since the filters were set
    EnvelopePlayer envelope;
    std::unique_ptr<VoiceSource> source;
    Biquad filters[5];
    std::array<SlotGains, 4> tapGains{};
    std::array<float, 3> sendGains{};
    float envelopeLevel = 0.0f;
    Compressor compressors[2];
    Limiter limiter;
    std::unique_ptr<Reverb> reverb;
};

namespace {

using r16::PoolVoice;

mod::ModuleHost* HostOf(PoolVoice& voice) { return reinterpret_cast<mod::ModuleHost*>(&voice); }
valloc::HwVoice* HwOf(PoolVoice& voice) { return reinterpret_cast<valloc::HwVoice*>(&voice); }

// Samples per frame of a voice's input bus.
uint32_t InputChannels(const PoolVoice& voice) {
    const uint32_t map = (voice.voice_18->layout_18->links_248[0].value >> 16) & 0xFF;
    return map == 0xFF ? kSlots : spk::GlobalSpeakers().channelMaps_820[map % spk::kChannelMapCount].channelCount_0;
}

// The voice connected to output port `port` (1..4); null when it takes no input.
PoolVoice* Target(PoolVoice& voice, int port) {
    auto* target = reinterpret_cast<PoolVoice*>(HostOf(voice)->links_20[port - 1]);
    return target && target->inputBus ? target : nullptr;
}

// Mixes one channel into a voice's bus, spread over the speakers; the gains glide from the
// last block's to the new ones. A bus without speakers gets the sum.
void MixToSpeakers(const float* samples, uint32_t frames, SlotGains& last, const SlotGains& now, PoolVoice* target) {
    if (!target) return;
    const uint32_t channels = InputChannels(*target);
    float* bus = target->inputBus;
    const float step = 1.0f / float(frames);
    if (channels != kSlots) {
        float gain = 0.0f;
        for (float g : now) gain = std::max(gain, g);
        for (uint32_t i = 0; i < frames; ++i)
            for (uint32_t c = 0; c < channels; ++c) bus[i * channels + c] += samples[i] * gain;
    } else {
        for (int slot = 0; slot < kSlots; ++slot) {
            float gain = last[slot];
            const float slope = (now[slot] - gain) * step;
            if (gain == 0.0f && slope == 0.0f) continue;
            for (uint32_t i = 0; i < frames; ++i, gain += slope) bus[i * kSlots + slot] += samples[i] * gain;
        }
    }
    last = now;
}

void MixMono(const float* samples, uint32_t frames, float& last, float now, PoolVoice* target) {
    if (target && (last != 0.0f || now != 0.0f)) {
        const uint32_t channels = InputChannels(*target);
        float gain = last;
        const float slope = (now - last) / float(frames);
        for (uint32_t i = 0; i < frames; ++i, gain += slope)
            for (uint32_t c = 0; c < channels; ++c) target->inputBus[i * channels + c] += samples[i] * gain;
    }
    last = now;
}

// Passes a speaker bus on as it is, scaled; the LFE channel has its own level.
void MixBus(const float* samples, uint32_t frames, float level, float lfe, PoolVoice* target) {
    if (!target) return;
    const uint32_t channels = InputChannels(*target);
    for (uint32_t i = 0; i < frames; ++i) {
        const float* in = samples + size_t(i) * kSlots;
        float* out = target->inputBus + size_t(i) * channels;
        if (channels == kSlots) {
            for (int slot = 0; slot < kSlots; ++slot) out[slot] += in[slot] * (slot == kLfe ? lfe : level);
        } else {
            float sum = 0.0f;
            for (int slot = 0; slot < kLfe; ++slot) sum += in[slot];
            for (uint32_t c = 0; c < channels; ++c) out[c] += sum * level;
        }
    }
}

// ---- samplers ----------------------------------------------------------------------------------

// Where the stages of a sampler class live in its parameter block.
struct SamplerLayout {
    uint32_t pitch, envelope, output;
    uint32_t stateId;          // source state module
    uint32_t queuedWord;       // its word that is set while a queued buffer waits
    uint32_t playedWord;       // samples played
    bool mp3;
};
constexpr SamplerLayout kPcmLayout = {0x28, 0x2C, 0x70, 0x00011C4F, 0x5C / 4, 0x3C / 4, false};
constexpr SamplerLayout kMp3Layout = {0x34, 0x38, 0x7C, 0x0001FCB0, 0x1C4 / 4, 0x18 / 4, true};
constexpr SamplerLayout kMp3SurroundLayout = {0x34, 0x38, 0, 0x00010001, 0x1C4 / 4, 0x18 / 4, true};

SourceRegion RegionOf(const SamplerLayout& layout, const uint8_t* params) {
    SourceRegion region;
    if (layout.mp3) {
        const auto* p = reinterpret_cast<const valloc::Mp3VoiceParams*>(params);
        region.format = SourceFormat::Mp3;
        region.data = p->frames_4;
        region.bytes = p->loopWord_8;
        region.loops = p->loopWord_10 != 0;
        region.loopData = p->frames_4;
        region.mp3Skip = p->field_18;     // field_14 is the frame size
        region.mp3Samples = p->field_1C;
        region.command = p->field_2C;
        return region;
    }
    const auto* p = reinterpret_cast<const valloc::SamplerVoiceParams*>(params);
    region.format = p->format_0 == 1 ? SourceFormat::Pcm16 : SourceFormat::Adpcm;
    region.data = p->data_14;
    region.bytes = p->size_20;
    region.samples = p->sampleCount_4;
    region.loops = p->loopStart_8 >= 0;
    region.loopStart = region.loops ? uint32_t(p->loopStart_8) : 0;
    region.loopEnd = std::min(p->loopEnd_C, p->sampleCount_4);
    region.loopData = p->loopData_1C;
    region.command = p->field_24;
    return region;
}

uint32_t* SourceStates(PoolVoice& voice, const SamplerLayout& layout) {
    void* states = nullptr;
    mod::GetModuleStates(HostOf(voice), &layout.stateId, &states);
    return static_cast<uint32_t*>(states);
}

void StartSampler(PoolVoice& voice, VoiceDsp& dsp, const SamplerLayout& layout) {
    const SourceRegion region = RegionOf(layout, dsp.params);
    // The surround sampler's format word is taken as its channel count (up to 5.1).
    const uint32_t format = layout.mp3 ? reinterpret_cast<const valloc::Mp3VoiceParams*>(dsp.params)->format_20 : 1;
    const uint32_t channels = format == 2 ? 2 : layout.mp3 && layout.output == 0 ? std::clamp(format, 1u, 6u) : 1;
    dsp.source = std::make_unique<VoiceSource>(region, channels);
    dsp.envelope.Start();
    dsp.envelopeLevel = 0.0f;
    for (Biquad& filter : dsp.filters) filter.Clear();
    if (uint32_t* states = SourceStates(voice, layout)) states[layout.queuedWord] = states[layout.playedWord] = 0;
}

// False once the sound is over.
bool RenderSampler(PoolVoice& voice, VoiceDsp& dsp, const SamplerLayout& layout, const Block& block) {
    const auto& envelope = *reinterpret_cast<const adsr::Envelope*>(dsp.params + layout.envelope);
    const auto& out = *reinterpret_cast<const valloc::VoiceOutputParams*>(dsp.params + layout.output);
    const uint32_t channels = dsp.source->Channels();

    float samples[kMaxMp3Channels][kMaxFrames];
    float* outputs[kMaxMp3Channels];
    for (uint32_t c = 0; c < kMaxMp3Channels; ++c) outputs[c] = samples[c];
    const float pitch = *reinterpret_cast<const float*>(dsp.params + layout.pitch);
    const bool more = dsp.source->Read(outputs, block.frames, std::clamp(std::fabs(pitch), 0.0f, 16.0f));

    // The envelope moves in small steps with a ramp in between.
    constexpr uint32_t kStep = 32;
    for (uint32_t at = 0; at < block.frames; at += kStep) {
        const uint32_t count = std::min(kStep, block.frames - at);
        dsp.envelope.Advance(envelope, float(count) / kSampleRate);
        const float target = dsp.envelope.Level();
        const float slope = (target - dsp.envelopeLevel) / float(count);
        for (uint32_t i = 0; i < count; ++i) {
            dsp.envelopeLevel += slope;
            for (uint32_t c = 0; c < channels; ++c) samples[c][at + i] *= dsp.envelopeLevel;
        }
        dsp.envelopeLevel = target;
    }

    if (layout.output != 0) {
        if (dsp.stale)
            for (int f = 0; f < 5; ++f) dsp.filters[f].Set(out.filters_C[f]);
        // NOTE: the block's first words are the distortion module (mode, drive, level).
        if (out.field_0 != 0)
            for (uint32_t c = 0; c < channels; ++c)
                for (uint32_t i = 0; i < block.frames; ++i)
                    samples[c][i] = std::tanh(samples[c][i] * out.gainA_4) * out.gainB_8;
    }
    // Stereo runs through the filters interleaved, so both channels share their settings.
    if (channels == 2) {
        float frames[kMaxFrames * 2];
        for (uint32_t i = 0; i < block.frames; ++i) {
            frames[i * 2] = samples[0][i];
            frames[i * 2 + 1] = samples[1][i];
        }
        for (Biquad& filter : dsp.filters) filter.Process(frames, block.frames, 2);
        for (uint32_t i = 0; i < block.frames; ++i) {
            samples[0][i] = frames[i * 2];
            samples[1][i] = frames[i * 2 + 1];
        }
    } else if (channels == 1) {
        for (Biquad& filter : dsp.filters) filter.Process(samples[0], block.frames, 1);
    }   // surround: the submix voice filters

    if (layout.output == 0) {
        // Surround sampler: its channels go straight into the submix voice's bus.
        // Channel order of the data: front left, front right, centre, LFE, surround left and
        // right (the library's own speaker table for 5.1 streams); that of the bus is the 5.1
        // map's, see RenderSubmix. A lone channel is the centre.
        static constexpr uint32_t kBusOf[6] = {1, 4, 0, 5, 2, 3};
        if (PoolVoice* target = Target(voice, 1)) {
            const uint32_t width = InputChannels(*target);
            for (uint32_t c = 0; c < channels; ++c) {
                const uint32_t slot = channels == 1 ? 0 : kBusOf[c];
                if (slot >= width) continue;
                for (uint32_t i = 0; i < block.frames; ++i) target->inputBus[i * width + slot] += samples[c][i];
            }
        }
    } else {
        // NOTE: the output stage names of VoiceOutputParams start one word off: tapCount_6C
        // and what follows is the mixer setup, ranges_78 the pan taps, distortionMode_5C..
        // the three aux send levels.
        const uint32_t taps = std::clamp<uint32_t>(out.tapCount_6C, 1, 4);
        const auto* pan = reinterpret_cast<const PanTap*>(out.ranges_78);
        for (uint32_t t = 0; t < 4; ++t) {
            const uint32_t channel = channels == 2 ? (t & 1) : 0;
            PanTap tap = t < taps ? pan[t] : PanTap{};
            if (channels == 2) {
                // A stereo sound keeps its image: each side at its own speaker angle, turned
                // and scaled by the first tap.
                if (t >= 2) continue;
                const bool own = (out.routing_74 & 0x1000) != 0;
                const float side = own ? out.speakerAngles_C4[t == 0 ? 1 : 6] : t == 0 ? kPi / 4 : -kPi / 4;
                tap = {pan[0].azimuth + side, 0.0f, pan[0].level, pan[0].lfe * 0.5f};
            }
            MixToSpeakers(samples[channel], block.frames, dsp.tapGains[t], PanGains(tap), Target(voice, 1));
        }
        const float* sends = reinterpret_cast<const float*>(&out.distortionMode_5C);
        if (channels == 2)
            for (uint32_t i = 0; i < block.frames; ++i) samples[0][i] = 0.5f * (samples[0][i] + samples[1][i]);
        for (int s = 0; s < 3; ++s)
            MixMono(samples[0], block.frames, dsp.sendGains[s], sends[s], Target(voice, 2 + s));
    }

    if (uint32_t* states = SourceStates(voice, layout)) {
        states[layout.playedWord] = dsp.source->Played();
        states[layout.queuedWord] = dsp.source->HasQueued() ? 1 : 0;
    }
    return more && !dsp.envelope.Done();
}

// ---- effect, bus and output voices ---------------------------------------------------------------

void RenderAuxSink(PoolVoice& voice, VoiceDsp& dsp, const Block& block) {
    MixMono(voice.inputBus, block.frames, dsp.sendGains[0], *reinterpret_cast<const float*>(dsp.params),
            Target(voice, 1));
}

void RenderReverb(PoolVoice& voice, VoiceDsp& dsp, const Block& block) {
    const auto& p = *reinterpret_cast<const ReverbParams*>(dsp.params);
    if (!dsp.reverb) dsp.reverb = std::make_unique<Reverb>();
    if (dsp.stale) {
        dsp.reverb->Set(p);
        dsp.filters[0].Set(p.filter_54);
    }
    float left[kMaxFrames], right[kMaxFrames];
    dsp.reverb->Process(voice.inputBus, left, right, block.frames);
    float frames[kMaxFrames * 2];
    for (uint32_t i = 0; i < block.frames; ++i) {
        frames[i * 2] = left[i] * p.level_0;
        frames[i * 2 + 1] = right[i] * p.level_0;
    }
    dsp.filters[0].Process(frames, block.frames, 2);
    for (uint32_t i = 0; i < block.frames; ++i) {
        left[i] = frames[i * 2];
        right[i] = frames[i * 2 + 1];
    }
    // The first tap's gains, split into a left and a right half; the centre gets both.
    SlotGains gains = PanGains(p.taps_74[0]);
    if (p.setup_64.mainChannels == 4 && p.taps_74[2].level > 0.0f) {
        for (int t = 1; t < 4; ++t) {
            const SlotGains more = PanGains(p.taps_74[t]);
            for (int s = 0; s < kSlots; ++s) gains[s] = std::sqrt(gains[s] * gains[s] + more[s] * more[s]);
        }
    }
    gains[kLfe] = 0.0f;
    SlotGains leftGains = gains, rightGains = gains;
    for (int s : {kFrontRight, kSideRight, kBackRight}) leftGains[s] = 0.0f;
    for (int s : {kFrontLeft, kSideLeft, kBackLeft}) rightGains[s] = 0.0f;
    MixToSpeakers(left, block.frames, dsp.tapGains[0], leftGains, Target(voice, 1));
    MixToSpeakers(right, block.frames, dsp.tapGains[1], rightGains, Target(voice, 1));
}

void Scale(float* samples, size_t count, float gain) {
    if (gain != 1.0f)
        for (size_t i = 0; i < count; ++i) samples[i] *= gain;
}

void RenderPremaster(PoolVoice& voice, VoiceDsp& dsp, const Block& block) {
    const auto& p = *reinterpret_cast<const PremasterParams*>(dsp.params);
    float* bus = voice.inputBus;
    if (dsp.stale)
        for (int b = 0; b < 4; ++b) dsp.filters[b].Set(p.eq_4[b]);
    Scale(bus, size_t(block.frames) * kSlots, p.preGain_0);
    for (int b = 0; b < 4; ++b) dsp.filters[b].Process(bus, block.frames, kSlots);
    for (int c = 0; c < 2; ++c)
        if (p.compressorOn_44[c]) dsp.compressors[c].Process(p.compressors_54[c], bus, block.frames, kSlots);
    MixBus(bus, block.frames, p.pan_A0.level, p.pan_A0.lfe, Target(voice, 1));
    MixBus(bus, block.frames, p.headsetLevel_BC, 0.0f, Target(voice, 3));
}

void RenderMaster(PoolVoice& voice, VoiceDsp& dsp, const Block& block) {
    const auto& p = *reinterpret_cast<const MasterParams*>(dsp.params);
    float* bus = voice.inputBus;
    if (dsp.stale)
        for (int b = 0; b < 4; ++b) dsp.filters[b].Set(p.eq_14[b]);
    Scale(bus, size_t(block.frames) * kSlots, p.preGain_10);
    for (int b = 0; b < 4; ++b) dsp.filters[b].Process(bus, block.frames, kSlots);
    for (int c = 0; c < 2; ++c)
        if (p.compressorOn_54[c]) dsp.compressors[c].Process(p.compressors_64[c], bus, block.frames, kSlots);
    if (p.limiterOn_94[0])
        dsp.limiter.Process(DbToGain(std::min(p.limiters_9C[0].ceilingDb, 0.0f)), bus, block.frames, kSlots);
    MixBus(bus, block.frames, p.pan_D0.level, p.pan_D0.lfe, Target(voice, 1));
}

// Speaker slots to the channel order of the PC's outputs: front left / right, centre, LFE,
// back left / right, side left / right (5.1 has only one surround pair). Layouts with fewer
// speakers never get anything on the slots they lack, except from multichannel sounds.
void RenderOutput(PoolVoice& voice, const Block& block) {
    constexpr float kFold = 0.70710678f;
    const float* in = voice.inputBus;
    float* out = block.output;
    for (uint32_t i = 0; i < block.frames; ++i, in += kSlots, out += block.outputChannels) {
        float channels[8] = {in[kFrontLeft], in[kFrontRight], in[kCentre], in[kLfe],
                             in[kBackLeft], in[kBackRight], in[kSideLeft], in[kSideRight]};
        if (block.outputChannels < 6) {
            channels[0] += kFold * (in[kCentre] + in[kSideLeft] + in[kBackLeft]);
            channels[1] += kFold * (in[kCentre] + in[kSideRight] + in[kBackRight]);
        } else if (block.outputChannels < 8) {
            channels[4] += in[kSideLeft];
            channels[5] += in[kSideRight];
        }
        for (uint32_t c = 0; c < std::min(block.outputChannels, 8u); ++c)
            out[c] += std::clamp(channels[c], -1.0f, 1.0f);
    }
}

const SamplerLayout* SamplerLayoutOf(uint32_t sid) {
    switch (sid) {
    case brb::kSidSamplerFatMono: return &kPcmLayout;
    case brb::kSidMp3SamplerFatMono:
    case brb::kSidMp3SamplerFatStereo: return &kMp3Layout;
    case brb::kSidMp3SamplerSurround: return &kMp3SurroundLayout;
    default: return nullptr;
    }
}

// The submix voice of surround MP3 voices: 5.1 input, the sampler's output stage behind it.
void RenderSubmix(PoolVoice& voice, VoiceDsp& dsp, const Block& block) {
    // Channel order of the 5.1 map: centre, front left, side left, side right, front right, LFE.
    static constexpr int kSlotOf[6] = {kCentre, kFrontLeft, kSideLeft, kSideRight, kFrontRight, kLfe};
    PoolVoice* target = Target(voice, 1);
    const auto* taps = reinterpret_cast<const PanTap*>(dsp.params + 0x78);
    if (!target || InputChannels(*target) != kSlots) return;
    if (dsp.stale)
        for (int f = 0; f < 5; ++f)
            dsp.filters[f].Set(*reinterpret_cast<const r16::FilterParams*>(dsp.params + 0xC + f * 0x10));
    for (Biquad& filter : dsp.filters) filter.Process(voice.inputBus, block.frames, 6);
    for (uint32_t i = 0; i < block.frames; ++i)
        for (int c = 0; c < 6; ++c)
            target->inputBus[i * kSlots + kSlotOf[c]] += voice.inputBus[i * 6 + c] * taps[0].level;
}

void RenderVoice(uint32_t sid, PoolVoice& voice, const Block& block) {
    const mod::ModuleLayout* layout = voice.voice_18->layout_18;
    const uint8_t* params = voice.params_10 + 0x18 + (layout->instance_244 | 1) * 8;
    const size_t bytes = std::min<size_t>(layout->paramOffsets_28[31], sizeof(VoiceDsp::params));
    if (!voice.dsp) voice.dsp = new VoiceDsp;
    VoiceDsp& dsp = *voice.dsp;
    const SamplerLayout* sampler = SamplerLayoutOf(sid);

    valloc::VoiceCommands commands;
    if (valloc::TakeVoiceCommands(HwOf(voice), &commands, dsp.params, params, bytes)) {
        if (commands.stop && dsp.playing) {
            dsp.playing = false;
            valloc::ReportVoiceFinished(HwOf(voice));
        }
        if (commands.start) {
            dsp.playing = true;
            dsp.paused = false;
            dsp.stale = true;
            dsp.tapGains = {};
            dsp.sendGains = {};
            if (sampler) StartSampler(voice, dsp, *sampler);
            valloc::ReportVoiceStarted(HwOf(voice));
        }
        if (commands.changedModules) dsp.stale = true;
        if (dsp.playing) {
            if (sampler && !commands.start && (commands.changedModules & 1)) {
                const SourceRegion region = RegionOf(*sampler, dsp.params);
                if (region.command == kQueueBuffer) dsp.source->Queue(region);
            }
            if (commands.keyOff && sampler)
                dsp.envelope.KeyOff(*reinterpret_cast<const adsr::Envelope*>(dsp.params + sampler->envelope));
            if (commands.pause || commands.resume) {
                dsp.paused = commands.pause;
                valloc::ReportVoicePaused(HwOf(voice), dsp.paused);
            }
        }
    }

    if (dsp.playing && !dsp.paused) {
        if (sampler) {
            if (!RenderSampler(voice, dsp, *sampler, block)) {
                dsp.playing = false;
                dsp.source.reset();
                valloc::ReportVoiceFinished(HwOf(voice));
            }
        } else {
            switch (sid) {
            case brb::kSidSubmixFat: RenderSubmix(voice, dsp, block); break;
            case brb::kSidAuxSinkMono: RenderAuxSink(voice, dsp, block); break;
            case brb::kSidLr1: RenderReverb(voice, dsp, block); break;
            case brb::kSidPremasterGroupSubmix: RenderPremaster(voice, dsp, block); break;
            case brb::kSidMasterStandard: RenderMaster(voice, dsp, block); break;
            case brb::kSidOutputPrimary: RenderOutput(voice, block); break;
            // NOTE: the headset chain (master headset, secondary output) carries chat audio to
            // a second device, which the PC version does not open.
            default: break;
            }
        }
        dsp.stale = false;
    }
    // The next block's mix starts from silence.
    if (voice.inputBus)
        std::fill(voice.inputBus, voice.inputBus + size_t(block.frames) * InputChannels(voice), 0.0f);
}

}  // namespace

void RenderUnit(r16::BrbSource& unit, const Block& block) {
    if (block.frames > kMaxFrames) return;
    for (uint32_t v = 0; v < unit.count_98; ++v)
        if (unit.inUse_A4[v / 32] & (1u << (v % 32))) RenderVoice(unit.keyHi_10, unit.voices_90[v], block);
}

void ReleaseUnit(r16::BrbSource& unit) {
    for (uint32_t v = 0; v < unit.count_98; ++v) {
        delete unit.voices_90[v].dsp;
        unit.voices_90[v].dsp = nullptr;
    }
}

}  // namespace snd::mix

#include "middleware/bink/BinkSoundOutput.h"

#include <algorithm>
#include <cmath>
#include <deque>
#include <map>
#include <mutex>
#include <utility>
#include <vector>

namespace bink {
namespace {

// Speaker layout of the output port: 2 (stereo) or 8 (7.1). The console's
// BinkOpenLibAudio picks it; the PC mix-down is stereo either way, but the layout
// decides how many speaker volumes a channel takes.
uint32_t g_speakerCount = 2;

// One movie track's channel ("BINKSND" on the console): its queued sound, kept as
// stereo float frames at the track's own rate, and the channel controls.
struct TrackQueue {
    uint32_t sampleRate = 48000;
    std::deque<float> left, right;
    std::vector<float> submitted;  // stereo frames waiting for Commit()
    double readPos = 0.0;  // fractional position into the queue when resampling
    float pan = 0.5f;      // 0 = left, 0.5 = centre, 1 = right
    bool on = true;        // SetOnOff
    bool paused = false;   // Pause
    float speakers[8] = {1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f};
};

// The channel volume curve: 0..0xFFFF where 0x7FFF is unity, raised to the 5/3
// power so the slider feels linear in loudness.
// @func 0x007B13C4 BinkSndVolume (libaudio)
float VolumeCurve(int32_t volume)
{
    volume = std::clamp(volume, 0, 0xFFFF);
    return std::pow(float(volume) / 32767.0f, 5.0f / 3.0f);
}

// Pan 0..0x10000 (0x8000 = centre) as a 0..1 position.
// @func 0x007B0E50 BinkSndPan (libaudio)
float PanPosition(int32_t pan)
{
    return float(std::clamp(pan, 0, 0x10000)) / 65536.0f;
}

// How much of a track's left and right channel each side of the stereo output gets.
struct StereoGains {
    float leftToLeft = 1.0f, leftToRight = 0.0f;
    float rightToLeft = 0.0f, rightToRight = 1.0f;
};

// The speakers in the order front left, front right, centre, low frequencies, then pairs of
// left and right surround speakers. The game sends each track to some of them; on a stereo
// output the centre goes to both sides and the surrounds to their own, 3 dB lower.
StereoGains DownmixSpeakers(const int32_t levels[8], uint32_t channels)
{
    constexpr float kHalfPower = 0.70710678f;
    const auto level = [levels](int speaker) { return float(levels[speaker]) / 32768.0f; };
    const float middle = (level(2) + level(3)) * kHalfPower;
    const float left = level(0) + std::max(level(4), level(6)) * kHalfPower;
    const float right = level(1) + std::max(level(5), level(7)) * kHalfPower;
    if (channels == 1)
        return { left + middle, right + middle, 0.0f, 0.0f };   // both channels are the same one
    // The channels of a stereo track take turns over its speakers.
    return { left + middle * 0.5f, middle * 0.5f, middle * 0.5f, right + middle * 0.5f };
}

class PcSoundOutput final : public SoundOutput {
public:
    void Submit(const void* movie, uint32_t trackId, const int16_t* pcm, size_t frames,
                uint32_t channels, uint32_t sampleRate, int32_t volume,
                const int32_t* speakerLevels) override {
        if (!pcm || frames == 0 || channels == 0)
            return;
        const StereoGains gains = speakerLevels ? DownmixSpeakers(speakerLevels, channels) : StereoGains{};
        // Bink volumes run 0..0x8000; the curve takes 0x7FFF as unity.
        const float master = VolumeCurve(std::min(volume, 0x7FFF));
        std::lock_guard<std::mutex> guard(lock_);
        TrackQueue& q = OpenChannel(movie, trackId, sampleRate);
        for (size_t i = 0; i < frames; ++i) {
            const int16_t* f = pcm + i * channels;
            float l = f[0], r = channels > 1 ? f[1] : f[0];
            // Centre and LFE (channels 2/3) go half to each side; further channels
            // alternate left/right like the surround pairs.
            for (uint32_t c = 2; c < channels; ++c) {
                if (c < 4) { l += 0.5f * f[c]; r += 0.5f * f[c]; }
                else if (c & 1) r += f[c];
                else l += f[c];
            }
            q.submitted.push_back((l * gains.leftToLeft + r * gains.rightToLeft) * master);
            q.submitted.push_back((l * gains.leftToRight + r * gains.rightToRight) * master);
        }
    }

    void Commit(const void* movie) override {
        ForChannels(movie, ~0u, [](TrackQueue& q) {
            for (size_t i = 0; i + 1 < q.submitted.size(); i += 2) {
                q.left.push_back(q.submitted[i]);
                q.right.push_back(q.submitted[i + 1]);
            }
            q.submitted.clear();
        });
    }

    size_t Queued(const void* movie, uint32_t trackId) const override {
        std::lock_guard<std::mutex> guard(lock_);
        auto it = tracks_.find({movie, trackId});
        if (it == tracks_.end())
            return 0;
        const double left = double(it->second.left.size()) - it->second.readPos;
        return left > 0 ? size_t(left) : 0;
    }

    void SetMoviePaused(const void* movie, bool paused) override { SetPaused(movie, paused); }

    void Stop(const void* movie) override {
        std::lock_guard<std::mutex> guard(lock_);
        for (auto it = tracks_.begin(); it != tracks_.end();)
            it = it->first.first == movie ? CloseChannel(it) : std::next(it);
    }

    // Opens a track's channel on first use with the defaults: full volume, centred,
    // on, every speaker at unity. The console version also links the channel into the
    // output's list and opens the audio port with the first channel.
    // @func 0x007B1030 BinkSndOpen (libaudio)
    TrackQueue& OpenChannel(const void* movie, uint32_t trackId, uint32_t sampleRate) {
        auto [it, created] = tracks_.try_emplace({movie, trackId});
        if (sampleRate)
            it->second.sampleRate = sampleRate;
        (void)created;
        return it->second;
    }

    // Drops a channel and its queued sound (the console silences the port block and
    // closes the port when the last channel goes).
    // @func 0x007B1280 BinkSndClose (libaudio)
    std::map<std::pair<const void*, uint32_t>, TrackQueue>::iterator CloseChannel(
        std::map<std::pair<const void*, uint32_t>, TrackQueue>::iterator it) {
        return tracks_.erase(it);
    }

    // Applies `fn` to every channel of `movie` (all tracks when trackId is ~0u).
    template <typename Fn>
    void ForChannels(const void* movie, uint32_t trackId, Fn fn) {
        std::lock_guard<std::mutex> guard(lock_);
        for (auto& [key, q] : tracks_)
            if (key.first == movie && (trackId == ~0u || key.second == trackId))
                fn(q);
    }

    // @func 0x007B0E84 BinkSndOnOff (libaudio)
    bool SetOn(const void* movie, uint32_t trackId, bool on) {
        ForChannels(movie, trackId, [&](TrackQueue& q) { q.on = on; });
        return on;
    }

    // Pauses or resumes a movie's channels. A paused channel keeps its queue; the
    // console clears the port block once nothing is left playing, which the PC mix
    // does by producing silence for it.
    // @func 0x007B0EC0 BinkSndPause (libaudio)
    bool SetPaused(const void* movie, bool paused) {
        ForChannels(movie, ~0u, [&](TrackQueue& q) { q.paused = paused; });
        return paused;
    }

    // Takes up to eight per-speaker volumes (clamped to the port's speaker count);
    // the rest go silent.
    // @func 0x007B0F98 BinkSndSpeakerVols (libaudio)
    void SetSpeakerVolumes(const void* movie, uint32_t trackId, const float* volumes, uint32_t count) {
        count = std::min({count, 8u, g_speakerCount});
        ForChannels(movie, trackId, [&](TrackQueue& q) {
            for (uint32_t i = 0; i < 8; ++i)
                q.speakers[i] = i < count ? volumes[i] : 0.0f;
        });
    }

    void SetPan(const void* movie, uint32_t trackId, int32_t pan) {
        const float position = PanPosition(pan);
        ForChannels(movie, trackId, [&](TrackQueue& q) { q.pan = position; });
    }

    // Mixes every playing channel into the output block (the console's Ready
    // callback fills the libaudio port the same way: resample, pan, sum, clamp).
    // @func 0x007B1430 BinkSndReady (libaudio)
    size_t Mix(int16_t* out, size_t frames, uint32_t outRate) {
        std::fill(out, out + frames * 2, int16_t(0));
        if (!outRate)
            return 0;
        std::vector<float> acc(frames * 2, 0.0f);
        size_t produced = 0;
        std::lock_guard<std::mutex> guard(lock_);
        for (auto& [key, q] : tracks_) {
            if (q.paused)
                continue;
            const double step = double(q.sampleRate) / double(outRate);
            // Equal-gain pan law with the front speaker volumes; a channel switched
            // off still consumes its sound so it stays in step with the picture.
            const float gainL = q.on ? std::min(1.0f, 2.0f * (1.0f - q.pan)) * q.speakers[0] : 0.0f;
            const float gainR = q.on ? std::min(1.0f, 2.0f * q.pan) * q.speakers[1] : 0.0f;
            size_t n = 0;
            for (; n < frames; ++n) {
                const size_t i = size_t(q.readPos);
                if (i + 1 >= q.left.size())
                    break;
                const float t = float(q.readPos - double(i));  // linear resample
                acc[n * 2] += (q.left[i] + (q.left[i + 1] - q.left[i]) * t) * gainL;
                acc[n * 2 + 1] += (q.right[i] + (q.right[i + 1] - q.right[i]) * t) * gainR;
                q.readPos += step;
            }
            const size_t consumed = std::min(size_t(q.readPos), q.left.size());
            q.left.erase(q.left.begin(), q.left.begin() + consumed);
            q.right.erase(q.right.begin(), q.right.begin() + consumed);
            q.readPos -= double(consumed);
            produced = std::max(produced, n);
        }
        for (size_t i = 0; i < frames * 2; ++i)
            out[i] = int16_t(std::clamp(acc[i], -32768.0f, 32767.0f));
        return produced;
    }

private:
    mutable std::mutex lock_;
    std::map<std::pair<const void*, uint32_t>, TrackQueue> tracks_;
};

PcSoundOutput& Output() {
    // Never destroyed: Bink's sound thread uses it until the very end of the program.
    static PcSoundOutput* const output = new PcSoundOutput;
    return *output;
}

}  // namespace

SoundOutput* OpenPcSoundOutput(void* /*param*/) { return &Output(); }

bool InstallPcSoundOutput() { return SetSoundSystem(OpenPcSoundOutput, nullptr); }

// BinkOpenLibAudio: picks the port's speaker layout (up to 2 channels -> stereo,
// otherwise 7.1) and returns the open function to pass to SetSoundSystem.
// @func 0x007B0E90 BinkOpenLibAudio
SoundSystemOpen OpenLibAudio(uint32_t speakers) {
    g_speakerCount = speakers <= 2 ? speakers : 8;
    return OpenPcSoundOutput;
}

void SetMovieSoundPan(const void* movie, uint32_t trackId, int32_t pan) { Output().SetPan(movie, trackId, pan); }
bool SetMovieSoundOn(const void* movie, uint32_t trackId, bool on) { return Output().SetOn(movie, trackId, on); }
bool PauseMovieSound(const void* movie, bool paused) { return Output().SetPaused(movie, paused); }
void SetMovieSoundSpeakerVolumes(const void* movie, uint32_t trackId, const float* volumes, uint32_t count) {
    Output().SetSpeakerVolumes(movie, trackId, volumes, count);
}

size_t MixMovieSound(int16_t* out, size_t frames, uint32_t sampleRate) {
    return out ? Output().Mix(out, frames, sampleRate) : 0;
}

}  // namespace bink

#include "middleware/bink/BinkSoundOutput.h"

#include <algorithm>
#include <deque>
#include <map>
#include <mutex>
#include <utility>
#include <vector>

namespace bink {
namespace {

// One movie track's queued sound, kept as stereo float frames at the track's own rate.
struct TrackQueue {
    uint32_t sampleRate = 48000;
    std::deque<float> left, right;
    double readPos = 0.0;  // fractional position into the queue when resampling
};

class PcSoundOutput final : public SoundOutput {
public:
    void Submit(const void* movie, uint32_t trackId, const int16_t* pcm, size_t frames,
                uint32_t channels, uint32_t sampleRate, int32_t volume,
                const int32_t* speakerLevels) override {
        if (!pcm || frames == 0 || channels == 0)
            return;
        // The front left/right speaker shares become the stereo gains.
        float gainL = 1.0f, gainR = 1.0f;
        if (speakerLevels) {
            gainL = float(speakerLevels[0]) / 32768.0f;
            gainR = float(speakerLevels[1]) / 32768.0f;
        }
        const float master = float(volume) / 32768.0f / 32768.0f;
        std::lock_guard<std::mutex> guard(lock_);
        TrackQueue& q = tracks_[{movie, trackId}];
        q.sampleRate = sampleRate ? sampleRate : 48000;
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
            q.left.push_back(l * gainL * master);
            q.right.push_back(r * gainR * master);
        }
    }

    size_t Queued(const void* movie, uint32_t trackId) const override {
        std::lock_guard<std::mutex> guard(lock_);
        auto it = tracks_.find({movie, trackId});
        if (it == tracks_.end())
            return 0;
        const double left = double(it->second.left.size()) - it->second.readPos;
        return left > 0 ? size_t(left) : 0;
    }

    void Stop(const void* movie) override {
        std::lock_guard<std::mutex> guard(lock_);
        for (auto it = tracks_.begin(); it != tracks_.end();)
            it = it->first.first == movie ? tracks_.erase(it) : std::next(it);
    }

    size_t Mix(int16_t* out, size_t frames, uint32_t outRate) {
        std::fill(out, out + frames * 2, int16_t(0));
        if (!outRate)
            return 0;
        std::vector<float> acc(frames * 2, 0.0f);
        size_t produced = 0;
        std::lock_guard<std::mutex> guard(lock_);
        for (auto& [key, q] : tracks_) {
            const double step = double(q.sampleRate) / double(outRate);
            size_t n = 0;
            for (; n < frames; ++n) {
                const size_t i = size_t(q.readPos);
                if (i + 1 >= q.left.size())
                    break;
                const float t = float(q.readPos - double(i));  // linear resample
                acc[n * 2] += q.left[i] + (q.left[i + 1] - q.left[i]) * t;
                acc[n * 2 + 1] += q.right[i] + (q.right[i + 1] - q.right[i]) * t;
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
    static PcSoundOutput output;
    return output;
}

}  // namespace

SoundOutput* OpenPcSoundOutput(void* /*param*/) { return &Output(); }

bool InstallPcSoundOutput() { return SetSoundSystem(OpenPcSoundOutput, nullptr); }

size_t MixMovieSound(int16_t* out, size_t frames, uint32_t sampleRate) {
    return out ? Output().Mix(out, frames, sampleRate) : 0;
}

}  // namespace bink

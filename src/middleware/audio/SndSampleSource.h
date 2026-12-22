// Sample sources of the synth's voices: decode PCM, ADPCM and MP3 voice data at a playback rate,
// with loops and queued follow-up buffers (streams).
#pragma once

#include <array>
#include <cstdint>
#include <memory>

#include "middleware/audio/SndMp3.h"

namespace snd::mix {

enum class SourceFormat : uint8_t { Adpcm, Pcm16, Mp3 };

constexpr uint32_t kQueueBuffer = 2;  // SourceRegion::command: play after the current region

// A stretch of voice data (addresses as in SndVoiceMemory.h). PCM is 16-bit big-endian and
// ADPCM the SPU's 16-byte blocks of 28 samples, as in the game's files. MP3 data is whole
// frames; its length comes from its header and a loop goes over all of it.
struct SourceRegion {
    SourceFormat format = SourceFormat::Adpcm;
    uint32_t data = 0;
    uint32_t bytes = 0;
    uint32_t samples = 0;
    bool loops = false;
    uint32_t loopStart = 0, loopEnd = 0;  // samples
    uint32_t loopData = 0;                // data of the loop start
    uint32_t mp3Skip = 0;                 // samples to drop at the start (codec delay)
    uint32_t mp3Samples = 0;              // samples to play, 0 = all
    uint32_t command = 0;
};

class VoiceSource {
public:
    VoiceSource(const SourceRegion& region, uint32_t channels);

    uint32_t Channels() const { return m_channels; }
    // Samples of the source used so far (over all regions and loops).
    uint32_t Played() const { return m_played; }
    void Queue(const SourceRegion& region);
    bool HasQueued() const { return m_hasQueued; }

    // Produces `frames` samples per channel at `rate` source samples per output sample.
    // False once the data has run out (the rest of the block is silent).
    bool Read(float* const* out, uint32_t frames, float rate);

private:
    static constexpr uint32_t kBlockSamples = 28;
    static constexpr uint32_t kMaxChannels = kMaxMp3Channels;

    bool NextFrame(float* frame);   // next source sample of every channel
    void Begin(const SourceRegion& region);
    bool DecodeAdpcmBlock(uint32_t block);
    void RestartMp3();
    bool NextMp3Frame(float* frame);  // false at the end of the region's data

    SourceRegion m_region;
    SourceRegion m_queued;
    bool m_hasQueued = false;
    uint32_t m_channels;
    uint32_t m_position = 0;        // next sample of the region
    uint32_t m_played = 0;

    // ADPCM: the decoded block and the predictor's history.
    std::array<float, kBlockSamples> m_block{};
    uint32_t m_blockIndex = 0xFFFFFFFFu;
    float m_previous[2] = {};

    // MP3: the decoded frame and what is left of the region. The decoder goes on from one
    // queued buffer to the next, as a stream's frames lean on the earlier ones.
    std::unique_ptr<Mp3Decoder> m_mp3;
    uint32_t m_mp3Offset = 0;       // bytes of the region used
    uint32_t m_mp3At = 0;           // next sample of the decoded frame
    uint32_t m_mp3Skip = 0;         // samples still to drop

    // Interpolation window: two samples on either side of the output position.
    float m_window[kMaxChannels][4] = {};
    double m_fraction = 0.0;
    int m_tail = 0;                 // silent samples fed after the end
    bool m_ended = false;
};

}  // namespace snd::mix

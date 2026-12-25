// MP3 frames of voice data to samples (the decoder itself is third_party/minimp3).
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>

namespace snd::mix {

constexpr uint32_t kMaxMp3Channels = 6;

// Decodes a run of MP3 frames into `channels` channels: one, two, or the six of the surround
// sampler (front left, front right, centre, LFE, surround left, surround right).
// Six-channel sounds are "MP3 Surround": one ordinary stereo stream, with a small side channel
// in the frames' spare bytes that tells a surround decoder how to spread it over the speakers.
// NOTE: the side channel is not read. Both sides of the stereo sound play from the front and
// from the surround speaker of their side, which is right for the ambiences nearly all of
// these files are; the centre and the LFE stay empty.
class Mp3Decoder {
public:
    static constexpr uint32_t kMaxFrameSamples = 1152;

    explicit Mp3Decoder(uint32_t channels);
    ~Mp3Decoder();

    // Forgets the earlier frames (the next one starts a piece of its own).
    void Reset();
    // Decodes the next frame from `data`; returns the bytes used, 0 when no whole frame is left. Samples() per channel can then be read. A damaged frame counts as
    // silence, so what follows stays in time.
    size_t Decode(const uint8_t* data, size_t bytes);
    uint32_t Samples() const { return m_samples; }
    const float* Channel(uint32_t channel) const { return m_pcm[channel].data(); }

private:
    struct Bitstream;
    std::unique_ptr<Bitstream> m_stream;
    std::array<std::array<float, kMaxFrameSamples>, kMaxMp3Channels> m_pcm{};
    uint32_t m_channels;
    uint32_t m_samples = 0;
};

}  // namespace snd::mix

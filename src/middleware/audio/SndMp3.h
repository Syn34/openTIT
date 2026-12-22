// MP3 frames of voice data to samples (the decoder itself is third_party/minimp3).
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

namespace snd::mix {

constexpr uint32_t kMaxMp3Channels = 6;

// Decodes a run of MP3 frames into `channels` channels. An MP3 frame holds at most two, so
// more are spread over several bitstreams whose frames take turns, each with a decoder of
// its own.
// NOTE: that is how the 5.1 sampler's data is taken to be laid out; its original decoder is
// an SPU program that was not studied.
class Mp3Decoder {
public:
    static constexpr uint32_t kMaxFrameSamples = 1152;

    explicit Mp3Decoder(uint32_t channels);
    ~Mp3Decoder();

    // Forgets the earlier frames (the next one starts a piece of its own).
    void Reset();
    // Decodes the next frame of every bitstream from `data`; returns the bytes used, 0 when no
    // whole frame is left. Samples() per channel can then be read. A damaged frame counts as
    // silence, so what follows stays in time.
    size_t Decode(const uint8_t* data, size_t bytes);
    uint32_t Samples() const { return m_samples; }
    const float* Channel(uint32_t channel) const { return m_pcm[channel].data(); }

private:
    struct Bitstream;
    std::vector<std::unique_ptr<Bitstream>> m_streams;
    std::array<std::array<float, kMaxFrameSamples>, kMaxMp3Channels> m_pcm{};
    uint32_t m_channels;
    uint32_t m_samples = 0;
};

}  // namespace snd::mix

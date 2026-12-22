// See SndMp3.h. The only file that sees minimp3.
#include "middleware/audio/SndMp3.h"

#include <algorithm>

#define MINIMP3_IMPLEMENTATION
#define MINIMP3_FLOAT_OUTPUT
#include "minimp3/minimp3.h"

namespace snd::mix {

namespace {

// Bytes of the Layer III frame that starts with `h` (four bytes); 0 when it is no such header.
size_t FrameBytes(const uint8_t* h) {
    static constexpr uint16_t kKbps[2][16] = {
        {0, 8, 16, 24, 32, 40, 48, 56, 64, 80, 96, 112, 128, 144, 160, 0},         // MPEG-2, 2.5
        {0, 32, 40, 48, 56, 64, 80, 96, 112, 128, 160, 192, 224, 256, 320, 0}};    // MPEG-1
    static constexpr uint32_t kRates[3] = {44100, 48000, 32000};
    const int version = (h[1] >> 3) & 3;  // 0 = 2.5, 2 = 2, 3 = 1
    if (h[0] != 0xFF || (h[1] & 0xE0) != 0xE0 || version == 1 || ((h[1] >> 1) & 3) != 1) return 0;
    const uint32_t kbps = kKbps[version == 3][h[2] >> 4];
    const int rate = (h[2] >> 2) & 3;
    if (kbps == 0 || rate == 3) return 0;
    const uint32_t hz = kRates[rate] >> (version == 3 ? 0 : version == 2 ? 1 : 2);
    return (version == 3 ? 144000u : 72000u) * kbps / hz + ((h[2] >> 1) & 1);
}

// Offset of the next whole frame; `bytes` when there is none. A header found after other
// bytes only counts when another one, or the end of the data, follows its frame.
size_t FindFrame(const uint8_t* data, size_t bytes, size_t* frameBytes) {
    for (size_t at = 0; at + 4 <= bytes; ++at) {
        const size_t size = FrameBytes(data + at);
        if (size == 0 || size > bytes - at) continue;
        const size_t next = at + size;
        if (at != 0 && next != bytes && (next + 4 > bytes || FrameBytes(data + next) == 0)) continue;
        *frameBytes = size;
        return at;
    }
    return bytes;
}

}  // namespace

struct Mp3Decoder::Bitstream {
    mp3dec_t decoder;
};

Mp3Decoder::Mp3Decoder(uint32_t channels) : m_channels(std::clamp(channels, 1u, kMaxMp3Channels)) {}

Mp3Decoder::~Mp3Decoder() = default;

void Mp3Decoder::Reset() {
    for (auto& stream : m_streams) mp3dec_init(&stream->decoder);
    m_samples = 0;
}

size_t Mp3Decoder::Decode(const uint8_t* data, size_t bytes) {
    m_samples = 0;
    size_t used = 0;
    uint32_t channel = 0;
    for (size_t s = 0; channel < m_channels; ++s) {
        if (s == m_streams.size()) {
            m_streams.push_back(std::make_unique<Bitstream>());
            mp3dec_init(&m_streams.back()->decoder);
        }
        // The decoder gets each frame by itself: with more behind it, it would want to see the
        // next header there and drop a last frame that has padding after it.
        size_t frameBytes = 0;
        const size_t skipped = FindFrame(data + used, bytes - used, &frameBytes);
        if (frameBytes == 0) return 0;
        used += skipped;
        float pcm[MINIMP3_MAX_SAMPLES_PER_FRAME];
        mp3dec_frame_info_t info{};
        int samples = mp3dec_decode_frame(&m_streams[s]->decoder, data + used, int(frameBytes), pcm, &info);
        used += frameBytes;
        if (info.channels < 1 || info.channels > 2) info.channels = 1;

        const bool damaged = samples == 0;
        if (damaged) samples = info.hz >= 32000 ? 1152 : 576;
        const uint32_t count = std::min(uint32_t(samples), kMaxFrameSamples);
        m_samples = std::max(m_samples, count);
        const uint32_t held = uint32_t(info.channels);
        // One channel asked for of a stereo frame: the left one, as for the other formats.
        for (uint32_t c = 0; c < held && channel < m_channels; ++c, ++channel) {
            for (uint32_t i = 0; i < count; ++i) m_pcm[channel][i] = damaged ? 0.0f : pcm[i * held + c];
            std::fill(m_pcm[channel].begin() + count, m_pcm[channel].end(), 0.0f);
        }
        // A mono frame plays on both sides of a stereo voice.
        if (m_channels == 2 && held == 1 && channel == 1) m_pcm[channel++] = m_pcm[0];
    }
    return used;
}

}  // namespace snd::mix

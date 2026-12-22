// See SndSampleSource.h.
#include "middleware/audio/SndSampleSource.h"

#include <algorithm>

#include "middleware/audio/SndVoiceMemory.h"

namespace snd::mix {

VoiceSource::VoiceSource(const SourceRegion& region, uint32_t channels) : m_channels(std::clamp(channels, 1u, kMaxChannels)) {
    Begin(region);
    // The window starts on the first sample.
    for (int i = 1; i < 4; ++i) {
        float frame[kMaxChannels] = {};
        if (!NextFrame(frame)) ++m_tail;
        for (uint32_t c = 0; c < m_channels; ++c) m_window[c][i] = frame[c];
    }
}

void VoiceSource::Begin(const SourceRegion& region) {
    m_region = region;
    m_position = 0;
    m_blockIndex = 0xFFFFFFFFu;
    if (region.format == SourceFormat::Mp3) {
        // Without a length the data plays to its end.
        m_region.samples = m_region.loopEnd = region.mp3Samples ? region.mp3Samples : UINT32_MAX;
        m_region.loopStart = 0;
        if (!m_mp3) m_mp3 = std::make_unique<Mp3Decoder>(m_channels);
        m_mp3Offset = 0;
        m_mp3Skip = region.mp3Skip;
        m_mp3At = m_mp3->Samples();
    }
    const size_t available = voicemem::Resolve(region.data).bytes;
    if (region.format == SourceFormat::Adpcm)
        m_region.samples = std::min<uint32_t>(m_region.samples, uint32_t(available / 16) * kBlockSamples);
    else if (region.format == SourceFormat::Pcm16)
        m_region.samples = std::min<uint32_t>(m_region.samples, uint32_t(available / 2));
    m_region.loopEnd = std::min(m_region.loopEnd, m_region.samples);
    if (m_region.loopStart >= m_region.loopEnd) m_region.loops = false;
}

void VoiceSource::Queue(const SourceRegion& region) {
    m_queued = region;
    m_hasQueued = true;
}

bool VoiceSource::DecodeAdpcmBlock(uint32_t index) {
    static constexpr float kFilters[5][2] = {
        {0.0f, 0.0f}, {60.0f / 64, 0.0f}, {115.0f / 64, -52.0f / 64}, {98.0f / 64, -55.0f / 64}, {122.0f / 64, -60.0f / 64}};
    const voicemem::Span span = voicemem::Resolve(m_region.data + index * 16);
    if (span.bytes < 16) return false;
    // Byte 0: shift and predictor; byte 1: the SPU's loop flags, which the library replaces
    // with its own loop points; then 28 four-bit samples, low half first.
    const int shift = std::min(span.data[0] & 0xF, 12);
    const float* filter = kFilters[std::min(span.data[0] >> 4, 4)];
    for (uint32_t i = 0; i < kBlockSamples; ++i) {
        const uint8_t byte = span.data[2 + i / 2];
        const int nibble = (i & 1) ? byte >> 4 : byte & 0xF;
        const int value = (nibble >= 8 ? nibble - 16 : nibble) * 4096 >> shift;
        const float sample =
            std::clamp(float(value) + m_previous[0] * filter[0] + m_previous[1] * filter[1], -32768.0f, 32767.0f);
        m_previous[1] = m_previous[0];
        m_previous[0] = sample;
        m_block[i] = sample * (1.0f / 32768.0f);
    }
    m_blockIndex = index;
    return true;
}

void VoiceSource::RestartMp3() {
    m_mp3->Reset();
    m_mp3Offset = m_mp3At = 0;
    m_mp3Skip = m_region.mp3Skip;
}

bool VoiceSource::NextMp3Frame(float* frame) {
    for (;;) {
        // The encoder's and decoder's delay in front of the sound is dropped.
        const uint32_t dropped = std::min(m_mp3Skip, m_mp3->Samples() - m_mp3At);
        m_mp3Skip -= dropped;
        m_mp3At += dropped;
        if (m_mp3At < m_mp3->Samples()) break;
        const voicemem::Span span = voicemem::Resolve(m_region.data + m_mp3Offset);
        size_t left = span.bytes;
        if (m_region.bytes != 0) left = std::min<size_t>(left, m_region.bytes - std::min(m_mp3Offset, m_region.bytes));
        const size_t used = left ? m_mp3->Decode(span.data, left) : 0;
        m_mp3At = 0;
        if (used == 0) {
            m_mp3At = m_mp3->Samples();
            return false;
        }
        m_mp3Offset += uint32_t(used);
    }
    for (uint32_t c = 0; c < m_channels; ++c) frame[c] = m_mp3->Channel(c)[m_mp3At];
    ++m_mp3At;
    return true;
}

bool VoiceSource::NextFrame(float* frame) {
    if (m_region.loops && m_position >= m_region.loopEnd) {
        m_position = m_region.loopStart;
        // NOTE: every pass of an MP3 loop plays the same stretch, delay left out again.
        if (m_region.format == SourceFormat::Mp3) RestartMp3();
        // Loops start on a block of the predictor, which carries on from the loop's end.
        if (m_blockIndex != m_position / kBlockSamples || m_region.format != SourceFormat::Adpcm)
            m_blockIndex = 0xFFFFFFFFu;
    }
    while (m_position >= m_region.samples) {
        if (!m_hasQueued) return false;
        m_hasQueued = false;
        Begin(m_queued);
    }
    switch (m_region.format) {
    case SourceFormat::Adpcm: {
        const uint32_t block = m_position / kBlockSamples;
        if (block != m_blockIndex && !DecodeAdpcmBlock(block)) return false;
        frame[0] = m_block[m_position % kBlockSamples];
        break;
    }
    case SourceFormat::Pcm16: {
        const voicemem::Span span = voicemem::Resolve(m_region.data + m_position * 2);
        if (span.bytes < 2) return false;
        frame[0] = float(int16_t(span.data[0] << 8 | span.data[1])) * (1.0f / 32768.0f);
        break;
    }
    case SourceFormat::Mp3:
        if (NextMp3Frame(frame)) break;
        // The data ended before the length given (or none was).
        if (m_region.loops && m_position > 0) {
            RestartMp3();
            m_position = 0;
            if (NextMp3Frame(frame)) break;
        }
        m_region.loops = false;
        m_region.samples = 0;
        return m_hasQueued && NextFrame(frame);
    }
    ++m_position;
    ++m_played;
    return true;
}

bool VoiceSource::Read(float* const* out, uint32_t frames, float rate) {
    for (uint32_t i = 0; i < frames; ++i) {
        if (m_ended) {
            for (uint32_t c = 0; c < m_channels; ++c) out[c][i] = 0.0f;
            continue;
        }
        const float t = float(m_fraction);
        for (uint32_t c = 0; c < m_channels; ++c) {
            // Cubic through the two middle samples (Catmull-Rom).
            const float* w = m_window[c];
            const float a = 0.5f * (3.0f * (w[1] - w[2]) + w[3] - w[0]);
            const float b = w[0] - 2.5f * w[1] + 2.0f * w[2] - 0.5f * w[3];
            const float d = 0.5f * (w[2] - w[0]);
            out[c][i] = ((a * t + b) * t + d) * t + w[1];
        }
        m_fraction += rate;
        while (m_fraction >= 1.0) {
            m_fraction -= 1.0;
            float frame[kMaxChannels] = {};
            // Past the end the last samples leave the window before the voice stops.
            if (!NextFrame(frame) && ++m_tail >= 3) m_ended = true;
            for (uint32_t c = 0; c < m_channels; ++c) {
                std::copy(m_window[c] + 1, m_window[c] + 4, m_window[c]);
                m_window[c][3] = frame[c];
            }
        }
    }
    return !m_ended;
}

}  // namespace snd::mix

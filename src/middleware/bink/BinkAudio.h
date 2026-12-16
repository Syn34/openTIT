// Bink audio: the transform codec that carries a movie's sound tracks. Each block holds the
// quantised DCT coefficients of one frame of samples per channel; the decoder dequantises
// them band by band, runs the inverse DCT, converts to 16-bit PCM and crossfades the start
// of the block with the tail held back from the previous one.
#pragma once

#include "middleware/bink/BinkDsp.h"

#include <cstddef>
#include <cstdint>
#include <vector>

namespace bink {

// Track flags as stored in the .bik track table.
constexpr uint16_t kTrackDct = 0x1000;
constexpr uint16_t kTrackStereo = 0x2000;

class AudioDecoder {
public:
    // Sets up the frame length, the critical-band edges and the overlap for a track.
    // `useDct` selects the DCT variant; the other (RDFT) variant stores its channels
    // interleaved in one transform.
    void Init(uint32_t sampleRate, uint32_t channels, bool useDct);

    // Decodes one block starting at `data` into `pcm` (interleaved int16, appended). Returns
    // the bytes consumed (whole 32-bit words). `samplesToSkip` (per channel, may be null) is
    // decremented by the samples dropped from the start of the output.
    size_t DecodeBlock(const uint8_t* data, size_t size, std::vector<int16_t>& pcm, uint32_t* samplesToSkip);

    uint32_t Channels() const { return channels_; }
    uint32_t SampleRate() const { return sampleRate_; }
    // Samples per channel produced by one block.
    uint32_t BlockSamples() const { return frameLen_ - overlapLen_; }
    // Bytes of 16-bit PCM in one decoded block (all channels, before the overlap is held back).
    // @func 0x007BAD24 BinkAudioBlockBytes
    uint32_t BlockBytes() const { return blockBytes_; }
    // Bytes the console reserves for the decoder state plus the overlap tail.
    // @func 0x007BAD1C BinkAudioBufferBytes
    uint32_t BufferBytes() const { return bufferBytes_; }

private:
    static constexpr int kMaxBands = 25;

    uint32_t sampleRate_ = 0;
    uint32_t channels_ = 1;        // channels coded per block (1 for the interleaved variant)
    uint32_t outChannels_ = 1;
    uint32_t frameLen_ = 0;        // coefficients per channel
    uint32_t overlapLen_ = 0;      // samples per channel crossfaded with the previous block
    int overlapShift_ = 0;
    uint32_t blockBytes_ = 0;
    uint32_t bufferBytes_ = 0;
    bool useDct_ = true;
    bool first_ = true;
    float scale_ = 1.0f;           // 2 / sqrt(frameLen)
    int numBands_ = 0;
    uint32_t bands_[kMaxBands + 1] = {};  // band edges in coefficient pairs
    std::vector<float> coeffs_;
    std::vector<int16_t> previous_;       // tail of the last block, interleaved
    dsp::TransformTables tables_;
};

}  // namespace bink

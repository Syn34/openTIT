// Bink audio block decoder (see BinkAudio.h).
#include "middleware/bink/BinkAudio.h"

#include "middleware/bink/BinkVideo.h"  // BitReader

#include <algorithm>
#include <cmath>
#include <cstring>

namespace bink {

namespace {

// Lower edges (Hz) of the critical bands that share one quantiser.
constexpr uint32_t kCriticalFreqs[25] = {
    0,    100,  200,  300,  400,  510,  630,  770,  920,  1080, 1270, 1480, 1720,
    2000, 2320, 2700, 3150, 3700, 4400, 5300, 6400, 7700, 9500, 12000, 15500};

// Coefficient run lengths (in units of 8) selected by a 4-bit code.
constexpr uint8_t kRunLengths[16] = {2, 3, 4, 5, 6, 8, 9, 10, 11, 12, 13, 14, 15, 16, 32, 64};

// Band quantiser for an 8-bit index: exp(i * 0.1529), index clamped to 95.
float Quantiser(uint32_t index) {
    return std::exp(static_cast<float>(std::min<uint32_t>(index, 95)) * 0.15289164787221953823f);
}

// 29-bit float: 5-bit exponent, 23-bit mantissa, sign.
// NOTE: the console looks the exponent up in a 24-entry power table, so exponents above 23
// read into the next table; real streams never use them.
float ReadPackedFloat(BitReader& bits) {
    const int power = static_cast<int>(bits.Read(5));
    const float value = std::ldexp(static_cast<float>(bits.Read(23)), power - 23);
    return bits.ReadBit() ? -value : value;
}

int16_t Saturate16(float v) {
    if (!(v > -32768.0f)) return -32768;  // also catches NaN like vctsxs (saturates to 0 there; harmless)
    if (v >= 32767.0f) return 32767;
    return static_cast<int16_t>(v);
}

}  // namespace

// @func 0x007BB660 BinkAudioInit
void AudioDecoder::Init(uint32_t sampleRate, uint32_t channels, bool useDct) {
    frameLen_ = sampleRate > 44099 ? 0x800 : sampleRate > 22049 ? 0x400 : 0x200;
    channels_ = channels;
    outChannels_ = channels;
    useDct_ = useDct;
    if (!useDct) {
        // The interleaved variant codes all channels as one long transform.
        frameLen_ *= channels;
        sampleRate *= channels;
        channels_ = 1;
    }
    sampleRate_ = useDct ? sampleRate : sampleRate / channels;

    const uint32_t half = (sampleRate + 1) / 2;
    numBands_ = 0;
    while (numBands_ < kMaxBands && kCriticalFreqs[numBands_] < half) ++numBands_;
    for (int i = 0; i < numBands_; ++i) bands_[i] = std::max(1u, kCriticalFreqs[i] * (frameLen_ / 2) / half);
    bands_[numBands_] = frameLen_ / 2;

    // The crossfade runs over 1/16 of the block; its length must be a power of two the
    // ramp can divide by with a shift, otherwise blocks are simply butted together.
    const uint32_t blockValues = frameLen_ * channels_;
    blockBytes_ = blockValues * 2;
    bufferBytes_ = (blockBytes_ / 16 + 0xBF) & ~15u;
    overlapLen_ = frameLen_ / 16;
    switch (blockValues / 16) {
        case 0x20: overlapShift_ = 5; break;
        case 0x40: overlapShift_ = 6; break;
        case 0x80: overlapShift_ = 7; break;
        case 0x100: overlapShift_ = 8; break;
        default: overlapShift_ = 0; break;
    }
    scale_ = 2.0f / std::sqrt(static_cast<float>(frameLen_));
    first_ = true;
    coeffs_.assign(size_t(frameLen_) * channels_, 0.0f);
    previous_.assign(size_t(overlapLen_) * channels_, 0);
    tables_.Init(static_cast<int>(frameLen_));
}

// @func 0x007BAD30 BinkAudioDecodeBlock
size_t AudioDecoder::DecodeBlock(const uint8_t* data, size_t size, std::vector<int16_t>& pcm,
                                 uint32_t* samplesToSkip) {
    BitReader bits(data, size);
    if (useDct_) bits.Skip(2);

    for (uint32_t ch = 0; ch < channels_; ++ch) {
        float* c = coeffs_.data() + size_t(ch) * frameLen_;
        auto fail = [&] { std::fill(c, c + frameLen_, 0.0f); };

        c[0] = ReadPackedFloat(bits);
        c[1] = ReadPackedFloat(bits);
        float quant[kMaxBands];
        for (int i = 0; i < numBands_; ++i) quant[i] = Quantiser(bits.Read(8));
        if (bits.Overrun()) {
            fail();
            continue;
        }

        // Walk the coefficients in runs; each run has one bit width. The quantiser
        // changes at every band edge.
        int band = 0;
        float q = 0.0f;
        while (bands_[band] * 2 < 2) q = quant[band++];
        uint32_t i = 2;
        while (i < frameLen_) {
            uint32_t end = i + 8;
            if (bits.ReadBit()) end = i + kRunLengths[bits.Read(4)] * 8u;
            end = std::min(end, frameLen_);
            const int width = static_cast<int>(bits.Read(4));
            if (width == 0) {
                std::fill(c + i, c + end, 0.0f);
                i = end;
                while (bands_[band] * 2 < i) q = quant[band++];
                continue;
            }
            for (; i < end; ++i) {
                if (bands_[band] * 2 == i) q = quant[band++];
                const uint32_t magnitude = bits.Read(width);
                if (magnitude == 0) {
                    c[i] = 0.0f;
                } else {
                    const float v = q * static_cast<float>(magnitude);
                    c[i] = bits.ReadBit() ? -v : v;
                }
            }
            if (bits.Overrun()) break;
        }
        if (bits.Overrun()) {
            fail();
            continue;
        }
        // NOTE: the console only transforms DCT tracks; the interleaved (RDFT) variant is
        // left untransformed there, and the port does the same.
        if (useDct_) dsp::InverseDct(static_cast<int>(frameLen_), c, tables_);
    }

    // Scale to 16-bit and interleave.
    const size_t blockStart = pcm.size();
    const size_t values = size_t(frameLen_) * channels_;
    pcm.resize(blockStart + values);
    int16_t* out = pcm.data() + blockStart;
    for (uint32_t s = 0; s < frameLen_; ++s)
        for (uint32_t ch = 0; ch < channels_; ++ch)
            out[s * channels_ + ch] = Saturate16(coeffs_[size_t(ch) * frameLen_ + s] * scale_);

    // Crossfade the head with the previous tail, then hold back this block's tail.
    const size_t overlapValues = previous_.size();
    if (!first_ && overlapShift_ != 0) {
        for (size_t k = 0; k < overlapValues; ++k)
            out[k] = static_cast<int16_t>(previous_[k] + (((out[k] - previous_[k]) * static_cast<int>(k)) >> overlapShift_));
    }
    std::memcpy(previous_.data(), out + values - overlapValues, overlapValues * sizeof(int16_t));
    first_ = false;
    pcm.resize(blockStart + values - overlapValues);

    // Drop samples the caller still has to skip (after a seek).
    if (samplesToSkip && *samplesToSkip) {
        const size_t produced = (values - overlapValues) / channels_;
        if (produced > *samplesToSkip) {
            pcm.erase(pcm.begin() + blockStart, pcm.begin() + blockStart + size_t(*samplesToSkip) * channels_);
            *samplesToSkip = 0;
        } else {
            *samplesToSkip -= static_cast<uint32_t>(produced);
            pcm.resize(blockStart);
        }
    }

    const size_t usedBits = std::min(bits.Position(), bits.SizeBits());
    return ((usedBits + 31) / 32) * 4;
}

}  // namespace bink

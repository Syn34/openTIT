// openTIT - decoding of hkaPredictiveCompressedAnimation clips (see hkAnimationSampling.h).
#include "middleware/havok/hkAnimationSampling.h"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <vector>

namespace hk::anim {
namespace {

constexpr int kScalarsPerBone = 12;

// A signed number of `bits` bits, the lowest of them at bit `at` of the word.
std::int16_t signedField(std::uint32_t word, int at, int bits)
{
    if (bits == 0)
        return 0;
    const std::uint32_t field = word >> at << (32 - bits);
    return std::int16_t(std::int32_t(field) >> (32 - bits));
}

// The low 32 bits of a 16-byte big-endian number after dropping `drop` bits.
std::uint32_t lowWord(const std::uint8_t* number, int drop)
{
    std::uint64_t bits = 0;
    const int lastByte = 15 - drop / 8;
    for (int i = std::max(lastByte - 4, 0); i <= lastByte; ++i)
        bits = bits << 8 | number[i];
    return std::uint32_t(bits >> (drop % 8));
}

// Eight samples: four words packed towards the end of the stream, each with its size (the
// bits of one sample) in the low 4 bits and the two samples above.
void unpackStream(const std::uint8_t* streamEnd, std::int16_t out[8])
{
    int drop = 0;
    for (int w = 0; w < 4; ++w) {
        const std::uint32_t word = lowWord(streamEnd - 16, drop);
        const int bits = int(word & 15);
        out[2 * w] = signedField(word, 4, bits);
        out[2 * w + 1] = signedField(word, 4 + bits, bits);
        drop += 4 + 2 * bits;
    }
}

float clampedDifference(const float q[4])
{
    return std::clamp(1.0f - (std::fabs(q[0]) + std::fabs(q[1]) + std::fabs(q[2])), 0.0f, 1.0f);
}

} // namespace

// A group is 16 bytes with the sizes of its 32 streams (a nibble each, bytes less one,
// upper nibble first), then the streams: two per channel, 8 samples each.
// NOTE: the console skips the work and gives zeros when the library's licence check fails.
// @func 0x00AB8318 hkaPredictiveCompression::unpack (one frame) (NOTE: name guessed)
// @func 0x00AB8E88 hkaPredictiveCompression::unpack (two frames) (NOTE: name guessed)
const std::uint8_t* PredictiveCompressedAnimation::unpackGroup(const std::uint8_t* data, const std::uint8_t* end,
                                                               int frame, std::int16_t values[kChannels],
                                                               std::int16_t* next)
{
    if (!data || end - data < 16)
        return nullptr;
    const std::uint8_t* stream = data + 16;
    for (int channel = 0; channel < kChannels; ++channel) {
        const std::uint8_t sizes = data[channel];
        const std::uint8_t* firstEnd = stream + (sizes >> 4) + 1;
        const std::uint8_t* secondEnd = firstEnd + (sizes & 15) + 1;
        if (end - stream < secondEnd - stream)
            return nullptr;
        std::int16_t samples[16];
        unpackStream(firstEnd, samples);
        unpackStream(secondEnd, samples + 8);
        stream = secondEnd;

        // Stored are third differences; they add up modulo 2^14.
        std::uint32_t bend = 0, change = 0, value = 0;
        for (std::int16_t& sample : samples) {
            bend += std::uint32_t(std::int32_t(sample));
            change += bend;
            value += change;
            sample = signedField(value, 0, 14);
        }
        values[channel] = samples[frame & 15];
        if (next)
            next[channel] = samples[(frame + 1) & 15];
    }
    return stream;
}

int PredictiveCompressedAnimation::countAnimated(int firstBit, int count) const
{
    int animated = 0;
    for (int i = firstBit; i < firstBit + count; ++i)
        animated += m_intData[m_animatedBitsBegin + i / 16] >> (i % 16) & 1;
    return animated;
}

bool PredictiveCompressedAnimation::isConsistent() const
{
    constexpr int kMost = 0x8000;
    if (!m_intData || m_numFrames <= 0 || m_numFrames > 0x100000 || m_numBones < 0 || m_numBones > kMost ||
        m_numFloatSlots < 0 || m_numFloatSlots > kMost)
        return false;
    const int blocks = (std::max(m_numFrames - 2, 0)) / kFramesPerBlock + 1;
    const auto fits = [](int begin, int count, int size) { return begin >= 0 && count >= 0 && begin <= size - count; };
    const int tables[] = {m_dynamicBoneBegin, m_dynamicFloatBegin, m_staticBoneBegin, m_staticFloatBegin,
                          m_renormalizeBegin, m_intDataSize - kIntPadding};
    if (tables[0] < 0 || !std::is_sorted(std::begin(tables), std::end(tables)))
        return false;
    const int groups = (m_staticBoneBegin - m_dynamicBoneBegin + kChannels - 1) / kChannels;
    if (!fits(m_frameOffsetsBegin, 2 * blocks, m_intDataSize) || !fits(m_frameOffsetsEnd, 2 * blocks, m_intDataSize) ||
        !fits(m_animatedBitsBegin, firstFloatSlotBit() / 16 + (m_numFloatSlots + 15) / 16, m_intDataSize) ||
        !fits(m_scaleMasksBegin, groups, m_intDataSize))
        return false;

    int scales = 0;   // channels with a scale and offset of their own
    int scalesBeforeFloats = 0;
    for (int g = 0; g < groups; ++g) {
        for (int i = 0; i < kChannels; ++i)
            scales += (m_intData[m_scaleMasksBegin + g] >> i & 1) == 0;
        if (g < (m_dynamicFloatBegin - m_dynamicBoneBegin) / kChannels)
            scalesBeforeFloats = scales;
    }
    if (m_firstFloatScale < 0 || m_firstFloatScale > m_floatDataSize)
        return false;
    const int own = std::max(scales, m_firstFloatScale + scales - scalesBeforeFloats);
    return fits(m_scalesBegin, own, m_floatDataSize) &&
           fits(m_offsetsBegin, own, m_floatDataSize) &&
           fits(m_staticValuesBegin, m_renormalizeBegin - m_staticBoneBegin, m_floatDataSize);
}

// Rotations are stored scaled so that |x| + |y| + |z| + w = 1; w is not stored. They are
// brought back to unit length after the blend of the two frames around the time.
// NOTE: when a clip animates float slots but no bone at all, the console takes the first
// group for decoded already and reads stale memory; the port decodes it.
// @func 0x00A660D8 hkaPredictiveCompressedAnimation::sampleTracks
void PredictiveCompressedAnimation::sampleTracks(float time, const ReferencePose& reference,
                                                 QsTransform* transformsOut, float* floatsOut) const
{
    // One step of a channel that has no scale of its own.
    constexpr float kDefaultScale = 1.0f / 8191.0f;
    if (m_numFrames <= 0 || !m_intData)
        return;

    // The frame, and how far to the next; close to a frame only that one is used.
    float position = m_duration > 0.0f ? time / m_duration * float(m_numFrames - 1) : 0.0f;
    int frame = 0;
    float blend = 0.0f;
    if (m_numFrames > 1) {
        frame = std::clamp(int(position), 0, m_numFrames - 2);
        blend = std::clamp(position - float(frame), 0.0f, 1.0f);
    }
    const int block = frame / kFramesPerBlock;
    int frameInBlock = frame % kFramesPerBlock;
    bool single = false;
    if (blend < 0.001f) {
        single = true;
    } else if (blend > 0.999f) {
        single = true;
        ++frameInBlock;
    }

    const int numScalars = m_numBones * kScalarsPerBone;
    std::vector<float> pose(size_t(numScalars), 0.0f), slots(size_t(m_numFloatSlots), 0.0f);
    for (int b = 0; b < m_numBones; ++b)
        for (const int one : {7, 8, 9, 10})   // identity, for bones the reference lacks
            pose[size_t(b) * kScalarsPerBone + size_t(one)] = 1.0f;
    for (int b = 0; b < m_numBones && b < reference.numTransforms && reference.transforms; ++b) {
        const QsTransform& t = reference.transforms[b];
        const float values[kScalarsPerBone] = {t.translation.x, t.translation.y, t.translation.z, t.translation.w,
                                               t.rotation.vec.x, t.rotation.vec.y, t.rotation.vec.z, t.rotation.vec.w,
                                               t.scale.x, t.scale.y, t.scale.z, t.scale.w};
        std::copy(values, values + kScalarsPerBone, &pose[size_t(b) * kScalarsPerBone]);
    }
    for (int f = 0; f < m_numFloatSlots && f < reference.numFloats && reference.floats; ++f)
        slots[size_t(f)] = reference.floats[f];

    const float* staticValue = m_floatData + m_staticValuesBegin;
    for (int i = m_staticBoneBegin; i < m_staticFloatBegin; ++i, ++staticValue)
        if (m_intData[i] < numScalars)
            pose[m_intData[i]] = *staticValue;
    for (int i = m_staticFloatBegin; i < m_renormalizeBegin; ++i, ++staticValue)
        if (m_intData[i] < m_numFloatSlots)
            slots[m_intData[i]] = *staticValue;
    std::vector<float> nextPose = pose;

    // Runs over the channels from `channel` on, group by group, handing each one's two
    // samples to `store(index into the tables, sample, next sample)`.
    const std::uint8_t* end = m_compressedData + m_compressedDataSize;
    const auto decode = [&](std::uint32_t dataAt, int channel, int numChannels, int scaleAt, auto&& store) {
        const std::uint8_t* data = m_compressedData + std::min(dataAt, m_compressedDataSize);
        const float* scale = m_floatData + m_scalesBegin + scaleAt;
        const float* offset = m_floatData + m_offsetsBegin + scaleAt;
        for (int group = channel / kChannels; group * kChannels < numChannels; ++group) {
            std::int16_t now[kChannels], next[kChannels];
            data = unpackGroup(data, end, frameInBlock, now, single ? nullptr : next);
            if (!data)
                return;
            const std::uint16_t own = m_intData[m_scaleMasksBegin + group];
            for (int i = 0; i < kChannels; ++i) {
                // A set bit: the channel makes do with the default scale.
                const bool plain = own >> i & 1;
                const float s = plain ? kDefaultScale : *scale++;
                const float o = plain ? 0.0f : *offset++;
                const int at = group * kChannels + i;
                if (at >= channel && at < numChannels)
                    store(at, float(now[i]) * s + o, single ? 0.0f : float(next[i]) * s + o);
            }
        }
    };

    const std::uint32_t blockStart = block == 0 ? 0 : blockEnd(block - 1);
    const int numBoneChannels = m_dynamicFloatBegin - m_dynamicBoneBegin;
    decode(blockStart, 0, numBoneChannels, 0, [&](int at, float now, float next) {
        const int scalar = m_intData[m_dynamicBoneBegin + at];
        if (scalar < numScalars) {
            pose[size_t(scalar)] = now;
            nextPose[size_t(scalar)] = next;
        }
    });
    // Float slots carry on in the group the bones end in.
    decode(blockStart + wide(m_frameOffsetsEnd + 2 * block), numBoneChannels, m_staticBoneBegin - m_dynamicBoneBegin,
           m_firstFloatScale, [&](int at, float now, float next) {
               const int slot = m_intData[m_dynamicBoneBegin + at];
               if (slot < m_numFloatSlots)
                   slots[size_t(slot)] = single ? now : now * (1.0f - blend) + next * blend;
           });

    std::vector<bool> renormalize(size_t(m_numBones), false);
    for (int i = m_renormalizeBegin; i < m_intDataSize - kIntPadding; ++i)
        if (m_intData[i] < m_numBones)
            renormalize[m_intData[i]] = true;
    for (int b = 0; b < m_numBones; ++b) {
        float* now = &pose[size_t(b) * kScalarsPerBone];
        float* next = &nextPose[size_t(b) * kScalarsPerBone];
        float weight = blend;
        if (renormalize[size_t(b)]) {
            now[7] = clampedDifference(now + 4);
            next[7] = clampedDifference(next + 4);
            if (now[4] * next[4] + now[5] * next[5] + now[6] * next[6] + now[7] * next[7] < 0.0f)
                weight = -blend;
        }
        if (!single)
            for (int i = 0; i < kScalarsPerBone; ++i)
                now[i] = now[i] * (1.0f - blend) + next[i] * (i >= 4 && i < 8 ? weight : blend);
        if (renormalize[size_t(b)]) {
            const float length = std::sqrt(now[4] * now[4] + now[5] * now[5] + now[6] * now[6] + now[7] * now[7]);
            for (int i = 4; i < 8; ++i)
                now[i] = length > 0.0f ? now[i] / length : 0.0f;
        }
    }

    const auto animated = [&](int i) { return countAnimated(i, 1) != 0; };
    for (int b = 0; transformsOut && b < m_numBones; ++b) {
        if (!animated(b))
            continue;
        const float* s = &pose[size_t(b) * kScalarsPerBone];
        QsTransform& out = *transformsOut++;
        out.translation = {s[0], s[1], s[2], s[3]};
        out.rotation.vec = {s[4], s[5], s[6], s[7]};
        out.scale = {s[8], s[9], s[10], s[11]};
    }
    for (int f = 0; floatsOut && f < m_numFloatSlots; ++f)
        if (animated(firstFloatSlotBit() + f))
            *floatsOut++ = slots[size_t(f)];
}

} // namespace hk::anim

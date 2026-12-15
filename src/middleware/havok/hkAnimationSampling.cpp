// Animation sampling helpers; see hkAnimationSampling.h.
#include "middleware/havok/hkAnimationSampling.h"

#include <cstdio>

namespace hk::anim {

// @func 0x00A56110 hkaAnimation pose copy (transforms and float slots)
void copyPose(Vector4* transformsOut, Vector4* floatsOut, const Vector4* transformsIn, int numTransforms,
              const Vector4* floatsIn, int numFloats)
{
    for (int i = 0; i < numTransforms * 3; ++i)
        transformsOut[i] = transformsIn[i];
    const int floatVectors = (numFloats + 3) / 4;
    for (int i = 0; i < floatVectors; ++i)
        floatsOut[i] = floatsIn[i];
}

// @func 0x00A56198 findLastSampledTrack
int findLastSampledTrack(const std::int16_t* trackToBone, const std::uint8_t* mask, int numBones,
                         int numTracks)
{
    if (!trackToBone) {
        const int last = numTracks - 1;
        return last <= numBones - 1 ? last : numBones - 1;
    }
    for (int track = numTracks - 1; track >= 0; --track) {
        const int bone = trackToBone[track];
        if (bone < 0 || bone >= numBones)
            continue;
        if (!mask || mask[track] != 0)
            return track;
    }
    return -1;
}

namespace {
int align16(int bytes) { return (bytes + 15) & ~15; }
} // namespace

// @func 0x00A65810 hkaAnimation::getDataChunks
void defaultGetDataChunks(std::uint32_t, float, DataChunk*, int)
{
    // Error 0x54E32124 (Animation/hkaAnimation.cpp line 119 on the console).
    std::fprintf(stderr, "Animation/hkaAnimation.cpp(119): [0x54E32124] getDataChunks not implemented for this type of animation\n");
}

// @func 0x00A59AC4 hkaInterleavedUncompressedAnimation::getDataChunks
void InterleavedUncompressedAnimation::getDataChunks(std::uint32_t frame, float, DataChunk* chunks, int) const
{
    constexpr std::uint32_t kTransformSize = 48;
    int n = 0;
    chunks[n++] = {this, kObjectSize};
    if (m_numberOfTransformTracks > 0) {
        const std::uint32_t frameBytes = std::uint32_t(m_numberOfTransformTracks) * kTransformSize;
        chunks[n++] = {m_transforms + frame * frameBytes, frameBytes * 2};
    }
    if (m_numberOfFloatTracks > 0) {
        const std::uint32_t frameFloats = std::uint32_t(m_numberOfFloatTracks);
        chunks[n] = {m_floats + frame * frameFloats, frameFloats * 8};
    }
}

// @func 0x00A5B1D0 hkaQuantizedAnimation::getDataChunks
void QuantizedAnimation::getDataChunks(std::uint32_t frame, float, DataChunk* chunks, int) const
{
    const auto* bytes = reinterpret_cast<const std::uint8_t*>(m_data);
    const std::uint8_t* frames = bytes + m_data->headerSize;
    chunks[0] = {this, kObjectSize};
    chunks[1] = {bytes, m_data->headerSize};
    chunks[2] = {frames + frame * m_data->frameSize, m_data->frameSize};
    chunks[3] = {frames + (frame + 1) * m_data->frameSize, m_data->frameSize};
}

// @func 0x00A5B1A4 hkaQuantizedAnimation::getMaxSizeOfCombinedDataChunks
int QuantizedAnimation::getMaxSizeOfCombinedDataChunks() const
{
    return align16(m_data->headerSize) + 0x40 + 2 * align16(m_data->frameSize);
}

namespace {
int roundUp4(int n) { return (n + 3) & ~3; }
} // namespace

// 148 bytes per bone and 16 per float slot.
// @func 0x00A5B158 hkaQuantizedAnimation::getMaxDecompressionTempBytes
int QuantizedAnimation::getMaxDecompressionTempBytes() const
{
    return roundUp4(m_skeleton->numBones) * 148 + roundUp4(m_skeleton->numFloatSlots) * 16;
}

// @func 0x00A5B078 hkaPredictiveCompressedAnimation::hkaPredictiveCompressedAnimation(hkFinishLoadedObjectFlag)
PredictiveCompressedAnimation::PredictiveCompressedAnimation(bool finishing)
{
    if (!finishing)
        return;
    m_maxCompressedBytesPerFrame = 0;
    // Frame start offsets are 32-bit values stored as two 16-bit halves (low first).
    const int numOffsets = (m_frameOffsetsEnd - m_frameOffsetsBegin) / 2;
    const std::uint16_t* offsets = m_intData + m_frameOffsetsBegin;
    int previous = 0;
    for (int i = 0; i < numOffsets; ++i) {
        const int offset = int(offsets[2 * i] | (std::uint32_t(offsets[2 * i + 1]) << 16));
        const int size = offset - previous;
        previous = offset;
        if (size > m_maxCompressedBytesPerFrame)
            m_maxCompressedBytesPerFrame = size;
    }
}

// @func 0x00A65CA8 hkaPredictiveCompressedAnimation::getDataChunks
void PredictiveCompressedAnimation::getDataChunks(std::uint32_t frame, float, DataChunk* chunks, int) const
{
    const int block = int(frame / kFramesPerBlock);
    const std::uint32_t start = block == 0 ? 0 : blockEnd(block - 1);
    const std::uint32_t end = blockEnd(block);
    chunks[0] = {this, kObjectSize};
    chunks[1] = {m_compressedData + start, end - start};
    chunks[2] = {m_intDataSize ? m_intData : nullptr, std::uint32_t(m_intDataSize) * 2};
    chunks[3] = {m_floatDataSize ? m_floatData : nullptr, std::uint32_t(m_floatDataSize) * 4};
}

// 144 bytes per bone and 4 per float slot, two 16-byte aligned flag rows and a
// fixed 256-byte header.
// @func 0x00A65964 hkaPredictiveCompressedAnimation::getMaxDecompressionTempBytes
int PredictiveCompressedAnimation::getMaxDecompressionTempBytes() const
{
    const int bones = roundUp4(m_skeleton->numBones);
    const int floats = roundUp4(m_skeleton->numFloatSlots);
    return bones * 144 + floats * 4 + align16(bones) + align16(floats) + 0x100;
}

// @func 0x00A65924 hkaPredictiveCompressedAnimation::getMaxSizeOfCombinedDataChunks
int PredictiveCompressedAnimation::getMaxSizeOfCombinedDataChunks() const
{
    return align16(m_maxCompressedBytesPerFrame + 0x10) + align16(m_intDataSize * 2) +
           align16(m_floatDataSize * 4) + 0xA0;
}

// @func 0x00A5FAF0 hkaSplineCompressedAnimation::getDataChunks
void SplineCompressedAnimation::getDataChunks(std::uint32_t frame, float, DataChunk* chunks, int) const
{
    int block = int(frame / std::uint32_t(m_maxFramesPerBlock - 1));
    if (block < 0)
        block = 0;
    std::uint32_t end;
    if (block >= m_numBlocks - 1) {
        block = m_numBlocks - 1;
        end = m_dataSize;
    } else {
        end = m_blockOffsets[block + 1];
    }
    const std::uint32_t start = m_blockOffsets[block];
    chunks[0] = {this, kObjectSize};
    chunks[1] = {m_data + start, std::uint32_t(align16(int(end - start)))};
    chunks[2] = {m_floatBlockOffsets + block, 4};
}

// @func 0x00A5F3F0 hkaSplineCompressedAnimation::getMaxSizeOfCombinedDataChunks
int SplineCompressedAnimation::getMaxSizeOfCombinedDataChunks() const
{
    if (m_numBlockOffsets <= 0)
        return 0xA0;
    int largest = 0;
    std::uint32_t next = m_dataSize;
    for (int i = m_numBlockOffsets - 1; i >= 0; --i) {
        const int size = int(next - m_blockOffsets[i]);
        next = m_blockOffsets[i];
        if (size > largest)
            largest = size;
    }
    return align16(largest) + 0xA0;
}

// NOTE: no direct caller in the binary (reached through the spline sampler's tables).
// @func 0x00A5F380 hkaSplineCompressedAnimation::interpolateLinear
void SplineCompressedAnimation::interpolateLinear(float t, const float times[2], const float values[2][4], float out[4])
{
    const float fromStart = t - times[0];
    const float span = (times[1] - t) + fromStart;
    const float blend = fromStart * (1.0f / span);
    for (int i = 0; i < 4; ++i)
        out[i] = values[0][i] + (values[1][i] - values[0][i]) * blend;
}

} // namespace hk::anim

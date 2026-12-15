// Helpers of the compressed animation formats (hkaQuantizedAnimation,
// hkaPredictiveCompressedAnimation) and of pose sampling: the data chunks a sampler
// needs for one frame, pose block copies and the last track a partial sample needs.
#pragma once
#include <cstdint>

#include "middleware/havok/hkMath.h"

namespace hk::anim {

// hkaAnimation::DataChunk: one block of memory a sampler reads.
struct DataChunk {
    const void* data = nullptr;
    std::uint32_t size = 0;
};

// Copies a sampled pose: `numTransforms` hkQsTransforms (three vectors each) and
// `numFloats` float slots (rounded up to whole vectors).
void copyPose(Vector4* transformsOut, Vector4* floatsOut, const Vector4* transformsIn, int numTransforms,
              const Vector4* floatsIn, int numFloats);

// The highest track index that a sample has to produce: the last track that maps to a
// bone below `numBones` (and is enabled in `mask`, when given), or -1. Without a mapping
// every track maps to itself. NOTE: the name is a guess.
int findLastSampledTrack(const std::int16_t* trackToBone, const std::uint8_t* mask, int numBones,
                         int numTracks);

// hkaAnimation's default: formats without data chunks report an error.
void defaultGetDataChunks(std::uint32_t frame, float delta, DataChunk* chunks, int numChunks);

// hkaInterleavedUncompressedAnimation: every frame stores all transforms and floats.
class InterleavedUncompressedAnimation {
public:
    // The object, plus this frame and the next of the transforms and of the floats.
    void getDataChunks(std::uint32_t frame, float delta, DataChunk* chunks, int numChunks) const;

    static constexpr std::uint32_t kObjectSize = 0x40;
    int m_numberOfTransformTracks = 0;        // +0x10
    int m_numberOfFloatTracks = 0;            // +0x14
    const std::uint8_t* m_transforms = nullptr; // +0x28 (hkQsTransform, 48 bytes each)
    const float* m_floats = nullptr;          // +0x34
};

// hkaQuantizedAnimation: one header block plus fixed-size frames.
class QuantizedAnimation {
public:
    // The animation object, the header and the two frames around the sample time.
    void getDataChunks(std::uint32_t frame, float delta, DataChunk* chunks, int numChunks) const;
    int getMaxSizeOfCombinedDataChunks() const;

    struct Header {
        std::uint16_t headerSize;   // +0x00
        std::uint8_t pad[0x1A];
        std::uint16_t frameSize;    // +0x1C
    };
    static constexpr std::uint32_t kObjectSize = 0x3C;
    const Header* m_data = nullptr; // +0x28
};

// hkaPredictiveCompressedAnimation, as far as loading goes.
class PredictiveCompressedAnimation {
public:
    // Loaded from a packfile: recompute the largest compressed frame.
    PredictiveCompressedAnimation(bool finishing);
    // Frames are compressed in blocks of 15: the object, the block's bytes and the
    // two side tables.
    void getDataChunks(std::uint32_t frame, float delta, DataChunk* chunks, int numChunks) const;
    int getMaxSizeOfCombinedDataChunks() const;

    static constexpr int kFramesPerBlock = 15;
    static constexpr std::uint32_t kObjectSize = 0x94;

    const std::uint8_t* m_compressedData = nullptr;    // +0x28
    const std::uint16_t* m_intData = nullptr;          // +0x34
    int m_intDataSize = 0;                             // +0x38
    int m_frameOffsetsBegin = 0;                       // +0x40: block end offsets in m_intData (32-bit, two halves)
    int m_frameOffsetsEnd = 0;                         // +0x44
    const float* m_floatData = nullptr;                // +0x64
    int m_floatDataSize = 0;                           // +0x68
    int m_maxCompressedBytesPerFrame = 0;              // +0x90

private:
    std::uint32_t blockEnd(int block) const
    {
        const std::uint16_t* offsets = m_intData + m_frameOffsetsBegin + 2 * block;
        return offsets[0] | (std::uint32_t(offsets[1]) << 16);
    }
};

// hkaSplineCompressedAnimation: frames are grouped in blocks that share spline control
// points; a sample needs its block's bytes and its float-block offset.
class SplineCompressedAnimation {
public:
    void getDataChunks(std::uint32_t frame, float delta, DataChunk* chunks, int numChunks) const;
    // The object, the largest block and room for the block header.
    int getMaxSizeOfCombinedDataChunks() const;

    static constexpr std::uint32_t kObjectSize = 0x84;

    int m_numBlocks = 0;                          // +0x2C
    int m_maxFramesPerBlock = 0;                  // +0x30
    const std::uint32_t* m_blockOffsets = nullptr; // +0x44
    int m_numBlockOffsets = 0;                    // +0x48
    const std::uint32_t* m_floatBlockOffsets = nullptr; // +0x50
    const std::uint8_t* m_data = nullptr;         // +0x74
    std::uint32_t m_dataSize = 0;                 // +0x78
};

} // namespace hk::anim

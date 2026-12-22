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
// The track counts of the hkaSkeleton a compressed animation decompresses for.
struct SkeletonTrackCounts {
    std::uint8_t pad00[0x1C];
    int numBones;            // +0x1C (m_bones size)
    std::uint8_t pad20[0x20];
    int numFloatSlots;       // +0x40 (m_floatSlots size)
};

// Scratch bytes a decompressing sampler needs for a skeleton: per bone and per float
// slot, counts rounded up to multiples of four.
// NOTE: the slot follows getMaxSizeOfCombinedDataChunks in the vtable; the name
// getMaxDecompressionTempBytes is inferred from what it computes.
class QuantizedAnimation {
public:
    int getMaxDecompressionTempBytes() const;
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
    const SkeletonTrackCounts* m_skeleton = nullptr;   // +0x38
};

// hkaPredictiveCompressedAnimation. Every scalar of the pose (12 per bone: translation,
// rotation, scale, 4 each) and every float slot is absent (reference value), static (one
// value) or dynamic. Dynamic scalars go in groups of 16 ("channels"), frames in blocks of
// 15 plus the first frame of the next one; a group's 16 x 16 samples are stored as third
// differences, with as few bits as they need.
//
// m_intData holds, one after the other, tables of 16-bit values, m_floatData three tables
// of floats; the m_...Begin members tell where each starts.
class PredictiveCompressedAnimation {
public:
    PredictiveCompressedAnimation() = default;

    // What scalars that the clip does not have come from; either may be null.
    struct ReferencePose {
        const QsTransform* transforms = nullptr;
        const float* floats = nullptr;
        int numTransforms = 0;
        int numFloats = 0;
    };
    // The pose at `time`: the bones the clip has, in order and without gaps, then the same
    // for its float slots.
    void sampleTracks(float time, const ReferencePose& reference, QsTransform* transformsOut,
                      float* floatsOut) const;

    // How many of `count` bones or slots the clip has, from a bit of m_animatedBitsBegin on.
    int countAnimated(int firstBit, int count) const;
    int firstFloatSlotBit() const { return (m_numBones + 15) / 16 * 16; }
    // Whether every table lies within the data (to be checked for clips from files).
    bool isConsistent() const;

    static constexpr int kChannels = 16;
    // One frame (0..15) of a group of 16 channels, and the frame after it when `next` is
    // given. Returns where the following group starts, or null when `end` cuts the data off.
    static const std::uint8_t* unpackGroup(const std::uint8_t* data, const std::uint8_t* end, int frame,
                                           std::int16_t values[kChannels], std::int16_t* next);

    int getMaxDecompressionTempBytes() const;
    // Loaded from a packfile: recompute the largest compressed frame.
    PredictiveCompressedAnimation(bool finishing);
    // Frames are compressed in blocks of 15: the object, the block's bytes and the
    // two side tables.
    void getDataChunks(std::uint32_t frame, float delta, DataChunk* chunks, int numChunks) const;
    int getMaxSizeOfCombinedDataChunks() const;

    static constexpr int kFramesPerBlock = 15;
    static constexpr std::uint32_t kObjectSize = 0x94;

    const std::uint8_t* m_compressedData = nullptr;    // +0x28
    std::uint32_t m_compressedDataSize = 0;            // +0x2C
    const std::uint16_t* m_intData = nullptr;          // +0x34
    int m_intDataSize = 0;                             // +0x38
    int m_frameOffsetsBegin = 0;                       // +0x40: block end offsets in m_intData (32-bit, two halves)
    int m_frameOffsetsEnd = 0;                         // +0x44; the next table: where in each block the float slots' groups start
    int m_animatedBitsBegin = 0;                       // +0x48: a bit per bone, then per float slot (16 per value)
    int m_scaleMasksBegin = 0;                         // +0x4C: per group, which channels have a scale and offset
    int m_dynamicBoneBegin = 0;                        // +0x50: pose scalar of each dynamic channel
    int m_dynamicFloatBegin = 0;                       // +0x54: float slot of each
    int m_staticBoneBegin = 0;                         // +0x58: pose scalar of each static value
    int m_staticFloatBegin = 0;                        // +0x5C: float slot of each
    int m_renormalizeBegin = 0;                        // +0x60: bones with an animated rotation; the table is
                                                       //        followed by 8 values of padding
    static constexpr int kIntPadding = 8;
    const float* m_floatData = nullptr;                // +0x64
    int m_floatDataSize = 0;                           // +0x68
    int m_staticValuesBegin = 0;                       // +0x70
    int m_scalesBegin = 0;                             // +0x74
    int m_offsetsBegin = 0;                            // +0x78
    int m_numBones = 0;                                // +0x7C
    int m_numFloatSlots = 0;                           // +0x80
    int m_numFrames = 0;                               // +0x84
    int m_firstFloatScale = 0;                         // +0x88: scale of the group the float slots start in
    float m_duration = 0.0f;                           // +0x0C
    int m_maxCompressedBytesPerFrame = 0;              // +0x90
    const SkeletonTrackCounts* m_skeleton = nullptr;   // +0x8C

private:
    std::uint32_t blockEnd(int block) const
    {
        return wide(m_frameOffsetsBegin + 2 * block);
    }
    std::uint32_t wide(int at) const { return m_intData[at] | (std::uint32_t(m_intData[at + 1]) << 16); }
};

// hkaSplineCompressedAnimation: frames are grouped in blocks; inside a block every
// degree of freedom is either absent (identity), static (one value) or a B-spline
// over the block's frames with quantized control points.
//
// A block starts with one 4-byte mask per transform track (quantization byte:
// position bits 0-1, rotation bits 2-5, scale bits 6-7; then the position,
// rotation and scale type bytes: bits 0-3 static x/y/z/w, bits 4-7 spline x/y/z/w)
// and one mask byte per float track (bit 0 static, bits 1-2 quantization, bit 4
// spline). The track data follows at m_maskAndQuantizationSize, each track's
// position, rotation and scale (then each float track) in turn, 4-byte aligned.
// A spline is: u16 last control point index, u8 degree, u8 knots[n + degree + 2]
// (in frames from the block start), then the control points.
class SplineCompressedAnimation {
public:
    void getDataChunks(std::uint32_t frame, float delta, DataChunk* chunks, int numChunks) const;
    // The object, the largest block and room for the block header.
    int getMaxSizeOfCombinedDataChunks() const;

    static constexpr std::uint32_t kObjectSize = 0x84;

    // Rotation formats (rotation quantization of the mask).
    enum RotationQuantization { kPolar32, kThreeComp40, kThreeComp48, kThreeComp24, kStraight16, kUncompressed };

    // Straight-line blend of two keyed 4-vectors: `times` are the keys' times,
    // `values` their values (4 floats each); out = value at time `t`.
    static void interpolateLinear(float t, const float times[2], const float values[2][4], float out[4]);
    // B-spline value of degree 2 / 3 at `t`: `knots` are the 2*degree knots around
    // the span (knot span - degree + 1 onwards), `points` its degree + 1 control points.
    static void evaluateQuadratic(float t, const float knots[4], const float points[3][4], float out[4]);
    static void evaluateCubic(float t, const float knots[6], const float points[4][4], float out[4]);
    // Any degree (the console has one routine per degree, picked from a table).
    static void evaluate(float t, int degree, const float* knots, const float (*points)[4], float out[4]);

    // Unpacks one stored rotation. Multi-byte formats are read in the data's byte
    // order (bigEndian).
    static void unpackPolar32(const std::uint8_t* in, bool bigEndian, float out[4]);
    static void unpackThreeComp40(const std::uint8_t* in, float out[4]);
    static void unpackThreeComp48(const std::uint8_t* in, bool bigEndian, float out[4]);
    static void unpackThreeComp24(const std::uint8_t* in, float out[4]);
    static void unpackStraight16(const std::uint8_t* in, float out[4]);
    static void unpackUncompressed(const std::uint8_t* in, bool bigEndian, float out[4]);
    // Bytes and alignment of one stored rotation of a format.
    static int rotationSize(int quantization);
    static int rotationAlignment(int quantization);

    // Compressor side: packs a unit quaternion (x, y, z, w) into the format.
    static void packPolar32(const float q[4], bool bigEndian, std::uint8_t out[4]);
    static void packThreeComp24(const float q[4], std::uint8_t out[3]);
    static void packStraight16(const float q[4], std::uint8_t out[2]);
    static void packThreeComp40(const float q[4], std::uint8_t out[5]);
    static void packThreeComp48(const float q[4], bool bigEndian, std::uint8_t out[6]);

    // The bytes of `block` from `offset` on (hkaSplineCompressedAnimation's block
    // lookup, behind the library's licence check).
    const std::uint8_t* blockData(int block, std::uint32_t offset) const;

    // The pose at `time`: transform tracks below maxTransformTracks as hkQsTransforms
    // (translation, rotation, scale), float tracks below maxFloatTracks.
    void samplePartialTracks(float time, int maxTransformTracks, QsTransform* transformsOut, int maxFloatTracks,
                             float* floatsOut) const;
    // The listed tracks only (negative or out-of-range entries give identity / zero).
    void sampleIndividualTransformTracks(float time, const std::int16_t* tracks, int numTracks,
                                         QsTransform* transformsOut) const;
    void sampleIndividualFloatTracks(float time, const std::int16_t* tracks, int numTracks, float* floatsOut) const;

    // Whether every block, walked track by track, stays within the data (to be checked for
    // clips from files; the samplers do not look).
    bool isConsistent() const;

    // Rewrites the block data in place in the other byte order when it is not already
    // `bigEndian`. `data` is the writable block data (m_data is pointed at it).
    void convertEndian(std::uint8_t* data, bool bigEndian);

    float m_duration = 0.0f;                      // +0x0C
    int m_numTransformTracks = 0;                 // +0x10
    int m_numFloatTracks = 0;                     // +0x14
    int m_numFrames = 0;                          // +0x28
    int m_numBlocks = 0;                          // +0x2C
    int m_maxFramesPerBlock = 0;                  // +0x30
    int m_maskAndQuantizationSize = 0;            // +0x34
    float m_blockDuration = 0.0f;                 // +0x38
    float m_blockInverseDuration = 0.0f;          // +0x3C
    float m_frameDuration = 0.0f;                 // +0x40
    const std::uint32_t* m_blockOffsets = nullptr; // +0x44
    int m_numBlockOffsets = 0;                    // +0x48
    const std::uint32_t* m_floatBlockOffsets = nullptr; // +0x50
    const std::uint32_t* m_transformOffsets = nullptr;  // +0x5C (per block and track)
    const std::uint32_t* m_floatOffsets = nullptr;      // +0x68 (per block and float track)
    const std::uint8_t* m_data = nullptr;         // +0x74
    std::uint32_t m_dataSize = 0;                 // +0x78
    bool m_bigEndian = true;                      // byte order of the block data (+0x80 m_endian)

private:
    struct Cursor;
    // Block, frame within the block and the fraction to the next frame for `time`.
    void locate(float time, int& block, float& localFrame) const;
    void readVector(Cursor& cursor, std::uint8_t types, int quantization, int numComponents, float localFrame,
                    const float defaults[4], float out[4]) const;
    void readRotation(Cursor& cursor, std::uint8_t types, int quantization, float localFrame, float out[4]) const;
    void readTransformTrack(Cursor& cursor, const std::uint8_t mask[4], float localFrame, QsTransform& out) const;
};

} // namespace hk::anim

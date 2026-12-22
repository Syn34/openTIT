// openTIT - hkaQuantizedAnimation decoding (see AnimQuantized.h).
#include "sly/anim/AnimQuantized.h"

#include "sly/anim/AnimHavok.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <vector>

namespace sly::anim {
namespace {

// Block header (all u16 unless noted; offsets are from the start of the block).
struct QuantizedHeader {
    uint16_t headerSize;          // +0x00 frames start here
    uint16_t numBones;            // +0x02
    uint16_t numFloatSlots;       // +0x04
    uint16_t numFrames;           // +0x06
    float duration;               // +0x08
    uint16_t numStaticScalars;    // +0x0C + +0x10: translation and scale scalars
    uint16_t numStaticRotations;  // +0x0E
    uint16_t numStaticFloats;     // +0x12
    uint16_t numDynamicScalars;   // +0x14 + +0x18
    uint16_t numDynamicRotations; // +0x16
    uint16_t numDynamicFloats;    // +0x1A
    uint16_t frameSize;           // +0x1C
    uint16_t staticIndices;       // +0x1E scalars, then rotations, then floats
    uint16_t dynamicIndices;      // +0x20 the same order
    uint16_t staticValues;        // +0x22
    uint16_t dynamicOffsets;      // +0x24 per dynamic scalar, then (aligned) per float
    uint16_t dynamicScales;       // +0x26 the same
    // +0x28: one weight byte per bone, then one per float slot.
};
constexpr size_t kWeightsOffset = 0x28;
constexpr int kScalarsPerBone = 12;   // translation, rotation, scale (4 each)

// Big-endian reads from the block; reads past the end give zero.
class Block {
public:
    explicit Block(const std::vector<uint8_t>& bytes) : m_bytes(bytes) {}
    uint16_t U16(size_t at) const { return at + 2 <= m_bytes.size() ? uint16_t(m_bytes[at] << 8 | m_bytes[at + 1]) : 0; }
    float F32(size_t at) const
    {
        if (at + 4 > m_bytes.size())
            return 0.0f;
        const uint32_t bits = uint32_t(m_bytes[at]) << 24 | uint32_t(m_bytes[at + 1]) << 16 |
                              uint32_t(m_bytes[at + 2]) << 8 | m_bytes[at + 3];
        float value;
        std::memcpy(&value, &bits, 4);
        return value;
    }
    uint8_t U8(size_t at) const { return at < m_bytes.size() ? m_bytes[at] : 0; }
    size_t size() const { return m_bytes.size(); }

private:
    const std::vector<uint8_t>& m_bytes;
};

size_t Align16(size_t offset) { return (offset + 15) & ~size_t(15); }

bool ReadHeader(const Block& block, QuantizedHeader& h)
{
    if (block.size() < kWeightsOffset)
        return false;
    h.headerSize = block.U16(0x00);
    h.numBones = block.U16(0x02);
    h.numFloatSlots = block.U16(0x04);
    h.numFrames = block.U16(0x06);
    h.duration = block.F32(0x08);
    h.numStaticScalars = uint16_t(block.U16(0x0C) + block.U16(0x10));
    h.numStaticRotations = block.U16(0x0E);
    h.numStaticFloats = block.U16(0x12);
    h.numDynamicScalars = uint16_t(block.U16(0x14) + block.U16(0x18));
    h.numDynamicRotations = block.U16(0x16);
    h.numDynamicFloats = block.U16(0x1A);
    h.frameSize = block.U16(0x1C);
    h.staticIndices = block.U16(0x1E);
    h.dynamicIndices = block.U16(0x20);
    h.staticValues = block.U16(0x22);
    h.dynamicOffsets = block.U16(0x24);
    h.dynamicScales = block.U16(0x26);
    return h.numFrames > 0 && h.headerSize <= block.size();
}

// A 48-bit rotation: three 15-bit components in [-1/sqrt2, 1/sqrt2]; the top
// bits of the first two give the slot of the dropped (largest) component, the
// top bit of the third its sign. The dropped component is rebuilt from unit
// length.
// @func 0x00A64C78 hkaSignedQuaternion unpack (48-bit, four at a time on the console)
void UnpackRotation48(const Block& block, size_t at, float out[4])
{
    const uint16_t x = block.U16(at), y = block.U16(at + 2), z = block.U16(at + 4);
    constexpr float kScale = 1.41421356f / 32767.0f;   // 4.3161e-5
    constexpr float kOffset = -0.70710677f;
    const float a = float(x & 0x7FFF) * kScale + kOffset;
    const float b = float(y & 0x7FFF) * kScale + kOffset;
    const float c = float(z & 0x7FFF) * kScale + kOffset;
    const int dropped = (x >> 15) | ((y >> 15) << 1);
    float w = std::sqrt(std::max(0.0f, 1.0f - (a * a + b * b + c * c)));
    if (z & 0x8000)
        w = -w;
    const float rest[3] = {a, b, c};
    for (int i = 0, r = 0; i < 4; ++i)
        out[i] = i == dropped ? w : rest[r++];
}

// Dynamic scalars: out[index[i]] = sample[i] * scale[i] + offset[i], until the
// first index past `limit` (indices are sorted).
// @func 0x00AB9A60 hkaQuantizedAnimation dequantize (u16 samples to floats)
void Dequantize(const Block& block, float* out, int limit, size_t indices, size_t offsets, size_t scales,
                size_t samples, int count)
{
    for (int i = 0; i < count; ++i) {
        const int index = block.U16(indices + 2 * size_t(i));
        if (index >= limit)
            break;
        out[index] = float(block.U16(samples + 2 * size_t(i))) * block.F32(scales + 4 * size_t(i)) +
                     block.F32(offsets + 4 * size_t(i));
    }
}

// One frame of every bone (12 scalars each) and float slot, on top of the
// reference values already in `pose` / `floats`.
void DecodeFrame(const Block& block, const QuantizedHeader& h, int frame, float* pose, float* floats)
{
    const int poseScalars = h.numBones * kScalarsPerBone;
    const int poseVectors = h.numBones * 3;

    // Statics: scalars, then rotations (6 bytes each, index in 4-wide slots),
    // then (16-byte aligned) float slots.
    size_t index = h.staticIndices;
    size_t value = h.staticValues;
    for (int i = 0; i < h.numStaticScalars; ++i, index += 2, value += 4) {
        const int slot = block.U16(index);
        if (slot < poseScalars)
            pose[slot] = block.F32(value);
    }
    for (int i = 0; i < h.numStaticRotations; ++i, index += 2, value += 6) {
        const int slot = block.U16(index);
        if (slot < poseVectors)
            UnpackRotation48(block, value, pose + 4 * slot);
    }
    value = Align16(value);
    for (int i = 0; i < h.numStaticFloats; ++i, index += 2, value += 4) {
        const int slot = block.U16(index);
        if (slot < h.numFloatSlots)
            floats[slot] = block.F32(value);
    }

    // Dynamics, from this frame's samples: scalars, rotations, floats.
    const size_t samples = size_t(h.headerSize) + size_t(frame) * h.frameSize;
    Dequantize(block, pose, poseScalars, h.dynamicIndices, h.dynamicOffsets, h.dynamicScales, samples,
               h.numDynamicScalars);
    index = h.dynamicIndices + 2 * size_t(h.numDynamicScalars);
    size_t rotation = samples + 2 * size_t(h.numDynamicScalars);
    for (int i = 0; i < h.numDynamicRotations; ++i, index += 2, rotation += 6) {
        const int slot = block.U16(index);
        if (slot < poseVectors)
            UnpackRotation48(block, rotation, pose + 4 * slot);
    }
    Dequantize(block, floats, h.numFloatSlots, index, Align16(h.dynamicOffsets + 4 * size_t(h.numDynamicScalars)),
               Align16(h.dynamicScales + 4 * size_t(h.numDynamicScalars)), rotation, h.numDynamicFloats);
}

void ToTransform(const float* s, HkQsTransform& t)
{
    t.translation = {s[0], s[1], s[2], s[3]};
    t.rotation = {s[4], s[5], s[6], s[7]};
    t.scale = {s[8], s[9], s[10], s[11]};
}

// The reference pose of the skeleton (identity / zero where it has none).
void ReferencePose(const QuantizedHeader& h, const HkaSkeleton* skeleton, std::vector<float>& pose,
                   std::vector<float>& floats)
{
    static const float kIdentity[kScalarsPerBone] = {0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 0};
    pose.resize(size_t(h.numBones) * kScalarsPerBone);
    floats.assign(h.numFloatSlots, 0.0f);
    for (int b = 0; b < h.numBones; ++b) {
        float* out = &pose[size_t(b) * kScalarsPerBone];
        if (skeleton && skeleton->referencePose && b < skeleton->referenceCount) {
            const HkQsTransform& r = skeleton->referencePose[b];
            const float values[kScalarsPerBone] = {r.translation.x, r.translation.y, r.translation.z, 0.0f,
                                                   r.rotation.x, r.rotation.y, r.rotation.z, r.rotation.w,
                                                   r.scale.x, r.scale.y, r.scale.z, 0.0f};
            std::copy(values, values + kScalarsPerBone, out);
        } else {
            std::copy(kIdentity, kIdentity + kScalarsPerBone, out);
        }
    }
    if (skeleton && skeleton->referenceFloats)
        for (int f = 0; f < h.numFloatSlots && f < skeleton->referenceFloatCount; ++f)
            floats[size_t(f)] = skeleton->referenceFloats[f];
}

// Only bones / float slots with a non-zero weight byte are tracks.
bool BoneIsTrack(const Block& block, int bone) { return block.U8(kWeightsOffset + size_t(bone)) != 0; }
bool FloatIsTrack(const Block& block, const QuantizedHeader& h, int slot)
{
    return block.U8(kWeightsOffset + h.numBones + size_t(slot)) != 0;
}

float Dot4(const float* a, const float* b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2] + a[3] * b[3]; }

enum class FloatBlendMode { Normal = 0, Additive = 1, Subtractive = -1 };

void QuatMul(const float* a, const float* b, float* out)
{
    const float r[4] = {a[3] * b[0] + a[0] * b[3] + a[1] * b[2] - a[2] * b[1],
                        a[3] * b[1] + a[1] * b[3] + a[2] * b[0] - a[0] * b[2],
                        a[3] * b[2] + a[2] * b[3] + a[0] * b[1] - a[1] * b[0],
                        a[3] * b[3] - a[0] * b[0] - a[1] * b[1] - a[2] * b[2]};
    std::copy(r, r + 4, out);
}

void Normalize4(float* q)
{
    const float length = std::sqrt(Dot4(q, q));
    if (length > 0.0f)
        for (int i = 0; i < 4; ++i)
            q[i] /= length;
}

// hkaBlender transform blend over `count` transforms (12 scalars each: translation,
// rotation, scale). Normal mode lerps everything, the rotations along the shorter
// arc, renormalized when `renormalize` is set. Additive mode adds b's translation
// scaled by the weight and applies b's rotation / scale weighted from identity on
// top of a; subtractive mode removes them.
// NOTE: the console works on four transforms per step with one weight lane each
// (all equal here); the order of the additive rotation product (a * b) is assumed.
// @func 0x00A53BF0 hkaBlender::blend (transforms)
void BlendTransforms(float* out, const float* a, const float* b, float weight, int count, FloatBlendMode mode,
                     bool renormalize)
{
    for (int bone = 0; bone < count; ++bone) {
        const float* pa = a + size_t(bone) * kScalarsPerBone;
        const float* pb = b + size_t(bone) * kScalarsPerBone;
        float* po = out + size_t(bone) * kScalarsPerBone;
        if (mode == FloatBlendMode::Normal) {
            const float rotationWeight = Dot4(pa + 4, pb + 4) < 0.0f ? -weight : weight;
            for (int i = 0; i < kScalarsPerBone; ++i)
                po[i] = (i >= 4 && i < 8) ? pa[i] * (1.0f - weight) + pb[i] * rotationWeight
                                          : pa[i] + (pb[i] - pa[i]) * weight;
            if (renormalize)
                Normalize4(po + 4);
            continue;
        }
        const float sign = mode == FloatBlendMode::Additive ? 1.0f : -1.0f;
        // b's rotation weighted from identity (shorter arc), inverted to subtract.
        const float flip = pb[7] < 0.0f ? -1.0f : 1.0f;
        float delta[4] = {pb[4] * flip * weight, pb[5] * flip * weight, pb[6] * flip * weight,
                          1.0f - weight + pb[7] * flip * weight};
        Normalize4(delta);
        if (sign < 0.0f)
            delta[0] = -delta[0], delta[1] = -delta[1], delta[2] = -delta[2];
        float rotation[4];
        QuatMul(pa + 4, delta, rotation);
        Normalize4(rotation);
        for (int i = 0; i < 4; ++i) {
            po[i] = pa[i] + sign * pb[i] * weight;
            const float scale = 1.0f + (pb[8 + i] - 1.0f) * weight;
            po[8 + i] = sign > 0.0f ? pa[8 + i] * scale : (scale != 0.0f ? pa[8 + i] / scale : pa[8 + i]);
        }
        std::copy(rotation, rotation + 4, po + 4);
    }
}

// Blends frame b into frame a by t (normal blend, rotations renormalized).
void BlendPose(float* a, const float* b, int numBones, float t)
{
    BlendTransforms(a, a, b, t, numBones, FloatBlendMode::Normal, true);
}

// hkaBlender float blend: per value, b blended into a by `weight` (rotations of the
// transform pose go through BlendPose). Normal mode lerps; additive adds b scaled by
// the weight; subtractive takes it away. The console reads four weights, one per
// lane, all equal here.
// @func 0x00A4EBF8 hkaBlender::blend (floats)
void BlendFloats(float* out, const float* a, const float* b, float weight, int count, FloatBlendMode mode)
{
    for (int i = 0; i < count; ++i) {
        switch (mode) {
        case FloatBlendMode::Normal: out[i] = a[i] + (b[i] - a[i]) * weight; break;
        case FloatBlendMode::Additive: out[i] = a[i] + b[i] * weight; break;
        case FloatBlendMode::Subtractive: out[i] = a[i] - b[i] * weight; break;
        }
    }
}

} // namespace

namespace {

// Every bone and float slot at `time`. The console decodes only the frame it needs when
// the time sits within 0.001 of a frame, and both frames otherwise.
void SampleBlock(const Block& block, const QuantizedHeader& h, const HkaSkeleton* skeleton, float time,
                 std::vector<float>& pose, std::vector<float>& floats)
{
    int frame = 0;
    float t = 0.0f;
    if (h.numFrames > 1 && h.duration > 0.0f) {
        const float position = time / h.duration * float(h.numFrames - 1);
        frame = std::min(std::max(int(position), 0), h.numFrames - 2);
        t = std::min(std::max(position - float(frame), 0.0f), 1.0f);
    }

    ReferencePose(h, skeleton, pose, floats);
    if (t <= 0.001f || t >= 0.999f) {
        DecodeFrame(block, h, t >= 0.999f ? frame + 1 : frame, pose.data(), floats.data());
    } else {
        std::vector<float> nextPose = pose, nextFloats = floats;
        DecodeFrame(block, h, frame, pose.data(), floats.data());
        DecodeFrame(block, h, frame + 1, nextPose.data(), nextFloats.data());
        BlendPose(pose.data(), nextPose.data(), h.numBones, t);
        BlendFloats(floats.data(), floats.data(), nextFloats.data(), t, int(floats.size()), FloatBlendMode::Normal);
    }
}

} // namespace

int32_t QuantizedBoneCount(const HkaAnimation& animation)
{
    QuantizedHeader h;
    return ReadHeader(Block(animation.data), h) ? h.numBones : 0;
}

// @func 0x00A5BE00 hkaQuantizedAnimation::samplePartialTracks
void QuantizedSamplePartialTracks(const HkaAnimation& animation, const HkaSkeleton* skeleton, float time,
                                  uint32_t maxTransformTracks, HkQsTransform* transformsOut,
                                  uint32_t maxFloatTracks, float* floatsOut)
{
    const Block block(animation.data);
    QuantizedHeader h;
    if (!ReadHeader(block, h))
        return;
    std::vector<float> pose, floats;
    SampleBlock(block, h, skeleton, time, pose, floats);

    uint32_t written = 0;
    for (int bone = 0; transformsOut && bone < h.numBones && written < maxTransformTracks; ++bone)
        if (BoneIsTrack(block, bone))
            ToTransform(&pose[size_t(bone) * kScalarsPerBone], transformsOut[written++]);
    written = 0;
    for (int slot = 0; floatsOut && slot < h.numFloatSlots && written < maxFloatTracks; ++slot)
        if (FloatIsTrack(block, h, slot))
            floatsOut[written++] = floats[size_t(slot)];
}

// NOTE: the console works from data chunks copied out of the clip (it can run on an SPU);
// the port samples the clip itself.
// @func 0x00A5B238 hkaQuantizedAnimation::samplePartialWithDataChunks
void QuantizedSampleBones(const HkaAnimation& animation, const HkaSkeleton* skeleton, float time, int32_t numBones,
                          HkQsTransform* transformsOut, float* boneWeightsOut, int32_t numFloats, float* floatsOut,
                          float* floatWeightsOut)
{
    std::fill_n(boneWeightsOut, std::max(numBones, 0), 0.0f);
    std::fill_n(floatWeightsOut, std::max(numFloats, 0), 0.0f);
    const Block block(animation.data);
    QuantizedHeader h;
    if (!ReadHeader(block, h))
        return;
    std::vector<float> pose, floats;
    SampleBlock(block, h, skeleton, time, pose, floats);

    for (int bone = 0; bone < std::min<int>(numBones, h.numBones); ++bone) {
        ToTransform(&pose[size_t(bone) * kScalarsPerBone], transformsOut[bone]);
        boneWeightsOut[bone] = BoneIsTrack(block, bone) ? 1.0f : 0.0f;
    }
    for (int slot = 0; slot < std::min<int>(numFloats, h.numFloatSlots); ++slot) {
        floatsOut[slot] = floats[size_t(slot)];
        floatWeightsOut[slot] = FloatIsTrack(block, h, slot) ? 1.0f : 0.0f;
    }
}

// @func 0x00A5D330 hkaQuantizedAnimation::sampleTracks
void QuantizedSampleTracks(const HkaAnimation& animation, const HkaSkeleton* skeleton, float time,
                           HkQsTransform* transformsOut, float* floatsOut)
{
    QuantizedSamplePartialTracks(animation, skeleton, time, ~0u, transformsOut, ~0u, floatsOut);
}

namespace {
void SwapRun(std::vector<uint8_t>& data, size_t at, size_t count, size_t width)
{
    for (size_t i = 0; i < count; ++i) {
        const size_t start = at + i * width;
        if (start + width > data.size())
            return;
        std::reverse(data.begin() + std::ptrdiff_t(start), data.begin() + std::ptrdiff_t(start + width));
    }
}
} // namespace

// Flips every multi-byte value of the block: the 16-bit header (its duration as
// 32 bits), the static / dynamic index lists, the static values (32-bit scalars,
// 48-bit rotations as three 16-bit words, floats from the next 16-byte boundary),
// the dynamic offsets and scales (scalars, then floats from the next 16-byte
// boundary) and every frame's 16-bit samples. The console runs it when the clip's
// m_endian differs from the machine's and then marks the clip native; the port
// runs it on clips stored little-endian, so the decoder can read big-endian.
// @func 0x00A5E7B8 hkaQuantizedAnimation::swapEndian
void SwapQuantizedEndian(std::vector<uint8_t>& data)
{
    if (data.size() < kWeightsOffset)
        return;
    SwapRun(data, 0, 4, 2);     // +0x00..+0x07
    SwapRun(data, 8, 1, 4);     // duration
    SwapRun(data, 0x0C, 14, 2); // +0x0C..+0x27
    const Block block(data);
    auto u16 = [&](size_t at) { return size_t(block.U16(at)); };
    const size_t staticScalars = u16(0x0C) + u16(0x10);
    const size_t staticRotations = u16(0x0E);
    const size_t staticFloats = u16(0x12);
    const size_t dynamicScalars = u16(0x14) + u16(0x18);
    const size_t dynamicRotations = u16(0x16);
    const size_t dynamicFloats = u16(0x1A);

    SwapRun(data, u16(0x1E), staticScalars + staticRotations + staticFloats, 2);
    SwapRun(data, u16(0x20), dynamicScalars + dynamicRotations + dynamicFloats, 2);

    const size_t staticValues = u16(0x22);
    SwapRun(data, staticValues, staticScalars, 4);
    SwapRun(data, staticValues + 4 * staticScalars, 3 * staticRotations, 2);
    SwapRun(data, staticValues + Align16(4 * staticScalars + 6 * staticRotations), staticFloats, 4);

    for (const size_t table : {u16(0x24), u16(0x26)}) {
        SwapRun(data, table, dynamicScalars, 4);
        SwapRun(data, table + Align16(4 * dynamicScalars), dynamicFloats, 4);
    }

    const size_t samplesPerFrame = dynamicScalars + 3 * dynamicRotations + dynamicFloats;
    for (size_t frame = 0; frame < u16(0x06); ++frame)
        SwapRun(data, u16(0x00) + frame * u16(0x1C), samplesPerFrame, 2);
}

bool DecodeQuantizedAnimation(HkaAnimation& animation, const HkaSkeleton* skeleton)
{
    const Block block(animation.data);
    QuantizedHeader h;
    if (!ReadHeader(block, h))
        return false;
    int transformTracks = 0, floatTracks = 0;
    for (int bone = 0; bone < h.numBones; ++bone)
        transformTracks += BoneIsTrack(block, bone) ? 1 : 0;
    for (int slot = 0; slot < h.numFloatSlots; ++slot)
        floatTracks += FloatIsTrack(block, h, slot) ? 1 : 0;

    std::vector<float> reference, referenceFloats;
    ReferencePose(h, skeleton, reference, referenceFloats);
    animation.frames.clear();
    animation.floatFrames.clear();
    animation.frames.reserve(size_t(h.numFrames) * size_t(transformTracks));
    animation.floatFrames.reserve(size_t(h.numFrames) * size_t(floatTracks));
    for (int frame = 0; frame < h.numFrames; ++frame) {
        std::vector<float> pose = reference, floats = referenceFloats;
        DecodeFrame(block, h, frame, pose.data(), floats.data());
        for (int bone = 0; bone < h.numBones; ++bone) {
            if (!BoneIsTrack(block, bone))
                continue;
            HkQsTransform t;
            ToTransform(&pose[size_t(bone) * kScalarsPerBone], t);
            animation.frames.push_back(t);
        }
        for (int slot = 0; slot < h.numFloatSlots; ++slot)
            if (FloatIsTrack(block, h, slot))
                animation.floatFrames.push_back(floats[size_t(slot)]);
    }
    animation.frameCount = h.numFrames;
    animation.transformTrackCount = transformTracks;
    animation.floatTrackCount = floatTracks;
    if (animation.duration <= 0.0f)
        animation.duration = h.duration;
    return true;
}

} // namespace sly::anim

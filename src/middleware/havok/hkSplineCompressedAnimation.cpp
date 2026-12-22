// hkaSplineCompressedAnimation sampling: block lookup, per-track spline / static
// decoding, the rotation formats and the B-spline evaluators (see hkAnimationSampling.h).
#include "middleware/havok/hkAnimationSampling.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace hk::anim {

namespace {

constexpr float kSqrt2 = 1.41421356f;

std::uint16_t readU16(const std::uint8_t* p, bool bigEndian)
{
    return bigEndian ? std::uint16_t(p[0] << 8 | p[1]) : std::uint16_t(p[0] | p[1] << 8);
}

std::uint32_t readU32(const std::uint8_t* p, bool bigEndian)
{
    return bigEndian ? std::uint32_t(p[0]) << 24 | std::uint32_t(p[1]) << 16 | std::uint32_t(p[2]) << 8 | p[3]
                     : std::uint32_t(p[0]) | std::uint32_t(p[1]) << 8 | std::uint32_t(p[2]) << 16 |
                           std::uint32_t(p[3]) << 24;
}

float readF32(const std::uint8_t* p, bool bigEndian)
{
    const std::uint32_t bits = readU32(p, bigEndian);
    float f;
    std::memcpy(&f, &bits, 4);
    return f;
}

void normalize4(float q[4])
{
    const float lengthSquared = q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3];
    if (lengthSquared <= 0.0f) {
        q[0] = q[1] = q[2] = 0.0f;
        q[3] = 1.0f;
        return;
    }
    const float inverse = 1.0f / std::sqrt(lengthSquared);
    for (int i = 0; i < 4; ++i)
        q[i] *= inverse;
}

// The "three components" formats store the three smallest components; the largest
// is rebuilt from the unit length, at `index`, negated when `negative`.
void finishThreeComp(const float values[3], int index, bool negative, float out[4])
{
    float sumSquares = 0.0f;
    for (int i = 0, v = 0; i < 4; ++i) {
        if (i == index)
            continue;
        out[i] = values[v++];
        sumSquares += out[i] * out[i];
    }
    const float largest = std::sqrt(std::max(0.0f, 1.0f - sumSquares));
    out[index] = negative ? -largest : largest;
}

// The index of the component with the largest magnitude.
int largestComponent(const float q[4])
{
    int index = 0;
    for (int i = 1; i < 4; ++i)
        if (std::fabs(q[i]) > std::fabs(q[index]))
            index = i;
    return index;
}

// Knot span of `u` (Piegl & Tiller A2.1) among knots[degree .. lastPoint + 1].
int findSpan(int lastPoint, int degree, int u, const std::uint8_t* knots)
{
    if (u >= knots[lastPoint + 1])
        return lastPoint;
    int low = degree;
    int high = lastPoint + 1;
    if (u < knots[low])
        return low;
    // Binary search for knots[mid] <= u < knots[mid + 1].
    while (high - low > 1) {
        const int mid = (low + high) / 2;
        if (u < knots[mid])
            high = mid;
        else
            low = mid;
    }
    return low;
}

int alignUp(int value, int alignment) { return (value + alignment - 1) & ~(alignment - 1); }

} // namespace

// Reads a block's track data in order.
struct SplineCompressedAnimation::Cursor {
    const std::uint8_t* base;
    int offset;
    const std::uint8_t* at() const { return base + offset; }
    void align(int alignment) { offset = alignUp(offset, alignment); }
};

// ---------------------------------------------------------------------------
// Rotation formats

// 32 bits: the top four bits are the component signs (x .. w from bit 28), the
// next ten a radius giving w = 1 - r^2, the low 18 a point on a quarter sphere
// (row r = isqrt, column = the rest) giving the direction of (x, y, z).
// @func 0x00ABAF28 hkaSplineCompressedAnimation unpack POLAR32
void SplineCompressedAnimation::unpackPolar32(const std::uint8_t* in, bool bigEndian, float out[4])
{
    const std::uint32_t packed = readU32(in, bigEndian);
    const std::uint32_t point = packed & 0x3FFFF;
    const float radius = float((packed >> 18) & 0x3FF) / 1023.0f;
    const float w = 1.0f - radius * radius;

    const int row = int(std::sqrt(float(point)));
    const float halfPi = 1.57079633f;
    const float phi = float(row) / 511.0f * halfPi;
    const float theta = row != 0 ? float(int(point) - row * row) / float(2 * row) * halfPi : 0.0f;

    const float sideLength = std::sqrt(std::max(0.0f, 1.0f - w * w));
    out[0] = std::cos(theta) * std::sin(phi) * sideLength;
    out[1] = std::sin(theta) * std::sin(phi) * sideLength;
    out[2] = std::cos(phi) * sideLength;
    out[3] = w;
    for (int i = 0; i < 4; ++i)
        if (packed & (0x10000000u << i))
            out[i] = -out[i];
}

// 40 bits, least significant first: three 12-bit components, the 2-bit index of
// the dropped one, its sign bit.
// @func 0x00ABABD8 hkaSplineCompressedAnimation unpack THREECOMP40
void SplineCompressedAnimation::unpackThreeComp40(const std::uint8_t* in, float out[4])
{
    std::uint64_t bits = 0;
    for (int i = 0; i < 5; ++i)
        bits |= std::uint64_t(in[i]) << (8 * i);
    const float scale = kSqrt2 / 4094.0f;
    float values[3];
    for (int i = 0; i < 3; ++i)
        values[i] = float((bits >> (12 * i)) & 0xFFF) * scale - 0.70710678f;
    finishThreeComp(values, int((bits >> 36) & 3), ((bits >> 38) & 1) != 0, out);
}

// Three 16-bit words: 15-bit components (offset 16383), the dropped index in the
// top bits of the first two, its sign in the top bit of the third.
// @func 0x00ABA858 hkaSplineCompressedAnimation unpack THREECOMP48
void SplineCompressedAnimation::unpackThreeComp48(const std::uint8_t* in, bool bigEndian, float out[4])
{
    std::uint16_t words[3];
    for (int i = 0; i < 3; ++i)
        words[i] = readU16(in + 2 * i, bigEndian);
    const float scale = 1.0f / (kSqrt2 * 16383.0f);
    float values[3];
    for (int i = 0; i < 3; ++i)
        values[i] = float(int(words[i] & 0x7FFF) - 0x3FFF) * scale;
    const int index = ((words[0] >> 15) & 1) | ((words[1] >> 14) & 2);
    finishThreeComp(values, index, (words[2] & 0x8000) != 0, out);
}

// Three bytes: 7-bit components (offset 63), index in the top bits of the first
// two, sign in the top bit of the third.
// @func 0x00ABAA18 hkaSplineCompressedAnimation unpack THREECOMP24
void SplineCompressedAnimation::unpackThreeComp24(const std::uint8_t* in, float out[4])
{
    const float scale = 1.0f / (kSqrt2 * 63.0f);
    float values[3];
    for (int i = 0; i < 3; ++i)
        values[i] = float(int(in[i] & 0x7F) - 63) * scale;
    const int index = ((in[0] >> 7) & 1) | ((in[1] >> 6) & 2);
    finishThreeComp(values, index, (in[2] & 0x80) != 0, out);
}

// Four signed nibbles (offset 7, x and y in the first byte, low nibble first),
// renormalized.
// @func 0x00ABAE2C hkaSplineCompressedAnimation unpack STRAIGHT16
void SplineCompressedAnimation::unpackStraight16(const std::uint8_t* in, float out[4])
{
    out[0] = float(int(in[0] & 0xF) - 7) / 7.0f;
    out[1] = float(int(in[0] >> 4) - 7) / 7.0f;
    out[2] = float(int(in[1] & 0xF) - 7) / 7.0f;
    out[3] = float(int(in[1] >> 4) - 7) / 7.0f;
    normalize4(out);
}

// Four floats.
void SplineCompressedAnimation::unpackUncompressed(const std::uint8_t* in, bool bigEndian, float out[4])
{
    for (int i = 0; i < 4; ++i)
        out[i] = readF32(in + 4 * i, bigEndian);
}

int SplineCompressedAnimation::rotationSize(int quantization)
{
    static constexpr int kSizes[] = {4, 5, 6, 3, 2, 16};
    return quantization >= 0 && quantization < 6 ? kSizes[quantization] : 4;
}

int SplineCompressedAnimation::rotationAlignment(int quantization)
{
    static constexpr int kAlignments[] = {4, 1, 2, 1, 2, 4};
    return quantization >= 0 && quantization < 6 ? kAlignments[quantization] : 4;
}

// The compressor's side of POLAR32: component signs, the radius sqrt(1 - |w|) on
// ten bits, and the direction of (|x|, |y|, |z|) as a point on the quarter-sphere
// grid (row from the polar angle, column from the azimuth within the row).
// The cubic arc tangent the encoder uses (off by up to 0.004 rad), for y, x >= 0.
static float encoderAtan2(float y, float x)
{
    constexpr float kTiny = 1.1920929e-7f;
    auto atan01 = [](float t) { return t + t * t * (-0.12107899f + t * -0.093522f); };
    return y <= x ? atan01(y / (x + kTiny)) : 1.57079633f - atan01(x / (y + kTiny));
}

// @func 0x00ABA508 hkaSplineCompressedAnimation pack POLAR32
void SplineCompressedAnimation::packPolar32(const float q[4], bool bigEndian, std::uint8_t out[4])
{
    std::uint32_t packed = 0;
    for (int i = 0; i < 4; ++i)
        if (q[i] < 0.0f)
            packed |= 0x10000000u << i;

    const float x = std::fabs(q[0]), y = std::fabs(q[1]), z = std::fabs(q[2]), w = std::fabs(q[3]);
    if (x != 0.0f || y != 0.0f || z != 0.0f) {
        const float length = std::sqrt(x * x + y * y + z * z);
        const float nx = x / length, ny = y / length, nz = z / length;
        const float halfPi = 1.57079633f;

        // The pole is a row of its own (row 0, one column).
        int rowStart = 0;
        float columns = 0.0f;
        if (nz < 1.0f) {
            const int row = int(std::acos(nz) / halfPi * 511.0f + 0.5f);
            rowStart = row * row;
            columns = float(2 * row);
        }
        const float azimuth = encoderAtan2(ny, nx);
        const int column = int(azimuth / halfPi * columns + 0.5f);
        const int radius = int(std::sqrt(std::max(0.0f, 1.0f - w)) * 1023.0f + 0.5f);
        packed |= std::uint32_t(radius) << 18;
        packed |= std::uint32_t(rowStart + column);
    }

    for (int i = 0; i < 4; ++i) {
        const int shift = bigEndian ? 24 - 8 * i : 8 * i;
        out[i] = std::uint8_t(packed >> shift);
    }
}

// The compressor's side of THREECOMP24: drop the largest component.
// @func 0x00AB9E44 hkaSplineCompressedAnimation pack THREECOMP24
void SplineCompressedAnimation::packThreeComp24(const float q[4], std::uint8_t out[3])
{
    const int index = largestComponent(q);
    const float scale = kSqrt2 * 63.0f;
    for (int i = 0, v = 0; i < 4; ++i) {
        if (i == index)
            continue;
        out[v++] = std::uint8_t(int(q[i] * scale) + 63);
    }
    out[0] |= std::uint8_t((index & 1) << 7);
    out[1] |= std::uint8_t((index & 2) << 6);
    if (q[index] < 0.0f)
        out[2] |= 0x80;
}

// @func 0x00AB9C8C hkaSplineCompressedAnimation pack STRAIGHT16
void SplineCompressedAnimation::packStraight16(const float q[4], std::uint8_t out[2])
{
    int nibbles[4];
    for (int i = 0; i < 4; ++i)
        nibbles[i] = int(q[i] * 7.0f) + 7;
    out[0] = std::uint8_t(nibbles[0] | nibbles[1] << 4);
    out[1] = std::uint8_t(nibbles[2] | nibbles[3] << 4);
}

// @func 0x00ABA2D4 hkaSplineCompressedAnimation pack THREECOMP40
void SplineCompressedAnimation::packThreeComp40(const float q[4], std::uint8_t out[5])
{
    const int index = largestComponent(q);
    const float scale = kSqrt2 * 2047.0f;
    std::uint64_t bits = 0;
    for (int i = 0, v = 0; i < 4; ++i) {
        if (i == index)
            continue;
        bits |= std::uint64_t((int(q[i] * scale) + 2047) & 0xFFF) << (12 * v++);
    }
    bits |= std::uint64_t(index) << 36;
    if (q[index] < 0.0f)
        bits |= std::uint64_t(1) << 38;
    for (int i = 0; i < 5; ++i)
        out[i] = std::uint8_t(bits >> (8 * i));
}

// @func 0x00ABA094 hkaSplineCompressedAnimation pack THREECOMP48
void SplineCompressedAnimation::packThreeComp48(const float q[4], bool bigEndian, std::uint8_t out[6])
{
    const int index = largestComponent(q);
    const float scale = kSqrt2 * 16383.0f;
    std::uint16_t words[3];
    for (int i = 0, v = 0; i < 4; ++i) {
        if (i == index)
            continue;
        words[v++] = std::uint16_t((int(q[i] * scale) + 0x3FFF) & 0x7FFF);
    }
    words[0] |= std::uint16_t((index & 1) << 15);
    words[1] |= std::uint16_t((index & 2) << 14);
    if (q[index] < 0.0f)
        words[2] |= 0x8000;
    for (int i = 0; i < 3; ++i) {
        out[2 * i + (bigEndian ? 0 : 1)] = std::uint8_t(words[i] >> 8);
        out[2 * i + (bigEndian ? 1 : 0)] = std::uint8_t(words[i]);
    }
}

// ---------------------------------------------------------------------------
// B-splines

void SplineCompressedAnimation::evaluate(float t, int degree, const float* knots, const float (*points)[4],
                                         float out[4])
{
    // Basis functions (Piegl & Tiller A2.2); knots[degree - j] is the knot j before
    // the span, knots[degree - 1 + j] the knot j after it.
    float basis[8] = {1.0f};
    float left[8] = {};
    float right[8] = {};
    for (int j = 1; j <= degree; ++j) {
        left[j] = t - knots[degree - j];
        right[j] = knots[degree - 1 + j] - t;
        float saved = 0.0f;
        for (int r = 0; r < j; ++r) {
            const float denominator = right[r + 1] + left[j - r];
            const float temp = denominator != 0.0f ? basis[r] / denominator : 0.0f;
            basis[r] = saved + right[r + 1] * temp;
            saved = left[j - r] * temp;
        }
        basis[j] = saved;
    }
    for (int c = 0; c < 4; ++c) {
        float sum = 0.0f;
        for (int i = 0; i <= degree; ++i)
            sum += basis[i] * points[i][c];
        out[c] = sum;
    }
}

// NOTE: no direct caller in the binary (reached through the degree table 0x00F93E68).
// @func 0x00A5F460 hkaSplineCompressedAnimation::evaluate (degree 2)
void SplineCompressedAnimation::evaluateQuadratic(float t, const float knots[4], const float points[3][4], float out[4])
{
    evaluate(t, 2, knots, points, out);
}

// @func 0x00A5F55C hkaSplineCompressedAnimation::evaluate (degree 3)
void SplineCompressedAnimation::evaluateCubic(float t, const float knots[6], const float points[4][4], float out[4])
{
    evaluate(t, 3, knots, points, out);
}

// ---------------------------------------------------------------------------
// Block access

// NOTE: the console first validates the library's licence key string (0x00ABC3B0, with an
// empty hook at 0x00ABC3A8) and reports an invalid or expired one; the port needs no key.
// @func 0x00ABAD80 hkaSplineCompressedAnimation block data lookup
const std::uint8_t* SplineCompressedAnimation::blockData(int block, std::uint32_t offset) const
{
    return m_data + m_blockOffsets[block] + (offset & 0x7FFFFFFF);
}

void SplineCompressedAnimation::locate(float time, int& block, float& localFrame) const
{
    int frame = 0;
    float delta = 0.0f;
    if (m_numFrames >= 2 && m_duration > 0.0f) {
        const float position = time / m_duration * float(m_numFrames - 1);
        frame = int(position);
        if (frame < 0) {
            frame = 0;
        } else if (frame > m_numFrames - 2) {
            frame = m_numFrames - 2;
            delta = 1.0f;
        } else {
            delta = std::min(std::max(position - float(frame), 0.0f), 1.0f);
        }
    }
    const int framesPerBlock = std::max(m_maxFramesPerBlock - 1, 1);
    block = std::min(frame / framesPerBlock, std::max(m_numBlocks - 1, 0));
    localFrame = float(frame - block * framesPerBlock) + delta;
}

// Position / scale / float: per component either static (one float), a spline
// (min, max) or absent (the default); the spline's control points are quantized
// to 8 or 16 bits between min and max.
void SplineCompressedAnimation::readVector(Cursor& cursor, std::uint8_t types, int quantization, int numComponents,
                                           float localFrame, const float defaults[4], float out[4]) const
{
    for (int c = 0; c < 4; ++c)
        out[c] = defaults[c];
    const bool anySpline = (types & 0xF0) != 0;
    const bool anyStatic = (types & 0x0F) != 0;
    if (!anySpline) {
        if (anyStatic) {
            cursor.align(4);
            for (int c = 0; c < numComponents; ++c)
                if (types & (1 << c)) {
                    out[c] = readF32(cursor.at(), m_bigEndian);
                    cursor.offset += 4;
                }
        }
        return;
    }

    const int lastPoint = readU16(cursor.at(), m_bigEndian);
    const int degree = std::min<int>(cursor.at()[2], 7);
    const std::uint8_t* knots = cursor.at() + 3;
    cursor.offset += 3 + lastPoint + degree + 2;
    cursor.align(4);

    float minimum[4] = {};
    float range[4] = {};
    int numSplineComponents = 0;
    for (int c = 0; c < numComponents; ++c) {
        if (types & (1 << c)) {
            out[c] = readF32(cursor.at(), m_bigEndian);
            cursor.offset += 4;
        } else if (types & (0x10 << c)) {
            minimum[c] = readF32(cursor.at(), m_bigEndian);
            range[c] = readF32(cursor.at() + 4, m_bigEndian) - minimum[c];
            cursor.offset += 8;
            ++numSplineComponents;
        }
    }

    const int bytesPerValue = quantization == 0 ? 1 : 2;
    const float quantScale = quantization == 0 ? 1.0f / 255.0f : 1.0f / 65535.0f;
    cursor.align(2);
    const std::uint8_t* points = cursor.at();
    cursor.offset += (lastPoint + 1) * numSplineComponents * bytesPerValue;

    const int span = findSpan(lastPoint, degree, int(localFrame), knots);
    float localKnots[16];
    for (int i = 0; i < 2 * degree; ++i)
        localKnots[i] = float(knots[span - degree + 1 + i]);
    float controlPoints[8][4] = {};
    for (int i = 0; i <= degree; ++i) {
        const std::uint8_t* point = points + (span - degree + i) * numSplineComponents * bytesPerValue;
        for (int c = 0; c < numComponents; ++c) {
            if (!(types & (0x10 << c)) || (types & (1 << c))) {
                controlPoints[i][c] = out[c];
                continue;
            }
            const float q = bytesPerValue == 1 ? float(point[0]) : float(readU16(point, m_bigEndian));
            point += bytesPerValue;
            controlPoints[i][c] = minimum[c] + q * quantScale * range[c];
        }
    }
    float value[4];
    evaluate(localFrame, degree, localKnots, controlPoints, value);
    for (int c = 0; c < numComponents; ++c)
        if ((types & (0x10 << c)) && !(types & (1 << c)))
            out[c] = value[c];
}

void SplineCompressedAnimation::readRotation(Cursor& cursor, std::uint8_t types, int quantization, float localFrame,
                                             float out[4]) const
{
    out[0] = out[1] = out[2] = 0.0f;
    out[3] = 1.0f;
    const int size = rotationSize(quantization);
    auto unpack = [&](const std::uint8_t* in, float q[4]) {
        switch (quantization) {
        case kPolar32: unpackPolar32(in, m_bigEndian, q); break;
        case kThreeComp40: unpackThreeComp40(in, q); break;
        case kThreeComp48: unpackThreeComp48(in, m_bigEndian, q); break;
        case kThreeComp24: unpackThreeComp24(in, q); break;
        case kStraight16: unpackStraight16(in, q); break;
        default: unpackUncompressed(in, m_bigEndian, q); break;
        }
    };

    if (types & 0xF0) {
        const int lastPoint = readU16(cursor.at(), m_bigEndian);
        const int degree = std::min<int>(cursor.at()[2], 7);
        const std::uint8_t* knots = cursor.at() + 3;
        cursor.offset += 3 + lastPoint + degree + 2;
        cursor.align(rotationAlignment(quantization));
        const std::uint8_t* points = cursor.at();
        cursor.offset += (lastPoint + 1) * size;

        const int span = findSpan(lastPoint, degree, int(localFrame), knots);
        float localKnots[16];
        for (int i = 0; i < 2 * degree; ++i)
            localKnots[i] = float(knots[span - degree + 1 + i]);
        float controlPoints[8][4];
        for (int i = 0; i <= degree; ++i) {
            unpack(points + (span - degree + i) * size, controlPoints[i]);
        }
        evaluate(localFrame, degree, localKnots, controlPoints, out);
        normalize4(out);
    } else if (types & 0x0F) {
        cursor.align(rotationAlignment(quantization));
        unpack(cursor.at(), out);
        cursor.offset += size;
    }
    cursor.align(4);
}

void SplineCompressedAnimation::readTransformTrack(Cursor& cursor, const std::uint8_t mask[4], float localFrame,
                                                   QsTransform& out) const
{
    static constexpr float kZero[4] = {0.0f, 0.0f, 0.0f, 0.0f};
    static constexpr float kOne[4] = {1.0f, 1.0f, 1.0f, 1.0f};
    const std::uint8_t quantization = mask[0];
    float values[4];

    readVector(cursor, mask[1], quantization & 3, 3, localFrame, kZero, values);
    cursor.align(4);
    out.translation = {values[0], values[1], values[2], 0.0f};

    readRotation(cursor, mask[2], (quantization >> 2) & 0xF, localFrame, values);
    out.rotation.vec = {values[0], values[1], values[2], values[3]};

    readVector(cursor, mask[3], (quantization >> 6) & 3, 3, localFrame, kOne, values);
    cursor.align(4);
    out.scale = {values[0], values[1], values[2], 1.0f};
}

// ---------------------------------------------------------------------------
// Sampling

// @func 0x00A61EE8 hkaSplineCompressedAnimation::samplePartialTracks
void SplineCompressedAnimation::samplePartialTracks(float time, int maxTransformTracks, QsTransform* transformsOut,
                                                    int maxFloatTracks, float* floatsOut) const
{
    if (m_numBlocks <= 0 || !m_data)
        return;
    int block;
    float localFrame;
    locate(time, block, localFrame);

    const std::uint8_t* masks = blockData(block, 0);
    if (!masks)
        return;
    const int numTransforms = std::min(maxTransformTracks, m_numTransformTracks);
    if (transformsOut) {
        Cursor cursor{masks, m_maskAndQuantizationSize};
        cursor.align(4);
        for (int track = 0; track < numTransforms; ++track)
            readTransformTrack(cursor, masks + 4 * track, localFrame, transformsOut[track]);
    }

    const int numFloats = std::min(maxFloatTracks, m_numFloatTracks);
    if (floatsOut && numFloats > 0) {
        static constexpr float kZero[4] = {0.0f, 0.0f, 0.0f, 0.0f};
        const std::uint8_t* floatMasks = masks + 4 * m_numTransformTracks;
        Cursor cursor{masks, int(m_floatBlockOffsets ? m_floatBlockOffsets[block] : 0)};
        for (int track = 0; track < numFloats; ++track) {
            cursor.align(4);
            const std::uint8_t mask = floatMasks[track];
            float value[4];
            readVector(cursor, std::uint8_t(mask & 0xF9), (mask >> 1) & 3, 1, localFrame, kZero, value);
            floatsOut[track] = value[0];
        }
    }
}

// Each listed track is read from its own offset in the block.
// @func 0x00A5FF50 hkaSplineCompressedAnimation::sampleIndividualTransformTracks
void SplineCompressedAnimation::sampleIndividualTransformTracks(float time, const std::int16_t* tracks, int numTracks,
                                                                QsTransform* transformsOut) const
{
    int block;
    float localFrame;
    locate(time, block, localFrame);
    for (int i = 0; i < numTracks; ++i) {
        const int track = tracks[i];
        transformsOut[i] = QsTransform{};
        if (track < 0 || track >= m_numTransformTracks || !m_transformOffsets || !m_data)
            continue;
        const std::uint8_t* masks = blockData(block, 0);
        if (!masks)
            return;
        Cursor cursor{masks, int(m_transformOffsets[block * m_numTransformTracks + track])};
        readTransformTrack(cursor, masks + 4 * track, localFrame, transformsOut[i]);
    }
}

// @func 0x00A614A0 hkaSplineCompressedAnimation::sampleIndividualFloatTracks
void SplineCompressedAnimation::sampleIndividualFloatTracks(float time, const std::int16_t* tracks, int numTracks,
                                                            float* floatsOut) const
{
    static constexpr float kZero[4] = {0.0f, 0.0f, 0.0f, 0.0f};
    int block;
    float localFrame;
    locate(time, block, localFrame);
    for (int i = 0; i < numTracks; ++i) {
        const int track = tracks[i];
        floatsOut[i] = 0.0f;
        if (track < 0 || track >= m_numFloatTracks || !m_floatOffsets || !m_data)
            continue;
        const std::uint8_t* masks = blockData(block, 0);
        if (!masks)
            return;
        const std::uint8_t mask = masks[4 * m_numTransformTracks + track];
        Cursor cursor{masks, int(m_floatOffsets[block * m_numFloatTracks + track])};
        float value[4];
        readVector(cursor, std::uint8_t(mask & 0xF9), (mask >> 1) & 3, 1, localFrame, kZero, value);
        floatsOut[i] = value[0];
    }
}

// ---------------------------------------------------------------------------
// Byte order conversion

namespace {

// Walks a block's track data in order, reversing each multi-byte value it passes.
class BlockSwapper {
public:
    BlockSwapper(std::uint8_t* block, int offset, bool bigEndian)
        : m_block(block), m_offset(offset), m_bigEndian(bigEndian) {}

    void align(int alignment) { m_offset = alignUp(m_offset, alignment); }

    void swapValues(int count, int size)
    {
        for (int i = 0; i < count; ++i, m_offset += size)
            std::reverse(m_block + m_offset, m_block + m_offset + size);
    }

    void skip(int bytes) { m_offset += bytes; }

    // A spline's header: the control point count is swapped, the degree and the knots
    // are bytes. Returns the number of control points.
    int swapSplineHeader()
    {
        const int lastPoint = readU16(m_block + m_offset, m_bigEndian);
        const int degree = m_block[m_offset + 2];
        swapValues(1, 2);
        skip(1 + lastPoint + degree + 2);
        return lastPoint + 1;
    }

    void swapVector(std::uint8_t types, int quantization, int numComponents)
    {
        const bool anySpline = (types & 0xF0) != 0;
        const int numPoints = anySpline ? swapSplineHeader() : 0;
        align(4);
        int numSplineComponents = 0;
        for (int c = 0; c < numComponents; ++c) {
            if (types & (0x10 << c)) {
                swapValues(2, 4); // minimum and maximum
                ++numSplineComponents;
            } else if (types & (1 << c)) {
                swapValues(1, 4);
            }
        }
        const int numValues = numPoints * numSplineComponents;
        if (quantization == 0)
            skip(numValues);
        else
            swapValues(numValues, 2);
        align(4);
    }

    void swapRotation(std::uint8_t types, int quantization)
    {
        if (types == 0)
            return;
        const int numPoints = (types & 0xF0) ? swapSplineHeader() : 1;
        align(SplineCompressedAnimation::rotationAlignment(quantization));
        switch (quantization) {
        case SplineCompressedAnimation::kPolar32: swapValues(numPoints, 4); break;
        case SplineCompressedAnimation::kThreeComp48: swapValues(3 * numPoints, 2); break;
        // NOTE: the console's routine for this format (0x00AB9D3C) reverses only x, y
        // and z; w is part of the stored rotation, so the port reverses it as well.
        case SplineCompressedAnimation::kUncompressed: swapValues(4 * numPoints, 4); break;
        default: skip(numPoints * SplineCompressedAnimation::rotationSize(quantization)); break;
        }
        align(4);
    }

private:
    std::uint8_t* m_block;
    int m_offset;
    bool m_bigEndian;
};

// Walks a block's track data in order without changing it, to see that it stays within
// its bytes and that its splines have the control points their degree needs.
class BlockWalker {
public:
    BlockWalker(const std::uint8_t* block, std::int64_t size, std::int64_t offset, bool bigEndian)
        : m_block(block), m_size(size), m_offset(offset), m_bigEndian(bigEndian) {}

    bool isInside() const { return m_isSound && m_offset <= m_size; }

    void walkVector(std::uint8_t types, int quantization, int numComponents)
    {
        const int numPoints = (types & 0xF0) ? walkSplineHeader() : 0;
        align(4);
        int numSplineComponents = 0;
        for (int c = 0; c < numComponents; ++c) {
            if (types & (1 << c)) {
                m_offset += 4;
            } else if (types & (0x10 << c)) {
                m_offset += 8;
                ++numSplineComponents;
            }
        }
        m_offset += std::int64_t(numPoints) * numSplineComponents * (quantization == 0 ? 1 : 2);
        align(4);
    }

    void walkRotation(std::uint8_t types, int quantization)
    {
        if (types == 0)
            return;
        const int numPoints = (types & 0xF0) ? walkSplineHeader() : 1;
        align(SplineCompressedAnimation::rotationAlignment(quantization));
        m_offset += std::int64_t(numPoints) * SplineCompressedAnimation::rotationSize(quantization);
        align(4);
    }

private:
    static constexpr int kHighestDegree = 7;   // what the samplers have room for

    void align(int alignment) { m_offset = (m_offset + alignment - 1) & ~std::int64_t(alignment - 1); }

    int walkSplineHeader()
    {
        if (!m_isSound || m_offset + 3 > m_size) {
            m_isSound = false;
            return 0;
        }
        const int lastPoint = readU16(m_block + m_offset, m_bigEndian);
        const int degree = m_block[m_offset + 2];
        m_offset += 3 + lastPoint + degree + 2;
        m_isSound = degree <= kHighestDegree && lastPoint >= degree && m_offset <= m_size;
        return lastPoint + 1;
    }

    const std::uint8_t* m_block;
    std::int64_t m_size;
    std::int64_t m_offset;
    bool m_bigEndian;
    bool m_isSound = true;
};

} // namespace

bool SplineCompressedAnimation::isConsistent() const
{
    if (!m_data || !m_blockOffsets || m_numFrames <= 0 || m_numBlocks <= 0 || m_numBlocks > m_numBlockOffsets
        || m_numTransformTracks < 0 || m_numFloatTracks < 0 || m_maskAndQuantizationSize < 0
        || std::uint32_t(m_maskAndQuantizationSize) > m_dataSize)
        return false;
    const std::int64_t maskBytes = 4 * std::int64_t(m_numTransformTracks) + m_numFloatTracks;
    for (int b = 0; b < m_numBlocks; ++b) {
        const std::int64_t size = std::int64_t(m_dataSize) - m_blockOffsets[b];
        if (maskBytes > size || (m_numFloatTracks > 0 && (!m_floatBlockOffsets || m_floatBlockOffsets[b] > size)))
            return false;
        const std::uint8_t* const block = m_data + m_blockOffsets[b];
        BlockWalker transforms(block, size, alignUp(m_maskAndQuantizationSize, 4), m_bigEndian);
        for (int track = 0; track < m_numTransformTracks && transforms.isInside(); ++track) {
            const std::uint8_t* const mask = block + 4 * std::int64_t(track);
            transforms.walkVector(mask[1], mask[0] & 3, 3);
            transforms.walkRotation(mask[2], (mask[0] >> 2) & 0xF);
            transforms.walkVector(mask[3], (mask[0] >> 6) & 3, 3);
        }
        if (!transforms.isInside())
            return false;
        if (m_numFloatTracks == 0)
            continue;
        BlockWalker floats(block, size, alignUp(int(m_floatBlockOffsets[b]), 4), m_bigEndian);
        for (int track = 0; track < m_numFloatTracks && floats.isInside(); ++track) {
            const std::uint8_t mask = block[4 * std::int64_t(m_numTransformTracks) + track];
            floats.walkVector(std::uint8_t(mask & 0xF9), (mask >> 1) & 3, 1);
        }
        if (!floats.isInside())
            return false;
    }
    return true;
}

// The console runs this from the loading constructor, to its own (big-endian) order.
// @func 0x00A63BE8 hkaSplineCompressedAnimation::handleEndian
void SplineCompressedAnimation::convertEndian(std::uint8_t* data, bool bigEndian)
{
    m_data = data;
    if (m_bigEndian == bigEndian)
        return;
    for (int b = 0; b < m_numBlocks; ++b) {
        std::uint8_t* block = data + m_blockOffsets[b];
        const std::uint8_t* masks = block;
        const std::uint8_t* floatMasks = masks + 4 * m_numTransformTracks;
        BlockSwapper swapper(block, m_maskAndQuantizationSize, m_bigEndian);
        swapper.align(4);
        for (int track = 0; track < m_numTransformTracks; ++track) {
            const std::uint8_t* mask = masks + 4 * track;
            const int quantization = mask[0];
            swapper.swapVector(mask[1], quantization & 3, 3);
            swapper.swapRotation(mask[2], (quantization >> 2) & 0xF);
            swapper.swapVector(mask[3], (quantization >> 6) & 3, 3);
        }
        for (int track = 0; track < m_numFloatTracks; ++track)
            swapper.swapVector(std::uint8_t(floatMasks[track] & 0xF9), (floatMasks[track] >> 1) & 3, 1);
    }
    m_bigEndian = bigEndian;
}

} // namespace hk::anim

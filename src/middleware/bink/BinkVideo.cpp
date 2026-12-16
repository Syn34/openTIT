// Bink 1 video decoding: bit reader, Huffman trees, bundle readers, coefficient readers and
// the per-plane block decoder.
#include "middleware/bink/BinkVideo.h"

#include "middleware/bink/BinkDsp.h"

#include <algorithm>
#include <cstring>
#include <utility>

namespace bink {

namespace {

#include "middleware/bink/BinkVideoTables.inc"

// Run lengths of the block-type escape symbols 12..15.
constexpr uint8_t kBlockTypeRuns[4] = {4, 8, 12, 32};

// Coefficient scan order: position in the coded order -> index in the 8x8 block.
constexpr uint8_t kScan[64] = {
    0,  1,  8,  9,  2,  3,  10, 11, 4,  5,  12, 13, 6,  7,  14, 15, 20, 21, 28, 29, 22, 23,
    30, 31, 16, 17, 24, 25, 32, 33, 40, 41, 34, 35, 42, 43, 48, 49, 56, 57, 50, 51, 58, 59,
    18, 19, 26, 27, 36, 37, 44, 45, 38, 39, 46, 47, 52, 53, 60, 61, 54, 55, 62, 63};

// Bits of the first DC value of a row.
constexpr int kDcStartBits = 11;

enum BlockType {
    kSkipBlock,
    kScaledBlock,
    kMotionBlock,
    kRunBlock,
    kResidueBlock,
    kIntraBlock,
    kFillBlock,
    kInterBlock,
    kPatternBlock,
    kRawBlock,
};

int Log2(uint32_t v) {
    int n = 0;
    while (v >>= 1) ++n;
    return n;
}

// Applies a sign bit read from the stream to a non-zero magnitude.
int ReadSigned(BitReader& bits, int magnitude) {
    if (magnitude != 0 && bits.ReadBit())
        return -magnitude;
    return magnitude;
}

// One merge step of the tree permutation: interleaves two sorted runs of `size` symbols,
// a stream bit choosing which run supplies the next symbol.
void MergeRuns(BitReader& bits, uint8_t* dst, const uint8_t* src, int size) {
    const uint8_t* first = src;
    const uint8_t* second = src + size;
    int left1 = size;
    int left2 = size;
    while (left1 > 0 && left2 > 0) {
        if (!bits.ReadBit()) {
            *dst++ = *first++;
            --left1;
        } else {
            *dst++ = *second++;
            --left2;
        }
    }
    while (left1-- > 0) *dst++ = *first++;
    while (left2-- > 0) *dst++ = *second++;
}

void Copy8x8(uint8_t* dst, ptrdiff_t dstStride, const uint8_t* src, ptrdiff_t srcStride) {
    for (int y = 0; y < 8; ++y) std::memcpy(dst + y * dstStride, src + y * srcStride, 8);
}

void Fill8x8(uint8_t* dst, ptrdiff_t stride, uint8_t value) {
    for (int y = 0; y < 8; ++y) std::memset(dst + y * stride, value, 8);
}

// Writes an 8x8 block doubled in both directions (16x16 pixels).
void Upscale8x8(uint8_t* dst, ptrdiff_t stride, const uint8_t block[64]) {
    for (int y = 0; y < 8; ++y) {
        uint8_t* line0 = dst + (2 * y) * stride;
        uint8_t* line1 = line0 + stride;
        for (int x = 0; x < 8; ++x) {
            const uint8_t p = block[y * 8 + x];
            line0[2 * x] = line0[2 * x + 1] = p;
            line1[2 * x] = line1[2 * x + 1] = p;
        }
    }
}

}  // namespace

// ---- bit reader ------------------------------------------------------------

uint32_t BitReader::Peek(int count) const {
    if (count == 0 || pos_ >= sizeBits_ + 32)
        return 0;
    const uint8_t* p = data_ + (pos_ >> 3);
    uint64_t window = 0;
    for (int i = 0; i < 8; ++i) window |= uint64_t(p[i]) << (8 * i);
    window >>= (pos_ & 7);
    return static_cast<uint32_t>(window & ((uint64_t(1) << count) - 1));
}

uint32_t BitReader::Read(int count) {
    const uint32_t v = Peek(count);
    pos_ += count;
    return v;
}

// ---- Huffman trees ---------------------------------------------------------

// @func 0x007BCAD0 ReadTree
void ReadTree(BitReader& bits, HuffTree* tree) {
    tree->shape = static_cast<uint8_t>(bits.Read(4));
    if (tree->shape == 0) {
        // Shape 0 is a plain 4-bit code: symbols map to themselves.
        for (int i = 0; i < 16; ++i) tree->symbols[i] = static_cast<uint8_t>(i);
        return;
    }
    if (bits.ReadBit()) {
        // Explicit list of the first symbols; the rest follow in ascending order.
        const int listed = static_cast<int>(bits.Read(3)) + 1;
        bool used[16] = {};
        for (int i = 0; i < listed; ++i) {
            const uint8_t s = static_cast<uint8_t>(bits.Read(4));
            tree->symbols[i] = s;
            used[s] = true;
        }
        int next = listed;
        for (int s = 0; s < 16 && next < 16; ++s) {
            if (!used[s])
                tree->symbols[next++] = static_cast<uint8_t>(s);
        }
        return;
    }
    // Permutation built by up to four rounds of merging runs of 1, 2, 4 and 8 symbols.
    const int rounds = static_cast<int>(bits.Read(2)) + 1;
    uint8_t bufA[16];
    uint8_t bufB[16];
    uint8_t* in = bufA;
    uint8_t* out = bufB;
    for (int i = 0; i < 16; ++i) in[i] = static_cast<uint8_t>(i);
    for (int r = 0; r < rounds; ++r) {
        const int size = 1 << r;
        for (int t = 0; t < 16; t += size * 2) MergeRuns(bits, out + t, in + t, size);
        std::swap(in, out);
    }
    std::memcpy(tree->symbols, in, 16);
}

uint8_t ReadHuff(BitReader& bits, const HuffTree& tree) {
    const uint8_t entry = kTreeLookup[tree.shape][bits.Peek(kTreeBits[tree.shape])];
    bits.Skip(entry >> 4);
    return tree.symbols[entry & 15];
}

// ---- bundles -----------------------------------------------------------------

// @func 0x007BE0E8 ComputeBundleSizes
BundleSizes ComputeBundleSizes(uint32_t width, uint32_t blocksWide) {
    width = (std::max<uint32_t>(width, 8) + 7) & ~7u;
    BundleSizes s{};
    const int perBlock = Log2((width >> 3) + 511) + 1;
    s.lengthBits[kBundleBlockTypes] = perBlock;
    s.lengthBits[kBundleSubBlockTypes] = Log2((width >> 4) + 511) + 1;
    s.lengthBits[kBundleColors] = Log2(blocksWide * 64 + 511) + 1;
    s.lengthBits[kBundleXOff] = perBlock;
    s.lengthBits[kBundleYOff] = perBlock;
    s.lengthBits[kBundleIntraDc] = perBlock;
    s.lengthBits[kBundleInterDc] = perBlock;
    s.lengthBits[kBundlePattern] = Log2((blocksWide << 3) + 511) + 1;
    s.lengthBits[kBundleRun] = Log2(blocksWide * 48 + 511) + 1;
    // A single read can deliver at most 2^bits - 1 values; run-length fills may overshoot
    // by one escape run.
    for (int i = 0; i < kBundleCount; ++i) s.capacity[i] = (1u << s.lengthBits[i]) + 64;
    return s;
}

// @func 0x007C9350 Fill16
void Fill16(int16_t* dst, int16_t value, size_t count) { std::fill(dst, dst + count, value); }

uint32_t VideoDecoder::BeginRead(BitReader& bits, Bundle& b) {
    // A row reads new values only once everything read before has been used.
    if (b.finished || b.used < b.decoded)
        return 0;
    b.used = 0;
    b.decoded = 0;
    const uint32_t count = bits.Read(b.lengthBits);
    if (count == 0) {
        b.finished = true;
        return 0;
    }
    const size_t capacity = b.words.empty() ? b.bytes.size() : b.words.size();
    if (count > capacity) {
        error_ = true;
        b.finished = true;
        return 0;
    }
    return count;
}

// @func 0x007BC398 ReadBlockTypes
bool VideoDecoder::ReadBlockTypes(BitReader& bits, Bundle& b) {
    const uint32_t count = BeginRead(bits, b);
    if (count == 0)
        return !error_;
    uint8_t* out = b.bytes.data();
    if (bits.ReadBit()) {
        std::memset(out, static_cast<int>(bits.Read(4)), count);
        b.decoded = count;
        return true;
    }
    uint8_t last = 0;
    size_t n = 0;
    while (n < count) {
        const uint8_t v = ReadHuff(bits, b.tree);
        if (v < 12) {
            last = v;
            out[n++] = v;
            continue;
        }
        const uint32_t run = kBlockTypeRuns[v - 12];
        if (n + run > count)
            return error_ = true, false;
        std::memset(out + n, last, run);
        n += run;
    }
    b.decoded = n;
    return true;
}

// Colours: a high nibble coded with one of 16 trees chosen by the previous high nibble,
// then the low nibble with the bundle's own tree. Files before revision 'i' store colours
// as sign-magnitude offsets around 128. The original has one reader per variant (picked
// through a function pointer per file); here the revision check covers both.
// @func 0x007BBBE8 ReadColors
// @func 0x007BBFB0 ReadColorsSigned
bool VideoDecoder::ReadColors(BitReader& bits, Bundle& b) {
    const uint32_t count = BeginRead(bits, b);
    if (count == 0)
        return !error_;
    auto readColor = [&]() {
        colorLastHigh_ = ReadHuff(bits, colorHigh_[colorLastHigh_]);
        int v = (colorLastHigh_ << 4) | ReadHuff(bits, b.tree);
        if (revision_ < 'i') {
            const int magnitude = v & 0x7F;
            v = ((v & 0x80) ? -magnitude : magnitude) + 0x80;
        }
        return static_cast<uint8_t>(v);
    };
    uint8_t* out = b.bytes.data();
    if (bits.ReadBit()) {
        std::memset(out, readColor(), count);
    } else {
        for (uint32_t i = 0; i < count; ++i) out[i] = readColor();
    }
    b.decoded = count;
    return true;
}

bool VideoDecoder::ReadPatterns(BitReader& bits, Bundle& b) {
    const uint32_t count = BeginRead(bits, b);
    if (count == 0)
        return !error_;
    uint8_t* out = b.bytes.data();
    for (uint32_t i = 0; i < count; ++i) {
        const uint8_t low = ReadHuff(bits, b.tree);
        const uint8_t high = ReadHuff(bits, b.tree);
        out[i] = static_cast<uint8_t>(low | (high << 4));
    }
    b.decoded = count;
    return true;
}

// @func 0x007BB900 ReadMotionValues
bool VideoDecoder::ReadMotionValues(BitReader& bits, Bundle& b) {
    const uint32_t count = BeginRead(bits, b);
    if (count == 0)
        return !error_;
    uint8_t* out = b.bytes.data();
    if (bits.ReadBit()) {
        const int v = ReadSigned(bits, static_cast<int>(bits.Read(4)));
        std::memset(out, static_cast<uint8_t>(v), count);
    } else {
        for (uint32_t i = 0; i < count; ++i) out[i] = static_cast<uint8_t>(ReadSigned(bits, ReadHuff(bits, b.tree)));
    }
    b.decoded = count;
    return true;
}

// DC values: an absolute first value, then groups of up to eight deltas sharing one bit
// width (width 0 repeats the last value).
// @func 0x007BC720 ReadDcs
bool VideoDecoder::ReadDcs(BitReader& bits, Bundle& b, bool hasSign) {
    const uint32_t count = BeginRead(bits, b);
    if (count == 0)
        return !error_;
    int16_t* out = b.words.data();
    int v = static_cast<int>(bits.Read(kDcStartBits - (hasSign ? 1 : 0)));
    if (hasSign)
        v = ReadSigned(bits, v);
    out[0] = static_cast<int16_t>(v);
    uint32_t n = 1;
    while (n < count) {
        const uint32_t group = std::min<uint32_t>(count - n, 8);
        const int width = static_cast<int>(bits.Read(4));
        if (width == 0) {
            Fill16(out + n, static_cast<int16_t>(v), group);
        } else {
            for (uint32_t j = 0; j < group; ++j) {
                v += ReadSigned(bits, static_cast<int>(bits.Read(width)));
                if (v < -32768 || v > 32767)
                    return error_ = true, false;
                out[n + j] = static_cast<int16_t>(v);
            }
        }
        n += group;
    }
    b.decoded = count;
    return true;
}

bool VideoDecoder::ReadRuns(BitReader& bits, Bundle& b) {
    const uint32_t count = BeginRead(bits, b);
    if (count == 0)
        return !error_;
    uint8_t* out = b.bytes.data();
    if (bits.ReadBit()) {
        std::memset(out, static_cast<int>(bits.Read(4)), count);
    } else {
        for (uint32_t i = 0; i < count; ++i) out[i] = ReadHuff(bits, b.tree);
    }
    b.decoded = count;
    return true;
}

void VideoDecoder::ReadBundleTrees(BitReader& bits) {
    for (int i = 0; i < kBundleCount; ++i) {
        Bundle& b = bundles_[i];
        if (i == kBundleColors) {
            for (HuffTree& t : colorHigh_) ReadTree(bits, &t);
            colorLastHigh_ = 0;
        }
        if (i != kBundleIntraDc && i != kBundleInterDc)
            ReadTree(bits, &b.tree);
        b.decoded = b.used = 0;
        b.finished = false;
    }
}

uint8_t VideoDecoder::NextByte(BundleId id) {
    Bundle& b = bundles_[id];
    if (b.used >= b.decoded) {
        error_ = true;
        return 0;
    }
    return b.bytes[b.used++];
}

int16_t VideoDecoder::NextDc(BundleId id) {
    Bundle& b = bundles_[id];
    if (b.used >= b.decoded) {
        error_ = true;
        return 0;
    }
    return b.words[b.used++];
}

// ---- coefficients --------------------------------------------------------------

namespace {

// Work list shared by the coefficient and residue readers. Entries are (first coefficient,
// mode): mode 0 = group of 4 that may expand into 4 more groups, 1 = expanded group,
// 2 = group of 4 single coefficients, 3 = single coefficient. Newly found singles are put
// in front of the list, expansions at the back.
struct CoeffList {
    int coef[128];
    int mode[128];
    int start = 64;
    int end = 64;

    void PushBack(int c, int m) {
        coef[end] = c;
        mode[end++] = m;
    }
    void PushFront(int c, int m) {
        coef[--start] = c;
        mode[start] = m;
    }
};

// A coefficient value of `bits` magnitude bits (the top bit implicit) plus sign.
int ReadCoeffValue(BitReader& bits, int magnitudeBits) {
    if (magnitudeBits == 0)
        return bits.ReadBit() ? -1 : 1;
    const int v = static_cast<int>(bits.Read(magnitudeBits)) | (1 << magnitudeBits);
    return bits.ReadBit() ? -v : v;
}

}  // namespace

// Reads the AC coefficients of a DCT block, most significant bit plane first, then the
// 4-bit quantiser index which is returned. coeffs[0] (DC) is left to the caller.
// @func 0x007C8890 ReadDctCoeffs
int ReadDctCoeffs(BitReader& bits, int16_t coeffs[64]) {
    CoeffList list;
    list.PushBack(4, 0);
    list.PushBack(24, 0);
    list.PushBack(44, 0);
    list.PushBack(1, 3);
    list.PushBack(2, 3);
    list.PushBack(3, 3);

    for (int plane = static_cast<int>(bits.Read(4)) - 1; plane >= 0; --plane) {
        int pos = list.start;
        while (pos < list.end) {
            if ((list.mode[pos] == 0 && list.coef[pos] == 0) || !bits.ReadBit()) {
                ++pos;
                continue;
            }
            int c = list.coef[pos];
            const int mode = list.mode[pos];
            if (mode == 1) {
                list.mode[pos] = 2;
                for (int i = 0; i < 3; ++i) {
                    c += 4;
                    list.PushBack(c, 2);
                }
                continue;
            }
            if (mode == 3) {
                coeffs[kScan[c]] = static_cast<int16_t>(ReadCoeffValue(bits, plane));
                list.coef[pos] = 0;
                list.mode[pos++] = 0;
                continue;
            }
            if (mode == 0) {
                list.coef[pos] = c + 4;
                list.mode[pos] = 1;
            } else {
                list.coef[pos] = 0;
                list.mode[pos++] = 0;
            }
            for (int i = 0; i < 4; ++i, ++c) {
                if (bits.ReadBit())
                    list.PushFront(c, 3);
                else
                    coeffs[kScan[c]] = static_cast<int16_t>(ReadCoeffValue(bits, plane));
            }
        }
    }
    return static_cast<int>(bits.Read(4));
}

// Residue refinement: bit planes from 2^n down to 1; coefficients already non-zero grow by
// the plane's magnitude, new ones start at it. Stops after `maxCoeffs` changes.
// @func 0x007C7D48 ReadResidue
void ReadResidue(BitReader& bits, int16_t coeffs[64], int maxCoeffs) {
    CoeffList list;
    list.PushBack(4, 0);
    list.PushBack(24, 0);
    list.PushBack(44, 0);
    list.PushBack(0, 2);
    int nonZero[64];
    int nonZeroCount = 0;
    int budget = maxCoeffs;

    auto setNew = [&](int c, int mask) {
        const int idx = kScan[c];
        nonZero[nonZeroCount++] = idx;
        coeffs[idx] = static_cast<int16_t>(bits.ReadBit() ? -mask : mask);
        return --budget >= 0;
    };

    for (int mask = 1 << bits.Read(3); mask != 0; mask >>= 1) {
        for (int i = 0; i < nonZeroCount; ++i) {
            if (!bits.ReadBit())
                continue;
            int16_t& v = coeffs[nonZero[i]];
            v = static_cast<int16_t>(v < 0 ? v - mask : v + mask);
            if (--budget < 0)
                return;
        }
        int pos = list.start;
        while (pos < list.end) {
            if ((list.coef[pos] == 0 && list.mode[pos] == 0) || !bits.ReadBit()) {
                ++pos;
                continue;
            }
            int c = list.coef[pos];
            const int mode = list.mode[pos];
            if (mode == 1) {
                list.mode[pos] = 2;
                for (int i = 0; i < 3; ++i) {
                    c += 4;
                    list.PushBack(c, 2);
                }
                continue;
            }
            if (mode == 3) {
                list.coef[pos] = 0;
                list.mode[pos++] = 0;
                if (!setNew(c, mask))
                    return;
                continue;
            }
            if (mode == 0) {
                list.coef[pos] = c + 4;
                list.mode[pos] = 1;
            } else {
                list.coef[pos] = 0;
                list.mode[pos++] = 0;
            }
            for (int i = 0; i < 4; ++i, ++c) {
                if (bits.ReadBit()) {
                    list.PushFront(c, 3);
                } else if (!setNew(c, mask)) {
                    return;
                }
            }
        }
    }
}

// @func 0x007C8358 DecodeResidueBlock
void DecodeResidueBlock(BitReader& bits, uint8_t* dst, ptrdiff_t stride, const uint8_t* ref,
                        ptrdiff_t refStride, int maxCoeffs) {
    int16_t residue[64] = {};
    ReadResidue(bits, residue, maxCoeffs);
    for (int y = 0; y < 8; ++y) {
        for (int x = 0; x < 8; ++x)
            dst[y * stride + x] = static_cast<uint8_t>(ref[y * refStride + x] + residue[y * 8 + x]);
    }
}

// ---- planes --------------------------------------------------------------------

void Plane::Allocate(uint32_t w, uint32_t h) {
    width = w;
    height = h;
    // Round up to whole 16x16 blocks so scaled blocks at the edges fit.
    stride = (w + 15) & ~15u;
    rows = (h + 15) & ~15u;
    pixels.assign(size_t(stride) * rows, 0);
}

void VideoDecoder::Init(uint32_t width, uint32_t height, char revision, uint32_t flags) {
    width_ = width;
    height_ = height;
    revision_ = revision;
    hasAlpha_ = (flags & 0x100000) != 0;
    grayscale_ = (flags & 0x20000) != 0;
    for (Picture& p : frames_) {
        p.y.Allocate(width, height);
        p.u.Allocate((width + 1) / 2, (height + 1) / 2);
        p.v.Allocate((width + 1) / 2, (height + 1) / 2);
        std::fill(p.u.pixels.begin(), p.u.pixels.end(), uint8_t(128));
        std::fill(p.v.pixels.begin(), p.v.pixels.end(), uint8_t(128));
        if (hasAlpha_) {
            p.a.Allocate(width, height);
            std::fill(p.a.pixels.begin(), p.a.pixels.end(), uint8_t(255));
        }
    }
    current_ = 0;
}

// Decodes one plane, block row by block row. Chroma planes are coded at half resolution
// with 16-pixel-wide rows of blocks counted on the full-size frame.
// @func 0x007BE160 DecodePlane
bool VideoDecoder::DecodePlane(BitReader& bits, Plane& dst, const Plane& prev, bool chroma) {
    const uint32_t blocksWide = chroma ? (width_ + 15) >> 4 : (width_ + 7) >> 3;
    const uint32_t blocksHigh = chroma ? (height_ + 15) >> 4 : (height_ + 7) >> 3;
    const BundleSizes sizes = ComputeBundleSizes(chroma ? width_ >> 1 : width_, blocksWide);
    for (int i = 0; i < kBundleCount; ++i) {
        Bundle& b = bundles_[i];
        b.lengthBits = sizes.lengthBits[i];
        if (i == kBundleIntraDc || i == kBundleInterDc) {
            b.words.resize(sizes.capacity[i]);
            b.bytes.clear();
        } else {
            b.bytes.resize(sizes.capacity[i]);
            b.words.clear();
        }
    }
    ReadBundleTrees(bits);

    const ptrdiff_t stride = dst.stride;
    const size_t planeBytes = dst.pixels.size();
    error_ = false;

    // Reference block for motion-compensated types; null when it would leave the plane.
    auto motionRef = [&](uint32_t bx, uint32_t by) -> const uint8_t* {
        const int dx = NextOffset(kBundleXOff);
        const int dy = NextOffset(kBundleYOff);
        const ptrdiff_t x = ptrdiff_t(bx) * 8 + dx;
        const ptrdiff_t y = ptrdiff_t(by) * 8 + dy;
        if (x < 0 || y < 0 || x + 8 > stride || size_t((y + 7) * stride + x + 8) > planeBytes)
            return nullptr;
        return prev.pixels.data() + y * stride + x;
    };

    // Run-coded block: runs along one of the 16 scan patterns, each run either one repeated
    // colour or a list of colours.
    auto decodeRuns = [&](uint8_t* out, ptrdiff_t outStride) {
        const uint8_t* scan = kBlockPatterns[bits.Read(4)];
        int i = 0;
        do {
            const int run = NextByte(kBundleRun) + 1;
            i += run;
            if (i > 64) {
                error_ = true;
                return;
            }
            const bool repeated = bits.ReadBit();
            const uint8_t fill = repeated ? NextByte(kBundleColors) : 0;
            for (int j = 0; j < run; ++j) {
                const int p = *scan++;
                out[(p >> 3) * outStride + (p & 7)] = repeated ? fill : NextByte(kBundleColors);
            }
        } while (i < 63);
        if (i == 63) {
            const int p = *scan;
            out[(p >> 3) * outStride + (p & 7)] = NextByte(kBundleColors);
        }
    };
    auto decodePattern = [&](uint8_t* out, ptrdiff_t outStride) {
        const uint8_t colors[2] = {NextByte(kBundleColors), NextByte(kBundleColors)};
        for (int y = 0; y < 8; ++y) {
            uint8_t mask = NextByte(kBundlePattern);
            for (int x = 0; x < 8; ++x, mask >>= 1) out[y * outStride + x] = colors[mask & 1];
        }
    };
    auto decodeRaw = [&](uint8_t* out, ptrdiff_t outStride) {
        for (int y = 0; y < 8; ++y)
            for (int x = 0; x < 8; ++x) out[y * outStride + x] = NextByte(kBundleColors);
    };

    for (uint32_t by = 0; by < blocksHigh && !error_; ++by) {
        ReadBlockTypes(bits, bundles_[kBundleBlockTypes]);
        ReadBlockTypes(bits, bundles_[kBundleSubBlockTypes]);
        ReadColors(bits, bundles_[kBundleColors]);
        ReadPatterns(bits, bundles_[kBundlePattern]);
        ReadMotionValues(bits, bundles_[kBundleXOff]);
        ReadMotionValues(bits, bundles_[kBundleYOff]);
        ReadDcs(bits, bundles_[kBundleIntraDc], false);
        ReadDcs(bits, bundles_[kBundleInterDc], true);
        ReadRuns(bits, bundles_[kBundleRun]);
        if (error_ || bits.Overrun())
            return false;

        uint8_t* rowBase = dst.Row(by * 8);
        const uint8_t* prevRow = prev.pixels.data() + size_t(by) * 8 * stride;
        for (uint32_t bx = 0; bx < blocksWide && !error_; ++bx) {
            uint8_t* out = rowBase + bx * 8;
            const uint8_t type = NextByte(kBundleBlockTypes);
            // The lower half of a 16x16 block was written with its upper half.
            if ((by & 1) && type == kScaledBlock) {
                ++bx;
                continue;
            }
            switch (type) {
                case kSkipBlock:
                    Copy8x8(out, stride, prevRow + bx * 8, stride);
                    break;
                case kScaledBlock: {
                    uint8_t block[64];
                    const uint8_t sub = NextByte(kBundleSubBlockTypes);
                    switch (sub) {
                        case kRunBlock:
                            decodeRuns(block, 8);
                            Upscale8x8(out, stride, block);
                            break;
                        case kIntraBlock: {
                            int16_t coeffs[64] = {};
                            coeffs[0] = NextDc(kBundleIntraDc);
                            const int q = ReadDctCoeffs(bits, coeffs);
                            dsp::IdctPutIntra2x(out, stride, coeffs, q);
                            break;
                        }
                        case kFillBlock:
                            std::memset(block, NextByte(kBundleColors), 64);
                            Upscale8x8(out, stride, block);
                            break;
                        case kPatternBlock:
                            decodePattern(block, 8);
                            Upscale8x8(out, stride, block);
                            break;
                        case kRawBlock:
                            decodeRaw(block, 8);
                            Upscale8x8(out, stride, block);
                            break;
                        default:
                            error_ = true;
                            break;
                    }
                    ++bx;
                    break;
                }
                case kMotionBlock: {
                    const uint8_t* ref = motionRef(bx, by);
                    if (!ref)
                        return false;
                    Copy8x8(out, stride, ref, stride);
                    break;
                }
                case kRunBlock:
                    decodeRuns(out, stride);
                    break;
                case kResidueBlock: {
                    const uint8_t* ref = motionRef(bx, by);
                    if (!ref)
                        return false;
                    const int maxCoeffs = static_cast<int>(bits.Read(7));
                    DecodeResidueBlock(bits, out, stride, ref, stride, maxCoeffs);
                    break;
                }
                case kIntraBlock: {
                    int16_t coeffs[64] = {};
                    coeffs[0] = NextDc(kBundleIntraDc);
                    const int q = ReadDctCoeffs(bits, coeffs);
                    dsp::IdctPutIntra(out, stride, coeffs, q);
                    break;
                }
                case kFillBlock:
                    Fill8x8(out, stride, NextByte(kBundleColors));
                    break;
                case kInterBlock: {
                    const uint8_t* ref = motionRef(bx, by);
                    if (!ref)
                        return false;
                    int16_t coeffs[64] = {};
                    coeffs[0] = NextDc(kBundleInterDc);
                    const int q = ReadDctCoeffs(bits, coeffs);
                    dsp::IdctAddInter(out, stride, coeffs, q, ref, stride);
                    break;
                }
                case kPatternBlock:
                    decodePattern(out, stride);
                    break;
                case kRawBlock:
                    decodeRaw(out, stride);
                    break;
                default:
                    error_ = true;
                    break;
            }
        }
    }
    bits.AlignTo32();
    return !error_ && !bits.Overrun();
}

// Decodes all planes of a frame into the back picture, then makes it current.
// @func 0x007C1110 DecodeVideoFrame
bool VideoDecoder::DecodeFrame(const uint8_t* data, size_t bytes) {
    // The reader may peek a few bytes past the end; work on a padded copy.
    std::vector<uint8_t> padded(bytes + 16, 0);
    std::memcpy(padded.data(), data, bytes);
    BitReader bits(padded.data(), bytes);

    const Picture& prev = frames_[current_];
    Picture& next = frames_[current_ ^ 1];
    bool ok = true;
    if (hasAlpha_) {
        if (revision_ >= 'i')
            bits.Skip(32);  // size of the alpha plane data
        ok = DecodePlane(bits, next.a, prev.a, false);
    }
    if (ok && revision_ >= 'i')
        bits.Skip(32);  // size of the colour plane data
    // Revision 'h' and later store Cr before Cb.
    const bool crFirst = revision_ >= 'h';
    Plane* planes[3] = {&next.y, crFirst ? &next.v : &next.u, crFirst ? &next.u : &next.v};
    const Plane* prevPlanes[3] = {&prev.y, crFirst ? &prev.v : &prev.u, crFirst ? &prev.u : &prev.v};
    for (int i = 0; i < 3 && ok; ++i) {
        ok = DecodePlane(bits, *planes[i], *prevPlanes[i], i != 0);
        if (bits.Position() >= bits.SizeBits())
            break;
    }
    current_ ^= 1;
    return ok;
}

}  // namespace bink

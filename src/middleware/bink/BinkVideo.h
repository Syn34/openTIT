// Bink 1 video decoder (file revisions 'f' to 'i').
//
// A frame is a sequence of planes (optional alpha, then Y and the two half-resolution chroma
// planes). Each plane is coded in rows of 8x8 blocks; the values a row needs are grouped in
// nine "bundles" (block types, sub-block types, colours, patterns, motion x/y, intra DC,
// inter DC, run lengths), each read in bulk at the start of the row, most of them through one
// of 16 fixed Huffman trees with a per-bundle symbol permutation. The bit stream is read LSB
// first from little-endian 32-bit words.
#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

namespace bink {

// Little-endian, LSB-first bit reader over a buffer that the caller pads with at least
// 8 zero bytes (so short peeks past the end are harmless).
class BitReader {
public:
    BitReader(const uint8_t* data, size_t bytes) : data_(data), sizeBits_(bytes * 8) {}

    uint32_t Peek(int count) const;
    uint32_t Read(int count);
    bool ReadBit() { return Read(1) != 0; }
    void Skip(size_t count) { pos_ += count; }
    // Skips to the next multiple of 32 bits.
    void AlignTo32() { pos_ = (pos_ + 31) & ~size_t(31); }
    size_t Position() const { return pos_; }
    size_t SizeBits() const { return sizeBits_; }
    bool Overrun() const { return pos_ > sizeBits_; }

private:
    const uint8_t* data_;
    size_t sizeBits_;
    size_t pos_ = 0;
};

// One of the 16 fixed Huffman code shapes plus the symbol permutation the stream assigns
// to its codes.
struct HuffTree {
    uint8_t shape = 0;
    uint8_t symbols[16] = {};
};

// Reads a tree description (shape number + permutation) from the stream.
void ReadTree(BitReader& bits, HuffTree* tree);
uint8_t ReadHuff(BitReader& bits, const HuffTree& tree);

enum BundleId {
    kBundleBlockTypes,
    kBundleSubBlockTypes,
    kBundleColors,
    kBundlePattern,
    kBundleXOff,
    kBundleYOff,
    kBundleIntraDc,
    kBundleInterDc,
    kBundleRun,
    kBundleCount
};

// Values of one bundle decoded but not yet used. Byte bundles store values in `bytes`,
// the DC bundles store signed 16-bit values in `words`.
struct Bundle {
    int lengthBits = 0;  // bits of the "how many values follow" counts
    HuffTree tree;
    std::vector<uint8_t> bytes;
    std::vector<int16_t> words;
    size_t decoded = 0;  // values read from the stream so far
    size_t used = 0;     // values consumed by blocks
    bool finished = false;
};

// Per-bundle bit width of the value counts and the buffer capacity (the most values one
// row can read) for a plane `width` pixels and `blocksWide` blocks wide.
struct BundleSizes {
    int lengthBits[kBundleCount];
    uint32_t capacity[kBundleCount];
};
BundleSizes ComputeBundleSizes(uint32_t width, uint32_t blocksWide);

// Fills `count` 16-bit slots with `value`.
void Fill16(int16_t* dst, int16_t value, size_t count);

// An 8-bit image plane with a little padding so that 16x16 blocks at the right and bottom
// edges stay inside the buffer.
struct Plane {
    uint32_t width = 0;
    uint32_t height = 0;
    uint32_t stride = 0;
    uint32_t rows = 0;
    std::vector<uint8_t> pixels;

    void Allocate(uint32_t w, uint32_t h);
    uint8_t* Row(uint32_t y) { return pixels.data() + size_t(y) * stride; }
};

// The decoded picture: Y, U (Cb), V (Cr) and optionally alpha.
struct Picture {
    Plane y, u, v, a;
};

class VideoDecoder {
public:
    // revision: the fourth character of the file magic ('f'..'i'); flags: the header's video
    // flags (alpha plane bit 20, grayscale bit 17).
    void Init(uint32_t width, uint32_t height, char revision, uint32_t flags);
    // Decodes one compressed video frame. Returns false on corrupt data (the picture then
    // holds whatever was decoded so far).
    bool DecodeFrame(const uint8_t* data, size_t bytes);

    const Picture& Current() const { return frames_[current_]; }
    bool HasAlpha() const { return hasAlpha_; }
    bool Grayscale() const { return grayscale_; }

private:
    bool DecodePlane(BitReader& bits, Plane& dst, const Plane& prev, bool chroma);

    // Bundle readers, run once per block row.
    void ReadBundleTrees(BitReader& bits);
    bool ReadBlockTypes(BitReader& bits, Bundle& b);
    bool ReadColors(BitReader& bits, Bundle& b);
    bool ReadPatterns(BitReader& bits, Bundle& b);
    bool ReadMotionValues(BitReader& bits, Bundle& b);
    bool ReadDcs(BitReader& bits, Bundle& b, bool hasSign);
    bool ReadRuns(BitReader& bits, Bundle& b);
    // Reads the value count of a bundle; 0 when nothing needs reading this row.
    uint32_t BeginRead(BitReader& bits, Bundle& b);

    uint8_t NextByte(BundleId id);
    int8_t NextOffset(BundleId id) { return static_cast<int8_t>(NextByte(id)); }
    int16_t NextDc(BundleId id);

    uint32_t width_ = 0;
    uint32_t height_ = 0;
    char revision_ = 'i';
    bool hasAlpha_ = false;
    bool grayscale_ = false;
    bool error_ = false;
    Bundle bundles_[kBundleCount];
    HuffTree colorHigh_[16];
    uint8_t colorLastHigh_ = 0;
    Picture frames_[2];
    int current_ = 0;
};

// Coefficient readers (shared by intra/inter blocks and residues). `coeffs` is the 8x8 block
// in natural order; ReadDctCoeffs returns the quantiser index that follows the coefficients.
int ReadDctCoeffs(BitReader& bits, int16_t coeffs[64]);
void ReadResidue(BitReader& bits, int16_t coeffs[64], int maxCoeffs);
// Residue block: copies the 8x8 reference block and adds a residue of at most
// `maxCoeffs` coefficient refinements read from the stream.
void DecodeResidueBlock(BitReader& bits, uint8_t* dst, ptrdiff_t stride, const uint8_t* ref,
                        ptrdiff_t refStride, int maxCoeffs);

}  // namespace bink

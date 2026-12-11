// Bink video/audio DSP kernels: dequantising 8x8 IDCT (put, add, put-2x) and small FFT
// butterflies used by the Bink audio transform.
#pragma once

#include <cstddef>
#include <cstdint>

namespace bink::dsp {

// Dequantisation matrices, one 8x8 table (row-major, 12.11 fixed point) per quantiser index.
// NOTE: the original keeps these in one block (inter tables first, intra tables 0x1000 bytes
// later); they are filled when the decoder is initialised.
constexpr int kQuantLevels = 16;
extern int32_t g_interQuant[kQuantLevels][64];
extern int32_t g_intraQuant[kQuantLevels][64];

// Dequantise + inverse DCT an 8x8 block of coefficients and store it as pixels.
void IdctPutIntra(uint8_t* dst, ptrdiff_t stride, const int16_t* coeffs, int quantIndex);
// Same, but writes the block upscaled 2x (16x16 pixels, each pixel doubled in both axes).
void IdctPutIntra2x(uint8_t* dst, ptrdiff_t stride, const int16_t* coeffs, int quantIndex);
// Dequantise + inverse DCT a residual block and add it to a reference block.
void IdctAddInter(uint8_t* dst, ptrdiff_t dstStride, const int16_t* coeffs, int quantIndex,
                  const uint8_t* ref, ptrdiff_t refStride);

struct Complex {
    float re;
    float im;
};

// In-place 8-point complex FFT step on interleaved (re, im) data; twiddle[1] holds sqrt(1/2).
void Fft8(Complex* data, const float* twiddle);

}  // namespace bink::dsp

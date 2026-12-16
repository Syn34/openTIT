// Bink video/audio DSP kernels: dequantising 8x8 IDCT (put, add, put-2x) and small FFT
// butterflies used by the Bink audio transform.
#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

namespace bink::dsp {

// Dequantisation matrices, one 8x8 table (row-major, 12.11 fixed point) per quantiser index.
// The original keeps these in one constant block (inter tables first, intra tables 0x1000
// bytes later); the values are in BinkQuantTables.inc.
constexpr int kQuantLevels = 16;
extern int32_t g_interQuant[kQuantLevels][64];
extern int32_t g_intraQuant[kQuantLevels][64];

// Dequantise (with an explicit 64-entry matrix) + inverse DCT, storing pixels.
void IdctPut(uint8_t* dst, ptrdiff_t stride, const int16_t* coeffs, const int32_t* quant);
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
// 8-point transform shifted by half a bin (odd block of the split-radix recursion),
// output in bit-reversed order.
void Fft8Odd(Complex* data, const float* twiddle);
// 16-point plain and half-bin-shifted transforms, output in bit-reversed order.
void Fft16(Complex* data, const float* twiddle);
void Fft16Odd(Complex* data, const float* twiddle);
// Leaf step of the recursion over four consecutive blocks; n is the leaf size in floats
// (128 -> 16-point blocks, otherwise 8-point blocks), nw the twiddle table length.
void FftLeaf(int n, Complex* data, int nw, const float* twiddle);
void FftLeafTail(int n, Complex* data, int nw, const float* twiddle);

// Radix-4 middle pass of the split-radix FFT over one column of n floats (n/2 complex
// values, four quarters). The plain pass applies twiddles w^k / w^3k; the odd pass works on
// the half-bin-shifted column.
void FftMiddle(int n, Complex* data, const float* twiddle);
void FftMiddleOdd(int n, Complex* data, const float* twiddle);

// Twiddle (w) and cosine (c) tables for the transforms below, in the layout of the split
// radix kernels: w holds one sub-table per recursion level (each starts with 1, sqrt(1/2)
// and then cos/sin of the 1x and 3x angles), c holds half-scaled cos/sin of a quarter turn.
// NOTE: the console sizes w for n/4 floats and folds the first radix-4 stage into the
// driver; the port sizes w for n/2 so the first stage is an ordinary FftMiddle pass.
struct TransformTables {
    int n = 0;                 // transform length in floats
    std::vector<float> w;      // n/2 entries
    std::vector<float> c;      // n entries
    void Init(int length);
};

// Sub-trees of the split-radix recursion over a column of n floats: the plain one
// (radix-4 pass, then blocks plain/odd/plain/plain) and the half-bin-shifted one.
void FftExpand(int n, Complex* data, int nw, const float* twiddle);
void FftRecurse(int n, Complex* data, int nw, const float* twiddle);
void FftRecurseOdd(int n, Complex* data, int nw, const float* twiddle);
// In-place complex FFT of n floats (n/2 values), X[k] = sum x[j] exp(+2 pi i j k / (n/2)),
// output in natural order.
void ComplexFft(int n, Complex* data, const TransformTables& tables);
// In-place inverse DCT (DCT-III without scale) of n floats:
// C[k] = sum_j a[j] cos(pi j (k + 1/2) / n). This is the Bink audio synthesis transform.
void InverseDct(int n, float* data, const TransformTables& tables);

}  // namespace bink::dsp

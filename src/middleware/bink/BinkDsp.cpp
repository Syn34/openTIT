// Bink DSP kernels. The IDCT is Bink's 8x8 fixed-point transform (column pass with fused
// dequantisation, row pass with rounding to 8-bit pixels).
#include "middleware/bink/BinkDsp.h"

namespace bink::dsp {

int32_t g_interQuant[kQuantLevels][64];
int32_t g_intraQuant[kQuantLevels][64];

namespace {

constexpr int kA1 = 2896;   // cos(pi/4) in 4.11
constexpr int kA2 = 2217;
constexpr int kA3 = 3784;
constexpr int kA4 = -5352;

// One 8-point 1-D inverse transform. in[i] are the eight inputs (strided by the caller),
// out receives the eight outputs in natural order.
void Idct8(const int32_t in[8], int32_t out[8]) {
    const int a0 = in[0] + in[4];
    const int a1 = in[0] - in[4];
    const int a2 = in[2] + in[6];
    const int a3 = (kA1 * (in[2] - in[6])) >> 11;
    const int a4 = in[5] + in[3];
    const int a5 = in[5] - in[3];
    const int a6 = in[1] + in[7];
    const int a7 = in[1] - in[7];
    const int b0 = a4 + a6;
    const int b1 = (kA3 * (a5 + a7)) >> 11;
    const int b2 = ((kA4 * a5) >> 11) - b0 + b1;
    const int b3 = ((kA1 * (a6 - a4)) >> 11) - b2;
    const int b4 = ((kA2 * a7) >> 11) + b3 - b1;
    out[0] = a0 + a2 + b0;
    out[1] = a1 + a3 - a2 + b2;
    out[2] = a1 - a3 + a2 + b3;
    out[3] = a0 - a2 - b4;
    out[4] = a0 - a2 + b4;
    out[5] = a1 - a3 + a2 - b3;
    out[6] = a1 + a3 - a2 - b2;
    out[7] = a0 + a2 - b0;
}

// Column pass: dequantise each column and transform it. Columns whose AC terms are all zero
// just replicate the dequantised DC value. Result is row-major in block[64].
void DequantColumns(const int16_t* coeffs, const int32_t* quant, int32_t block[64]) {
    for (int col = 0; col < 8; ++col) {
        bool acZero = true;
        for (int row = 1; row < 8; ++row) {
            if (coeffs[row * 8 + col] != 0) {
                acZero = false;
                break;
            }
        }
        if (acZero) {
            const int32_t dc = (coeffs[col] * quant[col]) >> 11;
            for (int row = 0; row < 8; ++row) block[row * 8 + col] = dc;
            continue;
        }
        int32_t in[8];
        int32_t out[8];
        for (int row = 0; row < 8; ++row) in[row] = (coeffs[row * 8 + col] * quant[row * 8 + col]) >> 11;
        Idct8(in, out);
        for (int row = 0; row < 8; ++row) block[row * 8 + col] = out[row];
    }
}

// Row pass rounding: values carry 8 fractional bits; results are truncated to a byte.
inline uint8_t RoundPixel(int32_t v) { return static_cast<uint8_t>((v + 0x7F) >> 8); }

}  // namespace

// @func 0x007C7528 IdctPutIntra
void IdctPutIntra(uint8_t* dst, ptrdiff_t stride, const int16_t* coeffs, int quantIndex) {
    int32_t block[64];
    DequantColumns(coeffs, g_intraQuant[quantIndex], block);
    for (int row = 0; row < 8; ++row) {
        int32_t out[8];
        Idct8(&block[row * 8], out);
        for (int x = 0; x < 8; ++x) dst[x] = RoundPixel(out[x]);
        dst += stride;
    }
}

// @func 0x007C7540 IdctPutIntra2x
void IdctPutIntra2x(uint8_t* dst, ptrdiff_t stride, const int16_t* coeffs, int quantIndex) {
    int32_t block[64];
    DequantColumns(coeffs, g_intraQuant[quantIndex], block);
    for (int row = 0; row < 8; ++row) {
        int32_t out[8];
        Idct8(&block[row * 8], out);
        uint8_t* line0 = dst;
        uint8_t* line1 = dst + stride;
        for (int x = 0; x < 8; ++x) {
            const uint8_t p = RoundPixel(out[x]);
            line0[2 * x] = line0[2 * x + 1] = p;
            line1[2 * x] = line1[2 * x + 1] = p;
        }
        dst += 2 * stride;
    }
}

// @func 0x007C7938 IdctAddInter
void IdctAddInter(uint8_t* dst, ptrdiff_t dstStride, const int16_t* coeffs, int quantIndex,
                  const uint8_t* ref, ptrdiff_t refStride) {
    int32_t block[64];
    DequantColumns(coeffs, g_interQuant[quantIndex], block);
    for (int row = 0; row < 8; ++row) {
        int32_t out[8];
        Idct8(&block[row * 8], out);
        for (int x = 0; x < 8; ++x) dst[x] = static_cast<uint8_t>(ref[x] + ((out[x] + 0x7F) >> 8));
        dst += dstStride;
        ref += refStride;
    }
}

// @func 0x007C4DE8 Fft8
void Fft8(Complex* x, const float* twiddle) {
    const float c = twiddle[1];
    auto add = [](Complex a, Complex b) { return Complex{a.re + b.re, a.im + b.im}; };
    auto sub = [](Complex a, Complex b) { return Complex{a.re - b.re, a.im - b.im}; };
    auto plusJ = [](Complex a, Complex b) { return Complex{a.re - b.im, a.im + b.re}; };   // a + j*b
    auto minusJ = [](Complex a, Complex b) { return Complex{a.re + b.im, a.im - b.re}; };  // a - j*b

    // First stage: butterflies between elements four apart.
    Complex s[4], d[4];
    for (int i = 0; i < 4; ++i) {
        s[i] = add(x[i], x[i + 4]);
        d[i] = sub(x[i], x[i + 4]);
    }

    // Even half (sums).
    const Complex a = add(s[0], s[2]);
    const Complex b = add(s[1], s[3]);
    const Complex e = sub(s[0], s[2]);
    const Complex f = sub(s[1], s[3]);
    x[0] = add(a, b);
    x[1] = sub(a, b);
    x[2] = plusJ(e, f);
    x[3] = minusJ(e, f);

    // Odd half (differences), with the +-45 degree rotations.
    const Complex k = plusJ(d[0], d[2]);
    const Complex l = plusJ(d[1], d[3]);
    const Complex m = minusJ(d[0], d[2]);
    const Complex n = minusJ(d[1], d[3]);
    const Complex lr{c * (l.re - l.im), c * (l.re + l.im)};  // l * c(1 + j)
    const Complex nr{c * (n.re + n.im), c * (n.im - n.re)};  // n * c(1 - j)
    x[4] = add(k, lr);
    x[5] = sub(k, lr);
    x[6] = sub(m, nr);
    x[7] = add(m, nr);
}

}  // namespace bink::dsp

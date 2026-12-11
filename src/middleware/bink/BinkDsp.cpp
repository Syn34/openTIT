// Bink DSP kernels. The IDCT is Bink's 8x8 fixed-point transform (column pass with fused
// dequantisation, row pass with rounding to 8-bit pixels).
#include "middleware/bink/BinkDsp.h"

#include <cmath>

namespace bink::dsp {

#include "middleware/bink/BinkQuantTables.inc"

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

// @func 0x007C7180 IdctPut
void IdctPut(uint8_t* dst, ptrdiff_t stride, const int16_t* coeffs, const int32_t* quant) {
    int32_t block[64];
    DequantColumns(coeffs, quant, block);
    for (int row = 0; row < 8; ++row) {
        int32_t out[8];
        Idct8(&block[row * 8], out);
        for (int x = 0; x < 8; ++x) dst[x] = RoundPixel(out[x]);
        dst += stride;
    }
}

// @func 0x007C7528 IdctPutIntra
void IdctPutIntra(uint8_t* dst, ptrdiff_t stride, const int16_t* coeffs, int quantIndex) {
    IdctPut(dst, stride, coeffs, g_intraQuant[quantIndex]);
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

namespace {

// Reverses the low `bits` bits of `v`.
int BitReverse(int v, int bits) {
    int r = 0;
    for (int i = 0; i < bits; ++i) r |= ((v >> i) & 1) << (bits - 1 - i);
    return r;
}

// Direct small DFT, in place:  X[k] = sum_n x[n] * exp(+2*pi*i * n * (k + shift) / N),
// stored in bit-reversed order of k (the order the radix-2/4 kernels produce). shift is
// 0 for the plain transform and 1/2 for the "odd" (half-bin shifted) blocks of the split
// radix recursion. N is 8 or 16, so the O(N^2) form costs nothing worth optimising.
void SmallDftBitReversed(Complex* x, int n, int bits, double shift) {
    constexpr double kPi = 3.14159265358979323846;
    Complex in[16];
    for (int i = 0; i < n; ++i) in[i] = x[i];
    for (int k = 0; k < n; ++k) {
        double re = 0.0;
        double im = 0.0;
        for (int j = 0; j < n; ++j) {
            const double angle = 2.0 * kPi * j * (k + shift) / n;
            const double c = std::cos(angle);
            const double sn = std::sin(angle);
            re += in[j].re * c - in[j].im * sn;
            im += in[j].re * sn + in[j].im * c;
        }
        x[BitReverse(k, bits)] = Complex{static_cast<float>(re), static_cast<float>(im)};
    }
}

}  // namespace

// NOTE: the original kernels read their rotation constants from the shared twiddle table
// (sqrt(1/2), cos/sin of pi/8 and pi/16, cos(pi/8)-sin(pi/8)); the table always holds the
// exact values, so the port evaluates the roots of unity directly and ignores `twiddle`.

// @func 0x007C5024 Fft8Odd
void Fft8Odd(Complex* data, const float* /*twiddle*/) { SmallDftBitReversed(data, 8, 3, 0.5); }

// @func 0x007C3910 Fft16
void Fft16(Complex* data, const float* /*twiddle*/) { SmallDftBitReversed(data, 16, 4, 0.0); }

// @func 0x007C42A0 Fft16Odd
void Fft16Odd(Complex* data, const float* /*twiddle*/) { SmallDftBitReversed(data, 16, 4, 0.5); }

// Leaf of the split-radix recursion: four consecutive sub-blocks of a 64-point (n = 128
// floats: 16-point blocks) or 32-point (8-point blocks) column, alternating plain and odd
// transforms. `nw` is the twiddle table length in floats.
// @func 0x007C52C0 FftLeaf
void FftLeaf(int n, Complex* data, int nw, const float* twiddle) {
    if (n == 128) {
        Fft16(data, twiddle + nw - 8);
        Fft16Odd(data + 16, twiddle + nw - 32);
        Fft16(data + 32, twiddle + nw - 8);
        Fft16Odd(data + 48, twiddle + nw - 32);
    } else {
        const float* w = twiddle + nw - 16;
        Fft8(data, w);
        Fft8Odd(data + 8, w);
        Fft8(data + 16, w);
        Fft8Odd(data + 24, w);
    }
}

// Same as FftLeaf for the last column of a recursion level, whose fourth block is a plain
// (not odd) transform.
// @func 0x007C53B0 FftLeafTail
void FftLeafTail(int n, Complex* data, int nw, const float* twiddle) {
    if (n == 128) {
        Fft16(data, twiddle + nw - 8);
        Fft16Odd(data + 16, twiddle + nw - 32);
        Fft16(data + 32, twiddle + nw - 8);
        Fft16(data + 48, twiddle + nw - 8);
    } else {
        const float* w = twiddle + nw - 16;
        Fft8(data, w);
        Fft8Odd(data + 8, w);
        Fft8(data + 16, w);
        Fft8(data + 24, w);
    }
}

namespace {

Complex Add(Complex a, Complex b) { return {a.re + b.re, a.im + b.im}; }
Complex Sub(Complex a, Complex b) { return {a.re - b.re, a.im - b.im}; }
Complex Mul(Complex a, Complex b) { return {a.re * b.re - a.im * b.im, a.re * b.im + a.im * b.re}; }
Complex Conj(Complex a) { return {a.re, -a.im}; }
Complex MulI(Complex a) { return {-a.im, a.re}; }       // a * i
Complex Swap(Complex a) { return {a.im, a.re}; }        // twiddle of the mirrored angle
Complex Twiddle(const float* w, int k) { return {w[k], w[k + 1]}; }

}  // namespace

// The column is split in quarters A|B|C|D of `quarter` complex values. Each index j and its
// mirror quarter-j are processed together so one twiddle read serves both.
// @func 0x007C2EA8 FftMiddle
void FftMiddle(int n, Complex* data, const float* twiddle) {
    const int quarter = n >> 3;
    Complex* a = data;
    Complex* b = data + quarter;
    Complex* c = data + 2 * quarter;
    Complex* d = data + 3 * quarter;

    auto butterfly = [&](int j, Complex w1, Complex w3) {
        const Complex x0 = Add(a[j], c[j]);
        const Complex x1 = Sub(a[j], c[j]);
        const Complex x2 = Add(b[j], d[j]);
        const Complex x3 = Sub(b[j], d[j]);
        a[j] = Add(x0, x2);
        b[j] = Sub(x0, x2);
        c[j] = Mul(w1, Add(x1, MulI(x3)));
        d[j] = Mul(Conj(w3), Sub(x1, MulI(x3)));
    };

    butterfly(0, {1.0f, 0.0f}, {1.0f, 0.0f});
    const float sqrtHalf = twiddle[1];
    for (int j = 1, k = 4; j < quarter / 2; ++j, k += 4) {
        const Complex w1 = Twiddle(twiddle, k);
        const Complex w3 = Twiddle(twiddle, k + 2);
        butterfly(j, w1, w3);
        butterfly(quarter - j, Swap(w1), Swap(w3));
    }
    // Middle element: w = e^{i pi/4}, w^3 = e^{3i pi/4}.
    butterfly(quarter / 2, {sqrtHalf, sqrtHalf}, {-sqrtHalf, sqrtHalf});
}

// Odd (half-bin-shifted) variant: the inputs are first combined as a +/- i*c, and the
// twiddles come from both ends of the table (k from the front, kr from the back).
// @func 0x007C3338 FftMiddleOdd
void FftMiddleOdd(int n, Complex* data, const float* twiddle) {
    const int quarter = n >> 3;
    Complex* a = data;
    Complex* b = data + quarter;
    Complex* c = data + 2 * quarter;
    Complex* d = data + 3 * quarter;
    const float sqrtHalf = twiddle[1];

    struct Inputs { Complex x0, x1, x2, x3; };
    auto load = [&](int j) {
        return Inputs{Add(a[j], MulI(c[j])), Sub(a[j], MulI(c[j])),
                      Add(b[j], MulI(d[j])), Sub(b[j], MulI(d[j]))};
    };
    auto store = [&](int j, Complex y0, Complex y2, Complex y1, Complex y3) {
        a[j] = Add(y0, y2);
        b[j] = Sub(y0, y2);
        c[j] = Add(y1, y3);
        d[j] = Sub(y1, y3);
    };

    {
        const Inputs x = load(0);
        const Complex diag{sqrtHalf, sqrtHalf};
        const Complex y2 = Mul(diag, x.x2);
        const Complex y3 = Mul(diag, x.x3);
        a[0] = Add(x.x0, y2);
        b[0] = Sub(x.x0, y2);
        c[0] = Add(x.x1, MulI(y3));
        d[0] = Sub(x.x1, MulI(y3));
    }
    const int m = 2 * quarter;  // floats per quarter
    for (int j = 1, k = 4, kr = 2 * m - 4; j < quarter / 2; ++j, k += 4, kr -= 4) {
        const Complex w1 = Twiddle(twiddle, k), w3 = Twiddle(twiddle, k + 2);
        const Complex wd1 = Swap(Twiddle(twiddle, kr)), wd3 = Swap(Twiddle(twiddle, kr + 2));

        Inputs x = load(j);
        store(j, Mul(w1, x.x0), Mul(wd1, x.x2), Mul(Conj(w3), x.x1), Mul(Conj(wd3), x.x3));

        const int jm = quarter - j;
        x = load(jm);
        store(jm, Mul(Swap(wd1), x.x0), Mul(Swap(w1), x.x2),
              Mul(Conj(Swap(wd3)), x.x1), Mul(Conj(Swap(w3)), x.x3));
    }
    {
        const int j = quarter / 2;
        const Complex w = Twiddle(twiddle, m);
        const Inputs x = load(j);
        const Complex y0 = Mul(w, x.x0), y2 = Mul(Swap(w), x.x2);
        const Complex y1 = Mul(Swap(w), x.x1), y3 = Mul(w, x.x3);
        a[j] = Add(y0, y2);
        b[j] = Sub(y0, y2);
        c[j] = Sub(y1, y3);
        d[j] = Add(y1, y3);
    }
}

}  // namespace bink::dsp

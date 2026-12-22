// openTIT - C runtime: extended precision helpers of the number conversions.
//
// On the console `long double` is the same type as `double`, so the library's
// strtod and printf engines carry intermediate results in a small software
// format of their own: a 64-bit mantissa with an explicit leading bit and a
// 15-bit style exponent (bias 0x3FFF, as in the x87 80-bit format). Scaling
// by powers of ten in this format keeps about 11 extra bits, which is what
// makes decimal <-> binary conversion round correctly in the common cases.
//
// The functions here reproduce that format and its arithmetic. Values are
// unsigned: the engines handle the sign themselves.
#include "crt/libc/Libc.h"

#include <cerrno>
#include <cmath>
#include <cstring>

namespace crt {

namespace {

constexpr uint64_t kLeadingBit = uint64_t(1) << 63;
// Exponent of 2^0 and the difference to the double exponent bias.
constexpr int32_t kExtBias = 0x3FFF;
constexpr int32_t kDoubleToExtBias = kExtBias - 1023;   // 0x3C00

// Powers of ten 10^(2^k), k = 0..8, and their reciprocals (the library's
// table of 10^1, 10^2, 10^4, ... 10^256), truncated or rounded to 64 bits
// as in the original.
// NOTE: the original's 1e128 entry has a typo (0x93BA48C9... for
// 0x93BA47C9..., a relative error of 1e-6 in every conversion that uses it);
// the correct value is used here.
constexpr ExtFloat kPowersOfTen[9] = {
    { 0x4002, 0xA000000000000000ull },   // 1e1
    { 0x4005, 0xC800000000000000ull },   // 1e2
    { 0x400C, 0x9C40000000000000ull },   // 1e4
    { 0x4019, 0xBEBC200000000000ull },   // 1e8
    { 0x4034, 0x8E1BC9BF04000000ull },   // 1e16
    { 0x4069, 0x9DC5ADA82B70B59Eull },   // 1e32
    { 0x40D3, 0xC2781F49FFCFA6D5ull },   // 1e64
    { 0x41A8, 0x93BA47C980E98CE0ull },   // 1e128
    { 0x4351, 0xAA7EEBFB9DF9DE8Eull },   // 1e256
};
constexpr ExtFloat kNegativePowersOfTen[9] = {
    { 0x3FFB, 0xCCCCCCCCCCCCCCCDull },   // 1e-1
    { 0x3FF8, 0xA3D70A3D70A3D70Aull },   // 1e-2
    { 0x3FF1, 0xD1B71758E219652Cull },   // 1e-4
    { 0x3FE4, 0xABCC77118461CEFDull },   // 1e-8
    { 0x3FC9, 0xE69594BEC44DE15Bull },   // 1e-16
    { 0x3F94, 0xCFB11EAD453994BAull },   // 1e-32
    { 0x3F2A, 0xA87FEA27A539E9A5ull },   // 1e-64
    { 0x3E55, 0xDDD0467C64BCE4A1ull },   // 1e-128
    { 0x3CAC, 0xC0314325637A193Aull },   // 1e-256
};
// Bits of the decimal exponent handled with the table; what is left over
// is applied as repeated factors of 10^+-256.
constexpr int kTableBits = 8;

// Shifts 'mantissa' left until its leading bit is set, adjusting 'exponent'.
ExtFloat Normalized(int32_t exponent, uint64_t mantissa)
{
    if (mantissa == 0)
        return { 0, 0 };
    while (!(mantissa & kLeadingBit)) {
        mantissa <<= 1;
        --exponent;
    }
    return { exponent, mantissa };
}

} // namespace

// @func 0x0072B094 FloatNormalize
// _FDnorm(): moves the fraction of a zero-exponent float up until its leading
// bit sits at the hidden-bit position (or just above it), clearing the
// exponent field and keeping the sign. Returns the exponent the value now
// needs: 1 for an already normalised fraction or zero, less for subnormals.
short FloatNormalize(float* value)
{
    uint32_t bits;
    std::memcpy(&bits, value, sizeof(bits));
    const uint32_t sign = bits & 0x80000000u;
    constexpr uint32_t kHiddenBit = 0x00800000u;
    uint32_t fraction = bits & 0x007FFFFFu;

    short exponent = 1;
    if (fraction != 0) {
        while (fraction < kHiddenBit) {
            fraction <<= 1;
            --exponent;
        }
        fraction &= kHiddenBit - 1;
    }
    bits = sign | fraction;
    std::memcpy(value, &bits, sizeof(bits));
    return exponent;
}

// @func 0x0072F614 DoubleNormalize
// _Dnorm(): the double precision version of FloatNormalize.
short DoubleNormalize(double* value)
{
    uint64_t bits;
    std::memcpy(&bits, value, sizeof(bits));
    const uint64_t sign = bits & 0x8000000000000000ull;
    constexpr uint64_t kHiddenBit = 0x0010000000000000ull;
    uint64_t fraction = bits & (kHiddenBit - 1);

    short exponent = 1;
    if (fraction != 0) {
        while (fraction < kHiddenBit) {
            fraction <<= 1;
            --exponent;
        }
        fraction &= kHiddenBit - 1;
    }
    bits = sign | fraction;
    std::memcpy(value, &bits, sizeof(bits));
    return exponent;
}

// @func 0x0072B198 ExtFromDouble
// The magnitude of 'value' in extended format (subnormals are normalised).
// NOTE: the original turns zero into the smallest power of two instead of
// zero; every caller tests for zero first.
ExtFloat ExtFromDouble(double value)
{
    value = std::fabs(value);
    if (value == 0.0)
        return { 0, 0 };
    if (!std::isfinite(value)) {
        uint64_t bits;
        std::memcpy(&bits, &value, sizeof(bits));
        return { 0x7FF + kDoubleToExtBias, kLeadingBit | (bits << 11) };
    }
    int exponent = 0;
    const double fraction = std::frexp(value, &exponent);   // [0.5, 1)
    return { exponent + kExtBias - 1, uint64_t(std::ldexp(fraction, 64)) };
}

namespace {
// 64 x 64 -> 128 bit product, from 32-bit halves.
void MultiplyWide(uint64_t a, uint64_t b, uint64_t* high, uint64_t* low)
{
    const uint64_t a0 = uint32_t(a), a1 = a >> 32;
    const uint64_t b0 = uint32_t(b), b1 = b >> 32;
    const uint64_t p00 = a0 * b0, p01 = a0 * b1, p10 = a1 * b0, p11 = a1 * b1;
    const uint64_t middle = (p00 >> 32) + uint32_t(p01) + uint32_t(p10);
    *low = middle << 32 | uint32_t(p00);
    *high = p11 + (p01 >> 32) + (p10 >> 32) + (middle >> 32);
}
} // namespace

// @func 0x0072B244 ExtMultiply
// Product of two normalised values, rounded to 64 bits (half up).
ExtFloat ExtMultiply(ExtFloat a, ExtFloat b)
{
    uint64_t high, low;
    MultiplyWide(a.mantissa, b.mantissa, &high, &low);
    int32_t exponent = a.exponent + b.exponent - (kExtBias - 1);
    // Normalised inputs leave the leading bit at 127 or 126.
    if (!(high & kLeadingBit)) {
        high = (high << 1) | (low >> 63);
        low <<= 1;
        --exponent;
    }
    if (low & kLeadingBit) {
        if (++high == 0) {
            high = kLeadingBit;
            ++exponent;
        }
    }
    return { exponent, high };
}

// @func 0x0072B360 ExtSubtractAligned
// |a - b| for two mantissas already aligned to a's exponent (b's exponent
// is ignored), normalised again.
// NOTE: the original loses the result (mantissa 0) when the difference fits
// in the low 32 bits.
ExtFloat ExtSubtractAligned(ExtFloat a, ExtFloat b)
{
    const uint64_t difference = a.mantissa >= b.mantissa ? a.mantissa - b.mantissa : b.mantissa - a.mantissa;
    return Normalized(a.exponent, difference);
}

// @func 0x0072B49C ExtAdd
// a + b where a has the larger exponent: b is shifted into place (bits
// shifted out are lost) and the sum renormalised.
ExtFloat ExtAdd(ExtFloat a, ExtFloat b)
{
    const int32_t shift = a.exponent - b.exponent;
    const uint64_t aligned = shift >= 64 ? 0 : b.mantissa >> shift;
    const uint64_t sum = a.mantissa + aligned;
    if (sum < a.mantissa)   // carried out of bit 63
        return { a.exponent + 1, (sum >> 1) | kLeadingBit };
    return Normalized(a.exponent, sum);
}

// @func 0x0072B538 ExtScaleByPowerOfTen
// value * 10^power. The power is built from the table by its binary digits
// (smallest first), then applied to the value.
ExtFloat ExtScaleByPowerOfTen(ExtFloat value, int power)
{
    const ExtFloat* table = power < 0 ? kNegativePowersOfTen : kPowersOfTen;
    unsigned remaining = power < 0 ? 0u - unsigned(power) : unsigned(power);
    if (remaining == 0)
        return value;

    ExtFloat factor = { kExtBias, kLeadingBit };   // 1.0
    for (int bit = 0; bit < kTableBits && remaining != 0; ++bit, remaining >>= 1) {
        if (remaining & 1)
            factor = ExtMultiply(factor, table[bit]);
    }
    // Whatever is left counts multiples of 10^256.
    for (; remaining != 0; --remaining)
        factor = ExtMultiply(factor, table[kTableBits]);
    return ExtMultiply(value, factor);
}

// @func 0x0072B750 ExtToDouble
// Rounds an extended value to double (half up on the first dropped bit).
// Out of the double exponent range the result is infinity or zero,
// errno is set to ERANGE and bit 0 of *flags (when given) is set.
// NOTE: the original drops the leading bit for results in the lowest
// binade (exponent field 0); the PC builds the subnormal properly.
double ExtToDouble(ExtFloat value, int* flags)
{
    const int32_t biased = value.exponent - kDoubleToExtBias;
    if (biased < 0 || biased > 0x7FE) {
        *ErrnoLocation() = ERANGE;
        if (flags)
            *flags |= 1;
        return biased < 0 ? 0.0 : HUGE_VAL;
    }
    uint64_t mantissa53 = value.mantissa >> 11;
    int32_t exponent = biased - 1023;
    if (value.mantissa & (uint64_t(1) << 10)) {
        if (++mantissa53 == (uint64_t(1) << 53)) {
            mantissa53 >>= 1;
            ++exponent;
        }
    }
    return std::ldexp(double(mantissa53), exponent - 52);
}

// @func 0x0072AFE4 ScaleByPowerOfTen
// @func 0x0072FF44 ScaleByPowerOfTen (copy linked with the long double conversions)
// |value| * 10^power through the extended format (value itself when the
// power or the value is zero). Range errors as ExtToDouble.
// NOTE: the sign of 'value' is dropped; the callers pass magnitudes.
double ScaleByPowerOfTen(double value, int power, int* flags)
{
    if (power == 0 || value == 0.0)
        return value;
    return ExtToDouble(ExtScaleByPowerOfTen(ExtFromDouble(value), power), flags);
}

} // namespace crt

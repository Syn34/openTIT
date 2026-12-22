#include "middleware/audio/SndAdsr.h"

namespace snd::adsr {

namespace {
// Times (ms) of a full linear rise at each SPU rate (NOTE: 0x00B03920).
const float kLinearUpMs[128] = {
    0.0500000007f, 0.0599999987f, 0.0700000003f, 0.0900000036f, 0.100000001f, 0.119999997f, 0.150000006f, 0.180000007f,
    0.209999993f, 0.239999995f, 0.289999992f, 0.360000014f, 0.409999996f, 0.479999989f, 0.579999983f, 0.730000019f,
    0.829999983f, 0.970000029f, 1.20000005f, 1.5f, 1.70000005f, 1.89999998f, 2.29999995f, 2.9000001f,
    3.29999995f, 3.9000001f, 4.5999999f, 5.80000019f, 6.5999999f, 7.69999981f, 9.30000019f, 12.0f,
    13.0f, 15.0f, 19.0f, 23.0f, 27.0f, 31.0f, 37.0f, 46.0f,
    53.0f, 62.0f, 74.0f, 93.0f, 110.0f, 120.0f, 150.0f, 190.0f,
    210.0f, 250.0f, 300.0f, 370.0f, 420.0f, 500.0f, 590.0f, 740.0f,
    850.0f, 990.0f, 1200.0f, 1500.0f, 1700.0f, 2000.0f, 2400.0f, 3000.0f,
    3400.0f, 4000.0f, 4800.0f, 5900.0f, 6800.0f, 7900.0f, 9500.0f, 12000.0f,
    14000.0f, 16000.0f, 19000.0f, 24000.0f, 27000.0f, 32000.0f, 38000.0f, 48000.0f,
    54000.0f, 63000.0f, 76000.0f, 95000.0f, 109000.0f, 127000.0f, 152000.0f, 190000.0f,
    218000.0f, 254000.0f, 304000.0f, 380000.0f, 436000.0f, 508000.0f, 608000.0f, 760000.0f,
    872000.0f, 1016000.0f, 1216000.0f, 1520000.0f, 1744000.0f, 2032000.0f, 2432000.0f, 3040000.0f,
    3488000.0f, 4064000.0f, 4864000.0f, 6080000.0f, 6080000.0f, 6080000.0f, 6080000.0f, 6080000.0f,
    6080000.0f, 6080000.0f, 6080000.0f, 6080000.0f, 6080000.0f, 6080000.0f, 6080000.0f, 6080000.0f,
    6080000.0f, 6080000.0f, 6080000.0f, 6080000.0f, 6080000.0f, 6080000.0f, 6080000.0f, 6080000.0f,
};
// Linear fall (NOTE: 0x00B03B20).
const float kLinearDownMs[128] = {
    0.0399999991f, 0.0500000007f, 0.0599999987f, 0.0700000003f, 0.0900000036f, 0.100000001f, 0.119999997f, 0.150000006f,
    0.180000007f, 0.209999993f, 0.239999995f, 0.289999992f, 0.360000014f, 0.409999996f, 0.479999989f, 0.579999983f,
    0.730000019f, 0.829999983f, 0.970000029f, 1.20000005f, 1.5f, 1.70000005f, 1.89999998f, 2.29999995f,
    2.9000001f, 3.29999995f, 3.9000001f, 4.5999999f, 5.80000019f, 6.5999999f, 7.69999981f, 9.30000019f,
    12.0f, 13.0f, 15.0f, 19.0f, 23.0f, 27.0f, 31.0f, 37.0f,
    46.0f, 53.0f, 62.0f, 74.0f, 93.0f, 110.0f, 120.0f, 150.0f,
    190.0f, 210.0f, 250.0f, 300.0f, 370.0f, 420.0f, 500.0f, 590.0f,
    740.0f, 850.0f, 990.0f, 1200.0f, 1500.0f, 1700.0f, 2000.0f, 2400.0f,
    3000.0f, 3400.0f, 4000.0f, 4800.0f, 5900.0f, 6800.0f, 7900.0f, 9500.0f,
    12000.0f, 14000.0f, 16000.0f, 19000.0f, 24000.0f, 27000.0f, 32000.0f, 38000.0f,
    48000.0f, 54000.0f, 63000.0f, 76000.0f, 95000.0f, 109000.0f, 127000.0f, 152000.0f,
    190000.0f, 218000.0f, 254000.0f, 304000.0f, 380000.0f, 436000.0f, 508000.0f, 608000.0f,
    760000.0f, 872000.0f, 1016000.0f, 1216000.0f, 1520000.0f, 1744000.0f, 2032000.0f, 2432000.0f,
    3040000.0f, 3488000.0f, 4064000.0f, 4864000.0f, 6080000.0f, 6080000.0f, 6080000.0f, 6080000.0f,
    6080000.0f, 6080000.0f, 6080000.0f, 6080000.0f, 6080000.0f, 6080000.0f, 6080000.0f, 6080000.0f,
    6080000.0f, 6080000.0f, 6080000.0f, 6080000.0f, 6080000.0f, 6080000.0f, 6080000.0f, 6080000.0f,
};
// Exponential-style rise (NOTE: 0x00B03D20).
const float kExpUpMs[128] = {
    0.0900000036f, 0.109999999f, 0.129999995f, 0.159999996f, 0.180000007f, 0.209999993f, 0.25f, 0.319999993f,
    0.360000014f, 0.419999987f, 0.50999999f, 0.639999986f, 0.730000019f, 0.850000024f, 1.0f, 1.29999995f,
    1.5f, 1.70000005f, 2.0f, 2.5f, 2.9000001f, 3.4000001f, 4.0999999f, 5.0999999f,
    5.80000019f, 6.80000019f, 8.10000038f, 10.0f, 12.0f, 14.0f, 16.0f, 20.0f,
    23.0f, 27.0f, 33.0f, 41.0f, 46.0f, 54.0f, 65.0f, 81.0f,
    93.0f, 110.0f, 130.0f, 160.0f, 190.0f, 220.0f, 260.0f, 330.0f,
    370.0f, 430.0f, 520.0f, 650.0f, 740.0f, 870.0f, 1000.0f, 1300.0f,
    1500.0f, 1700.0f, 2100.0f, 2600.0f, 3000.0f, 3500.0f, 4200.0f, 5200.0f,
    5900.0f, 6900.0f, 8300.0f, 10000.0f, 12000.0f, 14000.0f, 17000.0f, 21000.0f,
    24000.0f, 28000.0f, 33000.0f, 42000.0f, 48000.0f, 55000.0f, 67000.0f, 83000.0f,
    95000.0f, 111000.0f, 133000.0f, 166000.0f, 190000.0f, 222000.0f, 266000.0f, 333000.0f,
    380000.0f, 444000.0f, 532000.0f, 666000.0f, 760000.0f, 888000.0f, 1064000.0f, 1332000.0f,
    1520000.0f, 1776000.0f, 2128000.0f, 2664000.0f, 2664000.0f, 2664000.0f, 2664000.0f, 2664000.0f,
    2664000.0f, 2664000.0f, 2664000.0f, 2664000.0f, 2664000.0f, 2664000.0f, 2664000.0f, 2664000.0f,
    2664000.0f, 2664000.0f, 2664000.0f, 2664000.0f, 2664000.0f, 2664000.0f, 2664000.0f, 2664000.0f,
    2664000.0f, 2664000.0f, 2664000.0f, 2664000.0f, 2664000.0f, 2664000.0f, 2664000.0f, 2664000.0f,
};
// Exponential fall (NOTE: 0x00B03F20).
const float kExpDownMs[128] = {
    0.0700000003f, 0.0900000036f, 0.109999999f, 0.140000001f, 0.180000007f, 0.209999993f, 0.25f, 0.310000002f,
    0.389999986f, 0.449999988f, 0.529999971f, 0.639999986f, 0.810000002f, 0.930000007f, 1.10000002f, 1.29999995f,
    1.60000002f, 1.89999998f, 2.20000005f, 2.5999999f, 3.29999995f, 3.79999995f, 4.4000001f, 5.30000019f,
    6.69999981f, 7.5999999f, 8.89999962f, 11.0f, 13.0f, 15.0f, 18.0f, 21.0f,
    27.0f, 31.0f, 36.0f, 43.0f, 53.0f, 61.0f, 71.0f, 86.0f,
    110.0f, 120.0f, 140.0f, 170.0f, 210.0f, 240.0f, 290.0f, 340.0f,
    430.0f, 490.0f, 570.0f, 680.0f, 860.0f, 980.0f, 1100.0f, 1400.0f,
    1700.0f, 2000.0f, 2300.0f, 2700.0f, 3400.0f, 3900.0f, 4600.0f, 5500.0f,
    6800.0f, 7800.0f, 9100.0f, 11000.0f, 14000.0f, 16000.0f, 18000.0f, 22000.0f,
    27000.0f, 31000.0f, 36000.0f, 44000.0f, 55000.0f, 63000.0f, 73000.0f, 88000.0f,
    109000.0f, 125000.0f, 146000.0f, 175000.0f, 219000.0f, 250000.0f, 292000.0f, 350000.0f,
    438000.0f, 500000.0f, 584000.0f, 700000.0f, 876000.0f, 1000000.0f, 1168000.0f, 1400000.0f,
    1752000.0f, 2000000.0f, 2336000.0f, 2800000.0f, 3504000.0f, 4000000.0f, 4672000.0f, 5600000.0f,
    11200000.0f, 11200000.0f, 11200000.0f, 11200000.0f, 11200000.0f, 11200000.0f, 11200000.0f, 11200000.0f,
    11200000.0f, 11200000.0f, 11200000.0f, 11200000.0f, 11200000.0f, 11200000.0f, 11200000.0f, 11200000.0f,
    11200000.0f, 11200000.0f, 11200000.0f, 11200000.0f, 11200000.0f, 11200000.0f, 11200000.0f, 11200000.0f,
};
// Decay to the sustain level (NOTE: 0x00B04120).
const float kDecayMs[16] = {
    0.0700000003f, 0.180000007f, 0.389999986f, 0.810000002f, 1.60000002f, 3.29999995f, 6.69999981f, 13.0f,
    27.0f, 53.0f, 110.0f, 210.0f, 430.0f, 860.0f, 1700.0f, 3400.0f,
};

constexpr float kExpShape = -5.0f;
}  // namespace

// @func 0x006F6198 BuildEnvelope
void BuildEnvelope(int32_t attackRate, int32_t decayRate, int32_t sustainLevel, int32_t sustainRate,
                   int32_t releaseRate, uint32_t flags, Envelope* out) {
    out->count_0 = 4;
    const bool hasDecay = sustainLevel < 15;
    const float level = float(sustainLevel + 1) * 0.0625f;

    Segment& attack = out->segments_4[0];
    attack.target_0 = 1.0f;
    attack.kind_C = hasDecay ? 1 : 2;
    const bool expAttack = flags & 1;
    attack.shape_4 = expAttack ? kExpShape : 0.0f;
    attack.seconds_8 = (expAttack ? kExpUpMs : kLinearUpMs)[attackRate] * 0.001f;

    Segment& decay = out->segments_4[1];
    decay.kind_C = 2;
    decay.shape_4 = hasDecay ? kExpShape : 0.0f;
    decay.seconds_8 = hasDecay ? kDecayMs[decayRate] * 0.001f : 0.0f;
    decay.target_0 = hasDecay ? level : 1.0f;

    Segment& sustain = out->segments_4[2];
    sustain.kind_C = 2;
    sustain.shape_4 = 0.0f;
    sustain.target_0 = level;
    if (sustainRate == 0x7F) {
        sustain.seconds_8 = 1.0f;  // NOTE: rate 127 = no change; the original stores 1.0 here
    } else {
        switch ((flags >> 1) & 3) {
        case 0: sustain.target_0 = 0.0f; sustain.kind_C = 4; sustain.seconds_8 = kLinearDownMs[sustainRate] * 0.001f; break;
        case 1: sustain.target_0 = 0.0f; sustain.kind_C = 4; sustain.seconds_8 = kExpDownMs[sustainRate] * 0.001f; break;
        case 2: sustain.target_0 = 1.0f; sustain.seconds_8 = kExpUpMs[sustainRate] * 0.001f; break;
        default: sustain.target_0 = 1.0f; sustain.seconds_8 = kLinearUpMs[sustainRate] * 0.001f; break;
        }
    }

    Segment& release = out->segments_4[3];
    release.kind_C = 4;
    release.target_0 = 0.0f;
    const bool expRelease = flags & 8;
    release.shape_4 = expRelease ? kExpShape : 0.0f;
    release.seconds_8 = (expRelease ? kExpDownMs : kLinearDownMs)[releaseRate * 4] * 0.001f;
}

// @func 0x006F63F4 BuildEnvelopeFromSpu
void BuildEnvelopeFromSpu(uint16_t adsr1, uint16_t adsr2, Envelope* out) {
    uint32_t flags = (adsr1 & 0x8000) ? 1 : 0;
    switch (adsr2 & 0xE000) {
    case 0xC000: flags |= 2; break;  // exponential decrease
    case 0x8000: flags |= 4; break;  // exponential increase
    case 0x0000: flags |= 6; break;  // linear increase
    default: break;                  // linear decrease
    }
    if (adsr2 & 0x20) flags |= 8;
    BuildEnvelope((adsr1 >> 8) & 0x7F, (adsr1 >> 4) & 0xF, adsr1 & 0xF, (adsr2 >> 6) & 0x7F, adsr2 & 0x1F, flags, out);
}

// @func 0x006DBB38 AdsrToTimes
void AdsrToTimes(uint16_t adsr1, uint16_t adsr2, AdsrTimes* out) {
    constexpr float kMsToSeconds = 0.001f;
    const bool expAttack = (adsr1 & 0x8000) != 0;
    const uint32_t attackRate = (adsr1 >> 8) & 0x7F;
    const uint32_t decayRate = (adsr1 >> 4) & 0xF;
    const uint32_t sustainLevel = adsr1 & 0xF;
    const uint32_t sustainRate = (adsr2 >> 6) & 0x7F;
    const uint32_t sustainMode = adsr2 & 0xE000;  // 0x8000 increase, 0x4000 exponential
    auto curveOf = [](uint32_t mode) {
        return mode == 0x8000 ? kCurveExpUp : mode == 0xC000 ? kCurveExpDown : kCurveLinear;
    };
    out->attackCurve_4 = expAttack ? kCurveExpUp : kCurveLinear;
    out->attackSeconds_0 = (expAttack ? kExpUpMs[attackRate] : kLinearUpMs[attackRate]) * kMsToSeconds;
    out->decayCurve_C = kCurveExpDown;
    out->sustainCurve_1C = curveOf(adsr2);  // NOTE: looks at the whole register, not just the mode bits

    // Time of the sustain ramp for the sustain mode bits.
    auto sustainRamp = [&]() -> float {
        switch (sustainMode) {
        case 0xC000: return kExpDownMs[sustainRate] * kMsToSeconds;
        case 0x8000: return kExpUpMs[sustainRate] * kMsToSeconds;
        case 0x4000: return kLinearDownMs[sustainRate] * kMsToSeconds;
        case 0x0000: return kLinearUpMs[sustainRate] * kMsToSeconds;
        default: return 0.0f;
        }
    };
    const float level = float(sustainLevel + 1) * 0.0625f;

    if (sustainLevel >= 15) {  // no decay phase
        if (sustainMode == 0x8000 || sustainMode == 0) {
            out->decaySeconds_8 = 0.0f;
            out->sustainLevel_10 = out->sustainStart_14 = out->sustainSeconds_18 = 1.0f;
            out->sustainHeld_20 = 1;
        } else if (sustainRate >= 0x7F) {
            out->decaySeconds_8 = 0.0f;
            out->sustainHeld_20 = 1;
            out->sustainStart_14 = out->sustainSeconds_18 = 1.0f;
            out->sustainLevel_10 = level;
        } else {
            out->decaySeconds_8 = sustainRamp();
            out->decayCurve_C = curveOf(sustainMode);
            out->sustainLevel_10 = out->sustainStart_14 = out->sustainSeconds_18 = 0.0f;
            out->sustainHeld_20 = 0;
        }
    } else {
        out->decaySeconds_8 = kDecayMs[decayRate] * kMsToSeconds;
        out->sustainLevel_10 = level;
        if (sustainMode == 0x8000 || sustainMode == 0) {
            out->sustainStart_14 = 1.0f;
            out->sustainSeconds_18 = sustainRamp();
            out->sustainHeld_20 = 1;
        } else if (sustainRate >= 0x7F) {
            out->sustainStart_14 = level;
            out->sustainSeconds_18 = 1.0f;
            out->sustainHeld_20 = 1;
        } else {
            out->sustainStart_14 = 0.0f;
            out->sustainSeconds_18 = sustainRamp();
            out->sustainHeld_20 = 0;
        }
    }

    const bool expRelease = (adsr2 & 0x20) != 0;
    const uint32_t releaseIndex = (adsr2 & 0x1F) * 4;
    out->releaseCurve_28 = expRelease ? kCurveExpDown : kCurveLinear;
    out->releaseSeconds_24 = (expRelease ? kExpDownMs[releaseIndex] : kLinearDownMs[releaseIndex]) * kMsToSeconds;
}

}  // namespace snd::adsr

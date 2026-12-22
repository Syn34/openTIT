// PS2/PS3 SPU-style ADSR envelopes converted into the synth's segment envelopes.
#pragma once

#include <cstdint>

namespace snd::adsr {

// One envelope segment: ramp towards `target` over `seconds`; `shape` 0 = linear,
// -5 = exponential. Kinds: 1 attack into decay, 2 hold/continue, 4 release.
struct Segment {
    float target_0;
    float shape_4;
    float seconds_8;
    int32_t kind_C;
};
struct Envelope {
    int32_t count_0;      // always 4
    Segment segments_4[4];  // attack, decay, sustain, release
};
// Flags: bit 0 exponential attack; bits 1..2 sustain mode (0 linear down, 1 exponential
// down, 2 exponential up, 3 linear up); bit 3 exponential release.
void BuildEnvelope(int32_t attackRate, int32_t decayRate, int32_t sustainLevel, int32_t sustainRate,
                   int32_t releaseRate, uint32_t flags, Envelope* out);
// Same from the two packed SPU ADSR registers.
void BuildEnvelopeFromSpu(uint16_t adsr1, uint16_t adsr2, Envelope* out);

// ADSR registers expressed as times (seconds), levels and curve selectors, as streams keep
// them (the same layout as r16::SamplerEnvelope).
enum EnvelopeCurve : int32_t { kCurveLinear = 0, kCurveExpUp = 1, kCurveExpDown = 2 };
struct AdsrTimes {
    float attackSeconds_0;
    int32_t attackCurve_4;
    float decaySeconds_8;
    int32_t decayCurve_C;
    float sustainLevel_10;       // 0..1
    float sustainStart_14;       // level the sustain segment starts from
    float sustainSeconds_18;     // time of the sustain ramp (0 = held)
    int32_t sustainCurve_1C;
    uint8_t sustainHeld_20;      // the sustain segment is flat / reaches its end level
    uint8_t pad_21[3];
    float releaseSeconds_24;
    int32_t releaseCurve_28;
};
// Converts the two SPU ADSR registers into times and levels.
void AdsrToTimes(uint16_t adsr1, uint16_t adsr2, AdsrTimes* out);

}  // namespace snd::adsr

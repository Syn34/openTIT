// 989snd sound LFOs (src/common/lfo.cpp): each sound instance carries four LFO slots;
// running ones are linked into one global active list that the synth tick updates.
#pragma once

#include <cstdint>

namespace snd::hand { struct SoundInstance; }

namespace snd::lfo {

// One LFO slot (0x30 bytes, at instance +0x5C + i * 0x30).
struct LfoSlot {
    uint16_t waveform_0;    // 0 none, 1 cosine, 2 square, 3 triangle, 4 saw, 5 random
    uint8_t destination_2;  // 0 off, 1 volume, 2 pan, 3 pitch, 4 filter, 5 rate / 6 depth of LFO targetLfo_3
    uint8_t targetLfo_3;
    uint8_t flags_4;        // bit 0: inverted, bit 1: random start phase
    uint8_t state_5;        // bit 0: linked into the active list
    uint16_t depth_6;       // current depth (1024 = full)
    int32_t baseDepth_8;
    int32_t phase_C;        // 16.16, one cycle = 0x800
    int32_t rate_10;
    int32_t baseRate_14;
    int32_t field_18;
    int32_t field_1C;
    int32_t field_20;
    int32_t ownerHandle_24;
    hand::SoundInstance* owner_28;
    LfoSlot* next_2C;       // active-list link
};

extern LfoSlot* g_activeLfos;   // 0x00F8E30C
extern int32_t g_activeLfoCount; // 0x011D71B0

constexpr int kLfosPerInstance = 4;

// What one LFO step asks of its sound (flags_4: 1 pitch, 2 filter, 4 volume, 8 pan).
struct LfoOutput {
    uint32_t pad_0;
    uint32_t flags_4;
    uint32_t pad_8[2];
    float volume_10;   // 0..1 multiplier
    uint32_t pan_14;   // degrees
    uint32_t pad_18;
    int32_t pitch_1C;  // -7680..7680
    float filter_20;   // -1..1
};
extern int32_t g_lfoTickScale;    // 0x00F8E304 (2)
extern int32_t g_maxActiveLfos;   // 0x00F8E308 (10)

// Advances the slot's phase by one tick and works out its effect: the output for sound
// parameters, or a change of another LFO's rate or depth.
void StepLfo(LfoSlot* slot, LfoOutput* out);
// Starts (or, with destination 0, stops) the instance LFO described by an LFO grain record
// and links it into the active list. Non-zero when the active list is full.
int32_t StartLfo(hand::SoundInstance* instance, const uint8_t* record);

// Synth tick: steps every active LFO and applies it to its sound (and type-4 children).
void UpdateLfos();

// Unlinks a slot from the active list (if it is there).
void UnlinkLfo(LfoSlot* slot);
// Stops all four LFOs of an instance.
void StopInstanceLfos(hand::SoundInstance* instance);

// Random (sample & hold) waveform: picks a new value each time the phase (0..0x7FF)
// crosses into the other half. The first half holds a full-range value, the second a
// value in -0x7FFF..0. Returns the current value (field_18; field_1C tracks the half).
int32_t RandomWaveStep(LfoSlot* slot, int32_t phase);

}  // namespace snd::lfo

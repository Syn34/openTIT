// 989snd sound LFOs (src/common/lfo.cpp): each sound instance carries four LFO slots;
// running ones are linked into one global active list that the synth tick updates.
#pragma once

#include <cstdint>

namespace snd::hand { struct SoundInstance; }

namespace snd::lfo {

// One LFO slot (0x30 bytes, at instance +0x5C + i * 0x30).
struct LfoSlot {
    uint16_t waveform_0;
    uint8_t enabled_2;
    uint8_t target_3;
    uint8_t flags_4;
    uint8_t state_5;        // bit 0: linked into the active list
    uint16_t depth_6;
    int32_t field_8;
    int32_t phase_C;
    int32_t rate_10;
    int32_t field_14;
    int32_t field_18;
    int32_t field_1C;
    int32_t field_20;
    int32_t field_24;
    void* owner_28;
    LfoSlot* next_2C;       // active-list link
};

extern LfoSlot* g_activeLfos;   // 0x00F8E30C
extern int32_t g_activeLfoCount; // 0x011D71B0

constexpr int kLfosPerInstance = 4;

// Unlinks a slot from the active list (if it is there).
void UnlinkLfo(LfoSlot* slot);
// Stops all four LFOs of an instance.
void StopInstanceLfos(hand::SoundInstance* instance);

// Random (sample & hold) waveform: picks a new value each time the phase (0..0x7FF)
// crosses into the other half. The first half holds a full-range value, the second a
// value in -0x7FFF..0. Returns the current value (field_18; field_1C tracks the half).
int32_t RandomWaveStep(LfoSlot* slot, int32_t phase);

}  // namespace snd::lfo

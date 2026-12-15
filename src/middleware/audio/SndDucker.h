// Master volume duckers (valloc.cpp / api.cpp): up to 32 duckers that pull the master
// volume down while sounds of their source are playing, with attack and release ramps.
#pragma once

#include <cstdint>

namespace snd::hand { struct SoundInstance; }
namespace snd::grain { struct GrainListTag; }

namespace snd::duck {

constexpr int32_t kDuckerCount = 32;

// snd_SetMasterVolumeDucker request.
struct DuckerSettings {
    int32_t source_0;     // 0..30
    int32_t field_4;      // NOTE: copied to the ducker unchanged
    float amount_8;       // 0..1, fraction of the volume removed
    float attackTime_C;   // seconds, 0..10
    float releaseTime_10; // seconds, 0..10
};

// One ducker. Levels and times are 16.16 fixed point.
struct Ducker {
    int32_t id_0;
    int32_t source_4;
    int32_t field_8;
    int32_t amount_C;
    int32_t attackTime_10;
    int32_t attackStep_14;   // level change per tick while attacking
    int32_t releaseTime_18;
    int32_t releaseStep_1C;
    int32_t level_20;        // current level (1.0 when the ducker is (re)started)
    uint32_t flags_24;       // bit 0: release and remove
    Ducker* next_28;
    uint8_t pad_2C[0x3C - 0x2C];
};

extern Ducker g_duckers[kDuckerCount];  // NOTE: 0x011D7E60
extern Ducker* g_activeDuckers;         // NOTE: 0x00F8E6F8
// NOTE: 0x00F8E6FC, the synth tick divisor (240 / it = ticks per second unit); duckers
// are ignored until the synth sets it.
extern uint32_t g_duckerTickDivisor;

// Starts, updates (settings) or releases (null settings) ducker `id`, without checks.
void SetDucker(int32_t id, const DuckerSettings* settings);
// Public API: clamps out-of-range values (with a warning) and calls SetDucker.
void SetMasterVolumeDucker(int32_t id, const DuckerSettings* settings);

}  // namespace snd::duck

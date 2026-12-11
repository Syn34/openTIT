// Small 989snd helpers: the C library atanf used by the panning code, and the
// re-entrancy-guarded synth event callback.
#pragma once

#include <cstdint>

namespace snd::misc {

// atanf with the SN libm special cases (NaN/zero returned unchanged, infinities -> +-pi/2).
float ATan(float x);

// Event record handed to the game's synth callback.
struct SynthEvent {
    int32_t arg0;
    int32_t arg2;
    void* userData;
    int32_t arg1;
    int32_t arg3;
};
using SynthEventCallback = void (*)(SynthEvent* event);
extern SynthEventCallback g_synthEventCallback;  // synth state (0x00F8E958) +0x230
extern void* g_synthEventUserData;               // synth state +0x234

// Calls the installed event callback, unless no callback is set or a callback is already
// running (events raised from inside the callback are dropped).
void DispatchSynthEvent(int32_t arg0, int32_t arg1, int32_t arg2, int32_t arg3);

}  // namespace snd::misc

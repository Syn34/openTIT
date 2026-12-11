// Small 989snd helpers. See SndMisc.h.
#include "middleware/audio/SndMisc.h"

#include <cmath>

namespace snd::misc {

SynthEventCallback g_synthEventCallback = nullptr;
void* g_synthEventUserData = nullptr;

namespace {
bool g_inSynthEvent = false;  // 0x00F8EB9C
}  // namespace

// @func 0x007056F0 ATan
float ATan(float x) { return std::atan(x); }

// @func 0x006FAC2C DispatchSynthEvent
void DispatchSynthEvent(int32_t arg0, int32_t arg1, int32_t arg2, int32_t arg3) {
    if (!g_synthEventCallback || g_inSynthEvent) return;
    SynthEvent event{arg0, arg2, g_synthEventUserData, arg1, arg3};
    g_inSynthEvent = true;
    g_synthEventCallback(&event);
    g_inSynthEvent = false;
}

}  // namespace snd::misc

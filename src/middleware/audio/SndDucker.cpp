#include "middleware/audio/SndDucker.h"

#include <algorithm>

#include "middleware/audio/SndLog.h"
#include "middleware/audio/SndRound8.h"

namespace snd::duck {

Ducker g_duckers[kDuckerCount] = {};
Ducker* g_activeDuckers = nullptr;
uint32_t g_duckerTickDivisor = 0;

namespace {
int32_t ToFixed(float v) { return static_cast<int32_t>(v * 65536.0f); }
// Level change per tick that covers the ducked range in `timeFixed` seconds (at least 1).
int32_t StepFor(int32_t range, int32_t timeFixed, int32_t ticksPerUnit) {
    const int32_t ticks = std::max(1, (timeFixed * ticksPerUnit) >> 16);
    return std::max(1, range / ticks);
}
}  // namespace

// @func 0x006EAB78 SetDucker
void SetDucker(int32_t id, const DuckerSettings* settings) {
    if (id < 0 || id >= kDuckerCount) {
        ErrorPrintf("%s(%d) : Invalid parameter.\n", "src/common/valloc.cpp", 0x78B);
        return;
    }
    r8::ApiSynthLock();
    if (!settings) {
        // Release: the update fades it out and unlinks it.
        for (Ducker* d = g_activeDuckers; d; d = d->next_28) {
            if (d->id_0 == id) {
                d->flags_24 |= 1;
                break;
            }
        }
        r8::ApiSynthUnlock();
        return;
    }
    if (g_duckerTickDivisor == 0) {
        r8::ApiSynthUnlock();
        return;
    }
    if (settings->source_0 < 0 || settings->source_0 > 30) {
        ErrorPrintf("%s(%d) : Invalid parameter.\n", "src/common/valloc.cpp", 0x7B0);
        r8::ApiSynthUnlock();
        return;
    }
    Ducker* active = g_activeDuckers;
    while (active && active->id_0 != id) active = active->next_28;
    Ducker& d = g_duckers[id];
    if (!active) {
        d.next_28 = g_activeDuckers;
        g_activeDuckers = &d;
    }
    d.source_4 = settings->source_0;
    d.field_8 = settings->field_4;
    d.amount_C = ToFixed(std::clamp(settings->amount_8, 0.0f, 1.0f));
    d.attackTime_10 = ToFixed(std::clamp(settings->attackTime_C, 0.0f, 10.0f));
    d.releaseTime_18 = ToFixed(std::clamp(settings->releaseTime_10, 0.0f, 10.0f));
    d.flags_24 = 0;
    if (!active) d.level_20 = 0x10000;
    const int32_t ticksPerUnit = int32_t(240 / g_duckerTickDivisor);
    const int32_t range = 0x10000 - d.amount_C;
    d.attackStep_14 = StepFor(range, d.attackTime_10, ticksPerUnit);
    d.releaseStep_1C = StepFor(range, d.releaseTime_18, ticksPerUnit);
    r8::ApiSynthUnlock();
}

// @func 0x006D5590 SetMasterVolumeDucker
void SetMasterVolumeDucker(int32_t id, const DuckerSettings* settings) {
    if (id < 0 || id >= kDuckerCount) {
        ErrorPrintf("%s(%d) : Invalid parameter.\n", "src/common/api.cpp", 0xA04);
        return;
    }
    if (settings) {
        if (settings->amount_8 < 0.0f || settings->amount_8 > 1.0f)
            ErrorPrintf("snd_SetMasterVolumeDucker():  Invalid ducking amount -- the ducking amount will be clamped.\n");
        if (settings->attackTime_C < 0.0f || settings->attackTime_C > 10.0f)
            ErrorPrintf("snd_SetMasterVolumeDucker():  Invalid attack time -- the attack time will be clamped.\n");
        if (settings->releaseTime_10 < 0.0f || settings->releaseTime_10 > 10.0f)
            ErrorPrintf("snd_SetMasterVolumeDucker():  Invalid release time -- the release time will be clamped.\n");
    }
    SetDucker(id, settings);
}

}  // namespace snd::duck

#include "middleware/audio/SndDucker.h"

#include <algorithm>

#include "middleware/audio/SndLog.h"
#include "middleware/audio/SndRound8.h"
#include "middleware/audio/SndHandles.h"
#include "middleware/audio/SndVoices.h"

namespace snd::duck {

Ducker g_duckers[kDuckerCount] = {};
Ducker* g_activeDuckers = nullptr;
uint32_t g_duckerTickDivisor = 0;
float g_groupDuckLevels[kDuckerCount] = {1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1,
                                         1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1};
int32_t g_groupNonDuckingCounts[kDuckerCount] = {};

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

// @func 0x006EBCF0 UpdateDuckers
void UpdateDuckers() {
    constexpr int32_t kOne = 0x10000;
    float levels[kDuckerCount];
    std::fill(levels, levels + kDuckerCount, 1.0f);

    Ducker* d = g_activeDuckers;
    while (d) {
        Ducker* const next = d->next_28;
        const bool releasing = (d->flags_24 & 1) != 0;
        const int32_t source = d->source_4;
        const bool sourcePlaying =
            hand::g_groupActiveCounts[source] > g_groupNonDuckingCounts[source];
        if (!releasing && sourcePlaying) {
            if (d->level_20 > d->amount_C)
                d->level_20 = std::max(d->level_20 - d->attackStep_14, d->amount_C);
            else if (d->level_20 < d->amount_C)
                d->level_20 = std::min(d->level_20 + d->releaseStep_1C, d->amount_C);
        } else if (d->level_20 < kOne) {
            d->level_20 += d->releaseStep_1C;
            if (d->level_20 > kOne || d->level_20 < 0) d->level_20 = kOne;
        }
        const float level = float(d->level_20) * (1.0f / 65536.0f);
        for (int32_t g = 0; g < kDuckerCount; ++g)
            if ((uint32_t(d->field_8) & (1u << g)) && level < levels[g]) levels[g] = level;
        if (releasing && d->level_20 == kOne) {
            // Unlink the finished ducker.
            if (g_activeDuckers == d) {
                g_activeDuckers = next;
            } else {
                for (Ducker* p = g_activeDuckers; p->next_28; p = p->next_28) {
                    if (p->next_28 == d) {
                        p->next_28 = next;
                        break;
                    }
                }
            }
        }
        d = next;
    }

    for (int32_t g = 0; g < kDuckerCount; ++g) {
        if (levels[g] != g_groupDuckLevels[g]) voice::g_groupVolumeDirty |= 1u << g;
        g_groupDuckLevels[g] = levels[g];
    }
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

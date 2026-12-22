// NavPower tune validation: every tune struct passed in through the API is clamped to
// sane limits (scaled by the context's world unit), with a warning for each fixed value.
#pragma once

#include <cstdint>

#include "middleware/navpower/NavReplaySpecs.h"
#include "middleware/navpower/NavUtil.h"

#include "middleware/navpower/NavSpace.h"
namespace navpower::api { using navpower::Space; }

namespace navpower::tune {

using replay::NavigatorTune;
using replay::RadiusData;

// Global upper limits. NOTE: these live in two NavPower settings blocks (0x011AEC18 +4 and
// 0x011AED78 +0x30); their static initialisers leave them at the largest float.
struct Limits {
    float maxDistance = 3.4e38f;  // 0x011AEC18 +0x04
    float maxBulk = 3.4e38f;      // 0x011AED78 +0x30
};
extern Limits g_limits;

// Clamps `value` to [min, max]; warns (naming the tune field) when it had to change it.
float ClampTuneValue(float value, float min, float max, const char* name);
// ClampTuneValue on each component of `v` (the same name in every report).
small::Vec3 ClampTuneVector(const small::Vec3& v, float min, float max, const char* name);
// Bulk must be in [0.001, maxBulk]. `name` defaults to "bulk".
float ValidateBulk(float bulk, const char* name);
// Fills defaults (negative = unset) and clamps; writes the result to `out` (may alias `in`).
RadiusData* ValidateRadiusData(RadiusData* out, const RadiusData* in);
void ValidateNavigatorTune(NavigatorTune* tune);

using replay::MoverTune;

// Mover settings block used by the validator (0x011AE230), with the values its static
// initialiser gives it; nothing changes them later.
struct MoverLimits {
    float maxPenalty = 3.4028235e38f;     // +0x00
    float initialAgentTimer = -3.4028235e38f;  // +0x04: a new agent's timer (Mover +0x2C8)
    bool forceNoClientMotion = false;  // +0xDC
};
extern MoverLimits g_moverLimits;

void ValidateMoverTune(MoverTune* tune);

}  // namespace navpower::tune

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
// 0x011AED78 +0x30); their writers are not ported yet, so they default to "no limit".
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

// Mover settings block used by the validator. NOTE: lives at 0x011AE230; writers not ported.
struct MoverLimits {
    float maxPenalty = 3.4e38f;     // +0x00
    float initialAgentTimer = 0;    // +0x04: a new agent's timer (Mover +0x2C8)
    bool forceNoClientMotion = false;  // +0xDC
};
extern MoverLimits g_moverLimits;

void ValidateMoverTune(MoverTune* tune);

// Navigator as far as tune handling needs it.
struct NavigatorSim {
    uint8_t pad_0[0x28];
    float radius_28;
    float halfCushion_2C;
    float halfCushion_30;
    float bulk_34;
    uint8_t pad_38[8];
    uint32_t repulsorBlockageFlags_40;
    uint32_t repulsorIdentityFlags_44;
    float detectionRadius_48;
};
struct Navigator {
    uint8_t pad_0[0x8];
    api::Space* space_8 = nullptr;
    uint32_t replayId_C;
    char* debugName_10 = nullptr;  // heap copy of the client's debug name
    uint8_t pad_14[0x2C - 0x14];
    small::Vec3 pos_2C{};          // position in its space
    uint8_t pad_38[0x5C - 0x38];
    NavigatorTune tune_5C;
    uint8_t pad_A5[0xA8 - 0x5C - sizeof(NavigatorTune)];
    NavigatorSim* sim_A8;
    uint8_t pad_AC[4];
    util::VersionedValue planLayer_B0;

    void SetTune(const NavigatorTune* tune);
    // Locked API entry: keeps a copy of `name` and logs the call for replay.
    void SetDebugName(const char* name);
    // Locked API entry: world position of the navigator.
    small::Vec3 GetPos() const;
};

// Locked API entry: logs the call for replay, then applies the tune.
void NavigatorSetTune(Navigator* navigator, const NavigatorTune* tune);
// Locked API entry: drops the navigator's cached path data by re-issuing its ids.
void NavigatorClearCachedData(Navigator* navigator);

}  // namespace navpower::tune

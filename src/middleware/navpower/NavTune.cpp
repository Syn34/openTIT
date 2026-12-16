// NavPower tune validation. See NavTune.h.
#include "middleware/navpower/NavTune.h"

#include <cstring>

#include "middleware/navpower/NavAsync.h"
#include "middleware/navpower/NavLocked.h"
#include "middleware/navpower/NavRound18.h"
#include "middleware/navpower/NavRound8.h"
#include "middleware/navpower/NavSmall2.h"

namespace navpower::tune {

Limits g_limits;
MoverLimits g_moverLimits;

namespace {
float WorldUnit() { return small2::GetCurrentContextValue(); }
}  // namespace

// @func 0x0067AC38 ClampTuneValue
float ClampTuneValue(float value, float min, float max, const char* name) {
    if (value < min) {
        async::ReportError("%s's value of %1.2f is below the minimum value of %1.2f.  Modifying %s.\n", name,
                           static_cast<double>(value), static_cast<double>(min), name);
        return min;
    }
    if (value > max) {
        async::ReportError("%s's value of %1.2f is above the maximum value of %1.2f.  Modifying %s.\n", name,
                           static_cast<double>(value), static_cast<double>(max), name);
        return max;
    }
    return value;
}

// @func 0x0067ACFC ClampTuneVector
small::Vec3 ClampTuneVector(const small::Vec3& v, float min, float max, const char* name) {
    return {ClampTuneValue(v.x, min, max, name), ClampTuneValue(v.y, min, max, name),
            ClampTuneValue(v.z, min, max, name)};
}

// @func 0x006CB8D0 ValidateBulk
float ValidateBulk(float bulk, const char* name) {
    return ClampTuneValue(bulk, 0.001f, g_limits.maxBulk, name ? name : "bulk");
}

// @func 0x006CB790 ValidateRadiusData
RadiusData* ValidateRadiusData(RadiusData* out, const RadiusData* in) {
    const float unit = WorldUnit();
    const float defaultRadius = unit * 0.25f;
    std::memmove(out, in, sizeof(RadiusData));
    if (out->radius < 0.0f) out->radius = defaultRadius;
    if (out->outerCushion < 0.0f) out->outerCushion = defaultRadius / 5.0f;
    if (out->innerCushion < 0.0f) out->innerCushion = defaultRadius / 5.0f;

    out->radius = ClampTuneValue(out->radius, WorldUnit() * 0.01f, WorldUnit() * 10000.0f, "RadiusData.m_radius");
    const float lo = out->radius * 0.001f;
    const float hi = out->radius * 1000.0f;
    out->outerCushion = ClampTuneValue(out->outerCushion, lo, hi, "RadiusData.m_outerCushion");
    out->innerCushion = ClampTuneValue(out->innerCushion, lo, hi, "RadiusData.m_innerCushion");
    return out;
}

// @func 0x006C306C ValidateNavigatorTune
void ValidateNavigatorTune(NavigatorTune* tune) {
    tune->bulk = ValidateBulk(tune->bulk, "navigatorBulk");
    if (tune->radius < 0.0f) tune->radius = WorldUnit() * 0.25f;
    tune->radiusCushion =
        ClampTuneValue(tune->radiusCushion, 0.0f, g_limits.maxDistance, "NavigatorTune::m_radiusCushion");
    tune->detectionRadius = ClampTuneValue(tune->detectionRadius, WorldUnit() * 0.01f, g_limits.maxDistance,
                                           "NavigatorTune::DetectionCylinderTune::m_radius");
    tune->detectionHeight = ClampTuneValue(tune->detectionHeight, WorldUnit() * 0.01f, g_limits.maxDistance,
                                           "NavigatorTune::DetectionCylinderTune::m_height");
}

// @func 0x00687EC0 ValidateMoverTune
void ValidateMoverTune(MoverTune* t) {
    t->surfaceOrientThreshold_E8 =
        ClampTuneValue(t->surfaceOrientThreshold_E8, 0.0f, 60.0f, "SurfaceOrientTune::m_surfaceOrientThreshold");
    t->surfaceOrientSlerpTime_F0 =
        ClampTuneValue(t->surfaceOrientSlerpTime_F0, 0.0f, 5.0f, "SurfaceOrientTune::m_surfaceOrientSlerpTime");
    RadiusData radius;
    ValidateRadiusData(&radius, &t->radius_8);
    t->radius_8 = radius;
    t->bulk_14 = ValidateBulk(t->bulk_14, "MoverTune::bulk");
    t->repulsorType_20 = r8::ClampRepulsorType(t->repulsorType_20);

    const float minAcc = WorldUnit() * 0.001f;
    const float maxAcc = WorldUnit() * 1000.0f;
    t->pathAcc_2C = ClampTuneValue(t->pathAcc_2C, minAcc, maxAcc, "MoverTune::m_pathAcc");
    t->cruiseAcc_18 = ClampTuneValue(t->cruiseAcc_18, minAcc, maxAcc, "MoverTune::m_cruiseAcc");
    t->startStopAcc_1C = ClampTuneValue(t->startStopAcc_1C, minAcc, maxAcc, "MoverTune::m_startStopAcc");
    t->flockAcc_24 = ClampTuneValue(t->flockAcc_24, 0.0f, maxAcc, "MoverTune::m_flockAcc");
    t->cautionSpeedX_30 = ClampTuneValue(t->cautionSpeedX_30, 0.01f, 1.0f, "MoverTune::m_cautionSpeedX");
    t->tightTurnDegrees_34 = ClampTuneValue(t->tightTurnDegrees_34, 5.0f, 180.0f, "MoverTune::m_tightTurnDegrees");
    t->pathSharingPenalty_40 =
        ClampTuneValue(t->pathSharingPenalty_40, 0.0f, g_moverLimits.maxPenalty, "MoverTune.m_pathSharingPenalty");
    t->maxPathSharingPenalty_44 = ClampTuneValue(t->maxPathSharingPenalty_44, 0.0f, g_moverLimits.maxPenalty,
                                                 "MoverTune.m_maxPathSharingPenalty");

    // The start/stop acceleration must be at least 25% of each of the other accelerations.
    const struct { const char* name; float value; } others[] = {
        {"pathAcc", t->pathAcc_2C}, {"cruiseAcc", t->cruiseAcc_18}, {"flockAcc", t->flockAcc_24}};
    for (const auto& other : others) {
        const float minimum = other.value * 0.25f;
        if (t->startStopAcc_1C >= minimum) continue;
        async::ReportError("m_startStopAcc (%.0f) is less than %.0f percent of %s (%.0f) and will be increased to %.0f\n",
                           static_cast<double>(t->startStopAcc_1C), 25.0, other.name,
                           static_cast<double>(other.value), static_cast<double>(minimum));
        t->startStopAcc_1C = minimum;
    }

    t->arcFraction_8C = ClampTuneValue(t->arcFraction_8C, 0.0f, 1.0f, "m_arcFraction");
    t->turnBeforeJumpAngle_90 = ClampTuneValue(t->turnBeforeJumpAngle_90, 0.0f, 180.0f, "m_turnBeforeJumpAngle");
    t->probeInterval_A4 = ClampTuneValue(t->probeInterval_A4, 0.01f, 1.0f, "m_probeInterval");
    if (t->accelAngle_D0 != 0.0f) t->accelAngle_D0 = ClampTuneValue(t->accelAngle_D0, 15.0f, 180.0f, "m_accelAngle");
    t->slideSpinThreshold_D4 =
        ClampTuneValue(t->slideSpinThreshold_D4, 0.0f, g_moverLimits.maxPenalty, "m_slideSpinThreshold");
    t->sidestepFraction_F4 = ClampTuneValue(t->sidestepFraction_F4, 0.0f, 1.0f, "MoverTune::m_sidestepFraction");
    t->backpedalFraction_38 = ClampTuneValue(t->backpedalFraction_38, 0.0f, 2.0f, "MoverTune::m_backpedalFraction");
    t->preferredTurningRadius_B8 = ClampTuneValue(t->preferredTurningRadius_B8, 0.0f, WorldUnit() * 1000.0f,
                                                  "GoalTune::m_preferredTurningRadius");
    if (g_moverLimits.forceNoClientMotion) t->clientMotion_FC = false;
}

// @func 0x006C3158 Navigator::SetTune
void Navigator::SetTune(const NavigatorTune* tune) {
    const float oldDetectionRadius = tune_5C.detectionRadius;
    const uint32_t oldPlanLayer = tune_5C.planLayer;
    std::memcpy(&tune_5C, tune, 0x49);
    ValidateNavigatorTune(&tune_5C);

    if (sim_A8) {
        sim_A8->repulsorBlockageFlags_40 = tune_5C.repulsorBlockageFlags;
        sim_A8->radius_28 = tune_5C.radius;
        sim_A8->repulsorIdentityFlags_44 = tune_5C.repulsorIdentityFlags;
        sim_A8->halfCushion_2C = sim_A8->halfCushion_30 = tune_5C.radiusCushion * 0.5f;
        sim_A8->bulk_34 = tune_5C.bulk;
    }
    if (tune_5C.planLayer != oldPlanLayer) planLayer_B0.Set(static_cast<int32_t>(tune_5C.planLayer));
    if (sim_A8 && tune_5C.detectionRadius != oldDetectionRadius)
        sim_A8->detectionRadius_48 = tune_5C.detectionRadius;
}

// @func 0x006C1A98 NavigatorSetTune
void NavigatorSetTune(Navigator* navigator, const NavigatorTune* tune) {
    api::NavLock lock;
    replay::LogNavigatorSetTune(navigator->replayId_C, tune);
    navigator->SetTune(tune);
}

// @func 0x006C14E4 NavigatorClearCachedData
void NavigatorClearCachedData(Navigator* navigator) {
    api::NavLock lock;
    replay::LogNavigatorClearCachedData(navigator->replayId_C);
    // NOTE: the navigator's id block (+0xB0) is the one IdOwner::AssignIds renews.
    reinterpret_cast<r8::IdOwner*>(navigator)->AssignIds();
}

}  // namespace navpower::tune

namespace navpower::tune {

// @func 0x006C1B94 Navigator::GetPos
small::Vec3 Navigator::GetPos() const {
    api::NavLock lock;
    return small3::TransformPoint(space_8->toWorld_3C, pos_2C);
}

// @func 0x006C1078 Navigator::SetDebugName
void Navigator::SetDebugName(const char* name) {
    api::NavLock lock;
    r18::AssignHeapString(&debugName_10, name);
    replay::LogNavigatorSetDebugName(replayId_C, name);
}

}  // namespace navpower::tune

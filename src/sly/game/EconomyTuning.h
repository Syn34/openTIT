// openTIT - Tuning variables of the economy / collectible module and its neighbours
// (subtitles, memory debug display, loading screen hints) that share one translation
// unit with the wind code (0x004A8xxx-0x004AFD54).
#pragma once

#include "ape/math/ApeMath.h"
#include "ape/memory/ApeTArray.h"
#include "ape/tuning/ApeTuning.h"

#include <cstdint>

namespace sly {

extern ape::TuningFloat g_economyLowChanceHealthSpawns;     // Game.Economy.LowThreshold.ChanceHealthSpawns
extern ape::TuningFloat g_economyHighChanceHealthSpawns;    // Game.Economy.HighThreshold.ChanceHealthSpawns
extern ape::TuningFloat g_economyHealthThreshold;
extern ape::TuningFloat g_economyHealthSpawnDelayTimeMax;
// Game.Economy.ThrowCollectible.*
extern ape::TuningVec3 g_throwFromSpawnerOffset;           // value at 0x010C1F00
extern ape::TuningFloat g_throwMaxNoSpawnDist;
extern ape::TuningFloat g_throwSpawnRangeDistInit;
extern ape::TuningFloat g_throwSpawnRangeDistMin;
extern ape::TuningFloat g_throwSpawnRangeDistMax;
extern ape::TuningFloat g_throwDeltaRangeDist;
extern ape::TuningFloat g_throwSpawnDelayTimeMin;
extern ape::TuningFloat g_throwSpawnDelayTimeMax;
extern ape::TuningFloat g_throwOverShootOffset;
extern ape::TuningFloat g_throwSpawnNoCollectTime;
extern ape::TuningFloat g_throwDeltaRangeAngle;
extern ape::TuningInt g_throwMaxSpawnAttempts;
extern ape::TuningVec3 g_throwSpawnRandAngVel;
extern ape::TuningVec3 g_throwSpawnRandAngInstVel;
extern ape::TuningFloat g_throwPlayerPosAdjustFactor;
extern ape::TuningFloat g_throwGlobalGravityScalar;
extern ape::TuningFloat g_throwCoinIncreasePercent;
extern ape::TuningFloat g_throwBoltIncreasePercent;        // value at 0x010C2478

extern ape::TuningBool g_debugDisplayMemory;
extern ape::TuningBool g_debugDisplayMemoryRsxMain;
extern ape::TuningBool g_debugMemoryDumpToFile;
extern ape::TuningFloat g_subtitleDisplayRate;
extern ape::TuningFloat g_subtitleDisplayRateFudgeFactor;
extern ape::TuningInt g_subtitleMaxLines;
extern ape::TuningFloat g_subtitleExtraTime;
extern ape::TuningVec3 g_debugDisplayTrackScrollVel;
extern ape::TuningBool g_debugDisplayLineOfSite;
extern ape::TuningInt g_debugDisplayCalcArc;
extern ape::TuningInt g_loadingScreenNumText;
extern ape::TuningString g_loadingScreenTextPrefix;

// Other globals of the unit; NOTE: purpose unknown.
extern uint32_t g_economyUnknown26B8[3];
extern float g_economyUnknown1AA0;
extern uint32_t g_economyUnknown1B84;

class WorldObject;
namespace entity { class EntityDef; }

// One collectible waiting to be spawned (0x80 bytes on the console), queued
// by ThrowCollectibles and consumed by the economy timers (0x004AE498).
struct CollectibleSpawnRequest {
    ape::Matrix34 frame{};               // +0x00 spawn frame (the spawner's attach point)
    ape::Vec3 angularVelocity{};         // +0x40 random spin (physical collectibles only)
    ape::Vec3 launchVelocity{};          // +0x50 ballistic launch towards the landing point
    entity::EntityDef* def = nullptr;    // +0x60 what to spawn
    uint32_t collisionGroup = 0;         // +0x64 the spawner's collision group
    WorldObject* spawner = nullptr;      // +0x68
    float delay = 0.0f;                  // +0x6C seconds before it appears
    bool flag70 = false;                 // +0x70 ThrowCollectibleParams flag2E || flag2F
};
// The queued requests (16 reserved; 0x010C2480).
extern ape::ApeTArray<CollectibleSpawnRequest> g_collectibleSpawnRequests;

} // namespace sly

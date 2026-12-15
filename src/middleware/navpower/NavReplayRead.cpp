// Replay playback: spec structs read back from a replay stream.
#include "middleware/navpower/NavReplayRead.h"

namespace navpower::replay {

// @func 0x00639120 ReadTriangle
// NOTE: the work item also covers the following TU static initialiser (0x0063922C).
void ReadTriangle(RecordReader& r, Triangle& tri) {
    r.BeginStruct("Triangle");
    r.ReadVec3("m_v0", &tri.v0);
    r.ReadVec3("m_v1", &tri.v1);
    r.ReadVec3("m_v2", &tri.v2);
    r.EndStruct();
}

// @func 0x00638C5C ReadObstacleData
void ReadObstacleData(RecordReader& r, ObstacleData& data) {
    r.BeginStruct("obstacle_data");
    r.ReadU32("affectedLayers", &data.affectedLayers, 1);
    r.ReadFloat("penalty", &data.penalty);
    r.ReadU32("blockageFlags", &data.blockageFlags, 1);
    r.ReadU64("userData", &data.userData, 1);
    r.EndStruct();
}

// @func 0x00638DA4 ReadPathSpec
void ReadPathSpec(RecordReader& r, PathSpec& spec) {
    r.BeginStruct("PathSpec");
    int32_t obstacleMode = 0;
    r.ReadInt("m_obstacleMode", &obstacleMode);
    spec.obstacleMode = obstacleMode;
    r.ReadU32("m_obstacleBlockageFlags", &spec.obstacleBlockageFlags, 1);
    r.ReadU32("m_areaUsageFlags", &spec.areaUsageFlags, 1);
    r.ReadU32("m_linkUsageFlags", &spec.linkUsageFlags, 1);
    r.ReadBool("m_usePathSharingPenalty", &spec.usePathSharingPenalty);
    r.ReadFloat("m_pathSharingPenalty", &spec.pathSharingPenalty);
    r.ReadFloat("m_maxPathSharingPenalty", &spec.maxPathSharingPenalty);
    r.ReadFloat("m_maxSearchDist", &spec.maxSearchDist);
    r.EndStruct();
}

// @func 0x00638FC0 ReadPathCreationOptions
// The flags are stored as ints in the stream.
void ReadPathCreationOptions(RecordReader& r, PathCreationOptions& options) {
    r.BeginStruct("PathCreationOptions");
    auto readFlag = [&r](const char* name, bool& flag) {
        int32_t value = 0;
        r.ReadInt(name, &value);
        flag = value != 0;
    };
    readFlag("m_performInitialNavProbe", options.performInitialNavProbe);
    readFlag("m_performAdditionalSmoothing", options.performAdditionalSmoothing);
    readFlag("m_forceFirstPosOntoNavGraph", options.forceFirstPosOntoNavGraph);
    r.EndStruct();
}

// @func 0x0063DAA8 ReadLinkData
void ReadLinkData(RecordReader& r, LinkData& data) {
    r.BeginStruct("link_data");
    r.ReadU32("layerMask", &data.layerMask, 1);
    uint32_t type = 0;
    r.ReadU32("type", &type, 0);
    data.type = type;
    r.ReadBool("bidirectional", &data.bidirectional);
    r.ReadU32("linkUsageFlags", &data.linkUsageFlags, 1);
    r.ReadFloat("penaltyMult", &data.penaltyMult);
    r.ReadFloat("maxSnapDist", &data.maxSnapDist);
    r.ReadFloat("mayUseDist", &data.mayUseDist);
    r.ReadFloat("mustUseDist", &data.mustUseDist);
    r.ReadBool("stopToUseLink", &data.stopToUseLink);
    r.ReadU64("userData", &data.userData, 1);
    r.BeginStruct("link_flow_tune");
    r.ReadU32("maxSimultaneous", &data.flowTune.maxSimultaneous, 0);
    r.EndStruct();
    r.EndStruct();
}

// @func 0x0067D5D4 ReadAsyncSimSpec
void ReadAsyncSimSpec(RecordReader& r, AsyncSimSpec& spec) {
    r.BeginStruct("AsyncSimSpec");
    r.ReadBool("m_applyThreadPriority", &spec.applyThreadPriority);
    r.ReadInt("m_threadPriority", &spec.threadPriority);
    r.ReadInt("m_xbox360Processor", &spec.xbox360Processor);
    r.EndStruct();
}

// @func 0x006C5358 ReadRadiusData
void ReadRadiusData(RecordReader& r, RadiusData& data) {
    r.BeginStruct("RadiusData");
    r.ReadFloat("m_radius", &data.radius);
    r.ReadFloat("m_outerCushion", &data.outerCushion);
    r.ReadFloat("m_innerCushion", &data.innerCushion);
    r.EndStruct();
}

// @func 0x006B1358 ReadGotoPosSpec
// NOTE: the work item also covers the following TU static initialiser (0x006B14F8).
bool ReadGotoPosSpec(RecordReader& r, GotoPosSpec& spec) {
    r.BeginStruct("GotoPosSpec");
    r.ReadFloat("m_allowedToStopDist", &spec.allowedToStopDist);
    r.ReadFloat("m_desiredStopDist", &spec.desiredStopDist);
    r.ReadBool("m_stopAtGoal", &spec.stopAtGoal);
    r.ReadBool("m_pushThroughCrowdAtGoal", &spec.pushThroughCrowdAtGoal);
    r.ReadBool("m_orientAtGoalEnable", &spec.orientAtGoalEnable);
    r.ReadVec3("m_orientAtGoalDir", &spec.orientAtGoalDir);
    r.EndStruct();
    return true;
}

// @func 0x006B2B94 ReadMoverTune
void ReadMoverTune(RecordReader& r, MoverTune& t) {
    r.BeginStruct("MoverTune");
    r.ReadFloat("m_speed", &t.speed_0);
    r.ReadFloat("m_maxSpeedFraction", &t.maxSpeedFraction_4);
    ReadRadiusData(r, t.radius_8);
    r.ReadFloat("m_bulk", &t.bulk_14);
    r.ReadFloat("m_cruiseAcc", &t.cruiseAcc_18);
    r.ReadFloat("m_startStopAcc", &t.startStopAcc_1C);
    r.ReadInt("m_repulsorType", &t.repulsorType_20);
    r.ReadFloat("m_flockAcc", &t.flockAcc_24);
    r.ReadFloat("m_maxFlockAccDist", &t.maxFlockAccDist_28);
    r.ReadFloat("m_pathAcc", &t.pathAcc_2C);

    r.BeginStruct("CautionTune");
    r.ReadFloat("m_speedX", &t.cautionSpeedX_30);
    r.ReadFloat("m_tightTurnDegrees", &t.tightTurnDegrees_34);
    r.EndStruct();

    r.ReadFloat("m_backpedalFraction", &t.backpedalFraction_38);
    r.ReadU32("m_planLayer", &t.planLayer_3C, 0);
    r.ReadFloat("m_pathSharingPenalty", &t.pathSharingPenalty_40);
    r.ReadFloat("m_maxPathSharingPenalty", &t.maxPathSharingPenalty_44);
    r.ReadInt("m_obstacleMode", &t.obstacleMode_48);
    r.ReadU32("m_obstacleBlockageFlags", &t.obstacleBlockageFlags_4C, 0);

    r.BeginStruct("AutoObstacleTune");
    r.ReadBool("m_autoCreateObstacle", &t.autoCreateObstacle_50);
    r.ReadFloat("m_delay", &t.autoObstacleDelay_54);
    ReadObstacleData(r, t.obstacle_58);
    r.EndStruct();

    r.ReadU32("m_repulsorBlockageFlags", &t.repulsorBlockageFlags_78, 0);
    r.ReadU32("m_repulsorIdentityFlags", &t.repulsorIdentityFlags_7C, 0);
    r.ReadU32("m_linkUsageFlags", &t.linkUsageFlags_80, 0);
    ReadPathCreationOptions(r, t.pathCreation_84);

    r.BeginStruct("JumperTune");
    r.ReadFloat("m_speed", &t.jumpSpeed_88);
    r.ReadFloat("m_arcFraction", &t.arcFraction_8C);
    r.ReadFloat("m_turnBeforeJumpAngle", &t.turnBeforeJumpAngle_90);
    r.ReadBool("m_keepSpeedWhenSwapToDefault", &t.keepSpeedWhenSwapToDefault_94);
    r.ReadBool("m_onlyJumpToEndPoint", &t.onlyJumpToEndPoint_95);
    r.EndStruct();

    r.BeginStruct("PuppetTune");
    r.ReadBool("m_exitPuppetInObstacles", &t.exitPuppetInObstacles_98);
    r.ReadU32("m_repulsionConstraintMode", &t.repulsionConstraintMode_9C, 0);
    r.EndStruct();

    r.BeginStruct("ProberTune");
    r.ReadBool("m_probeForGround", &t.probeForGround_A0);
    r.ReadFloat("m_probeInterval", &t.probeInterval_A4);
    r.EndStruct();

    r.ReadBool("m_allowDetour", &t.allowDetour_B0);

    r.BeginStruct("GoalTune");
    r.ReadBool("m_useCircularApproach", &t.useCircularApproach_B4);
    r.ReadFloat("m_preferredTurningRadius", &t.preferredTurningRadius_B8);
    r.EndStruct();

    r.BeginStruct("IdleTune");
    r.ReadFloat("m_tetherDist", &t.tetherDist_BC);
    r.ReadFloat("m_returnDelay", &t.returnDelay_C0);
    r.EndStruct();

    r.BeginStruct("TurnInPlaceTune");
    r.ReadFloat("m_whenMovingAngle", &t.whenMovingAngle_C4);
    r.ReadFloat("m_whenStoppedAngle", &t.whenStoppedAngle_C8);
    r.ReadFloat("m_speed", &t.turnSpeed_CC);
    r.ReadFloat("m_accelAngle", &t.accelAngle_D0);
    r.ReadFloat("m_slideSpinThreshold", &t.slideSpinThreshold_D4);
    r.ReadBool("m_enableUTurn", &t.enableUTurn_D8);
    r.EndStruct();

    r.BeginStruct("RepulsionAccelerationTune");
    r.ReadFloat("m_initialAcc", &t.initialAcc_DC);
    r.ReadFloat("m_outerCushionAcc", &t.outerCushionAcc_E0);
    r.ReadFloat("m_innerCushionAcc", &t.innerCushionAcc_E4);
    r.EndStruct();

    r.BeginStruct("SurfaceOrientTune");
    r.ReadFloat("m_surfaceOrientThreshold", &t.surfaceOrientThreshold_E8);
    r.ReadBool("m_alwaysVerticalOnAutoGen", &t.alwaysVerticalOnAutoGen_EC);
    r.ReadFloat("m_surfaceOrientSlerpTime", &t.surfaceOrientSlerpTime_F0);
    r.EndStruct();

    r.ReadFloat("m_sidestepFraction", &t.sidestepFraction_F4);
    r.ReadU32("m_areaUsageFlags", &t.areaUsageFlags_F8, 0);
    r.ReadBool("m_clientMotion", &t.clientMotion_FC);

    FollowerTune& f = t.follower_100;
    r.BeginStruct("FollowerTune");
    r.BeginStruct("Circulate");
    r.ReadBool("m_enable", &f.circulateEnable);
    r.ReadFloat("m_minTime", &f.circulateMinTime);
    r.ReadFloat("m_maxTime", &f.circulateMaxTime);
    r.EndStruct();
    r.ReadFloat("m_startupSlowness", &f.startupSlowness);
    r.ReadFloat("m_startupBulk", &f.startupBulk);
    r.ReadFloat("m_packingPadding", &f.packingPadding);
    r.EndStruct();

    r.ReadBool("m_ignoreUpsideDownMovers", &t.ignoreUpsideDownMovers_118);
    r.EndStruct();
}

// @func 0x006C5A98 ReadNavigatorTune
void ReadNavigatorTune(RecordReader& r, NavigatorTune& t) {
    r.BeginStruct("NavigatorTune");
    r.ReadFloat("m_radius", &t.radius);
    r.ReadFloat("m_radiusCushion", &t.radiusCushion);
    r.ReadU32("m_planLayer", &t.planLayer, 0);
    ReadPathSpec(r, t.pathSpec);
    r.ReadFloat("m_bulk", &t.bulk);
    r.ReadU32("m_repulsorBlockageFlags", &t.repulsorBlockageFlags, 0);
    r.ReadU32("m_repulsorIdentityFlags", &t.repulsorIdentityFlags, 0);
    r.BeginStruct("DetectionCylinderTune");
    r.ReadFloat("m_radius", &t.detectionRadius);
    r.ReadFloat("m_height", &t.detectionHeight);
    r.EndStruct();
    r.ReadBool("m_ignoreUpsideDownNeighbors", &t.ignoreUpsideDownNeighbors);
    r.EndStruct();
}

}  // namespace navpower::replay

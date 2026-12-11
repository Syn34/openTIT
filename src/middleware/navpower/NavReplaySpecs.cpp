// Replay serializers for NavPower spec/tune structs.
#include "middleware/navpower/NavReplaySpecs.h"

#include <string>

namespace navpower::replay {

// @func 0x006B1108 WriteMoveInDirectionSpec
void WriteMoveInDirectionSpec(RecordWriter& w, const MoveInDirectionSpec& spec) {
    w.BeginStruct("MoveInDirectionSpec");
    w.WriteBool("m_stopWhenBlocked", spec.stopWhenBlocked);
    w.WriteBool("m_blockedIgnoresCushions", spec.blockedIgnoresCushions);
    w.WriteBool("m_pushableByConstraintSolver", spec.pushableByConstraintSolver);
    w.EndStruct();
}

// @func 0x006B1208 WriteFollowMoverSpec
void WriteFollowMoverSpec(RecordWriter& w, const FollowMoverSpec& spec) {
    w.BeginStruct("FollowMoverSpec");
    w.WriteU32("m_formation", spec.formation, 0);
    w.WriteFloat("m_followDistance", spec.followDistance);
    w.WriteFloat("m_arcSpread", spec.arcSpread);
    w.EndStruct();
}

// @func 0x006B0F78 WriteGotoPosSpec
void WriteGotoPosSpec(RecordWriter& w, const GotoPosSpec& spec) {
    w.BeginStruct("GotoPosSpec");
    w.WriteFloat("m_allowedToStopDist", spec.allowedToStopDist);
    w.WriteFloat("m_desiredStopDist", spec.desiredStopDist);
    w.WriteBool("m_stopAtGoal", spec.stopAtGoal);
    w.WriteBool("m_pushThroughCrowdAtGoal", spec.pushThroughCrowdAtGoal);
    w.WriteBool("m_orientAtGoalEnable", spec.orientAtGoalEnable);
    w.WriteVec3("m_orientAtGoalDir", &spec.orientAtGoalDir);
    w.EndStruct();
}

// @func 0x00638814 WritePathSpec
void WritePathSpec(RecordWriter& w, const PathSpec& spec) {
    w.BeginStruct("PathSpec");
    w.WriteInt("m_obstacleMode", spec.obstacleMode);
    w.WriteU32("m_obstacleBlockageFlags", spec.obstacleBlockageFlags, 1);
    w.WriteU32("m_areaUsageFlags", spec.areaUsageFlags, 1);
    w.WriteU32("m_linkUsageFlags", spec.linkUsageFlags, 1);
    w.WriteBool("m_usePathSharingPenalty", spec.usePathSharingPenalty);
    w.WriteFloat("m_pathSharingPenalty", spec.pathSharingPenalty);
    w.WriteFloat("m_maxPathSharingPenalty", spec.maxPathSharingPenalty);
    w.WriteFloat("m_maxSearchDist", spec.maxSearchDist);
    w.EndStruct();
}

// @func 0x00638B04 WriteTriangle
void WriteTriangle(RecordWriter& w, const Triangle& tri) {
    w.BeginStruct("Triangle");
    w.WriteVec3("m_v0", &tri.v0);
    w.WriteVec3("m_v1", &tri.v1);
    w.WriteVec3("m_v2", &tri.v2);
    w.EndStruct();
}

// @func 0x006386D8 WriteObstacleData
void WriteObstacleData(RecordWriter& w, const ObstacleData& data) {
    w.BeginStruct("obstacle_data");
    w.WriteU32("affectedLayers", data.affectedLayers, 1);
    w.WriteFloat("penalty", data.penalty);
    w.WriteU32("blockageFlags", data.blockageFlags, 1);
    w.WriteU64("userData", data.userData, 1);
    w.EndStruct();
}

// @func 0x00638A00 WritePathCreationOptions
void WritePathCreationOptions(RecordWriter& w, const PathCreationOptions& options) {
    w.BeginStruct("PathCreationOptions");
    w.WriteInt("m_performInitialNavProbe", options.performInitialNavProbe);
    w.WriteInt("m_performAdditionalSmoothing", options.performAdditionalSmoothing);
    w.WriteInt("m_forceFirstPosOntoNavGraph", options.forceFirstPosOntoNavGraph);
    w.EndStruct();
}

// @func 0x006B0DA8 WriteFollowerTune
void WriteFollowerTune(RecordWriter& w, const FollowerTune& tune) {
    w.BeginStruct("FollowerTune");
    w.BeginStruct("Circulate");
    w.WriteBool("m_enable", tune.circulateEnable);
    w.WriteFloat("m_minTime", tune.circulateMinTime);
    w.WriteFloat("m_maxTime", tune.circulateMaxTime);
    w.EndStruct();
    w.WriteFloat("m_startupSlowness", tune.startupSlowness);
    w.WriteFloat("m_startupBulk", tune.startupBulk);
    w.WriteFloat("m_packingPadding", tune.packingPadding);
    w.EndStruct();
}

// @func 0x006B3D64 WriteMoverTune
void WriteMoverTune(RecordWriter& w, const MoverTune& t) {
    w.BeginStruct("MoverTune");
    w.WriteFloat("m_speed", t.speed_0);
    w.WriteFloat("m_maxSpeedFraction", t.maxSpeedFraction_4);
    WriteRadiusData(w, t.radius_8);
    w.WriteFloat("m_bulk", t.bulk_14);
    w.WriteFloat("m_cruiseAcc", t.cruiseAcc_18);
    w.WriteFloat("m_startStopAcc", t.startStopAcc_1C);
    w.WriteInt("m_repulsorType", t.repulsorType_20);
    w.WriteFloat("m_flockAcc", t.flockAcc_24);
    w.WriteFloat("m_maxFlockAccDist", t.maxFlockAccDist_28);
    w.WriteFloat("m_pathAcc", t.pathAcc_2C);

    w.BeginStruct("CautionTune");
    w.WriteFloat("m_speedX", t.cautionSpeedX_30);
    w.WriteFloat("m_tightTurnDegrees", t.tightTurnDegrees_34);
    w.EndStruct();

    w.WriteFloat("m_backpedalFraction", t.backpedalFraction_38);
    w.WriteU32("m_planLayer", t.planLayer_3C, 0);
    w.WriteFloat("m_pathSharingPenalty", t.pathSharingPenalty_40);
    w.WriteFloat("m_maxPathSharingPenalty", t.maxPathSharingPenalty_44);
    w.WriteInt("m_obstacleMode", t.obstacleMode_48);
    w.WriteU32("m_obstacleBlockageFlags", t.obstacleBlockageFlags_4C, 0);

    w.BeginStruct("AutoObstacleTune");
    w.WriteBool("m_autoCreateObstacle", t.autoCreateObstacle_50);
    w.WriteFloat("m_delay", t.autoObstacleDelay_54);
    WriteObstacleData(w, t.obstacle_58);
    w.EndStruct();

    w.WriteU32("m_repulsorBlockageFlags", t.repulsorBlockageFlags_78, 0);
    w.WriteU32("m_repulsorIdentityFlags", t.repulsorIdentityFlags_7C, 0);
    w.WriteU32("m_linkUsageFlags", t.linkUsageFlags_80, 0);
    WritePathCreationOptions(w, t.pathCreation_84);

    w.BeginStruct("JumperTune");
    w.WriteFloat("m_speed", t.jumpSpeed_88);
    w.WriteFloat("m_arcFraction", t.arcFraction_8C);
    w.WriteFloat("m_turnBeforeJumpAngle", t.turnBeforeJumpAngle_90);
    w.WriteBool("m_keepSpeedWhenSwapToDefault", t.keepSpeedWhenSwapToDefault_94);
    w.WriteBool("m_onlyJumpToEndPoint", t.onlyJumpToEndPoint_95);
    w.EndStruct();

    w.BeginStruct("PuppetTune");
    w.WriteBool("m_exitPuppetInObstacles", t.exitPuppetInObstacles_98);
    w.WriteU32("m_repulsionConstraintMode", t.repulsionConstraintMode_9C, 0);
    w.EndStruct();

    w.BeginStruct("ProberTune");
    w.WriteBool("m_probeForGround", t.probeForGround_A0);
    w.WriteFloat("m_probeInterval", t.probeInterval_A4);
    w.EndStruct();

    w.WriteBool("m_allowDetour", t.allowDetour_B0);

    w.BeginStruct("GoalTune");
    w.WriteBool("m_useCircularApproach", t.useCircularApproach_B4);
    w.WriteFloat("m_preferredTurningRadius", t.preferredTurningRadius_B8);
    w.EndStruct();

    w.BeginStruct("IdleTune");
    w.WriteFloat("m_tetherDist", t.tetherDist_BC);
    w.WriteFloat("m_returnDelay", t.returnDelay_C0);
    w.EndStruct();

    w.BeginStruct("TurnInPlaceTune");
    w.WriteFloat("m_whenMovingAngle", t.whenMovingAngle_C4);
    w.WriteFloat("m_whenStoppedAngle", t.whenStoppedAngle_C8);
    w.WriteFloat("m_speed", t.turnSpeed_CC);
    w.WriteFloat("m_accelAngle", t.accelAngle_D0);
    w.WriteFloat("m_slideSpinThreshold", t.slideSpinThreshold_D4);
    w.WriteBool("m_enableUTurn", t.enableUTurn_D8);
    w.EndStruct();

    w.BeginStruct("RepulsionAccelerationTune");
    w.WriteFloat("m_initialAcc", t.initialAcc_DC);
    w.WriteFloat("m_outerCushionAcc", t.outerCushionAcc_E0);
    w.WriteFloat("m_innerCushionAcc", t.innerCushionAcc_E4);
    w.EndStruct();

    w.BeginStruct("SurfaceOrientTune");
    w.WriteFloat("m_surfaceOrientThreshold", t.surfaceOrientThreshold_E8);
    w.WriteBool("m_alwaysVerticalOnAutoGen", t.alwaysVerticalOnAutoGen_EC);
    w.WriteFloat("m_surfaceOrientSlerpTime", t.surfaceOrientSlerpTime_F0);
    w.EndStruct();

    w.WriteFloat("m_sidestepFraction", t.sidestepFraction_F4);
    w.WriteU32("m_areaUsageFlags", t.areaUsageFlags_F8, 0);
    w.WriteBool("m_clientMotion", t.clientMotion_FC);
    WriteFollowerTune(w, t.follower_100);
    w.WriteBool("m_ignoreUpsideDownMovers", t.ignoreUpsideDownMovers_118);
    w.EndStruct();
}

// @func 0x006C727C WriteNavigatorTune
void WriteNavigatorTune(RecordWriter& w, const NavigatorTune& tune) {
    w.BeginStruct("NavigatorTune");
    w.WriteFloat("m_radius", tune.radius);
    w.WriteFloat("m_radiusCushion", tune.radiusCushion);
    w.WriteU32("m_planLayer", tune.planLayer, 0);
    WritePathSpec(w, tune.pathSpec);
    w.WriteFloat("m_bulk", tune.bulk);
    w.WriteU32("m_repulsorBlockageFlags", tune.repulsorBlockageFlags, 0);
    w.WriteU32("m_repulsorIdentityFlags", tune.repulsorIdentityFlags, 0);
    w.BeginStruct("DetectionCylinderTune");
    w.WriteFloat("m_radius", tune.detectionRadius);
    w.WriteFloat("m_height", tune.detectionHeight);
    w.EndStruct();
    w.WriteBool("m_ignoreUpsideDownNeighbors", tune.ignoreUpsideDownNeighbors);
    w.EndStruct();
}

// @func 0x0063DDA0 WriteLinkData
void WriteLinkData(RecordWriter& w, const LinkData& data) {
    w.BeginStruct("link_data");
    w.WriteU32("layerMask", data.layerMask, 1);
    w.WriteU32("type", data.type, 0);
    w.WriteBool("bidirectional", data.bidirectional);
    w.WriteU32("linkUsageFlags", data.linkUsageFlags, 1);
    w.WriteFloat("penaltyMult", data.penaltyMult);
    w.WriteFloat("maxSnapDist", data.maxSnapDist);
    w.WriteFloat("mayUseDist", data.mayUseDist);
    w.WriteFloat("mustUseDist", data.mustUseDist);
    w.WriteBool("stopToUseLink", data.stopToUseLink);
    w.WriteU64("userData", data.userData, 1);
    w.BeginStruct("link_flow_tune");
    w.WriteU32("maxSimultaneous", data.flowTune.maxSimultaneous, 0);
    w.EndStruct();
    w.EndStruct();
}

// @func 0x0067D4CC WriteAsyncSimSpec
void WriteAsyncSimSpec(RecordWriter& w, const AsyncSimSpec& spec) {
    w.BeginStruct("AsyncSimSpec");
    w.WriteBool("m_applyThreadPriority", spec.applyThreadPriority);
    w.WriteInt("m_threadPriority", spec.threadPriority);
    w.WriteInt("m_xbox360Processor", spec.xbox360Processor);
    w.EndStruct();
}

// @func 0x006C5258 WriteRadiusData
void WriteRadiusData(RecordWriter& w, const RadiusData& data) {
    w.BeginStruct("RadiusData");
    w.WriteFloat("m_radius", data.radius);
    w.WriteFloat("m_outerCushion", data.outerCushion);
    w.WriteFloat("m_innerCushion", data.innerCushion);
    w.EndStruct();
}

// @func 0x0067ECEC WriteProbeRequest
void WriteProbeRequest(RecordWriter& w, const ProbeRequest& request) {
    w.BeginStruct("ProbeRequest");
    w.BeginStruct("CollideData");
    w.WriteU64("m_probeUserData", request.probeUserData, 0);
    w.EndStruct();
    w.WriteVec3("m_startPos", &request.startPos);
    w.WriteVec3("m_endPos", &request.endPos);
    w.WriteBool("m_collided", request.collided);
    w.WriteVec3("m_collidePos", &request.collidePos);
    w.WriteInt("m_requestID", request.requestId);
    w.EndStruct();
}

}  // namespace navpower::replay

// ---- API loggers that carry a spec struct ------------------------------------------------
namespace navpower::replay {
namespace {

Recorder* BeginSpec(Category category, uint16_t opcode, const char* name) {
    Recorder* rec = GetRecorder();
    return rec ? rec->BeginRecord(category, opcode, name, 0) : nullptr;
}
void EndSpec() { GetRecorder()->EndRecord(); }

}  // namespace

// @func 0x006B9CF4 LogMoverMoveInDirection
void LogMoverMoveInDirection(uint32_t replayId, const Vec3* dir, float speed,
                             const MoveInDirectionSpec* spec) {
    if (Recorder* rec = BeginSpec(kCategoryMover, 0x05, small::GetMoverCommandName(0x05))) {
        rec->WriteU32("replayID", replayId, 0);
        rec->WriteVec3("dir", dir);
        rec->WriteFloat("speed", speed);
        WriteMoveInDirectionSpec(*rec, *spec);
        EndSpec();
    }
}

// @func 0x006B9980 LogMoverFollowMover
void LogMoverFollowMover(uint32_t replayId, uint32_t targetReplayId, const FollowMoverSpec* spec) {
    if (Recorder* rec = BeginSpec(kCategoryMover, 0x09, small::GetMoverCommandName(0x09))) {
        rec->WriteU32("replayID", replayId, 0);
        rec->WriteU32("targetMoverReplayID", targetReplayId, 0);
        WriteFollowMoverSpec(*rec, *spec);
        EndSpec();
    }
}

namespace {
void LogGotoPos(uint16_t opcode, uint32_t replayId, const Vec3* goalPos, const GotoPosSpec* spec,
                bool forceUpdate) {
    if (Recorder* rec = BeginSpec(kCategoryMover, opcode, small::GetMoverCommandName(opcode))) {
        rec->WriteU32("replayID", replayId, 0);
        rec->WriteVec3("goalPos", goalPos);
        WriteGotoPosSpec(*rec, *spec);
        rec->WriteBool("forceUpdate", forceUpdate);
        EndSpec();
    }
}
}  // namespace

// Two Mover::GotoPos overloads are logged under opcodes 2 and 3.
// @func 0x006BA098 LogMoverGotoPos
void LogMoverGotoPos(uint32_t replayId, const Vec3* goalPos, const GotoPosSpec* spec,
                     bool forceUpdate) {
    LogGotoPos(0x02, replayId, goalPos, spec, forceUpdate);
}

// @func 0x006B9F60 LogMoverGotoPosOnArea
void LogMoverGotoPosOnArea(uint32_t replayId, const Vec3* goalPos, const GotoPosSpec* spec,
                           bool forceUpdate) {
    LogGotoPos(0x03, replayId, goalPos, spec, forceUpdate);
}

// @func 0x006C7504 LogNavigatorSetTune
void LogNavigatorSetTune(uint32_t replayId, const NavigatorTune* tune) {
    if (Recorder* rec = BeginSpec(kCategoryNavigator, 0x06, "NavigatorSetTune")) {
        rec->WriteU32("replayID", replayId, 0);
        WriteNavigatorTune(*rec, *tune);
        EndSpec();
    }
}

// @func 0x006BA274 LogCreateMover
void LogCreateMover(SpaceHandle space, uint32_t replayId, const Vec3* pos, const Rotation* rot,
                    const MoverTune* tune, uint32_t flockId) {
    if (Recorder* rec = BeginSpec(kCategoryMover, 0x00, small::GetMoverCommandName(0x00))) {
        rec->WriteU32("spaceID", static_cast<uint32_t>(small2::GetHandleId(space)), 0);
        rec->WriteU32("replayID", replayId, 0);
        rec->WriteVec3("pos", pos);
        rec->WriteRotation("rot", rot);
        WriteMoverTune(*rec, *tune);
        rec->WriteU32("flockID", flockId, 0);
        EndSpec();
    }
}

// @func 0x006B8D14 LogMoverSetTune
void LogMoverSetTune(uint32_t replayId, const MoverTune* tune) {
    if (Recorder* rec = BeginSpec(kCategoryMover, 0x17, small::GetMoverCommandName(0x17))) {
        rec->WriteU32("replayID", replayId, 0);
        WriteMoverTune(*rec, *tune);
        EndSpec();
    }
}

// @func 0x0063B0E8 LogCreateObstacle
void LogCreateObstacle(SpaceHandle space, uint32_t obstacleId, const Vec3* pos, const Rotation* rot,
                       const Slot14Value* boxExtents, const ObstacleData* data) {
    if (Recorder* rec = BeginSpec(kCategoryPlanner, 0x00, "CreateObstacle")) {
        rec->WriteU32("spaceID", static_cast<uint32_t>(small2::GetHandleId(space)), 0);
        rec->WriteU32("obstacleID", obstacleId, 0);
        rec->WriteVec3("pos", pos);
        rec->WriteRotation("rot", rot);
        rec->WriteSlot14("boxExtents", boxExtents);
        WriteObstacleData(*rec, *data);
        EndSpec();
    }
}

// @func 0x0063A4B4 LogCreatePolylinePath
void LogCreatePolylinePath(SpaceHandle space, uint32_t pathId, const Vec3* startPos, const Vec3* goalPos,
                           uint32_t layer, const PathSpec* spec, const PathCreationOptions* options) {
    if (Recorder* rec = BeginSpec(kCategoryPlanner, 0x1B, "CreatePolylinePath")) {
        rec->WriteU32("spaceID", static_cast<uint32_t>(small2::GetHandleId(space)), 0);
        rec->WriteU32("pathID", pathId, 0);
        rec->WriteVec3("startPos", startPos);
        rec->WriteVec3("goalPos", goalPos);
        rec->WriteU32("layer", layer, 0);
        WritePathSpec(*rec, *spec);
        WritePathCreationOptions(*rec, *options);
        EndSpec();
    }
}

// @func 0x006C75C0 LogCreateNavigator
void LogCreateNavigator(SpaceHandle space, uint32_t replayId, const Vec3* pos,
                        const NavigatorTune* tune) {
    if (Recorder* rec = BeginSpec(kCategoryNavigator, 0x00, "CreateNavigator")) {
        rec->WriteU32("spaceID", static_cast<uint32_t>(small2::GetHandleId(space)), 0);
        rec->WriteU32("replayID", replayId, 0);
        rec->WriteVec3("pos", pos);
        WriteNavigatorTune(*rec, *tune);
        EndSpec();
    }
}

// @func 0x0067D950 LogSystemSimulateAsync
void LogSystemSimulateAsync(float simTime, const AsyncSimSpec* spec) {
    if (Recorder* rec = BeginSpec(kCategorySystem, 0x12, "SystemSimulateAsync")) {
        rec->WriteFloat("simTime", simTime);
        WriteAsyncSimSpec(*rec, *spec);
        EndSpec();
    }
}

// @func 0x0067EED8 LogSupplyProbeResults
void LogSupplyProbeResults(const ProbeRequest* requests, int32_t numRequests) {
    if (Recorder* rec = BeginSpec(kCategorySystem, 0x02, "SupplyProbeResults")) {
        rec->WriteInt("numRequests", numRequests);
        for (int32_t i = 0; i < numRequests; ++i) WriteProbeRequest(*rec, requests[i]);
        EndSpec();
    }
}

}  // namespace navpower::replay

namespace navpower::replay {

// NOTE: the record names below are truncated in the original string table and kept as-is
// so recorded sessions stay compatible.
// @func 0x0063E060 LogLinkSetLinkData
void LogLinkSetLinkData(uint32_t linkId, const LinkData* data) {
    if (Recorder* rec = BeginSpec(kCategoryPlanner, 0x07, "LinkSetLinkDat")) {
        rec->WriteU32("linkID", linkId, 0);
        WriteLinkData(*rec, *data);
        EndSpec();
    }
}

// @func 0x0063E11C LogCreateLinkStrip
void LogCreateLinkStrip(SpaceHandle space, uint32_t linkId, const Vec3 start[2], const Vec3 end[2],
                        const LinkData* data) {
    if (Recorder* rec = BeginSpec(kCategoryPlanner, 0x03, "CreateLinkStrip")) {
        rec->WriteU32("spaceID", static_cast<uint32_t>(small2::GetHandleId(space)), 0);
        rec->WriteU32("linkID", linkId, 0);
        rec->WriteVec3("start0", &start[0]);
        rec->WriteVec3("start1", &start[1]);
        rec->WriteVec3("end0", &end[0]);
        rec->WriteVec3("end1", &end[1]);
        WriteLinkData(*rec, *data);
        EndSpec();
    }
}

// @func 0x0063E2F8 LogCreateLink
void LogCreateLink(SpaceHandle space, uint32_t linkId, const Vec3* start, const Vec3* end,
                   const LinkData* data) {
    if (Recorder* rec = BeginSpec(kCategoryPlanner, 0x02, "CreateLink")) {
        rec->WriteU32("spaceID", static_cast<uint32_t>(small2::GetHandleId(space)), 0);
        rec->WriteU32("linkID", linkId, 0);
        rec->WriteVec3("start", start);
        rec->WriteVec3("end", end);
        WriteLinkData(*rec, *data);
        EndSpec();
    }
}

// @func 0x006C6434 LogRepulsorSetRadiusData
void LogRepulsorSetRadiusData(uint32_t repulsorId, const RadiusData* data) {
    if (Recorder* rec = BeginSpec(kCategoryNavigator, 0x13, "RepulsorSetRadiusDat")) {
        rec->WriteU32("repulsorID", repulsorId, 0);
        WriteRadiusData(*rec, *data);
        EndSpec();
    }
}

// @func 0x006C6E50 LogCreateRepulsor
void LogCreateRepulsor(SpaceHandle space, uint32_t repulsorId, const Vec3* pos, const Vec3* vel,
                       const RadiusData* radius, uint32_t type, float multiplier,
                       uint32_t identityFlags) {
    if (Recorder* rec = BeginSpec(kCategoryNavigator, 0x0F, "CreateRepulsor")) {
        rec->WriteU32("spaceID", static_cast<uint32_t>(small2::GetHandleId(space)), 0);
        rec->WriteU32("repulsorID", repulsorId, 0);
        rec->WriteVec3("pos", pos);
        rec->WriteVec3("vel", vel);
        WriteRadiusData(*rec, *radius);
        rec->WriteU32("type", type, 0);
        rec->WriteFloat("multiplier", multiplier);
        rec->WriteU32("identityFlags", identityFlags, 0);
        EndSpec();
    }
}

// @func 0x00639FEC LogDestroyPolylinePath
void LogDestroyPolylinePath(uint32_t pathId) {
    if (Recorder* rec = BeginSpec(kCategoryPlanner, 0x1E, "DestroyPolylinePath")) {
        rec->WriteU32("pathID", pathId, 0);
        EndSpec();
    }
}

// @func 0x0063A1A8 LogDestroyLink
void LogDestroyLink(uint32_t linkId) {
    if (Recorder* rec = BeginSpec(kCategoryPlanner, 0x04, "DestroyLink")) {
        rec->WriteU32("linkID", linkId, 0);
        EndSpec();
    }
}

// @func 0x0063A414 LogDestroyObstacle
void LogDestroyObstacle(uint32_t obstacleId) {
    if (Recorder* rec = BeginSpec(kCategoryPlanner, 0x01, "DestroyObstacle")) {
        rec->WriteU32("obstacleID", obstacleId, 0);
        EndSpec();
    }
}

namespace {
void WriteSpaceId(Recorder* rec, SpaceHandle space) {
    rec->WriteU32("spaceID", static_cast<uint32_t>(small2::GetHandleId(space)), 0);
}
}  // namespace

// @func 0x0063A684 LogGetClosestAreas
void LogGetClosestAreas(SpaceHandle space, const Vec3* pos, uint32_t layer, const PathSpec* spec, float radius,
                        int32_t maxNumAreas) {
    if (Recorder* rec = BeginSpec(kCategoryPlanner, 0x18, "GetClosestAreas")) {
        WriteSpaceId(rec, space);
        rec->WriteVec3("pos", pos);
        rec->WriteU32("PlanLayer", layer, 0);
        WritePathSpec(*rec, *spec);
        rec->WriteFloat("radius", radius);
        rec->WriteInt("maxNumAreas", maxNumAreas);
        EndSpec();
    }
}

// @func 0x0063A838 LogIsStraightLineReachable
void LogIsStraightLineReachable(SpaceHandle space, const Vec3* startPos, const Vec3* endPos, uint32_t layer,
                                const PathSpec* spec) {
    if (Recorder* rec = BeginSpec(kCategoryPlanner, 0x16, "IsStraightLineReachable")) {
        WriteSpaceId(rec, space);
        rec->WriteVec3("startPos", startPos);
        rec->WriteVec3("endPos", endPos);
        rec->WriteU32("PlanLayer", layer, 0);
        WritePathSpec(*rec, *spec);
        EndSpec();
    }
}

// @func 0x0063A9B4 LogGetClosestArea
void LogGetClosestArea(SpaceHandle space, const Vec3* pos, uint32_t layer, const PathSpec* spec) {
    if (Recorder* rec = BeginSpec(kCategoryPlanner, 0x13, "GetClosestArea")) {
        WriteSpaceId(rec, space);
        rec->WriteVec3("pos", pos);
        rec->WriteU32("PlanLayer", layer, 0);
        WritePathSpec(*rec, *spec);
        EndSpec();
    }
}

// @func 0x0063AC54 LogCheckBoxFit
void LogCheckBoxFit(SpaceHandle space, const Vec3* pos, const Rotation* rot, const Slot14Value* extents,
                    uint32_t layer, const PathSpec* spec) {
    if (Recorder* rec = BeginSpec(kCategoryPlanner, 0x0F, "CheckBoxFit")) {
        WriteSpaceId(rec, space);
        rec->WriteVec3("pos", pos);
        rec->WriteRotation("rot", rot);
        rec->WriteSlot14("extents", extents);
        rec->WriteU32("layer", layer, 0);
        WritePathSpec(*rec, *spec);
        EndSpec();
    }
}

// @func 0x0063AE08 LogCheckCircleFit
void LogCheckCircleFit(SpaceHandle space, const Vec3* centerPos, float radius, uint32_t layer,
                       const PathSpec* spec) {
    if (Recorder* rec = BeginSpec(kCategoryPlanner, 0x0D, "CheckCircleFit")) {
        WriteSpaceId(rec, space);
        rec->WriteVec3("centerPos", centerPos);
        rec->WriteFloat("radius", radius);
        rec->WriteU32("layer", layer, 0);
        WritePathSpec(*rec, *spec);
        EndSpec();
    }
}

// @func 0x0063AF84 LogCollideLineSegmentAndNavGraph
void LogCollideLineSegmentAndNavGraph(SpaceHandle space, const Vec3* startPos, const Vec3* endPos,
                                      uint32_t layer) {
    if (Recorder* rec = BeginSpec(kCategoryPlanner, 0x0B, "CollideLineSegmentAndNavGraph")) {
        WriteSpaceId(rec, space);
        rec->WriteVec3("startPos", startPos);
        rec->WriteVec3("endPos", endPos);
        rec->WriteU32("layer", layer, 0);
        EndSpec();
    }
}

// @func 0x0067E1D4 LogSpaceHandleSetRot
void LogSpaceHandleSetRot(SpaceHandle space, const Rotation* rot) {
    if (Recorder* rec = BeginSpec(kCategorySystem, 0x0A, "SpaceHandle::SetRot")) {
        WriteSpaceId(rec, space);
        rec->WriteRotation("rot", rot);
        EndSpec();
    }
}

// @func 0x006C5F14 LogDestroyLinkReservation
void LogDestroyLinkReservation(uint32_t linkReservationId) {
    if (Recorder* rec = BeginSpec(kCategoryNavigator, 0x19, "DestroyLinkReservation")) {
        rec->WriteU32("linkReservationID", linkReservationId, 0);
        EndSpec();
    }
}

// @func 0x006C5FB4 LogCreateLinkReservation
void LogCreateLinkReservation(uint32_t linkId, uint32_t linkReservationId) {
    if (Recorder* rec = BeginSpec(kCategoryNavigator, 0x18, "CreateLinkReservation")) {
        rec->WriteU32("linkID", linkId, 0);
        rec->WriteU32("linkReservationID", linkReservationId, 0);
        EndSpec();
    }
}

namespace {
// The original copies the name into a NavPower heap block for the duration of the write.
void WriteDebugName(Recorder* rec, const char* debugName) {
    const std::string copy = debugName ? debugName : "";
    rec->WriteString("debugName", debugName ? copy.c_str() : nullptr, nullptr);
}
}  // namespace

// @func 0x006C78E0 LogNavigatorSetDebugName
void LogNavigatorSetDebugName(uint32_t replayId, const char* debugName) {
    if (Recorder* rec = BeginSpec(kCategoryNavigator, 0x0D, "NavigatorSetDebugName")) {
        rec->WriteU32("replayID", replayId, 0);
        WriteDebugName(rec, debugName);
        EndSpec();
    }
}

// @func 0x006B7B80 LogMoverSetDebugName
void LogMoverSetDebugName(uint32_t replayId, const char* debugName) {
    if (Recorder* rec = BeginSpec(kCategoryMover, 0x29, small::GetMoverCommandName(0x29))) {
        rec->WriteU32("replayID", replayId, 0);
        WriteDebugName(rec, debugName);
        EndSpec();
    }
}

// @func 0x006B7824 LogMoverGroundProbe
void LogMoverGroundProbe(uint32_t replayId, bool collided, float height) {
    if (Recorder* rec = BeginSpec(kCategoryMover, 0x2C, small::GetMoverCommandName(0x2C))) {
        rec->WriteU32("replayID", replayId, 0);
        rec->WriteBool("collided", collided);
        rec->WriteFloat("height", height);
        EndSpec();
    }
}

// @func 0x006C8E70 LogNavigatorGetPosAlongPath
void LogNavigatorGetPosAlongPath(uint32_t replayId, const PosAlongPathSpec* spec) {
    if (Recorder* rec = BeginSpec(kCategoryNavigator, 0x09, "NavigatorGetPosAlongPath")) {
        rec->WriteU32("replayID", replayId, 0);
        rec->BeginStruct("PosAlongPathSpec");
        rec->WriteFloat("m_distAlongPath", spec->distAlongPath);
        rec->WriteBool("m_stopAtLink", spec->stopAtLink);
        rec->EndStruct();
        EndSpec();
    }
}

// @func 0x006C8900 LogNavigatorCalculateNextNCorners
void LogNavigatorCalculateNextNCorners(uint32_t replayId, const CalculateCornersSpec* spec, int32_t maxNumCorners) {
    if (Recorder* rec = BeginSpec(kCategoryNavigator, 0x07, "NavigatorCalculateNextNCorners")) {
        rec->WriteU32("replayID", replayId, 0);
        rec->BeginStruct("CalculateCornersSpec");
        rec->WriteBool("m_addCornersAtEveryAreaBoundary", spec->addCornersAtEveryAreaBoundary);
        rec->WriteFloat("m_pathDistThreshold", spec->pathDistThreshold);
        rec->EndStruct();
        rec->WriteInt("maxNumCorners", maxNumCorners);
        EndSpec();
    }
}

// @func 0x006C683C LogCalculateCollisionFreeWedges
void LogCalculateCollisionFreeWedges(uint32_t replayId, float speed, const Vec3* dirOfZeroAngle,
                                     int32_t maxNumWedges, const NavWedgeSpec* spec) {
    if (Recorder* rec = BeginSpec(kCategoryNavigator, 0x0C, "CalculateCollisionFreeWedges")) {
        rec->WriteU32("replayID", replayId, 0);
        rec->WriteFloat("speed", speed);
        rec->WriteVec3("dirOfZeroAngle", dirOfZeroAngle);
        rec->WriteInt("maxNumWedges", maxNumWedges);
        rec->BeginStruct("NavWedgeSpec");
        rec->WriteBool("m_ignoreGoalCampers", spec->ignoreGoalCampers);
        rec->EndStruct();
        EndSpec();
    }
}

// @func 0x0063ED18 LogNavProbe
void LogNavProbe(SpaceHandle space, const Vec3* startPos, const Vec3* dir, float dist, uint32_t layer,
                 const PathSpec* pathSpec, const ProbeSpec* probeSpec, const ProbeResults* results) {
    if (Recorder* rec = BeginSpec(kCategoryPlanner, 0x08, "NavProbe")) {
        WriteSpaceId(rec, space);
        rec->WriteVec3("startPos", startPos);
        rec->WriteVec3("dir", dir);
        rec->WriteFloat("dist", dist);
        rec->WriteU32("layer", layer, 0);
        WritePathSpec(*rec, *pathSpec);
        rec->BeginStruct("ProbeSpec");
        rec->WriteInt("m_probeType", probeSpec->probeType);
        rec->EndStruct();
        rec->WriteBool("results.m_generatePath", results->generatePath);
        EndSpec();
    }
}

// @func 0x006B75A0 LogMoverReplayPosRecords
void LogMoverReplayPosRecords(const small::SimpleFields* space, const MoverPosRecordList* list) {
    if (Recorder* rec = BeginSpec(kCategoryMover, 0x2E, small::GetMoverCommandName(0x2E))) {
        rec->WriteU32("spaceID", static_cast<uint32_t>(small::GetIdOrInvalid(space)), 0);
        rec->WriteU32("numRecords", static_cast<uint32_t>(list->count), 0);
        for (int32_t i = 0; i < list->count; ++i) {
            const MoverPosRecord& r = list->records[i];
            rec->WriteU32("replayID", r.replayId, 0);
            const Vec3 pos = r.pos;
            rec->WriteVec3("pos", &pos);
        }
        EndSpec();
    }
}

// @func 0x0063AAF8 LogCheckTriangleFit
void LogCheckTriangleFit(SpaceHandle space, const Triangle* tri, float height, uint32_t layer, const PathSpec* spec) {
    if (Recorder* rec = BeginSpec(kCategoryPlanner, 0x11, "CheckTriangleFit")) {
        WriteSpaceId(rec, space);
        WriteTriangle(*rec, *tri);
        rec->WriteFloat("height", height);
        rec->WriteU32("layer", layer, 0);
        WritePathSpec(*rec, *spec);
        EndSpec();
    }
}

}  // namespace navpower::replay

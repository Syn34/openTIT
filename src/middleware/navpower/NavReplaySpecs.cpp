// Replay serializers for NavPower spec/tune structs.
#include "middleware/navpower/NavReplaySpecs.h"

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

}  // namespace navpower::replay

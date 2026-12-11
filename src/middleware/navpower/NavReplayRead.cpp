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

}  // namespace navpower::replay

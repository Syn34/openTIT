// Replay serializers for the NavPower spec/tune structs passed to API calls.
//
// Each Write*Spec function writes one struct as a named block (BeginStruct ... EndStruct)
// through a RecordWriter, one typed field per member, so the replay player can rebuild it.
#pragma once

#include <cstdint>

#include "middleware/navpower/NavReplay.h"

namespace navpower::replay {

struct MoveInDirectionSpec {
    bool stopWhenBlocked;
    bool blockedIgnoresCushions;
    bool pushableByConstraintSolver;
};
struct FollowMoverSpec {
    uint32_t formation;
    float followDistance;
    float arcSpread;
};
struct GotoPosSpec {
    float allowedToStopDist;
    float desiredStopDist;
    bool stopAtGoal;
    bool pushThroughCrowdAtGoal;
    bool orientAtGoalEnable;
    Vec3 orientAtGoalDir;  // +0x0C
};
struct PathSpec {  // 0x20 bytes
    int32_t obstacleMode;
    uint32_t obstacleBlockageFlags;
    uint32_t areaUsageFlags;
    uint32_t linkUsageFlags;
    bool usePathSharingPenalty;
    float pathSharingPenalty;
    float maxPathSharingPenalty;
    float maxSearchDist;
};
struct NavigatorTune {
    float radius;
    float radiusCushion;
    uint32_t planLayer;
    PathSpec pathSpec;  // +0x0C
    float bulk;         // +0x2C
    uint32_t repulsorBlockageFlags;
    uint32_t repulsorIdentityFlags;
    float detectionRadius;  // +0x38
    float detectionHeight;
    uint32_t pad_40[2];
    bool ignoreUpsideDownNeighbors;  // +0x48
};
struct LinkFlowTune {
    uint32_t maxSimultaneous;
};
struct LinkData {
    uint32_t layerMask;
    uint32_t type;
    bool bidirectional;
    uint32_t linkUsageFlags;
    float penaltyMult;
    float maxSnapDist;
    float mayUseDist;
    float mustUseDist;
    bool stopToUseLink;
    uint32_t pad_24;
    uint64_t userData;  // +0x28
    LinkFlowTune flowTune;  // +0x30
};
struct AsyncSimSpec {
    bool applyThreadPriority;
    int32_t threadPriority;
    int32_t xbox360Processor;
};
struct RadiusData {
    float radius;
    float outerCushion;
    float innerCushion;
};
struct ProbeRequest {
    uint64_t probeUserData;  // CollideData
    Vec3 startPos;           // +0x08
    Vec3 endPos;             // +0x14
    bool collided;           // +0x20
    Vec3 collidePos;         // +0x24
    int32_t requestId;       // +0x30
};

void WriteMoveInDirectionSpec(RecordWriter& w, const MoveInDirectionSpec& spec);
void WriteFollowMoverSpec(RecordWriter& w, const FollowMoverSpec& spec);
void WriteGotoPosSpec(RecordWriter& w, const GotoPosSpec& spec);
void WritePathSpec(RecordWriter& w, const PathSpec& spec);
void WriteNavigatorTune(RecordWriter& w, const NavigatorTune& tune);
void WriteLinkData(RecordWriter& w, const LinkData& data);
void WriteAsyncSimSpec(RecordWriter& w, const AsyncSimSpec& spec);
void WriteRadiusData(RecordWriter& w, const RadiusData& data);
void WriteProbeRequest(RecordWriter& w, const ProbeRequest& request);

// API loggers that carry one of the structs above.
void LogMoverMoveInDirection(uint32_t replayId, const Vec3* dir, float speed,
                             const MoveInDirectionSpec* spec);
// NOTE: the original takes the target mover and reads its replay id itself.
void LogMoverFollowMover(uint32_t replayId, uint32_t targetReplayId, const FollowMoverSpec* spec);
void LogMoverGotoPos(uint32_t replayId, const Vec3* goalPos, const GotoPosSpec* spec,
                     bool forceUpdate);
void LogMoverGotoPosOnArea(uint32_t replayId, const Vec3* goalPos, const GotoPosSpec* spec,
                           bool forceUpdate);
void LogNavigatorSetTune(uint32_t replayId, const NavigatorTune* tune);
void LogCreateNavigator(SpaceHandle space, uint32_t replayId, const Vec3* pos,
                        const NavigatorTune* tune);
void LogSystemSimulateAsync(float simTime, const AsyncSimSpec* spec);
void LogSupplyProbeResults(const ProbeRequest* requests, int32_t numRequests);
void LogLinkSetLinkData(uint32_t linkId, const LinkData* data);
void LogCreateLinkStrip(SpaceHandle space, uint32_t linkId, const Vec3 start[2], const Vec3 end[2],
                        const LinkData* data);
void LogCreateLink(SpaceHandle space, uint32_t linkId, const Vec3* start, const Vec3* end,
                   const LinkData* data);
void LogRepulsorSetRadiusData(uint32_t repulsorId, const RadiusData* data);
void LogCreateRepulsor(SpaceHandle space, uint32_t repulsorId, const Vec3* pos, const Vec3* vel,
                       const RadiusData* radius, uint32_t type, float multiplier,
                       uint32_t identityFlags);

}  // namespace navpower::replay

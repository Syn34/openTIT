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
    float field_40;   // NOTE: default 60 (an angle in degrees?)
    bool field_44;    // NOTE: default true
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
struct ObstacleData {  // 0x18 bytes
    uint32_t affectedLayers;
    float penalty;
    uint32_t blockageFlags;
    uint32_t pad_0C;
    uint64_t userData;  // +0x10
};
struct PathCreationOptions {
    bool performInitialNavProbe;
    bool performAdditionalSmoothing;
    bool forceFirstPosOntoNavGraph;
};
struct FollowerTune {  // 0x18 bytes
    bool circulateEnable;
    float circulateMinTime;
    float circulateMaxTime;
    float startupSlowness;
    float startupBulk;
    float packingPadding;
};
// MoverTune (0x11C bytes on PS3). Field names follow the replay writer.
struct MoverTune {
    float speed_0;
    float maxSpeedFraction_4;
    RadiusData radius_8;
    float bulk_14;
    float cruiseAcc_18;
    float startStopAcc_1C;
    int32_t repulsorType_20;
    float flockAcc_24;
    float maxFlockAccDist_28;
    float pathAcc_2C;
    float cautionSpeedX_30;       // CautionTune
    float tightTurnDegrees_34;
    float backpedalFraction_38;
    uint32_t planLayer_3C;
    float pathSharingPenalty_40;
    float maxPathSharingPenalty_44;
    int32_t obstacleMode_48;
    uint32_t obstacleBlockageFlags_4C;
    bool autoCreateObstacle_50;   // AutoObstacleTune
    float autoObstacleDelay_54;
    ObstacleData obstacle_58;
    uint32_t pad_70[2];
    uint32_t repulsorBlockageFlags_78;
    uint32_t repulsorIdentityFlags_7C;
    uint32_t linkUsageFlags_80;
    PathCreationOptions pathCreation_84;
    float jumpSpeed_88;           // JumperTune
    float arcFraction_8C;
    float turnBeforeJumpAngle_90;
    bool keepSpeedWhenSwapToDefault_94;
    bool onlyJumpToEndPoint_95;
    bool exitPuppetInObstacles_98;  // PuppetTune
    uint32_t repulsionConstraintMode_9C;
    bool probeForGround_A0;       // ProberTune
    float probeInterval_A4;
    uint32_t collisionUserData_A8[2];  // 64-bit client data passed to collision probes
    uint64_t CollisionUserData() const { return (uint64_t(collisionUserData_A8[0]) << 32) | collisionUserData_A8[1]; }
    bool allowDetour_B0;
    bool useCircularApproach_B4;  // GoalTune
    float preferredTurningRadius_B8;
    float tetherDist_BC;          // IdleTune
    float returnDelay_C0;
    float whenMovingAngle_C4;     // TurnInPlaceTune
    float whenStoppedAngle_C8;
    float turnSpeed_CC;
    float accelAngle_D0;          // 0 = disabled
    float slideSpinThreshold_D4;
    bool enableUTurn_D8;
    float initialAcc_DC;          // RepulsionAccelerationTune
    float outerCushionAcc_E0;
    float innerCushionAcc_E4;
    float surfaceOrientThreshold_E8;  // SurfaceOrientTune
    bool alwaysVerticalOnAutoGen_EC;
    float surfaceOrientSlerpTime_F0;
    float sidestepFraction_F4;
    uint32_t areaUsageFlags_F8;
    bool clientMotion_FC;
    FollowerTune follower_100;
    bool ignoreUpsideDownMovers_118;
};
void WriteObstacleData(RecordWriter& w, const ObstacleData& data);
void WritePathCreationOptions(RecordWriter& w, const PathCreationOptions& options);
void WriteFollowerTune(RecordWriter& w, const FollowerTune& tune);
void WriteMoverTune(RecordWriter& w, const MoverTune& tune);
void LogCreateMover(SpaceHandle space, uint32_t replayId, const Vec3* pos, const Rotation* rot,
                    const MoverTune* tune, uint32_t flockId);
void LogMoverSetTune(uint32_t replayId, const MoverTune* tune);
void LogCreateObstacle(SpaceHandle space, uint32_t obstacleId, const Vec3* pos, const Rotation* rot,
                       const Slot14Value* boxExtents, const ObstacleData* data);
void LogCreatePolylinePath(SpaceHandle space, uint32_t pathId, const Vec3* startPos, const Vec3* goalPos,
                           uint32_t layer, const PathSpec* spec, const PathCreationOptions* options);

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
struct Triangle {
    Vec3 v0, v1, v2;
};
void WriteTriangle(RecordWriter& w, const Triangle& tri);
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

// Planner queries and object lifetime (round 13).
void LogDestroyPolylinePath(uint32_t pathId);
void LogDestroyLink(uint32_t linkId);
void LogDestroyObstacle(uint32_t obstacleId);
void LogGetClosestAreas(SpaceHandle space, const Vec3* pos, uint32_t layer, const PathSpec* spec, float radius,
                        int32_t maxNumAreas);
void LogIsStraightLineReachable(SpaceHandle space, const Vec3* startPos, const Vec3* endPos, uint32_t layer,
                                const PathSpec* spec);
void LogGetClosestArea(SpaceHandle space, const Vec3* pos, uint32_t layer, const PathSpec* spec);
void LogCheckBoxFit(SpaceHandle space, const Vec3* pos, const Rotation* rot, const Slot14Value* extents,
                    uint32_t layer, const PathSpec* spec);
void LogCheckCircleFit(SpaceHandle space, const Vec3* centerPos, float radius, uint32_t layer,
                       const PathSpec* spec);
void LogCollideLineSegmentAndNavGraph(SpaceHandle space, const Vec3* startPos, const Vec3* endPos,
                                      uint32_t layer);
void LogSpaceHandleSetRot(SpaceHandle space, const Rotation* rot);
void LogDestroyLinkReservation(uint32_t linkReservationId);
void LogCreateLinkReservation(uint32_t linkId, uint32_t linkReservationId);
void LogNavigatorSetDebugName(uint32_t replayId, const char* debugName);
void LogMoverSetDebugName(uint32_t replayId, const char* debugName);
void LogMoverGroundProbe(uint32_t replayId, bool collided, float height);

// Small query specs that the loggers write inline.
struct PosAlongPathSpec {
    float distAlongPath;  // m_distAlongPath
    bool stopAtLink;      // m_stopAtLink
};
struct CalculateCornersSpec {
    bool addCornersAtEveryAreaBoundary;  // m_addCornersAtEveryAreaBoundary
    float pathDistThreshold;             // m_pathDistThreshold
};
struct NavWedgeSpec {
    bool ignoreGoalCampers;  // m_ignoreGoalCampers
};
struct ProbeSpec {
    int32_t probeType;  // m_probeType
};
struct ProbeResults {
    uint8_t pad_0[0x20];
    bool generatePath;  // m_generatePath (+0x20)
};
void LogNavigatorGetPosAlongPath(uint32_t replayId, const PosAlongPathSpec* spec);
void LogNavigatorCalculateNextNCorners(uint32_t replayId, const CalculateCornersSpec* spec, int32_t maxNumCorners);
void LogCalculateCollisionFreeWedges(uint32_t replayId, float speed, const Vec3* dirOfZeroAngle,
                                     int32_t maxNumWedges, const NavWedgeSpec* spec);
void LogNavProbe(SpaceHandle space, const Vec3* startPos, const Vec3* dir, float dist, uint32_t layer,
                 const PathSpec* pathSpec, const ProbeSpec* probeSpec, const ProbeResults* results);

// Mover position snapshot for replay verification.
struct MoverPosRecord {
    uint32_t replayId;
    Vec3 pos;
};
struct MoverPosRecordList {
    const MoverPosRecord* records;
    int32_t count;
};
// `spaceId`: id of the space (-1: none).
void LogMoverReplayPosRecords(int32_t spaceId, const MoverPosRecordList* list);

void LogCheckTriangleFit(SpaceHandle space, const Triangle* tri, float height, uint32_t layer, const PathSpec* spec);

}  // namespace navpower::replay

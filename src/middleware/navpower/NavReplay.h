// NavPower replay recorder.
//
// Every public NavPower API call (system, planner, navigator/repulsor and mover calls) can be
// logged to a set of replay sinks so a session can be played back later. A call opens a record
// with BeginRecord(category, opcode, name), writes its named arguments through the recorder's
// typed Write* methods, and closes it with EndRecord(). The recorder fans each call out to
// every attached sink that accepted the record.
#pragma once

#include <cstdint>
#include <vector>

#include "middleware/navpower/NavSmall.h"
#include "middleware/navpower/NavSmall2.h"

namespace navpower::r8 {
struct SwappableHeader;
}

namespace navpower::replay {

using small::Vec3;

// Opaque argument types that the recorder only passes through to sinks.
struct Rotation {  // quaternion
    float x, y, z, w;
};
struct Color;
struct Slot14Value {  // box extents (CreateObstacle "boxExtents", CheckBoxFit "extents")
    float x, y, z;
};

enum Category : int32_t {
    kCategorySystem = 0,
    kCategoryPlanner = 1,
    kCategoryNavigator = 3,  // navigators and repulsors
    kCategoryMover = 4,
    kCategoryMoverAux = 5,
};

// Typed argument writer interface shared by the recorder and its sinks.
class RecordWriter {
public:
    virtual ~RecordWriter() = default;
    // NOTE: the three name-only entries are never used by the API loggers seen so far.
    virtual void WriteMarker2(const char* name) = 0;
    virtual void WriteMarker3(const char* name) = 0;
    virtual void WriteMarker4(const char* name) = 0;
    virtual void WriteInt(const char* name, int32_t value) = 0;
    virtual void WriteU8(const char* name, uint8_t value, uint32_t hex) = 0;
    virtual void WriteU16(const char* name, uint16_t value, uint32_t hex) = 0;
    virtual void WriteU32(const char* name, uint32_t value, uint32_t hex) = 0;
    virtual void WriteU64(const char* name, uint64_t value, uint32_t hex) = 0;
    virtual void WriteBool(const char* name, bool value) = 0;
    virtual void WriteFloat(const char* name, float value) = 0;
    virtual void WriteVec3(const char* name, const Vec3* value) = 0;
    virtual void WriteRotation(const char* name, const Rotation* value) = 0;
    virtual void WriteSlot14(const char* name, const Slot14Value* value) = 0;
    virtual void WriteColor(const char* name, const Color* value) = 0;
    virtual void WriteString(const char* name, const char* value, const char* extra) = 0;
    // Raw bytes (e.g. a resource image), written without a field name.
    virtual void WriteBlob(const void* data, uint32_t size) = 0;
    virtual void BeginStruct(const char* name) = 0;
    virtual void EndStruct() = 0;
};

// A replay destination (file writer, network streamer, ...).
class RecordSink : public RecordWriter {
public:
    // Returns true when the sink wants the arguments of this record.
    virtual bool BeginRecord(int32_t category, uint16_t opcode, const char* name,
                             uint32_t context) = 0;
    virtual void EndRecord() = 0;
};

// Fans records out to all attached sinks.
class Recorder : public RecordWriter {
public:
    struct SinkEntry {
        RecordSink* sink = nullptr;
        bool clientOwned = false;  // the recorder does not destroy it
        bool active = false;       // accepted the current record
    };

    // Returns this recorder when the record is open, or null when nothing should be logged
    // (no sinks, a record already open, or mover records suppressed).
    Recorder* BeginRecord(int32_t category, uint16_t opcode, const char* name, uint32_t context);
    void EndRecord();

    void WriteMarker2(const char* name) override;
    void WriteMarker3(const char* name) override;
    void WriteMarker4(const char* name) override;
    void WriteInt(const char* name, int32_t value) override;
    void WriteU8(const char* name, uint8_t value, uint32_t hex) override;
    void WriteU16(const char* name, uint16_t value, uint32_t hex) override;
    void WriteU32(const char* name, uint32_t value, uint32_t hex) override;
    void WriteU64(const char* name, uint64_t value, uint32_t hex) override;
    void WriteBool(const char* name, bool value) override;
    void WriteFloat(const char* name, float value) override;
    void WriteVec3(const char* name, const Vec3* value) override;
    void WriteRotation(const char* name, const Rotation* value) override;
    void WriteSlot14(const char* name, const Slot14Value* value) override;
    void WriteColor(const char* name, const Color* value) override;
    void WriteString(const char* name, const char* value, const char* extra) override;
    void WriteBlob(const void* data, uint32_t size) override;
    void BeginStruct(const char* name) override;
    void EndStruct() override;

    // Whether a sink of the system's own is attached.
    bool HasOwnedSink() const;
    // Destroys and detaches the first such sink.
    void RemoveOwnedSink();
    ~Recorder() override;
    static void operator delete(void* p);

    std::vector<SinkEntry> sinks;
    bool inRecord = false;
    bool suppressMoverRecords = false;

private:
    template <typename Fn>
    void ForEachActive(Fn&& fn) {
        for (SinkEntry& e : sinks)
            if (e.sink && e.active) fn(*e.sink);
    }
};

// The system's recorder (NavSystem +0x48 in the original).
Recorder* GetRecorder();
Recorder* NewRecorder();
void DestroyRecorder(Recorder* recorder);  // with its own sink (null is ignored)
void SetRecorder(Recorder* recorder);

// ---- API loggers --------------------------------------------------------------------
struct PlannerSystemParams {
    float navgraphConnectionDist;
};
struct MoverSystemParams {
    float maxSnapOnCreationDist;
};
struct DesiredMotion {
    Vec3 desiredVel;
    float desiredRotSpeed;
};
struct StopSpec {
    bool stopImmediately;
    // NOTE: not part of the replayed spec: the mover hands its goal's stop bytes on, the
    // second of which (always set) tells the walker a stop was requested.
    bool stopRequested = false;
};
struct SpursData {
    const void* spurs;
};
using SpaceHandle = small2::HandleTarget* const*;

// system
void LogEnableBatchProbeProcessing(bool enable);
void LogRelocateWorld(const Vec3* offset);
void LogCoreSystemSimulate(float simTime);
void LogSystemSimulate(float simTime);
void LogCreateSpace(uint32_t spaceId);
void LogDestroySpace(uint32_t spaceId);
void LogEnableSPUModule(uint32_t module, bool enable);
void LogSetSpursData(const SpursData* data);
void LogEnableAsyncSimulation(bool enable);
// Placement of a resource image inside a space (AddResource argument).
struct ResourceOffset {
    Vec3 position;          // +0x00
    float rotation[4];      // +0x0C quaternion, logged as a Rotation
    int32_t layer;          // +0x1C
};
void LogAddResource(SpaceHandle space, const r8::SwappableHeader* image,
                    const ResourceOffset* offset);
void LogRemoveResource(SpaceHandle space, uint32_t image);
void LogSpaceSetPos(SpaceHandle space, const Vec3* pos);
void LogSpaceSetUserData(SpaceHandle space, uint32_t userData);
void LogSpaceSimulate(SpaceHandle space, float simTime);
// planner
void LogLinkEnable(uint32_t linkId, bool enable);
void LogLinkSetLayerMask(uint32_t linkId, uint32_t layerMask);
void LogCollideLineSegmentAndNavGraphInAllSpaces(const Vec3* startPos, const Vec3* endPos,
                                                 uint32_t layer);
void LogEnableHighQualityPathing(bool enable);
void LogEnableAggressiveLinkSnapping(bool enable);
void LogEnableMultiNavGraphStreamConnections(bool enable);
void LogSetPlannerSystemParams(const PlannerSystemParams* params);
// navigators / repulsors
void LogDestroyNavigator(uint32_t replayId);
void LogNavigatorGetPos(uint32_t replayId);
void LogNavigatorGetArea(uint32_t replayId);
void LogNavigatorCalculatePathDistanceToGoal(uint32_t replayId);
void LogNavigatorGetPosInDirection(uint32_t replayId, const Vec3* direction, float distance);
void LogNavigatorClearCachedData(uint32_t replayId);
void LogNavigatorEnableRepulsor(uint32_t replayId, bool enable);
void LogDestroyRepulsor(uint32_t repulsorId);
void LogRepulsorSetPos(uint32_t repulsorId, const Vec3* pos);
void LogRepulsorSetVel(uint32_t repulsorId, const Vec3* vel);
void LogRepulsorSetBulk(uint32_t repulsorId, float bulk);
void LogRepulsorSetRepulsorType(uint32_t repulsorId, uint32_t type);
void LogRepulsorSetMultiplier(uint32_t repulsorId, float multiplier);
void LogRepulsorSetIdentityFlags(uint32_t repulsorId, uint32_t flags);
void LogNavigatorEnableConstraintSolver(bool enable);
// movers
void LogDestroyMover(uint32_t replayId);
void LogMoverStop(uint32_t replayId, const StopSpec* spec);
void LogMoverForceUseOfClientMotion(uint32_t replayId, bool enable);
void LogMoverSetClientMotionSkidTurnAllowed(uint32_t replayId, bool enable);
void LogMoverForceSnapToNavgraphForCreateAndTeleport(bool enable);
void LogMoverFreeze(uint32_t replayId, bool freeze);
void LogMoverFreezeTranslation(uint32_t replayId, bool freeze);
void LogMoverEnablePuppetMode(uint32_t replayId, bool enable);
void LogMoverSetPuppetPos(uint32_t replayId, const Vec3* pos);
void LogMoverSetPuppetRot(uint32_t replayId, const Rotation* rot);
void LogMoverEnableCustomLinkMode(uint32_t replayId, bool enable);
void LogMoverSetCustomLinkPos(uint32_t replayId, const Vec3* pos);
void LogMoverSetCustomLinkRot(uint32_t replayId, const Rotation* rot);
void LogMoverSwapToDefaultJump(uint32_t replayId, const float* initialSpeed);
void LogMoverOrientInDirectionOfTravel(uint32_t replayId);
void LogMoverOrientStrictlyInDirectionOfTravel(uint32_t replayId);
void LogMoverOrientTowardsTargetPos(uint32_t replayId, const Vec3* targetPos);
void LogMoverOrientInDirection(uint32_t replayId, const Vec3* dir);
void LogMoverSetSpeedX(uint32_t replayId, float speed);
void LogMoverSetSlowTime(uint32_t replayId, float slowTime);
void LogMoverSetFlockID(uint32_t replayId, uint32_t flockId);
void LogMoverSetExternalForce(uint32_t replayId, const Vec3* force);
void LogMoverReachedGoal(uint32_t replayId, bool reachedGoal);
void LogMoverIsWaitingAtLink(uint32_t replayId, bool waiting);
void LogMoverIsBlockedByRepulsor(uint32_t replayId, bool blocked);
void LogMoverGetClosestReachablePos(uint32_t replayId, const Vec3* pos);
void LogMoverCalculateNextNCorners(uint32_t replayId, int32_t maxNumCorners);
void LogMoverCalculatePathDistanceToGoal(uint32_t replayId);
void LogMoverEnableRepulsor(uint32_t replayId, bool enable);
void LogMoverTurnToEnd(uint32_t replayId, const Vec3* forwardVec);
void LogMoverOverrideColor(uint32_t replayId, const Color* color);
void LogMoverGetDesiredMotion(uint32_t replayId, const DesiredMotion* motion);
void LogMoverApplyClientMotion(uint32_t replayId, const Vec3* vel, float rotSpeed);
void LogEnableDistributedSteeringUpdates(bool enable);
void LogSetMoverSystemParams(const MoverSystemParams* params);

}  // namespace navpower::replay

// NavPower replay recorder and API call loggers. See NavReplay.h.
#include "middleware/navpower/NavReplay.h"

#include <algorithm>
#include <new>

#include "middleware/navpower/NavRound8.h"

namespace navpower::replay {

namespace {
Recorder* g_recorder = nullptr;
}

Recorder* GetRecorder() { return g_recorder; }
void SetRecorder(Recorder* recorder) { g_recorder = recorder; }

// @func 0x00676618 NewRecorder
Recorder* NewRecorder() { return new (r8::Memory().Allocate(sizeof(Recorder), r8::g_listCategory)) Recorder(); }

// @func 0x00A768FC Recorder::~Recorder
// @func 0x00A76968 Recorder::~Recorder  (deleting destructor)
Recorder::~Recorder() = default;
void Recorder::operator delete(void* p) { r8::Memory().Free(p); }

// @func 0x00675244 Recorder::HasOwnedSink
bool Recorder::HasOwnedSink() const {
    return std::any_of(sinks.begin(), sinks.end(), [](const SinkEntry& e) { return e.sink && !e.clientOwned; });
}

// @func 0x006752E0 Recorder::RemoveOwnedSink
void Recorder::RemoveOwnedSink() {
    auto it = std::find_if(sinks.begin(), sinks.end(), [](const SinkEntry& e) { return !e.clientOwned; });
    if (it == sinks.end()) return;
    delete it->sink;
    sinks.erase(it);
}

// @func 0x0067669C DestroyRecorder
void DestroyRecorder(Recorder* recorder) {
    if (!recorder) return;
    if (recorder->HasOwnedSink()) recorder->RemoveOwnedSink();
    delete recorder;
}

// @func 0x006754F8 Recorder::BeginRecord
Recorder* Recorder::BeginRecord(int32_t category, uint16_t opcode, const char* name,
                                uint32_t context) {
    if (suppressMoverRecords && (category == kCategoryMover || category == kCategoryMoverAux))
        return nullptr;
    if (sinks.empty() || inRecord) return nullptr;
    for (SinkEntry& e : sinks)
        if (e.sink) e.active = e.sink->BeginRecord(category, opcode, name, context);
    inRecord = true;
    return this;
}

// @func 0x00676520 Recorder::EndRecord
void Recorder::EndRecord() {
    if (sinks.empty() || !inRecord) return;
    inRecord = false;
    for (SinkEntry& e : sinks) {
        if (e.sink && e.active) {
            e.sink->EndRecord();
            e.active = false;
        }
    }
}

// Each write is forwarded to every sink that accepted the current record.
// @func 0x00675DE8 Recorder::WriteMarker2
void Recorder::WriteMarker2(const char* name) { ForEachActive([&](RecordSink& s) { s.WriteMarker2(name); }); }
// @func 0x00675418 Recorder::WriteMarker3
void Recorder::WriteMarker3(const char* name) { ForEachActive([&](RecordSink& s) { s.WriteMarker3(name); }); }
// @func 0x00676440 Recorder::WriteMarker4
void Recorder::WriteMarker4(const char* name) { ForEachActive([&](RecordSink& s) { s.WriteMarker4(name); }); }
// @func 0x00676364 Recorder::WriteInt
void Recorder::WriteInt(const char* name, int32_t value) {
    ForEachActive([&](RecordSink& s) { s.WriteInt(name, value); });
}
// @func 0x00676274 Recorder::WriteU8
void Recorder::WriteU8(const char* name, uint8_t value, uint32_t hex) {
    ForEachActive([&](RecordSink& s) { s.WriteU8(name, value, hex); });
}
// @func 0x00676184 Recorder::WriteU16
void Recorder::WriteU16(const char* name, uint16_t value, uint32_t hex) {
    ForEachActive([&](RecordSink& s) { s.WriteU16(name, value, hex); });
}
// @func 0x00676094 Recorder::WriteU32
void Recorder::WriteU32(const char* name, uint32_t value, uint32_t hex) {
    ForEachActive([&](RecordSink& s) { s.WriteU32(name, value, hex); });
}
// @func 0x00675FA8 Recorder::WriteU64
void Recorder::WriteU64(const char* name, uint64_t value, uint32_t hex) {
    ForEachActive([&](RecordSink& s) { s.WriteU64(name, value, hex); });
}
// @func 0x00675EC8 Recorder::WriteBool
void Recorder::WriteBool(const char* name, bool value) {
    ForEachActive([&](RecordSink& s) { s.WriteBool(name, value); });
}
// @func 0x00675D08 Recorder::WriteFloat
void Recorder::WriteFloat(const char* name, float value) {
    ForEachActive([&](RecordSink& s) { s.WriteFloat(name, value); });
}
// @func 0x00675C28 Recorder::WriteVec3
void Recorder::WriteVec3(const char* name, const Vec3* value) {
    ForEachActive([&](RecordSink& s) { s.WriteVec3(name, value); });
}
// @func 0x00675B48 Recorder::WriteRotation
void Recorder::WriteRotation(const char* name, const Rotation* value) {
    ForEachActive([&](RecordSink& s) { s.WriteRotation(name, value); });
}
// @func 0x00675A68 Recorder::WriteSlot14
void Recorder::WriteSlot14(const char* name, const Slot14Value* value) {
    ForEachActive([&](RecordSink& s) { s.WriteSlot14(name, value); });
}
// @func 0x00675988 Recorder::WriteColor
void Recorder::WriteColor(const char* name, const Color* value) {
    ForEachActive([&](RecordSink& s) { s.WriteColor(name, value); });
}
// @func 0x006758A8 Recorder::WriteString
void Recorder::WriteString(const char* name, const char* value, const char* extra) {
    ForEachActive([&](RecordSink& s) { s.WriteString(name, value, extra); });
}
// @func 0x006757CC Recorder::WriteBlob
void Recorder::WriteBlob(const void* data, uint32_t size) {
    ForEachActive([&](RecordSink& s) { s.WriteBlob(data, size); });
}
// @func 0x00675700 Recorder::BeginStruct
void Recorder::BeginStruct(const char* name) { ForEachActive([&](RecordSink& s) { s.BeginStruct(name); }); }
// @func 0x00675644 Recorder::EndStruct
void Recorder::EndStruct() { ForEachActive([](RecordSink& s) { s.EndStruct(); }); }

// ---- API loggers ----------------------------------------------------------------------
namespace {
Recorder* Begin(Category category, uint16_t opcode, const char* name) {
    Recorder* rec = GetRecorder();
    return rec ? rec->BeginRecord(category, opcode, name, 0) : nullptr;
}
void End() { GetRecorder()->EndRecord(); }
uint32_t SpaceId(SpaceHandle space) { return static_cast<uint32_t>(small2::GetHandleId(space)); }
}  // namespace

// @func 0x0067DF54 LogEnableBatchProbeProcessing
void LogEnableBatchProbeProcessing(bool enable) {
    if (Recorder* rec = Begin(kCategorySystem, 0x00, "EnableBatchProbeProcessing")) {
        rec->WriteBool("enable", enable);
        End();
    }
}

// @func 0x0067DEB4 LogRelocateWorld
void LogRelocateWorld(const Vec3* offset) {
    if (Recorder* rec = Begin(kCategorySystem, 0x05, "RelocateWorld")) {
        rec->WriteVec3("offset", offset);
        End();
    }
}

// @func 0x0067DE18 LogCoreSystemSimulate
void LogCoreSystemSimulate(float simTime) {
    if (Recorder* rec = Begin(kCategorySystem, 0x06, "CoreSystemSimulate")) {
        rec->WriteFloat("simTime", simTime);
        End();
    }
}

// @func 0x0067DD7C LogSystemSimulate
void LogSystemSimulate(float simTime) {
    if (Recorder* rec = Begin(kCategorySystem, 0x07, "SystemSimulate")) {
        rec->WriteFloat("simTime", simTime);
        End();
    }
}

// @func 0x0067DCDC LogCreateSpace
void LogCreateSpace(uint32_t spaceId) {
    if (Recorder* rec = Begin(kCategorySystem, 0x0D, "CreateSpace")) {
        rec->WriteU32("spaceID", spaceId, 0);
        End();
    }
}

// @func 0x0067DC3C LogDestroySpace
void LogDestroySpace(uint32_t spaceId) {
    if (Recorder* rec = Begin(kCategorySystem, 0x0E, "DestroySpace")) {
        rec->WriteU32("spaceID", spaceId, 0);
        End();
    }
}

// @func 0x0067DB58 LogEnableSPUModule
void LogEnableSPUModule(uint32_t module, bool enable) {
    if (Recorder* rec = Begin(kCategorySystem, 0x0F, "EnableSPUModule")) {
        rec->WriteU32("module", module, 0);
        rec->WriteBool("enable", enable);
        End();
    }
}

// @func 0x0067DAAC LogSetSpursData
void LogSetSpursData(const SpursData* data) {
    if (Recorder* rec = Begin(kCategorySystem, 0x10, "SetSpursData")) {
        rec->WriteBool("spursEnabled", data->spurs != nullptr);
        End();
    }
}

// @func 0x0067DA10 LogEnableAsyncSimulation
void LogEnableAsyncSimulation(bool enable) {
    if (Recorder* rec = Begin(kCategorySystem, 0x11, "EnableAsyncSimulation")) {
        rec->WriteBool("enable", enable);
        End();
    }
}

// @func 0x0067E4A8 LogAddResource
// Logs the placement and then the whole resource image, so a replay can rebuild the space.
void LogAddResource(SpaceHandle space, const r8::SwappableHeader* image,
                    const ResourceOffset* offset) {
    if (Recorder* rec = Begin(kCategorySystem, 0x03, "AddResource")) {
        rec->WriteU32("spaceID", SpaceId(space), 0);
        rec->WriteVec3("position_offset", &offset->position);
        rec->WriteRotation("rotation_offset", reinterpret_cast<const Rotation*>(offset->rotation));
        rec->WriteInt("layer_offset", offset->layer);
        // NOTE: the original logs the 32-bit image address; the port logs its low 32 bits.
        rec->WriteU32("image_ptr", static_cast<uint32_t>(reinterpret_cast<uintptr_t>(image)), 1);
        const uint32_t size = static_cast<uint32_t>(image->EndOffset());
        rec->WriteU32("image_size", size, 0);
        rec->WriteBlob(image, size);
        End();
    }
}

// @func 0x0067E3B4 LogRemoveResource
void LogRemoveResource(SpaceHandle space, uint32_t image) {
    if (Recorder* rec = Begin(kCategorySystem, 0x04, "RemoveResource")) {
        rec->WriteU32("spaceID", SpaceId(space), 0);
        rec->WriteU32("image_ptr", image, 1);
        End();
    }
}

// @func 0x0067E2C4 LogSpaceSetPos
void LogSpaceSetPos(SpaceHandle space, const Vec3* pos) {
    if (Recorder* rec = Begin(kCategorySystem, 0x09, "SpaceHandle::SetPos")) {
        rec->WriteU32("spaceID", SpaceId(space), 0);
        rec->WriteVec3("pos", pos);
        End();
    }
}

// @func 0x0067E0E0 LogSpaceSetUserData
void LogSpaceSetUserData(SpaceHandle space, uint32_t userData) {
    if (Recorder* rec = Begin(kCategorySystem, 0x0B, "SpaceHandle::SetUserData")) {
        rec->WriteU32("spaceID", SpaceId(space), 0);
        rec->WriteU32("userData", userData, 0);
        End();
    }
}

// @func 0x0067DFF0 LogSpaceSimulate
void LogSpaceSimulate(SpaceHandle space, float simTime) {
    if (Recorder* rec = Begin(kCategorySystem, 0x0C, "SpaceHandle::Simulate")) {
        rec->WriteU32("spaceID", SpaceId(space), 0);
        rec->WriteFloat("simTime", simTime);
        End();
    }
}

// @func 0x0063A330 LogLinkEnable
void LogLinkEnable(uint32_t linkId, bool enable) {
    if (Recorder* rec = Begin(kCategoryPlanner, 0x05, "LinkEnable")) {
        rec->WriteU32("linkID", linkId, 0);
        rec->WriteBool("enable", enable);
        End();
    }
}

// @func 0x0063A248 LogLinkSetLayerMask
void LogLinkSetLayerMask(uint32_t linkId, uint32_t layerMask) {
    if (Recorder* rec = Begin(kCategoryPlanner, 0x06, "LinkSetLayerMask")) {
        rec->WriteU32("linkID", linkId, 0);
        rec->WriteU32("layerMask", layerMask, 0);
        End();
    }
}

// @func 0x0063A08C LogCollideLineSegmentAndNavGraphInAllSpaces
void LogCollideLineSegmentAndNavGraphInAllSpaces(const Vec3* startPos, const Vec3* endPos, uint32_t layer) {
    if (Recorder* rec = Begin(kCategoryPlanner, 0x0C, "CollideLineSegmentAndNavGraphInAllSpaces")) {
        rec->WriteVec3("startPos", startPos);
        rec->WriteVec3("endPos", endPos);
        rec->WriteU32("layer", layer, 0);
        End();
    }
}

// @func 0x00639F50 LogEnableHighQualityPathing
void LogEnableHighQualityPathing(bool enable) {
    if (Recorder* rec = Begin(kCategoryPlanner, 0x21, "EnableHighQualityPathing")) {
        rec->WriteBool("enable", enable);
        End();
    }
}

// @func 0x00639EB4 LogEnableAggressiveLinkSnapping
void LogEnableAggressiveLinkSnapping(bool enable) {
    if (Recorder* rec = Begin(kCategoryPlanner, 0x22, "EnableAggressiveLinkSnapping")) {
        rec->WriteBool("enable", enable);
        End();
    }
}

// @func 0x00639E18 LogEnableMultiNavGraphStreamConnections
void LogEnableMultiNavGraphStreamConnections(bool enable) {
    if (Recorder* rec = Begin(kCategoryPlanner, 0x23, "EnableMultiNavGraphStreamConnections")) {
        rec->WriteBool("enable", enable);
        End();
    }
}

// @func 0x00639D7C LogSetPlannerSystemParams
void LogSetPlannerSystemParams(const PlannerSystemParams* params) {
    if (Recorder* rec = Begin(kCategoryPlanner, 0x24, "SetPlannerSystemParams")) {
        rec->WriteFloat("m_navgraphConnectionDist", params->navgraphConnectionDist);
        End();
    }
}

// @func 0x006C6DB0 LogDestroyNavigator
void LogDestroyNavigator(uint32_t replayId) {
    if (Recorder* rec = Begin(kCategoryNavigator, 0x01, "DestroyNavigator")) {
        rec->WriteU32("replayID", replayId, 0);
        End();
    }
}

// @func 0x006C6D10 LogNavigatorGetPos
void LogNavigatorGetPos(uint32_t replayId) {
    if (Recorder* rec = Begin(kCategoryNavigator, 0x03, "NavigatorGetPos")) {
        rec->WriteU32("replayID", replayId, 0);
        End();
    }
}

// @func 0x006C6C70 LogNavigatorGetArea
void LogNavigatorGetArea(uint32_t replayId) {
    if (Recorder* rec = Begin(kCategoryNavigator, 0x04, "NavigatorGetArea")) {
        rec->WriteU32("replayID", replayId, 0);
        End();
    }
}

// @func 0x006C6BD0 LogNavigatorCalculatePathDistanceToGoal
void LogNavigatorCalculatePathDistanceToGoal(uint32_t replayId) {
    if (Recorder* rec = Begin(kCategoryNavigator, 0x08, "NavigatorCalculatePathDistanceToGoal")) {
        rec->WriteU32("replayID", replayId, 0);
        End();
    }
}

// @func 0x006C6AB4 LogNavigatorGetPosInDirection
void LogNavigatorGetPosInDirection(uint32_t replayId, const Vec3* direction, float distance) {
    if (Recorder* rec = Begin(kCategoryNavigator, 0x0A, "NavigatorGetPosInDirection")) {
        rec->WriteU32("replayID", replayId, 0);
        rec->WriteVec3("direction", direction);
        rec->WriteFloat("distance", distance);
        End();
    }
}

// @func 0x006C6A14 LogNavigatorClearCachedData
void LogNavigatorClearCachedData(uint32_t replayId) {
    if (Recorder* rec = Begin(kCategoryNavigator, 0x0B, "NavigatorClearCachedData")) {
        rec->WriteU32("replayID", replayId, 0);
        End();
    }
}

// @func 0x006C6758 LogNavigatorEnableRepulsor
void LogNavigatorEnableRepulsor(uint32_t replayId, bool enable) {
    if (Recorder* rec = Begin(kCategoryNavigator, 0x0E, "NavigatorEnableRepulsor")) {
        rec->WriteU32("replayID", replayId, 0);
        rec->WriteBool("enable", enable);
        End();
    }
}

// @func 0x006C66B8 LogDestroyRepulsor
void LogDestroyRepulsor(uint32_t repulsorId) {
    if (Recorder* rec = Begin(kCategoryNavigator, 0x10, "DestroyRepulsor")) {
        rec->WriteU32("repulsorID", repulsorId, 0);
        End();
    }
}

// @func 0x006C65D4 LogRepulsorSetPos
void LogRepulsorSetPos(uint32_t repulsorId, const Vec3* pos) {
    if (Recorder* rec = Begin(kCategoryNavigator, 0x11, "RepulsorSetPos")) {
        rec->WriteU32("repulsorID", repulsorId, 0);
        rec->WriteVec3("pos", pos);
        End();
    }
}

// @func 0x006C64F0 LogRepulsorSetVel
void LogRepulsorSetVel(uint32_t repulsorId, const Vec3* vel) {
    if (Recorder* rec = Begin(kCategoryNavigator, 0x12, "RepulsorSetVel")) {
        rec->WriteU32("repulsorID", repulsorId, 0);
        rec->WriteVec3("vel", vel);
        End();
    }
}

// @func 0x006C6350 LogRepulsorSetBulk
void LogRepulsorSetBulk(uint32_t repulsorId, float bulk) {
    if (Recorder* rec = Begin(kCategoryNavigator, 0x14, "RepulsorSetBulk")) {
        rec->WriteU32("repulsorID", repulsorId, 0);
        rec->WriteFloat("bulk", bulk);
        End();
    }
}

// @func 0x006C6268 LogRepulsorSetRepulsorType
void LogRepulsorSetRepulsorType(uint32_t repulsorId, uint32_t type) {
    if (Recorder* rec = Begin(kCategoryNavigator, 0x15, "RepulsorSetRepulsorType")) {
        rec->WriteU32("repulsorID", repulsorId, 0);
        rec->WriteU32("repulsorType", type, 0);
        End();
    }
}

// @func 0x006C6184 LogRepulsorSetMultiplier
void LogRepulsorSetMultiplier(uint32_t repulsorId, float multiplier) {
    if (Recorder* rec = Begin(kCategoryNavigator, 0x16, "RepulsorSetMultiplier")) {
        rec->WriteU32("repulsorID", repulsorId, 0);
        rec->WriteFloat("multiplier", multiplier);
        End();
    }
}

// @func 0x006C609C LogRepulsorSetIdentityFlags
void LogRepulsorSetIdentityFlags(uint32_t repulsorId, uint32_t flags) {
    if (Recorder* rec = Begin(kCategoryNavigator, 0x17, "RepulsorSetIdentityFlags")) {
        rec->WriteU32("repulsorID", repulsorId, 0);
        rec->WriteU32("identityFlags", flags, 0);
        End();
    }
}

// @func 0x006C5E78 LogNavigatorEnableConstraintSolver
void LogNavigatorEnableConstraintSolver(bool enable) {
    if (Recorder* rec = Begin(kCategoryNavigator, 0x1A, "NavigatorEnableConstraintSolver")) {
        rec->WriteBool("enable", enable);
        End();
    }
}

// @func 0x006BA1D0 LogDestroyMover
void LogDestroyMover(uint32_t replayId) {
    if (Recorder* rec = Begin(kCategoryMover, 0x01, small::GetMoverCommandName(0x01))) {
        rec->WriteU32("replayID", replayId, 0);
        End();
    }
}

// @func 0x006B9E2C LogMoverStop
void LogMoverStop(uint32_t replayId, const StopSpec* spec) {
    if (Recorder* rec = Begin(kCategoryMover, 0x04, small::GetMoverCommandName(0x04))) {
        rec->WriteU32("replayID", replayId, 0);
        rec->BeginStruct("StopSpec");
        rec->WriteBool("m_stopImmediately", spec->stopImmediately);
        rec->EndStruct();
        End();
    }
}

// @func 0x006B9C0C LogMoverForceUseOfClientMotion
void LogMoverForceUseOfClientMotion(uint32_t replayId, bool enable) {
    if (Recorder* rec = Begin(kCategoryMover, 0x06, small::GetMoverCommandName(0x06))) {
        rec->WriteU32("replayID", replayId, 0);
        rec->WriteBool("bEnable", enable);
        End();
    }
}

// @func 0x006B9B24 LogMoverSetClientMotionSkidTurnAllowed
void LogMoverSetClientMotionSkidTurnAllowed(uint32_t replayId, bool enable) {
    if (Recorder* rec = Begin(kCategoryMover, 0x07, small::GetMoverCommandName(0x07))) {
        rec->WriteU32("replayID", replayId, 0);
        rec->WriteBool("bEnable", enable);
        End();
    }
}

// @func 0x006B9A84 LogMoverForceSnapToNavgraphForCreateAndTeleport
void LogMoverForceSnapToNavgraphForCreateAndTeleport(bool enable) {
    if (Recorder* rec = Begin(kCategoryMover, 0x08, small::GetMoverCommandName(0x08))) {
        rec->WriteBool("bEnable", enable);
        End();
    }
}

// @func 0x006B9898 LogMoverFreeze
void LogMoverFreeze(uint32_t replayId, bool freeze) {
    if (Recorder* rec = Begin(kCategoryMover, 0x0A, small::GetMoverCommandName(0x0A))) {
        rec->WriteU32("replayID", replayId, 0);
        rec->WriteBool("freeze", freeze);
        End();
    }
}

// @func 0x006B90EC LogMoverFreezeTranslation
void LogMoverFreezeTranslation(uint32_t replayId, bool freeze) {
    if (Recorder* rec = Begin(kCategoryMover, 0x0B, small::GetMoverCommandName(0x0B))) {
        rec->WriteU32("replayID", replayId, 0);
        rec->WriteBool("freeze", freeze);
        End();
    }
}

// @func 0x006B97B0 LogMoverEnablePuppetMode
void LogMoverEnablePuppetMode(uint32_t replayId, bool enable) {
    if (Recorder* rec = Begin(kCategoryMover, 0x0C, small::GetMoverCommandName(0x0C))) {
        rec->WriteU32("replayID", replayId, 0);
        rec->WriteBool("enable", enable);
        End();
    }
}

// @func 0x006B96C8 LogMoverSetPuppetPos
void LogMoverSetPuppetPos(uint32_t replayId, const Vec3* pos) {
    if (Recorder* rec = Begin(kCategoryMover, 0x0D, small::GetMoverCommandName(0x0D))) {
        rec->WriteU32("replayID", replayId, 0);
        rec->WriteVec3("pos", pos);
        End();
    }
}

// @func 0x006B95E0 LogMoverSetPuppetRot
void LogMoverSetPuppetRot(uint32_t replayId, const Rotation* rot) {
    if (Recorder* rec = Begin(kCategoryMover, 0x0E, small::GetMoverCommandName(0x0E))) {
        rec->WriteU32("replayID", replayId, 0);
        rec->WriteRotation("rot", rot);
        End();
    }
}

// @func 0x006B94F8 LogMoverEnableCustomLinkMode
void LogMoverEnableCustomLinkMode(uint32_t replayId, bool enable) {
    if (Recorder* rec = Begin(kCategoryMover, 0x0F, small::GetMoverCommandName(0x0F))) {
        rec->WriteU32("replayID", replayId, 0);
        rec->WriteBool("enable", enable);
        End();
    }
}

// @func 0x006B9410 LogMoverSetCustomLinkPos
void LogMoverSetCustomLinkPos(uint32_t replayId, const Vec3* pos) {
    if (Recorder* rec = Begin(kCategoryMover, 0x10, small::GetMoverCommandName(0x10))) {
        rec->WriteU32("replayID", replayId, 0);
        rec->WriteVec3("pos", pos);
        End();
    }
}

// @func 0x006B9328 LogMoverSetCustomLinkRot
void LogMoverSetCustomLinkRot(uint32_t replayId, const Rotation* rot) {
    if (Recorder* rec = Begin(kCategoryMover, 0x11, small::GetMoverCommandName(0x11))) {
        rec->WriteU32("replayID", replayId, 0);
        rec->WriteRotation("rot", rot);
        End();
    }
}

// @func 0x006B9048 LogMoverOrientInDirectionOfTravel
void LogMoverOrientInDirectionOfTravel(uint32_t replayId) {
    if (Recorder* rec = Begin(kCategoryMover, 0x13, small::GetMoverCommandName(0x13))) {
        rec->WriteU32("replayID", replayId, 0);
        End();
    }
}

// @func 0x006B8FA4 LogMoverOrientStrictlyInDirectionOfTravel
void LogMoverOrientStrictlyInDirectionOfTravel(uint32_t replayId) {
    if (Recorder* rec = Begin(kCategoryMover, 0x14, small::GetMoverCommandName(0x14))) {
        rec->WriteU32("replayID", replayId, 0);
        End();
    }
}

// @func 0x006B8EBC LogMoverOrientTowardsTargetPos
void LogMoverOrientTowardsTargetPos(uint32_t replayId, const Vec3* targetPos) {
    if (Recorder* rec = Begin(kCategoryMover, 0x15, small::GetMoverCommandName(0x15))) {
        rec->WriteU32("replayID", replayId, 0);
        rec->WriteVec3("targetPos", targetPos);
        End();
    }
}

// @func 0x006B8DD4 LogMoverOrientInDirection
void LogMoverOrientInDirection(uint32_t replayId, const Vec3* dir) {
    if (Recorder* rec = Begin(kCategoryMover, 0x16, small::GetMoverCommandName(0x16))) {
        rec->WriteU32("replayID", replayId, 0);
        rec->WriteVec3("dir", dir);
        End();
    }
}

// @func 0x006B8C2C LogMoverSetSpeedX
void LogMoverSetSpeedX(uint32_t replayId, float speed) {
    if (Recorder* rec = Begin(kCategoryMover, 0x18, small::GetMoverCommandName(0x18))) {
        rec->WriteU32("replayID", replayId, 0);
        rec->WriteFloat("speedX", speed);
        End();
    }
}

// @func 0x006B8B44 LogMoverSetSlowTime
void LogMoverSetSlowTime(uint32_t replayId, float slowTime) {
    if (Recorder* rec = Begin(kCategoryMover, 0x19, small::GetMoverCommandName(0x19))) {
        rec->WriteU32("replayID", replayId, 0);
        rec->WriteFloat("slowTime", slowTime);
        End();
    }
}

// @func 0x006B8A58 LogMoverSetFlockID
void LogMoverSetFlockID(uint32_t replayId, uint32_t flockId) {
    if (Recorder* rec = Begin(kCategoryMover, 0x1A, small::GetMoverCommandName(0x1A))) {
        rec->WriteU32("replayID", replayId, 0);
        rec->WriteU32("flockID", flockId, 0);
        End();
    }
}

// @func 0x006B8970 LogMoverSetExternalForce
void LogMoverSetExternalForce(uint32_t replayId, const Vec3* force) {
    if (Recorder* rec = Begin(kCategoryMover, 0x1B, small::GetMoverCommandName(0x1B))) {
        rec->WriteU32("replayID", replayId, 0);
        rec->WriteVec3("force", force);
        End();
    }
}

// @func 0x006B8888 LogMoverReachedGoal
void LogMoverReachedGoal(uint32_t replayId, bool reachedGoal) {
    if (Recorder* rec = Begin(kCategoryMover, 0x1C, small::GetMoverCommandName(0x1C))) {
        rec->WriteU32("replayID", replayId, 0);
        rec->WriteBool("reachedGoal", reachedGoal);
        End();
    }
}

// @func 0x006B87A0 LogMoverIsWaitingAtLink
void LogMoverIsWaitingAtLink(uint32_t replayId, bool waiting) {
    if (Recorder* rec = Begin(kCategoryMover, 0x1D, small::GetMoverCommandName(0x1D))) {
        rec->WriteU32("replayID", replayId, 0);
        rec->WriteBool("isWaitingAtLink", waiting);
        End();
    }
}

// @func 0x006B86B8 LogMoverIsBlockedByRepulsor
void LogMoverIsBlockedByRepulsor(uint32_t replayId, bool blocked) {
    if (Recorder* rec = Begin(kCategoryMover, 0x1E, small::GetMoverCommandName(0x1E))) {
        rec->WriteU32("replayID", replayId, 0);
        rec->WriteBool("isBlockedByRepulsor", blocked);
        End();
    }
}

// @func 0x006B85D0 LogMoverGetClosestReachablePos
void LogMoverGetClosestReachablePos(uint32_t replayId, const Vec3* pos) {
    if (Recorder* rec = Begin(kCategoryMover, 0x1F, small::GetMoverCommandName(0x1F))) {
        rec->WriteU32("replayID", replayId, 0);
        rec->WriteVec3("pos", pos);
        End();
    }
}

// @func 0x006B83E4 LogMoverCalculateNextNCorners
void LogMoverCalculateNextNCorners(uint32_t replayId, int32_t maxNumCorners) {
    if (Recorder* rec = Begin(kCategoryMover, 0x21, small::GetMoverCommandName(0x21))) {
        rec->WriteU32("replayID", replayId, 0);
        rec->WriteInt("maxNumCorners", maxNumCorners);
        End();
    }
}

// @func 0x006B8340 LogMoverCalculatePathDistanceToGoal
void LogMoverCalculatePathDistanceToGoal(uint32_t replayId) {
    if (Recorder* rec = Begin(kCategoryMover, 0x22, small::GetMoverCommandName(0x22))) {
        rec->WriteU32("replayID", replayId, 0);
        End();
    }
}

// @func 0x006B7F28 LogMoverEnableRepulsor
void LogMoverEnableRepulsor(uint32_t replayId, bool enable) {
    if (Recorder* rec = Begin(kCategoryMover, 0x25, small::GetMoverCommandName(0x25))) {
        rec->WriteU32("replayID", replayId, 0);
        rec->WriteBool("enable", enable);
        End();
    }
}

// @func 0x006B7CF0 LogMoverOverrideColor
void LogMoverOverrideColor(uint32_t replayId, const Color* color) {
    if (Recorder* rec = Begin(kCategoryMover, 0x28, small::GetMoverCommandName(0x28))) {
        rec->WriteU32("replayID", replayId, 0);
        rec->WriteColor("color", color);
        End();
    }
}

// @func 0x006B7A64 LogMoverGetDesiredMotion
void LogMoverGetDesiredMotion(uint32_t replayId, const DesiredMotion* motion) {
    if (Recorder* rec = Begin(kCategoryMover, 0x2A, small::GetMoverCommandName(0x2A))) {
        rec->WriteU32("replayID", replayId, 0);
        rec->WriteVec3("m_desiredVel", &motion->desiredVel);
        rec->WriteFloat("m_desiredRotSpeed", motion->desiredRotSpeed);
        End();
    }
}

// @func 0x006B7944 LogMoverApplyClientMotion
void LogMoverApplyClientMotion(uint32_t replayId, const Vec3* vel, float rotSpeed) {
    if (Recorder* rec = Begin(kCategoryMover, 0x2B, small::GetMoverCommandName(0x2B))) {
        rec->WriteU32("replayID", replayId, 0);
        rec->WriteVec3("vel", vel);
        rec->WriteFloat("rotSpeed", rotSpeed);
        End();
    }
}

// @func 0x006B7784 LogEnableDistributedSteeringUpdates
void LogEnableDistributedSteeringUpdates(bool enable) {
    if (Recorder* rec = Begin(kCategoryMover, 0x2D, small::GetMoverCommandName(0x2D))) {
        rec->WriteBool("enable", enable);
        End();
    }
}

// @func 0x006B74A0 LogSetMoverSystemParams
void LogSetMoverSystemParams(const MoverSystemParams* params) {
    if (Recorder* rec = Begin(kCategoryMover, 0x2F, small::GetMoverCommandName(0x2F))) {
        rec->BeginStruct("MoverSystemParams");
        rec->WriteFloat("m_maxSnapOnCreationDist", params->maxSnapOnCreationDist);
        rec->EndStruct();
        End();
    }
}

// @func 0x006B91D4 LogMoverSwapToDefaultJump
void LogMoverSwapToDefaultJump(uint32_t replayId, const float* initialSpeed) {
    if (Recorder* rec = Begin(kCategoryMover, 0x12, small::GetMoverCommandName(0x12))) {
        rec->WriteU32("replayID", replayId, 0);
        rec->WriteBool("useInitialSpeed", initialSpeed != nullptr);
        if (initialSpeed) rec->WriteFloat("InitialSpeed", *initialSpeed);
        End();
    }
}

// @func 0x006B7DDC LogMoverTurnToEnd
void LogMoverTurnToEnd(uint32_t replayId, const Vec3* forwardVec) {
    if (Recorder* rec = Begin(kCategoryMover, 0x26, small::GetMoverCommandName(0x26))) {
        rec->WriteU32("replayID", replayId, 0);
        rec->WriteBool("useForwardVec", forwardVec != nullptr);
        if (forwardVec) rec->WriteVec3("ForwardVec", forwardVec);
        End();
    }
}

}  // namespace navpower::replay

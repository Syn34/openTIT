// Replay logging of planner queries that take navigation-graph areas.
#include "middleware/navpower/NavAreaReplay.h"

namespace navpower::replay {

using area::Area;
using area::AreaHandle;
using area::Graph;

namespace {

// Identifies a non-dynamic area within its graph.
void WriteAreaLocation(RecordWriter& w, const Graph* graph, const Area* area) {
    w.WriteBool("IsAllocated", area->IsAllocated());
    if (area->IsAllocated()) {
        w.WriteU32("IndexOfAllocatedArea", static_cast<uint32_t>(graph->dynamicAreas_64.IndexOf(area)), 0);
    } else {
        const auto offset = reinterpret_cast<const uint8_t*>(area) - graph->areaBase_8;
        w.WriteU32("StaticAreaOffset", static_cast<uint32_t>(offset), 0);
    }
}

}  // namespace

// @func 0x0063B3AC WriteAreaHandle
void WriteAreaHandle(RecordWriter& w, const AreaHandle& handle) {
    w.BeginStruct("AreaHandle");
    if (!handle.IsLive()) {
        w.WriteBool("IsValid", false);
        w.EndStruct();
        return;
    }
    w.WriteBool("IsValid", true);
    const area::Space* space = handle.space;
    w.WriteU32("spaceID", space ? space->id_8 : 0xFFFFFFFFu, 0);

    const Area* area = handle.area;
    const uint32_t layer = area->PlanLayer();
    const uint32_t graphIndex = area->GraphIndex();
    const Graph* graph = space->FindGraph(layer, graphIndex);
    w.WriteU32("PlanLayer", layer, 0);
    w.WriteU32("GraphIndex", graphIndex, 0);

    if (!area->IsDynamic()) {
        WriteAreaLocation(w, graph, area);
        w.WriteBool("IsDynamic", false);
    } else {
        // A dynamic area is found through the area it was carved from.
        const Area* owner = graph->FindSubAreaOwner(area);
        WriteAreaLocation(w, graph, owner);
        w.WriteBool("IsDynamic", true);
        const int index = owner->subAreas_4 ? owner->subAreas_4->IndexOf(area) : -1;
        w.WriteInt("DynamicAreaIndex", index);
    }
    w.EndStruct();
}

// @func 0x0063B7B4 WriteMultiPathGoals
void WriteMultiPathGoals(RecordWriter& w, const MultiPathGoal* goals, int32_t numGoals) {
    w.BeginStruct("MultiPathGoal");
    w.WriteInt("numGoals", numGoals);
    for (int32_t i = 0; i < numGoals; ++i) {
        const MultiPathGoal& g = goals[i];
        w.WriteVec3("m_goalPos", &g.goalPos);
        WriteAreaHandle(w, g.area);
        w.WriteU64("m_userData", g.userData, 0);
        w.WriteBool("m_skip", g.skip);
    }
    w.EndStruct();
}

// ---- loggers ------------------------------------------------------------------------------
namespace {

// Opens a record on the system recorder; null when nothing is being recorded.
Recorder* Begin(Category category, uint16_t opcode, const char* name) {
    Recorder* rec = GetRecorder();
    return rec ? rec->BeginRecord(category, opcode, name, 0) : nullptr;
}
void End() { GetRecorder()->EndRecord(); }

void WriteArea(Recorder* rec, const AreaHandle* area) { WriteAreaHandle(*rec, *area); }

}  // namespace

// @func 0x0063BAD0 LogCreatePolylinePathOnArea
void LogCreatePolylinePathOnArea(uint32_t pathId, const AreaHandle* area, const Vec3* startPos,
                                 const Vec3* goalPos, const PathSpec* spec,
                                 const PathCreationOptions* options) {
    if (Recorder* rec = Begin(kCategoryPlanner, 0x1C, "CreatePolylinePath")) {
        rec->WriteU32("pathID", pathId, 0);
        WriteArea(rec, area);
        rec->WriteVec3("startPos", startPos);
        rec->WriteVec3("goalPos", goalPos);
        WritePathSpec(*rec, *spec);
        WritePathCreationOptions(*rec, *options);
        End();
    }
}

// @func 0x0063B954 LogCreatePolylinePathBetweenAreas
void LogCreatePolylinePathBetweenAreas(uint32_t pathId, const AreaHandle* startArea, const Vec3* startPos,
                                       const AreaHandle* goalArea, const Vec3* goalPos,
                                       const PathSpec* spec, const PathCreationOptions* options) {
    if (Recorder* rec = Begin(kCategoryPlanner, 0x1D, "CreatePolylinePath")) {
        rec->WriteU32("pathID", pathId, 0);
        WriteArea(rec, startArea);
        rec->WriteVec3("startPos", startPos);
        WriteArea(rec, goalArea);
        rec->WriteVec3("goalPos", goalPos);
        WritePathSpec(*rec, *spec);
        WritePathCreationOptions(*rec, *options);
        End();
    }
}

// @func 0x0063BC34 LogGetFloodFillAreas
void LogGetFloodFillAreas(const AreaHandle* area, const PathSpec* spec, int32_t maxNumAreas) {
    if (Recorder* rec = Begin(kCategoryPlanner, 0x1A, "GetFloodFillAreas")) {
        WriteArea(rec, area);
        WritePathSpec(*rec, *spec);
        rec->WriteInt("maxNumAreas", maxNumAreas);
        End();
    }
}

// @func 0x0063BD0C LogGetClosestReachableAreas
void LogGetClosestReachableAreas(const Vec3* pos, const AreaHandle* area, const PathSpec* spec,
                                 float radius, int32_t maxNumAreas) {
    if (Recorder* rec = Begin(kCategoryPlanner, 0x19, "GetClosestReachableAreas")) {
        rec->WriteVec3("pos", pos);
        WriteArea(rec, area);
        WritePathSpec(*rec, *spec);
        rec->WriteFloat("radius", radius);
        rec->WriteInt("maxNumAreas", maxNumAreas);
        End();
    }
}

// @func 0x0063BE54 LogIsStraightLineReachableOnAreas
void LogIsStraightLineReachableOnAreas(const Vec3* startPos, const AreaHandle* startArea,
                                       const Vec3* endPos, const AreaHandle* endArea,
                                       const PathSpec* spec) {
    if (Recorder* rec = Begin(kCategoryPlanner, 0x17, "IsStraightLineReachable")) {
        rec->WriteVec3("startPos", startPos);
        WriteArea(rec, startArea);
        rec->WriteVec3("endPos", endPos);
        WriteArea(rec, endArea);
        WritePathSpec(*rec, *spec);
        End();
    }
}

// @func 0x0063BF7C LogIsAreaReachableFromArea
void LogIsAreaReachableFromArea(const AreaHandle* from, const AreaHandle* to, const PathSpec* spec) {
    if (Recorder* rec = Begin(kCategoryPlanner, 0x15, "IsAreaReachableFromArea")) {
        WriteArea(rec, from);
        WriteArea(rec, to);
        WritePathSpec(*rec, *spec);
        End();
    }
}

// @func 0x0063C028 LogGetClosestReachableArea
void LogGetClosestReachableArea(const Vec3* pos, const AreaHandle* area, const PathSpec* spec) {
    if (Recorder* rec = Begin(kCategoryPlanner, 0x14, "GetClosestReachableArea")) {
        rec->WriteVec3("pos", pos);
        WriteArea(rec, area);
        WritePathSpec(*rec, *spec);
        End();
    }
}

// @func 0x0063C0F8 LogCheckTriangleFit
void LogCheckTriangleFit(const AreaHandle* area, const Triangle* tri, float height, const PathSpec* spec) {
    if (Recorder* rec = Begin(kCategoryPlanner, 0x12, "CheckTriangleFit")) {
        WriteArea(rec, area);
        WriteTriangle(*rec, *tri);
        rec->WriteFloat("height", height);
        WritePathSpec(*rec, *spec);
        End();
    }
}

// @func 0x0063C1E8 LogCheckBoxFitOnArea
void LogCheckBoxFitOnArea(const AreaHandle* area, const Vec3* pos, const Rotation* rot,
                          const Slot14Value* extents, const PathSpec* spec) {
    if (Recorder* rec = Begin(kCategoryPlanner, 0x10, "CheckBoxFit")) {
        WriteArea(rec, area);
        rec->WriteVec3("pos", pos);
        rec->WriteRotation("rot", rot);
        rec->WriteSlot14("extents", extents);
        WritePathSpec(*rec, *spec);
        End();
    }
}

// @func 0x0063C330 LogCheckCircleFitOnArea
void LogCheckCircleFitOnArea(const AreaHandle* area, const Vec3* centerPos, float radius,
                             const PathSpec* spec) {
    if (Recorder* rec = Begin(kCategoryPlanner, 0x0E, "CheckCircleFit")) {
        WriteArea(rec, area);
        rec->WriteVec3("centerPos", centerPos);
        rec->WriteFloat("radius", radius);
        WritePathSpec(*rec, *spec);
        End();
    }
}

// @func 0x0063C440 LogNavProbeWithinVerticalPlane
void LogNavProbeWithinVerticalPlane(const AreaHandle* area, const Vec3* startPos, const Vec3* dir,
                                    float dist, const PathSpec* spec, const ProbeResults* results) {
    if (Recorder* rec = Begin(kCategoryPlanner, 0x0A, "NavProbeWithinVerticalPlane")) {
        WriteArea(rec, area);
        rec->WriteVec3("startPos", startPos);
        rec->WriteVec3("dir", dir);
        rec->WriteFloat("dist", dist);
        WritePathSpec(*rec, *spec);
        rec->WriteBool("results.m_generatePath", results->generatePath);
        End();
    }
}

// @func 0x0063EB10 LogNavProbeOnArea
void LogNavProbeOnArea(const AreaHandle* area, const Vec3* startPos, const Vec3* dir, float dist,
                       const PathSpec* spec, const ProbeSpec* probeSpec, const ProbeResults* results) {
    if (Recorder* rec = Begin(kCategoryPlanner, 0x09, "NavProbe")) {
        WriteArea(rec, area);
        rec->WriteVec3("startPos", startPos);
        rec->WriteVec3("dir", dir);
        rec->WriteFloat("dist", dist);
        WritePathSpec(*rec, *spec);
        rec->BeginStruct("ProbeSpec");
        rec->WriteInt("m_probeType", probeSpec->probeType);
        rec->EndStruct();
        rec->WriteBool("results.m_generatePath", results->generatePath);
        End();
    }
}

namespace {
void WriteMultiPathSpec(Recorder* rec, const MultiPathSpec* spec) {
    rec->BeginStruct("MultiPathSpec");
    rec->WriteInt("m_generatePaths", spec->generatePaths);
    rec->WriteU32("m_maxNumCorners", spec->maxNumCorners, 0);
    rec->EndStruct();
}
}  // namespace

// @func 0x0063F508 LogSearchToMultipleGoalsInSpace
void LogSearchToMultipleGoalsInSpace(SpaceHandle space, const Vec3* startPos, uint32_t layer,
                                     const PathSpec* spec, const MultiPathSpec* multiSpec,
                                     const MultiPathGoal* goals, int32_t numGoals) {
    if (Recorder* rec = Begin(kCategoryPlanner, 0x1F, "LogSearchToMultipleGoals1")) {
        rec->WriteU32("spaceID", static_cast<uint32_t>(small2::GetHandleId(space)), 0);
        rec->WriteVec3("startPos", startPos);
        rec->WriteU32("layer", layer, 0);
        WritePathSpec(*rec, *spec);
        WriteMultiPathSpec(rec, multiSpec);
        WriteMultiPathGoals(*rec, goals, numGoals);
        End();
    }
}

// @func 0x0063F728 LogSearchToMultipleGoals
void LogSearchToMultipleGoals(const AreaHandle* startArea, const Vec3* startPos, const PathSpec* spec,
                              const MultiPathSpec* multiSpec, const MultiPathGoal* goals,
                              int32_t numGoals) {
    if (Recorder* rec = Begin(kCategoryPlanner, 0x20, "LogSearchToMultipleGoals2")) {
        WriteArea(rec, startArea);
        rec->WriteVec3("startPos", startPos);
        WritePathSpec(*rec, *spec);
        WriteMultiPathSpec(rec, multiSpec);
        WriteMultiPathGoals(*rec, goals, numGoals);
        End();
    }
}

// @func 0x006B8010 LogMoverTeleportToSpace
void LogMoverTeleportToSpace(uint32_t replayId, SpaceHandle space, const Vec3* newPos,
                             const Rotation* newRot, const Vec3* newVel, const AreaHandle* area) {
    if (Recorder* rec = Begin(kCategoryMover, 0x24, "Mover::TeleportToSpace")) {
        rec->WriteU32("replayID", replayId, 0);
        rec->WriteU32("spaceID", static_cast<uint32_t>(small2::GetHandleId(space)), 0);
        rec->WriteVec3("newPos", newPos);
        rec->WriteRotation("newRot", newRot);
        rec->WriteVec3("newVel", newVel);
        WriteArea(rec, area);
        End();
    }
}

// @func 0x006B81CC LogMoverTeleport
void LogMoverTeleport(uint32_t replayId, const Vec3* newPos, const Rotation* newRot,
                      const Vec3* newVel, const AreaHandle* area) {
    if (Recorder* rec = Begin(kCategoryMover, 0x23, "Mover::Teleport")) {
        rec->WriteU32("replayID", replayId, 0);
        rec->WriteVec3("newPos", newPos);
        rec->WriteRotation("newRot", newRot);
        rec->WriteVec3("newVel", newVel);
        WriteArea(rec, area);
        End();
    }
}

// @func 0x006B84CC LogMoverGetClosestReachablePos
void LogMoverGetClosestReachablePos(uint32_t replayId, const Vec3* pos, const AreaHandle* area) {
    if (Recorder* rec = Begin(kCategoryMover, 0x20, "Mover::GetClosestReachablePos")) {
        rec->WriteU32("replayID", replayId, 0);
        rec->WriteVec3("pos", pos);
        WriteArea(rec, area);
        End();
    }
}

// @func 0x006C707C LogNavigatorSetGoalPos
void LogNavigatorSetGoalPos(uint32_t replayId, const Vec3* goalPos, const AreaHandle* area) {
    if (Recorder* rec = Begin(kCategoryNavigator, 0x05, "NavigatorSetGoalPos")) {
        rec->WriteU32("replayID", replayId, 0);
        rec->WriteVec3("goalPos", goalPos);
        WriteArea(rec, area);
        End();
    }
}

// @func 0x006C717C LogNavigatorSetPos
void LogNavigatorSetPos(uint32_t replayId, const Vec3* pos, const AreaHandle* area) {
    if (Recorder* rec = Begin(kCategoryNavigator, 0x02, "NavigatorSetPos")) {
        rec->WriteU32("replayID", replayId, 0);
        rec->WriteVec3("pos", pos);
        WriteArea(rec, area);
        End();
    }
}

}  // namespace navpower::replay

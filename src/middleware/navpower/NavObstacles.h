// Dynamic obstacles: the per-space queue of obstacle creation requests (filled by movers
// that turn into obstacles while at rest) and the obstacle records the space carves out of
// its navigation mesh.
#pragma once

#include <cstdint>

#include "middleware/navpower/NavRefs.h"
#include "middleware/navpower/NavReplay.h"
#include "middleware/navpower/NavReplaySpecs.h"
#include "middleware/navpower/NavRound30.h"
#include "middleware/navpower/NavSpatial.h"

namespace navpower::obstacles {

using replay::ObstacleData;
using replay::Rotation;

// An obstacle registered with a space (polymorphic: deleted through its vtable). Only the
// fields the carving code reads are modelled.
struct Obstacle {
    virtual ~Obstacle() = default;  // slots 0/1
    // Slot 2: bounding sphere of the obstacle shape.
    virtual r30::BoundingSphere Bounds() const = 0;
    // Slot 3: world box around the obstacle shape.
    virtual small2::Box BoundingBox() const = 0;
    virtual void Slot4() {}  // NOTE: not used by the carving code
    virtual void Slot5() {}
    // Slot 6: the convex shape as outward planes (normal, offset).
    virtual void Planes(const r30::ClipPlane** planes, int32_t* count) const = 0;
    uint32_t pad_4;
    area::PlanLayerTable* planner_8;  // planner module of the obstacle's space
    uint32_t id_C;          // 1..0xFFF: slot in the space's obstacle table
    uint32_t replayId_10;
    Obstacle* prev_14;
    Obstacle* next_18;
    uint32_t pad_1C;
    ObstacleData data_20;   // affected layers, penalty, blockage flags, user data
    uint32_t carvedLayers_40;  // plan layers the obstacle is carved into
};

// Settings handed to CreateObstacle: the replay's ObstacleData plus one trailing word.
struct ObstacleSettings {  // 0x1C bytes
    ObstacleData data;
    uint32_t extra_18;  // NOTE: copied along, purpose unknown
};

// One queued creation request (pool element; ring-linked through next_50 / prev_54).
struct ObstacleRequest {
    small::Vec3 position_0;
    Rotation rotation_C;
    small::Vec3 extents_1C;
    ObstacleSettings settings_28;
    uint32_t pad_44;
    refs::RefPtr handle_48;  // filled with the obstacle once it exists
    uint32_t pad_4C;
    ObstacleRequest* next_50;
    ObstacleRequest* prev_54;
};

// The obstacles of a space: a table indexed by obstacle id and a list (newest first, linked
// through Obstacle::prev_14 / next_18).
// NOTE: only the fields DestroyObstacle uses are modelled; nothing in the port creates it yet.
struct ObstacleTable {
    uint32_t pad_0;
    Obstacle** slots_4;  // [id_C], 0x1000 entries
    uint32_t pad_8[3];
    Obstacle* newest_14;
};

// Creation queue of a space's obstacles, kept by the mover module (r23::MoverRegistry
// +0x24): pooled requests on a ring through a sentinel.
struct ObstacleQueue {
    spatial::NodePool* pool_0;
    uint32_t pad_4;
    ObstacleRequest* sentinel_8;  // ring head

    // Queues a box obstacle and returns a counted handle that receives the obstacle once
    // the space creates it.
    refs::RefPtr QueueCreate(const small::Vec3& position, const Rotation& rotation,
                             const small::Vec3& extents, const ObstacleSettings& settings);
    // Cancels the first request whose handle is `handle`'s block (its reference is
    // released and the request goes back to the pool).
    void Cancel(const refs::RefPtr& handle);
};

}  // namespace navpower::obstacles

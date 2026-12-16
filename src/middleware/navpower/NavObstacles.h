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
    uint32_t pad_4[2];
    uint32_t id_C;          // 1..0xFFF: slot in the space's obstacle table
    uint32_t pad_10;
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
    refs::RefBlock* handle_48;  // filled with the obstacle once it exists
    uint32_t pad_4C;
    ObstacleRequest* next_50;
    ObstacleRequest* prev_54;
};

// The part of a navigation space that holds the creation queue.
struct ObstacleQueue {
    uint8_t header_0[0x24];
    spatial::NodePool* pool_24;
    uint32_t pad_28;
    ObstacleRequest* sentinel_2C;  // ring head

    // Queues a box obstacle and returns a counted handle that receives the obstacle once
    // the space creates it.
    refs::RefPtr QueueCreate(const small::Vec3& position, const Rotation& rotation,
                             const small::Vec3& extents, const ObstacleSettings& settings);
};

}  // namespace navpower::obstacles

// Dynamic obstacles: the per-space queue of obstacle creation requests (filled by movers
// that turn into obstacles while at rest) and the obstacle records the space carves out of
// its navigation mesh.
#pragma once

#include <cstdint>

#include "middleware/navpower/NavArray.h"
#include "middleware/navpower/NavRefs.h"
#include "middleware/navpower/NavSmall3.h"
#include "middleware/navpower/NavReplay.h"
#include "middleware/navpower/NavReplaySpecs.h"
#include "middleware/navpower/NavRound30.h"
#include "middleware/navpower/NavSpatial.h"

namespace navpower::obstacles {

using replay::ObstacleData;
using replay::Rotation;
using replay::Slot14Value;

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
    // Slot 7: debug draw of the shape (placed by `frame`, grown by `margin`).
    virtual void DebugDraw(const small3::Mat44& frame, const float* colour, float margin) const {
        (void)frame, (void)colour, (void)margin;
    }
    refs::RefBlock* block_4 = nullptr;  // handle block (created on demand by RefPtr::InitFromObject)
    area::PlanLayerTable* planner_8;  // planner module of the obstacle's space
    uint32_t id_C;          // 1..0xFFF: slot in the space's obstacle table
    uint32_t replayId_10;
    Obstacle* prev_14;
    Obstacle* next_18;
    uint32_t pad_1C;
    ObstacleData data_20;   // affected layers, penalty, blockage flags, user data
    const char* name_38 = nullptr;  // caller's debug name (used in error messages)
    uint32_t carvedLayers_40;  // plan layers the obstacle is carved into
};

// The box obstacle CreateObstacle builds (vtable 0x00F2C0E8, 0x140 bytes): an oriented box
// in the space's local frame, with its six planes precomputed for carving.
struct BoxObstacle : Obstacle {
    small3::Mat44 toWorld_44;    // box frame -> space
    small3::Mat44 toLocal_84;    // space -> box frame
    small3::Aabb bounds_C4;      // -half extents .. +half extents
    r30::ClipPlane planes_DC[6];

    // Decrements the planner's live obstacle count and detaches the handle block
    // (NOTE: the base destructors 0x00624734 / 0x006261EC, tagged on the
    // refs::CountedDetachingHolder views).
    ~BoxObstacle() override;
    r30::BoundingSphere Bounds() const override;
    small2::Box BoundingBox() const override;
    void Planes(const r30::ClipPlane** planes, int32_t* count) const override;
    // The box as wire edges in `colour` and solid faces in the same colour at 30% opacity.
    void DebugDraw(const small3::Mat44& frame, const float* colour, float margin) const override;
};

// Settings handed to CreateObstacle: the replay's ObstacleData plus one trailing word.
struct ObstacleSettings {  // 0x1C bytes
    ObstacleData data;
    const char* name_18;  // debug name, copied to Obstacle::name_38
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
    const Space* space_0;
    HeapArray<Obstacle*> slots_4;  // [id_C]; slot 0 unused, ids 1..0xFFF
    Obstacle* newest_14;
    // Debug draw of every obstacle (planner debug flag 4) and of its blockage flags as a
    // label at its centre (flag 5).
    void DebugDraw() const;
};
// NOTE: runtime-initialised obstacle debug colour (0x011AD01C); the port uses red.
extern float g_obstacleDebugColour[4];

// Creates a box obstacle in the planner and carves it into every affected plan layer
// (position/rotation in the space's frame). On a carving failure the obstacle is removed
// again and, for a numerical failure, retried up to five times at slightly jittered
// positions. Null when the settings are rejected or the obstacle could not be carved.
// Creates the empty table of `space` (slot 0 is reserved, so ids start at 1).
ObstacleTable* CreateObstacleTable(const Space* space);
Obstacle* CreateObstacleInPlanner(area::PlanLayerTable& planner, const small::Vec3& position,
                                  const small3::QuatWxyz& rotation, const Slot14Value& extents,
                                  const ObstacleSettings& settings, uint32_t replayId);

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

// A box obstacle creation deferred while an asynchronous step runs (vtable 0x00F2C218;
// destructors on refs::RefTrackedHandle): ref_8 holds the space, the handle block (+4) receives the
// obstacle once Create runs.
class PendingObstacleCreation : public refs::RefTrackedHandle {
public:
    using RefTrackedHandle::RefTrackedHandle;
    // Vtable slot 2: creates the obstacle now (under the system lock) and links the block.
    virtual void Create();
    void Run() override { Create(); }

    small::Vec3 position_C{};
    Rotation rotation_18{};
    small::Vec3 extents_28{};
    ObstacleSettings settings_38{};
};

}  // namespace navpower::obstacles

// openTIT - The rope entity (vtable 0x00B162C8, 0x1A0 bytes; spawned by
// EntityDefRope).
//
// A chain of segments, each with a world object, simulated by the rope
// solver (Entity.Rope.UpdateMode selects how) along a spline the rope owns.
// The solver (Simulate 0x001BC5C8, StepSolver 0x001BC0F0, ApplySolver
// 0x001BBC40) is a mass-spring chain: one node per segment end.
#pragma once

#include "ape/core/ApeString.h"
#include "sly/entity/Entity.h"

namespace ape::world { class ApeSplineDef; }
namespace sly::objects { struct RopeInstanceDesc; }

namespace sly {
namespace entity {

class RopeEntity : public Entity {
public:
    // One segment (0x60 bytes); the rope keeps one more frame than it has
    // segments (the free end).
    struct Segment {
        ape::Vec3 xAxis{};                         // +0x00 frame of the segment
        ape::Vec3 axis{};                          // +0x10 direction of the segment (towards the start)
        ape::Vec3 zAxis{};                         // +0x20
        ape::Vec3 position{};                      // +0x30 top of the segment
        // +0x40 velocity of the segment's top; outside pushes (PushSegment)
        // add to it, the solver hands its result back here.
        ape::Vec3 push{};
        ape::world::ApeObj* object = nullptr;      // +0x50 segment geometry (counted)
        uint8_t field_54[0xC];
    };
    // ropeFlags (+0x18A).
    enum RopeFlags : uint16_t {
        kRope_Pending      = 0x0400,   // set by RequestUpdate, cleared by PostUpdate
        kRope_SharedObject = 0x0800,   // the end object is not detached on destruction
        kRope_1000         = 0x1000,   // NOTE: from bit 0 of the description's +0xB8, meaning unknown
        kRope_NoGravity    = 0x2000,   // cleared by the constructor; the script's "no gravity"
        kRope_Anchored     = 0x4000,   // the free end is held by the end object
        kRope_StartPinned  = 0x8000,   // the start follows the source object (set by the constructor)
        kRope_2000 = kRope_NoGravity,  // older names used elsewhere
        kRope_8000 = kRope_StartPinned,
    };
    // User tag the rope puts on its render object (data: the rope).
    static constexpr uint32_t kObjectTag = ape::NameHash("pEntity");

    RopeEntity() = default;
    // The rope's own object, or with `endObject` the object at its free end.
    // @func 0x0074CFBC RopeEntity::GetObject
    ape::world::ApeObj* GetObject(bool endObject) const { return endObject ? renderObject : object; }
    // 0x001B9EB8: lays the rope out from its start (the description's
    // position, or the start offset on the source object) down to the end
    // object's point or straight down, builds the segment instances, the
    // spline definition and its instance.
    explicit RopeEntity(const objects::RopeInstanceDesc& desc);
    ~RopeEntity() override;
    // Slot 5: runs the solver step (update modes 1-3).
    bool PostUpdate(float dt) override;
    // Slot 10: the plain entity release (the class carries its own copy).
    bool Release(bool kill) override;
    // Slot 12: takes the solver's result over (update mode 3).
    void UpdateTransform(float dt = 0.0f) override;
    // Slot 22: the segments follow the entity's visibility.
    void SetVisible(bool visible, bool immediate, bool children, bool components) override;

    // Swaps the spline instance for a fresh clone of it (kind and owner tag
    // set again) and lets the old one go; the "SetGravity" script command
    // does it (0x001BD540).
    void RecloneSpline();
    // Segment objects' slot 13 (0x001BD2B0).
    void SetSegmentsSlot13(uint8_t value, bool recurse);
    // Pushes the segment at `along` (0..1 of the rope) by the part of
    // `impulse` across it (0x001BD370). NOTE: the console takes a record
    // holding the impulse at +0x10 and the position along the rope at +0x24.
    void PushSegment(const ape::Vec3& impulse, float along);
    // @func 0x00755D58 RopeEntity::SetNoGravity
    void SetNoGravity(bool on) { ropeFlags = on ? (ropeFlags | kRope_NoGravity) : (ropeFlags & ~kRope_NoGravity); }
    // @func 0x00755D68 RopeEntity::SetStartPinned
    void SetStartPinned(bool on) { ropeFlags = on ? (ropeFlags | kRope_StartPinned) : (ropeFlags & ~kRope_StartPinned); }
    // @func 0x00755D78 RopeEntity::SetSharedObject
    void SetSharedObject(bool on) { ropeFlags = on ? (ropeFlags | kRope_SharedObject) : (ropeFlags & ~kRope_SharedObject); }
    // @func 0x001BD440 RopeEntity::RequestUpdate
    void RequestUpdate() { ropeFlags |= kRope_Pending; }
    void SetRopeObjectVisible(bool visible);
    bool IsRopeObjectVisible() const;
    void SetRenderObjectVisible(bool visible);
    Segment& SegmentAt(int index);

    // One solver node (0x40 bytes): the top of a segment.
    struct SolverNode {
        ape::Vec3 position{};       // +0x00
        ape::Vec3 velocity{};       // +0x10
        ape::Vec3 force{};          // +0x20 (w, +0x2C: the node's mass)
        ape::Vec3 direction{};      // +0x30 unit vector to the next node (w, +0x3C: distance to it)
        float& Mass() { return force.pad; }
        float& Length() { return direction.pad; }
    };
    // Solver job description (0x50 bytes on the console, built per frame on
    // the frame stack and run on the PPU or as an SPU job).
    struct SolverJob {
        SolverNode* nodes = nullptr;   // +0x00 segmentCount + 1 nodes
        uint32_t segmentCount = 0;     // +0x08
        uint32_t steps = 1;            // +0x0C sub steps
        bool startPinned = false;      // +0x10 kRope_StartPinned
        bool endPinned = false;        // +0x11 kRope_Anchored
        float stepTime = 0.0f;         // +0x14
        float segmentLength = 0.0f;    // +0x18
        float springStretched = 0.0f;  // +0x1C "SpringRetract"
        float springCompressed = 0.0f; // +0x20 "SpringExtend"
        float dampingLocal = 0.0f;     // +0x24
        float dampingWorld = 0.0f;     // +0x28
        ape::Vec3 gravity{};           // +0x30 per step, per unit mass
        ape::Vec3 wind{};              // +0x40 per step
    };

    // Slot-5 work: builds the solver job from the segments, the riders and
    // the wind, then runs it (Entity.Rope.UpdateMode 1-3) (0x001BC5C8).
    void Simulate(float dt);
    // Takes the solved nodes over: segment frames, object transforms and
    // scales, spline points and length, the entity position (0x001BBC40).
    void ApplySolver();

    ape::Vec3 startOffset{};                      // 0x160 start point on the source object
    ape::Vec3 endOffset{};                        // 0x170 end point on the end object
    ape::world::ApeObj* renderObject = nullptr;   // 0x180 end object (counted); see kRope_Anchored
    Segment* segments = nullptr;                  // 0x184 owned array (segmentCount + 1)
    uint16_t segmentCount = 0;                    // 0x188
    uint16_t ropeFlags = 0;                       // 0x18A RopeFlags
    ape::world::ApeSplineDef* splineDef = nullptr;   // 0x190 counted
    ape::world::ApeObj* spline = nullptr;         // 0x194 spline instance (counted)
    SolverJob* solver = nullptr;                  // 0x198 last solver job (the port keeps it allocated)
};

// Game world callback queued by the rope: its slot 12 later in the frame
// (0x001BD614).
void RopeQueuedUpdateTransform(void* owner, Entity* rope, float dt);

} // namespace entity
} // namespace sly

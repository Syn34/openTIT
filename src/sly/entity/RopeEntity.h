// openTIT - The rope entity (vtable 0x00B162C8, 0x1A0 bytes; spawned by
// EntityDefRope).
//
// A chain of segments, each with a world object, simulated by the rope
// solver (Entity.Rope.UpdateMode selects how) along a spline the rope owns.
// The solver itself (0x001BC5C8, 0x001BBC40) is not ported.
#pragma once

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
        ape::Vec3 push{};                          // +0x40 sideways push gathered this frame
        ape::world::ApeObj* object = nullptr;      // +0x50 segment geometry (counted)
        uint8_t field_54[0xC];
    };
    // ropeFlags (+0x18A).
    enum RopeFlags : uint16_t {
        kRope_Pending      = 0x0400,   // set by RequestUpdate, cleared by PostUpdate
        kRope_SharedObject = 0x0800,   // the end object is not detached on destruction
        kRope_1000         = 0x1000,   // NOTE: from bit 0 of the description's +0xB8, meaning unknown
        kRope_2000         = 0x2000,   // NOTE: cleared by the constructor
        kRope_Anchored     = 0x4000,   // the free end is held by the end object
        kRope_8000         = 0x8000,   // NOTE: set by the constructor, meaning unknown
    };
    // User tag the rope puts on its render object (data: the rope).
    static constexpr uint32_t kObjectTag = 0x02235C33u;

    RopeEntity() = default;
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
    // @func 0x001BD440 RopeEntity::RequestUpdate
    void RequestUpdate() { ropeFlags |= kRope_Pending; }
    void SetRopeObjectVisible(bool visible);
    bool IsRopeObjectVisible() const;
    void SetRenderObjectVisible(bool visible);
    Segment& SegmentAt(int index);

    // Solver step and result (0x001BC5C8 / 0x001BBC40, not ported).
    void Simulate();
    void ApplySolver();

    ape::Vec3 startOffset{};                      // 0x160 start point on the source object
    ape::Vec3 endOffset{};                        // 0x170 end point on the end object
    ape::world::ApeObj* renderObject = nullptr;   // 0x180 end object (counted); see kRope_Anchored
    Segment* segments = nullptr;                  // 0x184 owned array (segmentCount + 1)
    uint16_t segmentCount = 0;                    // 0x188
    uint16_t ropeFlags = 0;                       // 0x18A RopeFlags
    ape::world::ApeSplineDef* splineDef = nullptr;   // 0x190 counted
    ape::world::ApeObj* spline = nullptr;         // 0x194 spline instance (counted)
    uint32_t field_198 = 0;                       // 0x198
};

// Game world callback queued by the rope: its slot 12 later in the frame
// (0x001BD614).
void RopeQueuedUpdateTransform(void* owner, Entity* rope);

} // namespace entity
} // namespace sly

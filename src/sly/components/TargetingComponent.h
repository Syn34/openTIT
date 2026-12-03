// openTIT - <Targeting> component (type 1, vtable 0x00B1BFD8, 0x190 bytes):
// finds the entities the owner can interact with.
//
// There is one target list per interaction kind (six; kind 3 is the player
// interaction prompt). Each kind has a range - how many targets, how far,
// within which cone and height band - and every update the candidates in
// range are scored (angle off the aim direction and distance, weighted by
// the range) and the best ones kept, best first. Entities entering or
// leaving a list are told (Entity slots 77 / 78) with the owner and kind.
// The aim frame comes from the game camera, an explicit frame, a part
// object or a bone of the owner, plus a fixed offset.
#pragma once

#include "sly/components/ComponentDescs.h"
#include "sly/entity/Entity.h"

#include "ape/math/ApeMath.h"
#include "ape/memory/ApeTArray.h"

#include <cstdint>

namespace ape { namespace world { class ApeObj; } }

namespace sly {
namespace components {

class TargetingComponent;

// One target of a list: the entity and its score (lower is better; FLT_MAX
// in unused entries).
struct TargetEntry {
    entity::Entity* entity = nullptr;
    float score = 3.4028235e38f;
};

// The targets of one interaction kind (vtable 0x00B1D424, 0x28 bytes).
class TargetList {
public:
    TargetList(TargetingComponent* owner, uint32_t kind, const TargetingRange* range);
    virtual ~TargetList();

    // Replaces the targets by the first `count` of `candidates` (an array of
    // range->maxTargets entries): targets that are gone get OnInteractEnd,
    // new ones OnInteractStart (0x0026FAD4).
    void SetTargets(const TargetEntry* candidates, uint32_t count);
    // Scores `candidate` against the aim frame and inserts it into the
    // sorted `candidates` (range->maxTargets entries, `count` used) when it
    // is in range and good enough. Unless `skipCheck`, the candidate must
    // agree (CanInteractWith); with `unique` an entity already listed is
    // not added again (0x0026FD90).
    void Consider(const ape::Matrix34& frame, entity::Entity* candidate, TargetEntry* candidates,
                  uint32_t& count, bool skipCheck, bool unique) const;
    // Whether the owner's class lets this kind look for targets at all.
    bool KindAllowed() const;
    // Rebuilds the list from the local players and (kind 1) the pending
    // entities of the deferred release table (0x00270D78).
    void UpdateFromPlayers(const ape::Matrix34& frame);
    // Rebuilds the list from the pending entities only (kind 1)
    // (0x00270258).
    void UpdateFromPending(const ape::Matrix34& frame);
    // Rebuilds the list from the entities a box query around the aim point
    // found (`found`, `count`; the same list is shared by every kind) and
    // (kind 1) the pending entities (0x002704C0).
    void UpdateFromQuery(const ape::Matrix34& frame, entity::Entity* const* found, int count);
    // Rebuilds the list from the nearest thing the aim ray hit: only an
    // entity hit before any level geometry can become the target
    // (0x002708E8). `hit` is null when the ray hit nothing usable.
    void UpdateFromRayHit(const ape::Matrix34& frame, entity::Entity* hit);
    // Forgets every target (each is told), keeping the storage.
    void Clear();

    TargetingComponent* owner = nullptr;       // +0x04
    uint32_t kind = 0;                         // +0x08
    const TargetingRange* range = nullptr;     // +0x0C
    ape::ApeTArray<TargetEntry> entries;       // +0x10 range->maxTargets entries
    uint32_t count = 0;                        // +0x24 entries in use
};

class TargetingComponent : public entity::EntityComponent {
public:
    static constexpr int kKindCount = 6;

    explicit TargetingComponent(const TargetingComponentDesc* desc);
    ~TargetingComponent() override;
    // Slot 4: every list forgets its targets.
    void ResetState() override;
    // Slot 7: builds the aim frame and refreshes every list: the simple mode
    // looks at the players only, the raycast mode at what the aim ray hits,
    // the default mode at the entities in a box around the aim point (or the
    // pending entities only, per EntityComp.Targeting.Mode).
    void Update(float dt) override;

    // The frame targets are measured from (0x00271080): the camera's with
    // kFlag_UseCamera, else the explicit frame, else the part object's or
    // the bone's world frame moved by the offset and turned by the rotation
    // (the owner's own rotation with kFlag_OwnerRotation).
    ape::Matrix34 AimFrame() const;
    // The target of `kind` after `previous` (the first one for null), null
    // after the last (0x00271C08).
    entity::Entity* NextTarget(uint32_t kind, const entity::Entity* previous) const;
    // The range a kind uses (0x00271C90).
    const TargetingRange* RangeOf(uint32_t kind) const;
    // Makes `kind` use a copy of `range`, or its own range again for null;
    // with `refresh` the lists are rebuilt at once (0x00271CB0).
    void SetRange(uint32_t kind, const TargetingRange* range, bool refresh);
    // Measures from the camera (kFlag_UseCamera) or not.
    void SetUseCamera(bool on);

    // Flags (+0x18).
    enum Flags : uint32_t {
        kFlag_Simple        = 0x80000000u,   // desc "simple": players only
        kFlag_Raycast       = 0x40000000u,   // desc "raycast"
        kFlag_OwnerRotation = 0x20000000u,   // desc flag 0xD0: aim with the owner's rotation
        kFlag_UseCamera     = 0x10000000u,   // desc "useCamera"
    };

    uint32_t targetingFlags = 0;               // +0x18 Flags
    int32_t bone = -1;                         // +0x1C aim bone of the owner
    ape::world::ApeObj* part = nullptr;        // +0x20 aim object of the owner
    uint32_t field_24[3] = {};                 // +0x24
    ape::Vec3 offset = {0.0f, 0.0f, 0.0f, 0.0f};   // +0x30 aim position in the aim object's frame
    ape::Vec4 rotation = {0.0f, 0.0f, 0.0f, 1.0f}; // +0x40 aim rotation (quaternion)
    const ape::Matrix34* frame = nullptr;      // +0x50 explicit aim frame, null: none
    TargetingRange ranges[kKindCount];         // +0x54 the description's ranges
    TargetingRange overrides[kKindCount];      // +0xE4 ranges set by SetRange
    TargetList* lists[kKindCount] = {};        // +0x174
};

} // namespace components
} // namespace sly

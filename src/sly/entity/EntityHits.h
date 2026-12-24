// openTIT - Hit records and the deferred hit queue.
//
// A hit (damage, knockback, projectile impact) is described by a record of
// 0x80 bytes (base vtable 0x00B0DADC). Bits 13-15 of the flag word give its
// category; scripted entities receive each category through their own
// virtual slot (83..87). Hits that arrive while the physics step runs are
// queued (0x01022080 count, records from 0x01022100, at most 0x200) and
// delivered once it is over.
#pragma once

#include "ape/math/ApeMath.h"

#include <cstdint>

namespace sly {
namespace components { class CombatAttack; }
namespace entity {

class Entity;
class ScriptedEntity;

struct EntityHitRecord {
    // The console's records are small polymorphic classes (base vtable
    // 0x00B0DABC, the kinds 0x00B0DACC, 0x00B0DADC, 0x00B12698,
    // 0x00B126A8 and 0x00B0F048) whose destructors only reset the vtable to the base one;
    // the port's single record needs none of them.
    // @func 0x00733D60 EntityHitRecord::~EntityHitRecord
    // @func 0x00737694 EntityHitRecord::~EntityHitRecord (deleting)
    // @func 0x007375FC EntityHitRecord::~EntityHitRecord (base)
    // @func 0x0073760C EntityHitRecord::~EntityHitRecord (base, deleting)
    // @func 0x00733D50 EntityHitRecord::~EntityHitRecord (impact record 0x00B0DACC)
    // @func 0x00737650 EntityHitRecord::~EntityHitRecord (impact record, deleting)
    // @func 0x00746994 EntityHitRecord::~EntityHitRecord (record 0x00B12698)
    // @func 0x007473A8 EntityHitRecord::~EntityHitRecord (record 0x00B12698, deleting)
    // @func 0x007469A4 EntityHitRecord::~EntityHitRecord (record 0x00B126A8)
    // @func 0x007473EC EntityHitRecord::~EntityHitRecord (record 0x00B126A8, deleting)
    // @func 0x00739C4C EntityHitRecord::~EntityHitRecord (blast record 0x00B0F048)
    // @func 0x0073BD24 EntityHitRecord::~EntityHitRecord (blast record 0x00B0F048, deleting)
    ~EntityHitRecord() = default;

    enum Flags : uint16_t {
        kHit_Fatal      = 0x0100,  // bit 8: set by actors when the hit killed them
        kHit_Deferrable = 0x0200,  // bit 9: may be queued during the physics step
        kHit_FromPlayer = 0x1000,  // bit 12
    };

    // A knockback hit (category 3): `source` (marked FromPlayer when it is
    // a player), reaction, damage bits, optionally deferrable, push
    // direction, damage and knockback (0x007358D4).
    void SetKnockback(Entity* from, uint32_t reactionHash, uint16_t bits, bool deferrable,
                      const ape::Vec3& direction, float amount, float knockback);

    // An impact hit (category 1): `source` (marked FromPlayer when it is a
    // player), reaction, damage bits, optionally deferrable, hit position,
    // direction away from the source, second direction, damage, push, the
    // side bits (bit 31 / bit 30 of flags_48) and the melee attack that hit
    // (0x0074DAC4).
    void SetImpact(Entity* from, uint32_t reactionHash, uint16_t bits, bool deferrable, const ape::Vec3& position,
                   const ape::Vec3& direction, const ape::Vec3& direction2, float damage, float push, bool side31,
                   bool side30, const components::CombatAttack* attack);

    // A blast hit (category 2): `source` (marked FromPlayer when it is a
    // player), reaction, damage bits, optionally deferrable, centre, the
    // box half extents (zero: a sphere), outer and inner radius, damage,
    // push strength, the group of the blast's owner and byte +0x38; the
    // push direction starts as world up (0x00757D20).
    void SetBlast(Entity* from, uint32_t reactionHash, uint16_t bits, bool deferrable, const ape::Vec3& center,
                  const ape::Vec3& halfExtents, float outerRadius, float innerRadius, float damage, float force,
                  uint32_t group, uint8_t field38);
    // Category (bits 13-15 of the flags). NOTE: the meaning of the
    // categories is not decoded; 3 is the plain knockback hit.
    int Category() const { return flags >> 13; }

    Entity* source = nullptr;            // +0x04
    uint32_t reaction = 0;               // +0x08
    uint16_t damageBits = 0;             // +0x0C matched against the receiver's mask
    uint16_t flags = 3u << 13;           // +0x0E
    ape::Vec3 vec10{};                   // +0x10 category 3: direction; category 1: hit position

    // Category payload from +0x20. NOTE: the category names are guesses
    // from the fields actors read; the queue copies the whole block.
    struct Knockback {                   // category 3
        float amount;                    // +0x20
        float knockback;                 // +0x24
    };
    struct Impact {                      // category 1
        ape::Vec3 direction;             // +0x20 away from the source
        ape::Vec3 direction2;            // +0x30 (same value from impacts)
        float damage;                    // +0x40
        float push;                      // +0x44 push strength
        uint32_t flags_48;               // bits 30/31 only: a side (1 or 2) or 0
        // +0x4C the melee attack that hit (its hit direction gives the
        // side of the swing), or null.
        const components::CombatAttack* linked;
    };
    struct Collision {                   // category 0
        // +0x20 contact normal, pointing from the receiver's body to the other one.
        float normalX;
        float normalUp;                  // +0x24 up component of the contact normal
        float normalZ;                   // +0x28
        uint32_t field_2C;
        float speed;                     // +0x30 compared with the actor's threshold
        const void* otherCollidable;     // +0x34 Havok collidable of the other body
    };
    struct Blast {                       // category 2
        uint32_t field_20[4];            // +0x20 box half extents (x, y, z; zero: a sphere)
        float outerRadius;               // +0x30
        float innerRadius;               // +0x34 full damage inside
        uint32_t field_38;               // +0x38 NOTE: only the top byte is written (SetBlast)
        float damage;                    // +0x3C
        float force;                     // +0x40 push strength
        uint32_t field_44[3];
        ape::Vec3 pushDirection;         // +0x50
        float distance;                  // +0x60 of the receiver from the centre
        uint32_t group;                  // +0x64 collision group of the blast's owner
    };
    struct Projectile {                  // category 4
        ape::Vec3 direction;             // +0x20 contact normal towards the projectile
        float impactSpeed;               // +0x30 closing speed along the normal
        float damage;                    // +0x34
        const void* otherCollidable;     // +0x38 the receiver's collidable that was hit
        bool flag3C;                     // +0x3C PhysicalEntityDef::kDefFlag_HitFlag3C
    };
    union {
        Knockback knock;
        Impact impact;
        Collision collision;
        Blast blast;
        Projectile projectile;
        uint32_t raw[18];                // +0x20..+0x67
    } data = {};
};

// Queues a copy of `hit` for `target` (dropped when the queue is full).
void QueueDeferredHit(ScriptedEntity* target, const EntityHitRecord& hit);
// Forgets every queued hit for `target`.
void DropDeferredHits(const ScriptedEntity* target);
// Whether a queued hit names the entity as its source or its target.
bool NamedInDeferredHits(const Entity* entity);
// Delivers the queued hits to their (still alive) targets and empties the
// queue (0x000CF214).
void FlushDeferredHits();

// Sends a blast hit (category 2) to every scripted entity in its area and
// pushes the dynamic bodies there (0x000E1C28). The area is a sphere of
// blast.outerRadius around vec10 or, when the four words at +0x20 hold a
// non-zero vector, the box of those half extents around vec10.
void BroadcastBlast(EntityHitRecord& hit);

} // namespace entity
} // namespace sly

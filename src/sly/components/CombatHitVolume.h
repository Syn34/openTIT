// openTIT - Combat hit volumes: the shape phantoms a <Combat> component puts
// on a bone (or locator) of its owner while an attack is active
// (0x00277C90-0x00278830, contacts 0x002D41F0).
//
// On the console a hit volume is a 0x200-byte subclass of
// hkpSimpleShapePhantom (vtable 0x00B1D370). Every frame the combat update
// moves it with the bone and collects what it touches with a custom
// hkpAllCdPointCollector (vtable 0x00B1D3C8); each accepted contact sends
// the touched entity a category 1 hit. Here the volume derives from the PC
// physics world's phantom.
#pragma once

#include "sly/components/CombatDefs.h"
#include "sly/physics/PhysicsWorld.h"

#include <cstdint>
#include <vector>

namespace ape { class ApeAnimScript; }
namespace sly { namespace entity { class Entity; } }

namespace sly {
namespace components {

class CombatComponent;

// What a hit volume deals (0x1C bytes, kept by the volume at +0x1E0).
struct HitVolumeDamage {
    uint32_t reaction = 0;                   // +0x00 reaction type of the hit
    uint32_t damageTypes = 0;                // +0x04 damage bits (low 16 go into the hit)
    float damage = 0.0f;                     // +0x08
    float impulse = 0.0f;                    // +0x0C push strength
    bool sideA = false;                      // +0x10 -> hit flags_48 bit 31
    bool sideB = false;                      // +0x11 -> hit flags_48 bit 30
    const CombatAttack* attack = nullptr;    // +0x14 the attack (linked to the hit)
    ape::ApeAnimScript* hitScript = nullptr; // +0x18 started on every entity hit
};

// Optional test of a contact before it counts (+0x180, data +0x184): false
// ignores it.
using HitVolumeFilter = bool (*)(entity::Entity* attacker, const physics::ShapeCastResult& contact, void* data);

class HitVolume : public physics::Phantom {
public:
    HitVolume(CombatComponent* combat, const CombatAttack::VolumeShape& shape, const ape::Matrix34& frame);
    // Lets the list of touched bodies go (0x00761A68; deleting 0x00765BEC).
    ~HitVolume() override;

    CombatComponent* combat = nullptr;              // +0x160
    CombatAttack::VolumeShape volumeShape;          // +0x164
    // +0x174 bodies already hit (each only once, unless repeatHits).
    std::vector<physics::WorldObject*> touched;
    HitVolumeFilter filter = nullptr;               // +0x180
    void* filterData = nullptr;                     // +0x184
    uint32_t part = 0;                              // +0x188 bone or locator name the volume follows
    int16_t bone = -1;                              // +0x18C
    // +0x18E: the attack hits the same body again (attack flag bit 8)...
    bool repeatHits = false;
    // ...the hit needs a clear line from the attacker (Combat.Mode bits
    // 1/2 for players/AI, unless attack flag bit 5)...
    bool needsLineOfSight = false;
    uint8_t attackType = 0;                         // ...and the attack type (CombatAttack::type)
    entity::Entity* owner = nullptr;                // +0x190
    ape::Matrix34 localOffset;                      // +0x1A0 relative to the bone
    HitVolumeDamage damage;                         // +0x1E0
};

// Physics shape of a hit volume description (0x00277C90): a sphere of
// extent[0]; a capsule along y of radius extent[0] whose segment is
// extent[1] - extent[0] long (at least 0.002); a box of half extents
// extent[0..2]. Unknown shapes give an empty shape.
physics::Shape MakeHitVolumeShape(const CombatAttack::VolumeShape& shape);

// One hit volume update's contacts (the collector 0x00B1D3C8 on the
// console): where the volume was and goes, the attacker's centre for the
// line-of-sight test and the frame time for the contact speed.
struct HitVolumeContacts {
    HitVolume* volume = nullptr;                    // +0x1A4
    ape::Matrix34 from;                             // +0x1B0
    ape::Matrix34 to;                               // +0x1F0
    ape::Vec3 attackerCentre{};                     // +0x230
    uint32_t filterInfo = 0;                        // +0x240 for the line-of-sight ray
    float dt = 0.0f;                                // +0x244
    bool hitEntity = false;                         // +0x1A0
    // +0x10 the contacts kept (the all-hits collector's list).
    std::vector<physics::ShapeCastResult> hits;

    // Lets the kept contacts go (0x00760760; deleting 0x00765CD4).
    ~HitVolumeContacts();
    // Forgets the kept contacts (0x007623F8).
    // @func 0x007623F8 HitVolumeContacts::Reset
    void Reset() { hits.clear(); }

    // One contact (0x002D41F0): skipped when the volume's filter refuses
    // it, the body was already hit, or it lies outside the sector of a
    // sphere volume; a scripted entity gets a category 1 hit (once per
    // attack, its hit script started), other bodies only count as walls
    // steeper than Combat.WallAngleMin.
    void AddContact(const physics::ShapeCastResult& contact);
};

} // namespace components
} // namespace sly

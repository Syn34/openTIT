// openTIT - Spawn settings of entity files ("Spawn" section of an "Entities"
// document, loaded by 0x000D5C00).
//
// The section fills three name-keyed tables of the entity module:
//  * spawn groups (0x0103214C): which entity definition to spawn and how many,
//  * spawn volumes (0x01032164): where and how the spawned entities are placed
//    (a box, sphere or ring around the spawner, with rotation/velocity ranges),
//  * key pairs (0x0103217C, see EntityTuning.h).
// The spawning itself (0x000F6A68) places a random number of instances of the
// group's definition inside a volume and reports them in an array.
#pragma once

#include "ape/container/ApeTSortedMap.h"
#include "ape/math/ApeMath.h"
#include "ape/memory/ApeTArray.h"

#include <cstdint>

namespace ape {
namespace xml {
class XmlElement;
}
} // namespace ape

namespace sly {
namespace entity {

class Entity;

// One spawn group (0x0C bytes): the entity definition and the count range.
struct SpawnGroup {
    uint32_t defName = 0;   // +0x00 definition name hash
    int32_t minCount = 1;   // +0x04
    int32_t maxCount = 1;   // +0x08 (never below minCount)
};

// What one spawn call creates: the group (copied) plus two words that are
// zero for every caller in this module.
struct SpawnRequest {
    uint32_t field_00 = 0;  // NOTE: tested first by the spawner; meaning unknown
    SpawnGroup group;       // +0x04
    uint32_t field_10 = 0;
};

// Placement shape of a spawn volume (index into {"box", "sphere", "ring", ""}).
enum SpawnShape : uint8_t {
    kSpawnShape_Box = 0,
    kSpawnShape_Sphere = 1,
    kSpawnShape_Ring = 2,
    kSpawnShape_AxisRing = 3,   // no/empty shape name: a ring around a chosen axis
};

// Kind of a spawn volume, decided by the element it was loaded from.
enum SpawnVolumeKind : uint8_t {
    kSpawnVolume_Base = 0,     // the plain default volume the spawn helpers build on the stack
    kSpawnVolume_Placed = 1,   // element 0xDA39BEC8 (SpawnVolumeDefA)
    kSpawnVolume_Thrown = 2,   // element 0x17260CB7 (SpawnVolumeDefB)
};

// Spawn volume base (vtable 0x00B13840, 0x80 bytes of data). Angles are
// stored in radians; the file gives degrees.
class SpawnVolumeDef {
public:
    SpawnVolumeDef();
    virtual ~SpawnVolumeDef() = default;

    // Reads the attributes shared by every kind (0x000D4E28).
    void ParseBase(ape::xml::XmlElement* elem);
    // Slot 2: velocity of one spawned entity launched along `direction`
    // (the base volume launches nothing; console 0x00748528).
    virtual ape::Vec3 RandomVelocity(const ape::Vec3& direction) const;

    ape::Vec4 rotation;          // +0x10 base orientation (quaternion from Euler degrees)
    ape::Vec3 rotationRange;     // +0x20 random orientation range (radians)
    ape::Vec3 field_30;          // +0x30 NOTE: offset/extent pair of the volume (box min/max?)
    ape::Vec3 field_40;          // +0x40
    ape::Vec3 field_50;          // +0x50 angle range (radians)
    ape::Vec3 field_60;          // +0x60 angle range (radians)
    // +0x70: shape size. Sphere: radii per axis; ring: radius in x; axis ring:
    // radius in x and the axis (0 x, 1 y, 2 z) in `ringAxis`.
    ape::Vec3 size;
    uint8_t shape = kSpawnShape_Box;  // +0x7C bits 6-7
    bool flag_7C = false;             // +0x7C bit 5 (attribute 0x7B9BA162)
    uint8_t kind = kSpawnVolume_Base; // +0x7D
    uint8_t ringAxis = 1;             // +0x74 (byte) for kSpawnShape_AxisRing
};

// Spawn volume of kind 1 (vtable 0x00B13858, 0xA0 bytes).
class SpawnVolumeDefA : public SpawnVolumeDef {
public:
    SpawnVolumeDefA();
    void Parse(ape::xml::XmlElement* elem);
    // field_80 plus a random amount within +-field_90 per axis; the
    // direction is not used (0x000F64C8).
    ape::Vec3 RandomVelocity(const ape::Vec3& direction) const override;

    ape::Vec3 field_80;   // +0x80 attribute 0x048ED2F9: base velocity
    ape::Vec3 field_90;   // +0x90 attribute 0xAAAFF29E: random velocity range per axis
};

// Spawn volume of kind 2 (vtable 0x00B13870, 0xB0 bytes). NOTE: the two
// degree ranges and the scalar range look like spin and launch speed of
// thrown spawns; the attribute names are not in the binary.
class SpawnVolumeDefB : public SpawnVolumeDef {
public:
    SpawnVolumeDefB();
    // 0x000D5330
    void Parse(ape::xml::XmlElement* elem);
    // `direction` turned by random angles about the horizontal axis across
    // it, the up axis and itself (angleRangeA +- angleRangeB per axis),
    // times a random speed in [rangeMin, rangeMax] (0x000F6630).
    ape::Vec3 RandomVelocity(const ape::Vec3& direction) const override;

    ape::Vec3 angleRangeA;   // +0x80 base launch angles (radians)
    ape::Vec3 angleRangeB;   // +0x90 random angle range (radians)
    float rangeMin = 1.0f;   // +0xA0 launch speed range (negative values are ignored)
    float rangeMax = 1.0f;   // +0xA4 (values below rangeMin are ignored)
};

// The tables (defined with the module's other globals in EntityTuning.cpp).
extern ape::ApeTSortedMap<SpawnGroup*> g_spawnGroups;
extern ape::ApeTSortedMap<SpawnVolumeDef*> g_spawnVolumes;

using SpawnedEntities = ape::ApeTArray<Entity*>;

// Places the request's entities in `volume` around `origin` (0x000F6A68).
// NOTE: the callers build `origin` in a 0x80-byte frame; only its leading
// transform is known to be used.
void SpawnEntitiesInVolume(const ape::Matrix34& origin, const SpawnVolumeDef& volume, const SpawnRequest& request,
                           const ape::Vec3& forward, uint32_t flags, SpawnedEntities* spawned);

// Spawns group `groupName` with volume `volumeName` (a kind 1 volume; a
// default volume otherwise). Nothing happens for unknown groups.
void SpawnGroupInVolume(const ape::Matrix34& origin, uint32_t groupName, uint32_t volumeName, SpawnedEntities* spawned);
// Spawns `request` with volume `volumeName` (kind 1, default otherwise),
// facing along the origin's third row.
void SpawnRequestAt(const ape::Matrix34& origin, const SpawnRequest& request, uint32_t volumeName, SpawnedEntities* spawned);
// Spawns `request` with the kind 2 volume `volumeName`; nothing happens when
// there is none.
void SpawnRequestThrown(const ape::Matrix34& origin, const SpawnRequest& request, uint32_t volumeName,
                        const ape::Vec3& forward, uint32_t flags, SpawnedEntities* spawned);

} // namespace entity
} // namespace sly

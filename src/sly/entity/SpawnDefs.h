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

class EntityDef;

// What one spawn call creates: the group (copied), optionally a definition
// that replaces the group's and a name for the instances.
struct SpawnRequest {
    EntityDef* def = nullptr;     // +0x00 used instead of group.defName when set
    SpawnGroup group;             // +0x04
    const char* name = nullptr;   // +0x10 placement name of the instances ("" when null)
};

// Where a spawn happens (0x80 bytes, built by the callers): a transform,
// and a random offset and orientation applied once per spawn call inside it.
struct SpawnFrame {
    SpawnFrame() = default;
    explicit SpawnFrame(const ape::Matrix34& m) : transform(m) {}
    ape::Matrix34 transform{{1.0f, 0.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 1.0f, 0.0f},
                            {0.0f, 0.0f, 0.0f, 1.0f}};   // +0x00
    ape::Vec3 offset{};                                  // +0x40 local offset
    ape::Vec4 rotation{0.0f, 0.0f, 0.0f, 1.0f};          // +0x50 local orientation (quaternion)
    ape::Vec3 offsetRange{};                             // +0x60 random offset per axis (+-)
    ape::Vec3 angleRange{};                              // +0x70 random Euler angles (radians, +-)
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
    virtual ~SpawnVolumeDef();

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
    ~SpawnVolumeDefA() override;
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
    ~SpawnVolumeDefB() override;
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

// Places a random number (the group's count range) of instances of the
// request's definition in `volume` inside `frame` and reports them in
// `spawned` (0x000F6A68). TargetableC definitions get a launch placement
// (the volume's random velocity along `forward` and a random spin) and
// remember `owner` as their thrower; actors remember it too.
void SpawnEntitiesInVolume(const SpawnFrame& frame, const SpawnVolumeDef& volume, const SpawnRequest& request,
                           const ape::Vec3& forward, Entity* owner, SpawnedEntities* spawned);

// Spawns group `groupName` with volume `volumeName` (a kind 1 volume; a
// default volume otherwise). Nothing happens for unknown groups.
void SpawnGroupInVolume(const SpawnFrame& frame, uint32_t groupName, uint32_t volumeName, SpawnedEntities* spawned);
// Spawns `request` with volume `volumeName` (kind 1, default otherwise),
// facing along the frame's third row.
void SpawnRequestAt(const SpawnFrame& frame, const SpawnRequest& request, uint32_t volumeName, SpawnedEntities* spawned);
// Spawns `request` with the kind 2 volume `volumeName`; nothing happens when
// there is none.
void SpawnRequestThrown(const SpawnFrame& frame, const SpawnRequest& request, uint32_t volumeName,
                        const ape::Vec3& forward, Entity* owner, SpawnedEntities* spawned);

// The same around a plain transform (no extra offset or orientation).
inline void SpawnGroupInVolume(const ape::Matrix34& origin, uint32_t groupName, uint32_t volumeName,
                               SpawnedEntities* spawned)
{
    SpawnGroupInVolume(SpawnFrame(origin), groupName, volumeName, spawned);
}
inline void SpawnRequestAt(const ape::Matrix34& origin, const SpawnRequest& request, uint32_t volumeName,
                           SpawnedEntities* spawned)
{
    SpawnRequestAt(SpawnFrame(origin), request, volumeName, spawned);
}

} // namespace entity
} // namespace sly

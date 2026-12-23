// openTIT - Queries against the game physics world.
//
// Game code asks the physics world questions (what does a ray hit, where does
// a moving body stop) through these functions instead of reaching into Havok.
// On the console they wrap hkpWorld::castRay with the closest-hit or all-hits
// collectors (0x0092E510) on the level's physics world (game world
// +0x1240) and resolve the hit collidable to the entity that owns it: the
// collidable's entity (broadphase type 1) or phantom (type 2) carries the
// property "OwnerType" (0xA734004D) = "Entity" (0x7A30D7E3) and the entity
// pointer under "OwnerPtr" (0x91C7CF5B).
//
// On the PC these run against the world of sly/physics/PhysicsWorld.h.
#pragma once

#include "ape/core/ApeString.h"
#include "ape/math/ApeMath.h"

#include <cstdint>

namespace sly {
namespace entity { class Entity; }
namespace physics {

class WorldObject;

// User properties the game puts on bodies and phantoms (HashNameNoCase keys).
constexpr uint32_t kProp_OwnerType = ape::NameHash("OwnerType");
constexpr uint32_t kProp_OwnerPtr = ape::NameHash("OwnerPtr");
constexpr uint32_t kOwner_Entity = ape::NameHash("Entity");

// Entity that owns a body or phantom ("OwnerType" is "Entity"), or null.
entity::Entity* OwnerEntity(const WorldObject* object);

// One ray hit.
struct RayHit {
    float fraction = 1.0f;            // along the ray (0 = start, 1 = end)
    ape::Vec3 normal{};               // surface normal at the hit
    uint32_t collisionLayer = 0;      // low five bits of the collidable's filter word
    entity::Entity* entity = nullptr; // entity owning the collidable, null for level geometry
    void* body = nullptr;             // the hit physics::WorldObject
};

// Casts a ray from `from` to `to` and reports every hit accepted by
// `filterInfo` (0 accepts everything), nearest first, at most `maxHits`;
// returns the number reported.
int CastRayAll(const ape::Vec3& from, const ape::Vec3& to, RayHit* hits, int maxHits, uint32_t filterInfo = 0);
// Casts a ray and reports the nearest hit accepted by `filterInfo` (a
// collision filter word; 0 accepts everything). False when nothing is hit.
bool CastRayClosest(const ape::Vec3& from, const ape::Vec3& to, uint32_t filterInfo, RayHit& hit);

// Entities owning the collidables whose broadphase bounds overlap the box
// [min, max] (the physics world's broadphase querySingleAabb, world +0x58
// slot 19, resolved through the "OwnerPtr" property 0x91C7CF5B). Fills at
// most `maxCount` and returns how many; collidables without an owner are
// skipped. Phantoms (broadphase type 2) are only included with
// `includePhantoms`.
int QueryAabbEntities(const ape::Vec3& min, const ape::Vec3& max, entity::Entity** out, int maxCount,
                      bool includePhantoms = true);

// The bodies (and, with `includePhantoms`, phantoms) themselves whose
// bounds overlap the box [min, max], whether or not an entity owns them
// (the same broadphase query as QueryAabbEntities, for callers that need the
// collidable: its shape, filter word or owner via OwnerEntity). Fills at
// most `maxCount` and returns how many.
int QueryAabbObjects(const ape::Vec3& min, const ape::Vec3& max, WorldObject** out, int maxCount,
                     bool includePhantoms = false);

} // namespace physics
} // namespace sly

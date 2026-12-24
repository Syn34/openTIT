// openTIT - Queries against the game physics world (see PhysicsQuery.h).
#include "sly/physics/PhysicsQuery.h"

#include "sly/physics/PhysicsWorld.h"

#include <algorithm>
#include <vector>

namespace sly {
namespace physics {

entity::Entity* OwnerEntity(const WorldObject* object)
{
    if (!object || object->GetProperty(kProp_OwnerType, 0) != kOwner_Entity)
        return nullptr;
    return reinterpret_cast<entity::Entity*>((uintptr_t)object->GetProperty(kProp_OwnerPtr, 0));
}

namespace {

RayHit ToRayHit(const RayResult& result)
{
    RayHit hit;
    hit.fraction = result.fraction;
    hit.normal = result.normal;
    hit.collisionLayer = FilterLayer(result.object->FilterInfo());
    hit.entity = OwnerEntity(result.object);
    hit.body = result.object;
    return hit;
}

} // namespace

int CastRayAll(const ape::Vec3& from, const ape::Vec3& to, RayHit* hits, int maxHits, uint32_t filterInfo)
{
    World* world = CurrentWorld();
    if (!world || maxHits <= 0)
        return 0;
    std::vector<RayResult> results((size_t)maxHits);
    int count = world->CastRayAll(from, to, filterInfo, results.data(), maxHits);
    for (int i = 0; i < count; ++i)
        hits[i] = ToRayHit(results[(size_t)i]);
    return count;
}

bool CastRayClosest(const ape::Vec3& from, const ape::Vec3& to, uint32_t filterInfo, RayHit& hit)
{
    hit = RayHit{};
    World* world = CurrentWorld();
    RayResult result;
    if (!world || !world->CastRayClosest(from, to, filterInfo, result))
        return false;
    hit = ToRayHit(result);
    return true;
}

std::vector<entity::Entity*> QueryAabbEntities(const ape::Vec3& min, const ape::Vec3& max, bool includePhantoms)
{
    std::vector<entity::Entity*> owners;
    // Owner pointer only (the console reads "OwnerPtr" without checking the type).
    for (WorldObject* object : QueryAabbObjects(min, max, includePhantoms))
        if (auto* owner = reinterpret_cast<entity::Entity*>((uintptr_t)object->GetProperty(kProp_OwnerPtr, 0)))
            owners.push_back(owner);
    return owners;
}

std::vector<WorldObject*> QueryAabbObjects(const ape::Vec3& min, const ape::Vec3& max, bool includePhantoms)
{
    std::vector<WorldObject*> objects;
    if (World* world = CurrentWorld())
        world->QueryAabb({ min, max }, includePhantoms, objects);
    return objects;
}

} // namespace physics
} // namespace sly

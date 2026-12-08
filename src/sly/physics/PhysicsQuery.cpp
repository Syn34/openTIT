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

int QueryAabbEntities(const ape::Vec3& min, const ape::Vec3& max, entity::Entity** out, int maxCount,
                      bool includePhantoms)
{
    World* world = CurrentWorld();
    if (!world || maxCount <= 0)
        return 0;
    std::vector<WorldObject*> objects;
    world->QueryAabb({ min, max }, includePhantoms, objects);
    int count = 0;
    for (WorldObject* object : objects) {
        // Owner pointer only (the console reads "OwnerPtr" without checking the type).
        auto* owner = reinterpret_cast<entity::Entity*>((uintptr_t)object->GetProperty(kProp_OwnerPtr, 0));
        if (!owner)
            continue;
        out[count++] = owner;
        if (count == maxCount)
            break;
    }
    return count;
}

int QueryAabbObjects(const ape::Vec3& min, const ape::Vec3& max, WorldObject** out, int maxCount,
                     bool includePhantoms)
{
    World* world = CurrentWorld();
    if (!world || maxCount <= 0)
        return 0;
    std::vector<WorldObject*> objects;
    world->QueryAabb({ min, max }, includePhantoms, objects);
    const int count = std::min(maxCount, int(objects.size()));
    std::copy_n(objects.begin(), count, out);
    return count;
}

} // namespace physics
} // namespace sly

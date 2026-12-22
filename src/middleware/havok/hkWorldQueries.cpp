// hkpWorld queries on the port world (see hkWorldQueries.h).
#include "middleware/havok/hkWorldQueries.h"

#include <algorithm>
#include <iterator>
#include <memory>
#include <mutex>
#include <unordered_map>
#include <vector>

#include "middleware/havok/hkBroadPhaseListeners.h"
#include "middleware/havok/hkCollisionInput.h"
#include "middleware/havok/hkPairCollisionFilter.h"
#include "middleware/havok/hkShapeContainer.h"
#include "sly/physics/PhysicsWorld.h"

namespace hk {

namespace {

using sly::physics::ObjectType;
using sly::physics::WorldObject;

// Stand-in collidables, one per world object a query has reported. The object pointer
// sits next to the collidable so the reverse lookup is a field read.
struct StandIn {
    Collidable collidable{};
    WorldObject* object = nullptr;
};

struct CollidableRegistry {
    std::mutex lock;
    std::unordered_map<const WorldObject*, std::unique_ptr<StandIn>> byObject;
    std::unordered_map<const Collidable*, WorldObject*> byCollidable;
};

CollidableRegistry& registry()
{
    static CollidableRegistry instance;
    return instance;
}

constexpr std::uint8_t kBroadPhaseEntity = 1;
constexpr std::uint8_t kBroadPhasePhantom = 2;

ape::Vec3 toVec3(const Vector4& v) { return {v.x, v.y, v.z, 0.0f}; }
Vector4 toVector4(const ape::Vec3& v, float w = 0.0f) { return {v.x, v.y, v.z, w}; }

ape::Vec3 rayPoint(const RayVector& v) { return {v.v[0], v.v[1], v.v[2], 0.0f}; }

// The filter word a ray is cast with: none when the input does not ask for one.
std::uint32_t rayFilter(const WorldRayCastInput& input) { return input.m_filterInfo; }

constexpr int kMaxRayHits = 64;

} // namespace

const Collidable* collidableOf(const WorldObject* object)
{
    if (!object)
        return nullptr;
    CollidableRegistry& reg = registry();
    std::lock_guard<std::mutex> guard(reg.lock);
    std::unique_ptr<StandIn>& slot = reg.byObject[object];
    if (!slot) {
        slot = std::make_unique<StandIn>();
        slot->object = const_cast<WorldObject*>(object);
        slot->collidable.m_shape = &object->GetShape();
        slot->collidable.m_shapeKey = kInvalidShapeKey;
        slot->collidable.m_parent = nullptr;
        slot->collidable.m_broadPhaseType =
            object->Type() == ObjectType::Phantom ? kBroadPhasePhantom : kBroadPhaseEntity;
        reg.byCollidable[&slot->collidable] = slot->object;
    }
    slot->collidable.m_collisionFilterInfo = object->FilterInfo();
    return &slot->collidable;
}

WorldObject* worldObjectOf(const Collidable* collidable)
{
    if (!collidable)
        return nullptr;
    CollidableRegistry& reg = registry();
    std::lock_guard<std::mutex> guard(reg.lock);
    auto it = reg.byCollidable.find(collidable);
    return it == reg.byCollidable.end() ? nullptr : it->second;
}

void forgetCollidable(const WorldObject* object)
{
    CollidableRegistry& reg = registry();
    std::lock_guard<std::mutex> guard(reg.lock);
    auto it = reg.byObject.find(object);
    if (it == reg.byObject.end())
        return;
    reg.byCollidable.erase(&it->second->collidable);
    reg.byObject.erase(it);
}

// Closest hit only. The output keeps a hit it already holds when the new one is not
// nearer, so several casts can share one output.
// @func 0x00A86210 hkpWorldRayCaster::castRay
void WorldRayCaster::castRay(const sly::physics::World& world, const WorldRayCastInput& input,
                             WorldRayCastOutput& output)
{
    sly::physics::RayResult hit;
    if (!world.CastRayClosest(rayPoint(input.m_from), rayPoint(input.m_to), rayFilter(input), hit))
        return;
    if (hit.fraction >= output.hitFraction)
        return;
    output.hitFraction = hit.fraction;
    output.normal = toVector4(hit.normal);
    output.extraInfo = -1;
    output.shapeKeys[0] = kInvalidShapeKey;
    output.shapeKeyIndex = 0;
    output.rootCollidable = collidableOf(hit.object);
}

// Every hit, nearest first, until the collector's early-out fraction stops the walk.
// @func 0x00A86AA0 hkpWorldRayCaster::castRayCollector
void WorldRayCaster::castRay(const sly::physics::World& world, const WorldRayCastInput& input,
                             RayHitCollector& collector)
{
    std::vector<sly::physics::RayResult> hits(kMaxRayHits);
    const int count = world.CastRayAll(rayPoint(input.m_from), rayPoint(input.m_to),
                                       rayFilter(input), hits.data(), kMaxRayHits);
    for (int i = 0; i < count; ++i) {
        const sly::physics::RayResult& hit = hits[i];
        if (hit.fraction >= collector.m_earlyOutHitFraction)
            break;
        ShapeRayCastCollectorOutput info;
        info.normal = toVector4(hit.normal);
        info.hitFraction = hit.fraction;
        collector.addRayHit(*collidableOf(hit.object), info);
    }
}

// The cast body's shape is swept from where it is to input.m_to. Bodies it already
// touches at the start go to the start collector (when given); every other touch goes
// to the cast collector as a point whose distance (w) is the fraction of the path.
// @func 0x00A86780 hkpWorldLinearCaster::linearCast
void WorldLinearCaster::linearCast(const sly::physics::World& world, const Collidable& collA,
                                   const LinearCastInput& input, CdPointCollector& castCollector,
                                   CdPointCollector* startCollector)
{
    WorldObject* object = worldObjectOf(&collA);
    if (!object)
        return;
    ape::Matrix34 from;
    if (sly::physics::Body* body = object->AsBody())
        from = body->Transform();
    else if (sly::physics::Phantom* phantom = object->AsPhantom())
        from = phantom->Transform();
    else
        return;

    std::vector<sly::physics::ShapeCastResult> touches;
    world.CastShapeAll(object->GetShape(), from, toVec3(input.m_to), collA.m_collisionFilterInfo, object, touches);
    for (const sly::physics::ShapeCastResult& touch : touches) {
        const bool atStart = touch.fraction <= input.m_startPointTolerance;
        CdPointCollector* target = atStart ? startCollector : &castCollector;
        if (!target)
            continue;
        if (!atStart && touch.fraction >= castCollector.m_earlyOutDistance)
            break;
        CdPoint point{};
        point.contact.position = toVector4(touch.position);
        point.contact.separatingNormal = toVector4(touch.normal, touch.fraction);
        point.unweldedNormal = point.contact.separatingNormal;
        point.cdBodyA = &collA;
        point.cdBodyB = collidableOf(touch.object);
        target->addCdPoint(point);
    }
}

// NOTE: the console versions also open and close "TtworldCastRay" / "TtworldLinCast"
// monitor timers around the caster; the port has no monitor stream.
// @func 0x0092E2E8 hkpWorld::castRay(const hkpWorldRayCastInput&, hkpWorldRayCastOutput&)
void worldCastRay(const sly::physics::World& world, const WorldRayCastInput& input, WorldRayCastOutput& output)
{
    WorldRayCaster::castRay(world, input, output);
}

// @func 0x0092E510 hkpWorld::castRay(const hkpWorldRayCastInput&, hkpRayHitCollector&)
void worldCastRay(const sly::physics::World& world, const WorldRayCastInput& input, RayHitCollector& collector)
{
    WorldRayCaster::castRay(world, input, collector);
}

// @func 0x0092E3D8 hkpWorld::linearCast
void worldLinearCast(const sly::physics::World& world, const Collidable& collA, const LinearCastInput& input,
                     CdPointCollector& castCollector, CdPointCollector* startCollector)
{
    WorldLinearCaster::linearCast(world, collA, input, castCollector, startCollector);
}

// @func 0x00A86638 hkpBroadPhaseCastCollector::addBroadPhaseHandle
float BroadPhaseCastCollector::addBroadPhaseHandle(const TypedBroadPhaseHandle* handle, int /*castIndex*/)
{
    const Collidable* collidable = handle->collidable();
    if (collidable->m_shape && collidable != m_castCollidable &&
        m_filter->isCollisionEnabled(*m_castCollidable, *collidable)) {
        const auto* shape = static_cast<const Shape*>(collidable->m_shape);
        const CollisionDispatcher::LinearCastFunc cast =
            m_input->m_dispatcher->getLinearCastFunc(m_castShapeType, shape->m_type);
        cast(*m_castCollidable, *collidable, *m_input, *m_castCollector, m_startCollector);
    }
    return m_castCollector->m_earlyOutDistance;
}

namespace {

// A world ray as `collidable`'s shape sees it.
ShapeRayCastInput rayInShapeOf(const Collidable& collidable, const WorldRayCastInput& ray, const CollisionFilter* filter)
{
    const auto toLocal = [&](const RayVector& p) {
        const Vector4 local = transformedInversePos(*static_cast<const Transform*>(collidable.m_motion),
                                                    {p.v[0], p.v[1], p.v[2], 0.0f});
        return RayVector{{local.x, local.y, local.z, 0.0f}};
    };
    ShapeRayCastInput input{};
    input.m_from = toLocal(ray.m_from);
    input.m_to = toLocal(ray.m_to);
    input.m_filterInfo = ray.m_filterInfo;
    input.m_userData = ray.m_userData;
    input.m_rayShapeCollectionFilter = ray.m_enableShapeCollectionFilter ? filter : nullptr;
    return input;
}

} // namespace

// @func 0x00A8637C hkpWorldRayCaster::addBroadPhaseHandle
float WorldRayCastBroadPhaseCollector::addBroadPhaseHandle(const TypedBroadPhaseHandle* handle, int castIndex)
{
    const Collidable& collidable = *handle->collidable();
    const WorldRayCastInput& ray = m_inputs[castIndex];
    WorldRayCastOutput& output = m_outputs[castIndex];
    if (!collidable.m_shape || !m_filter->isCollisionEnabled(ray, collidable))
        return output.hitFraction;

    ShapeRayCastOutput hit;
    hit.hitFraction = output.hitFraction;
    if (static_cast<const Shape*>(collidable.m_shape)->castRay(rayInShapeOf(collidable, ray, m_filter), hit)) {
        static_cast<ShapeRayCastCollectorOutput&>(output) = hit;
        output.normal = rotatedDir(static_cast<const Transform*>(collidable.m_motion)->rotation, hit.normal);
        std::copy(std::begin(hit.shapeKeys), std::end(hit.shapeKeys), output.shapeKeys);
        output.shapeKeyIndex = hit.shapeKeyIndex;
        output.rootCollidable = &collidable;
    }
    return output.hitFraction;
}

// NOTE: the console takes the start point of the first ray for all of them (the broad phase
// casts bundles from one point); here each ray uses its own.
// @func 0x00A86C60 hkpWorldRayCaster::addBroadPhaseHandle (with a collector)
float WorldRayCastCollectorBroadPhaseCollector::addBroadPhaseHandle(const TypedBroadPhaseHandle* handle, int castIndex)
{
    const Collidable& collidable = *handle->collidable();
    const WorldRayCastInput& ray = m_inputs[castIndex];
    RayHitCollector& collector = *m_collectors[castIndex];
    if (collidable.m_shape && m_filter->isCollisionEnabled(ray, collidable))
        static_cast<const Shape*>(collidable.m_shape)
            ->castRayWithCollector(rayInShapeOf(collidable, ray, m_filter), collidable, collector);
    return collector.m_earlyOutHitFraction;
}

} // namespace hk

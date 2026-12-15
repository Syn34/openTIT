// Filter queries of hkpPairCollisionFilter and hkpConstrainedSystemFilter that defer to
// the wrapped filter, and the pair table test; see hkPairCollisionFilter.h.
#include "middleware/havok/hkPairCollisionFilter.h"

#include "middleware/havok/hkWorldQueries.h"
#include "sly/physics/PhysicsConstraints.h"
#include "sly/physics/PhysicsWorld.h"

#include <utility>

namespace hk {

namespace {
// A missing wrapped filter allows everything.
template <typename Query>
bool wrappedAllows(const CollisionFilter* wrapped, Query query)
{
    return !wrapped || query(*wrapped);
}
} // namespace

// Defines the four forwarding queries and their interface entries for one class.
#define HK_DEFINE_FORWARDING_FILTER_QUERIES(Class, wrapped)                                                    \
    bool Class::isCollisionEnabled(const CollisionInput& input, const CdBody& a, const CdBody& b,               \
                                   const ShapeContainer& bContainer, ShapeKey bKey) const                      \
    {                                                                                                          \
        return wrappedAllows(wrapped, [&](const CollisionFilter& f) {                                          \
            return f.isCollisionEnabled(input, a, b, bContainer, bKey);                                        \
        });                                                                                                    \
    }                                                                                                          \
    bool Class::isCollisionEnabled(const CollisionInput& input, const CdBody& a, const CdBody& b,               \
                                   const ShapeContainer& containerA, const ShapeContainer& containerB,         \
                                   ShapeKey keyA, ShapeKey keyB) const                                         \
    {                                                                                                          \
        return wrappedAllows(wrapped, [&](const CollisionFilter& f) {                                          \
            return f.isCollisionEnabled(input, a, b, containerA, containerB, keyA, keyB);                      \
        });                                                                                                    \
    }                                                                                                          \
    bool Class::isCollisionEnabled(const ShapeRayCastInput& input, const ShapeContainer& container,            \
                                   ShapeKey key) const                                                         \
    {                                                                                                          \
        return wrappedAllows(wrapped,                                                                          \
                             [&](const CollisionFilter& f) { return f.isCollisionEnabled(input, container, key); }); \
    }                                                                                                          \
    bool Class::isCollisionEnabled(const WorldRayCastInput& input, const Collidable& collidable) const         \
    {                                                                                                          \
        return wrappedAllows(wrapped,                                                                          \
                             [&](const CollisionFilter& f) { return f.isCollisionEnabled(input, collidable); }); \
    }                                                                                                          \
    bool Class::isCollisionEnabledFromBase(const ShapeCollectionFilter* base, const CollisionInput& input,      \
                                           const CdBody& a, const CdBody& b, const ShapeContainer& bContainer, \
                                           ShapeKey bKey)                                                      \
    {                                                                                                          \
        return static_cast<const Class*>(base)->isCollisionEnabled(input, a, b, bContainer, bKey);             \
    }                                                                                                          \
    bool Class::isCollisionEnabledFromBase(const ShapeCollectionFilter* base, const CollisionInput& input,      \
                                           const CdBody& a, const CdBody& b, const ShapeContainer& containerA, \
                                           const ShapeContainer& containerB, ShapeKey keyA, ShapeKey keyB)     \
    {                                                                                                          \
        return static_cast<const Class*>(base)->isCollisionEnabled(input, a, b, containerA, containerB, keyA,  \
                                                                   keyB);                                      \
    }                                                                                                          \
    bool Class::isCollisionEnabledFromBase(const RayShapeCollectionFilter* base, const ShapeRayCastInput& input, \
                                           const ShapeContainer& container, ShapeKey key)                      \
    {                                                                                                          \
        return static_cast<const Class*>(base)->isCollisionEnabled(input, container, key);                     \
    }                                                                                                          \
    bool Class::isCollisionEnabledFromBase(const RayCollidableFilter* base, const WorldRayCastInput& input,     \
                                           const Collidable& collidable)                                       \
    {                                                                                                          \
        return static_cast<const Class*>(base)->isCollisionEnabled(input, collidable);                         \
    }

// --- hkpPairCollisionFilter ------------------------------------------------------------

// @func 0x00908408 hkpPairCollisionFilter::isCollisionEnabled (body, shape collection child)
// @func 0x00908360 hkpPairCollisionFilter::isCollisionEnabled (shape collection)
// @func 0x009082D0 hkpPairCollisionFilter::isCollisionEnabled (shape ray cast, shape container)
// @func 0x00908248 hkpPairCollisionFilter::isCollisionEnabled (world ray cast, collidable)
// @func 0x00908400 hkpPairCollisionFilter::isCollisionEnabled (body, shape collection child; thunk via shape collection filter)
// @func 0x00908358 hkpPairCollisionFilter::isCollisionEnabled (shape collection; thunk via shape collection filter)
// @func 0x009082C8 hkpPairCollisionFilter::isCollisionEnabled (shape ray cast; thunk via ray/shape collection filter)
// @func 0x00908240 hkpPairCollisionFilter::isCollisionEnabled (world ray cast; thunk via ray/collidable filter)
HK_DEFINE_FORWARDING_FILTER_QUERIES(PairCollisionFilter, m_childFilter)

// @func 0x00908680 hkpPairCollisionFilter::isCollisionEnabled (collidable, collidable)
bool PairCollisionFilter::isCollisionEnabled(const Collidable& a, const Collidable& b) const
{
    if (m_childFilter && !m_childFilter->isCollisionEnabled(a, b))
        return false;
    const void* entityA = ownerEntity(a);
    const void* entityB = ownerEntity(b);
    if (!entityA || !entityB)
        return true;
    if (entityB < entityA)
        std::swap(entityA, entityB);
    return findPair(entityA, entityB) < 0;
}

// @func 0x00908678 hkpPairCollisionFilter::isCollisionEnabled (collidable, collidable; thunk via collidable/collidable filter)
bool PairCollisionFilter::isCollisionEnabledFromBase(const CollidableCollidableFilter* base, const Collidable& a,
                                                     const Collidable& b)
{
    return static_cast<const PairCollisionFilter*>(base)->isCollisionEnabled(a, b);
}

// --- hkpConstrainedSystemFilter --------------------------------------------------------

// @func 0x009DAEBC hkpConstrainedSystemFilter::isCollisionEnabled (body, shape collection child)
// @func 0x009DAE14 hkpConstrainedSystemFilter::isCollisionEnabled (shape collection)
// @func 0x009DAD84 hkpConstrainedSystemFilter::isCollisionEnabled (shape ray cast, shape container)
// @func 0x009DACFC hkpConstrainedSystemFilter::isCollisionEnabled (world ray cast, collidable)
// @func 0x009DAEB4 hkpConstrainedSystemFilter::isCollisionEnabled (body, shape collection child; thunk via shape collection filter)
// @func 0x009DAE0C hkpConstrainedSystemFilter::isCollisionEnabled (shape collection; thunk via shape collection filter)
// @func 0x009DAD7C hkpConstrainedSystemFilter::isCollisionEnabled (shape ray cast; thunk via ray/shape collection filter)
// @func 0x009DACF4 hkpConstrainedSystemFilter::isCollisionEnabled (world ray cast; thunk via ray/collidable filter)
HK_DEFINE_FORWARDING_FILTER_QUERIES(ConstrainedSystemFilter, m_otherFilter)

namespace {
sly::physics::Body* bodyOf(const Collidable& collidable)
{
    sly::physics::WorldObject* object = worldObjectOf(&collidable);
    return object ? object->AsBody() : nullptr;
}
} // namespace

// The constraint list of the body with fewer constraints is searched for one that
// also names the other body.
// NOTE: the console skips contact constraints (type 11); the port's constraint list
// holds none.
// @func 0x009DAFE8 hkpConstrainedSystemFilter::isCollisionEnabled (collidable, collidable)
bool ConstrainedSystemFilter::isCollisionEnabled(const Collidable& a, const Collidable& b) const
{
    sly::physics::Body* bodyA = bodyOf(a);
    sly::physics::Body* bodyB = bodyOf(b);
    if (m_otherFilter && !m_otherFilter->isCollisionEnabled(a, b))
        return false;
    if (!bodyA || !bodyB)
        return true;
    if (bodyA->NumConstraints() > bodyB->NumConstraints())
        std::swap(bodyA, bodyB);
    for (int i = 0; i < bodyA->NumConstraints(); ++i) {
        const sly::physics::Constraint* constraint = bodyA->GetConstraint(i);
        if (constraint && constraint->Involves(bodyB))
            return false;
    }
    return true;
}

// @func 0x009DAFE0 hkpConstrainedSystemFilter::isCollisionEnabled (collidable, collidable; thunk via collidable/collidable filter)
bool ConstrainedSystemFilter::isCollisionEnabledFromBase(const CollidableCollidableFilter* base, const Collidable& a,
                                                         const Collidable& b)
{
    return static_cast<const ConstrainedSystemFilter*>(base)->isCollisionEnabled(a, b);
}

// On the console a non-contact constraint looks up the collision agent between its two
// bodies and removes it from the world, so the bodies stop pushing each other apart before
// the filter is consulted again. The port's world runs no persistent agents: contacts are
// rebuilt every step from the filter, so a constrained pair simply stops colliding on the
// next step and there is nothing to tear down here.
// @func 0x009DAF50 hkpConstrainedSystemFilter::constraintAddedCallback
void ConstrainedSystemFilter::constraintAddedCallback(sly::physics::Constraint* constraint)
{
    if (!constraint || !constraint->BodyA() || !constraint->BodyB())
        return;
}

// @func 0x009DAF48 hkpConstrainedSystemFilter::constraintAddedCallback (thunk via constraint listener)
void ConstrainedSystemFilter::constraintAddedCallbackFromBase(ConstraintListener* base,
                                                              sly::physics::Constraint* constraint)
{
    static_cast<ConstrainedSystemFilter*>(base)->constraintAddedCallback(constraint);
}

#undef HK_DEFINE_FORWARDING_FILTER_QUERIES

} // namespace hk

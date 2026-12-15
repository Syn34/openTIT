// Child-forwarding collision agents and contact managers; see hkCollisionAgents.h.
#include "middleware/havok/hkCollisionAgents.h"

namespace hk {

// --- hkpTransformAgent (also used unchanged by hkpSymmetricAgent<hkpTransformAgent>) ---

// @func 0x008D9868 hkpTransformAgent::cleanup
void TransformAgent::cleanup(CollisionConstraintOwner& owner)
{
    m_childAgent->cleanup(owner);
    delete this;
}

// Collide the child shape as if it were body A: its world transform is A's transform
// followed by the transform shape's own.
// @func 0x008D9A30 hkpTransformAgent::processCollision
void TransformAgent::processCollision(const CdBody& a, const CdBody& b, const ProcessCollisionInput& input,
                                      ProcessCollisionOutput& output)
{
    ChildBody child;
    makeChildBody(a, child);
    m_childAgent->processCollision(child.body, b, input, output);
}

void TransformAgent::makeChildBody(const CdBody& a, ChildBody& out)
{
    const auto* shape = static_cast<const TransformShapeView*>(a.m_shape);
    out.transform.setMul(bodyTransform(a), shape->transform);
    out.body.m_shape = shape->childShape;
    out.body.m_shapeKey = 0;
    out.body.m_motion = &out.transform;
    out.body.m_parent = &a;
}

// @func 0x008D9C0C hkpTransformAgent::getPenetrations
void TransformAgent::getPenetrations(const CdBody& a, const CdBody& b, const CollisionInput& input,
                                     CdBodyPairCollector& collector)
{
    ChildBody child;
    makeChildBody(a, child);
    m_childAgent->getPenetrations(child.body, b, input, collector);
}

// @func 0x008D9DE8 hkpTransformAgent::getClosestPoints
void TransformAgent::getClosestPoints(const CdBody& a, const CdBody& b, const CollisionInput& input,
                                      CdPointCollector& collector)
{
    ChildBody child;
    makeChildBody(a, child);
    m_childAgent->getClosestPoints(child.body, b, input, collector);
}

// @func 0x008D9FCC hkpTransformAgent::linearCast
void TransformAgent::linearCast(const CdBody& a, const CdBody& b, const LinearCastCollisionInput& input,
                                CdPointCollector& collector, CdPointCollector* startCollector)
{
    ChildBody child;
    makeChildBody(a, child);
    m_childAgent->linearCast(child.body, b, input, collector, startCollector);
}

// @func 0x00866D28 hkpSymmetricAgentFlipBodyCollector::addCdBodyPair
void SymmetricAgentFlipBodyCollector::addCdBodyPair(const CdBody& a, const CdBody& b)
{
    m_collector.addCdBodyPair(b, a);
    m_earlyOut = m_collector.m_earlyOut;
}

// @func 0x008DA8B8 hkpSymmetricAgent<hkpTransformAgent>::getPenetrations
void SymmetricTransformAgent::getPenetrations(const CdBody& a, const CdBody& b, const CollisionInput& input,
                                              CdBodyPairCollector& collector)
{
    ChildBody child;
    makeChildBody(b, child);
    SymmetricAgentFlipBodyCollector flipped(collector);
    childAgent().getPenetrations(child.body, a, input, flipped);
}

// The transform shape is body B: collide A against B's child, bodies swapped; the
// contact manager of a symmetric pair expects them in this order.
// @func 0x008DAA88 hkpSymmetricAgent<hkpTransformAgent>::processCollision
void SymmetricTransformAgent::processCollision(const CdBody& a, const CdBody& b, const ProcessCollisionInput& input,
                                               ProcessCollisionOutput& output)
{
    ChildBody child;
    makeChildBody(b, child);
    childAgent().processCollision(child.body, a, input, output);
}

// Closest points with the bodies swapped; the flip collector turns each point back
// round before handing it on.
// @func 0x008DA9A0 hkpSymmetricAgent<hkpTransformAgent>::getClosestPoints
void SymmetricTransformAgent::getClosestPoints(const CdBody& a, const CdBody& b, const CollisionInput& input,
                                               CdPointCollector& collector)
{
    ChildBody child;
    makeChildBody(b, child);
    SymmetricAgentFlipCollector flipped(collector);
    childAgent().getClosestPoints(child.body, a, input, flipped);
}

// @func 0x008DAB60 hkpSymmetricAgent<hkpTransformAgent>::staticLinearCast
void SymmetricTransformAgent::staticLinearCast(const CdBody& a, const CdBody& b, const LinearCastCollisionInput& input,
                                               CdPointCollector& castCollector, CdPointCollector* startCollector)
{
    // Casting A along the path against B is casting B along the reversed path against A.
    LinearCastCollisionInput reversed = input;
    reversed.m_path = Vector4{} - input.m_path;
    SymmetricAgentFlipCastCollector flippedCast(input.m_path, castCollector);

    ChildBody child;
    makeChildBody(b, child);
    const CollisionDispatcher::LinearCastFunc cast =
        input.m_dispatcher->getLinearCastFunc(static_cast<const Shape*>(child.body.m_shape)->m_type,
                                              static_cast<const Shape*>(a.m_shape)->m_type);

    if (startCollector) {
        SymmetricAgentFlipCollector flippedStart(*startCollector);
        cast(child.body, a, reversed, flippedCast, &flippedStart);
    } else {
        cast(child.body, a, reversed, flippedCast, nullptr);
    }
}

// NOTE: the transform agent forwards slots 10-14 unchanged; the slot meanings come from
// the hkpBvAgent forwarders (input / times+input / 16-bit point ids).
// @func 0x008D98DC hkpTransformAgent::invalidateTim
void TransformAgent::invalidateTim(const CollisionInput& input) { m_childAgent->invalidateTim(input); }

// @func 0x008D9920 hkpTransformAgent::warpTime
void TransformAgent::warpTime(float oldTime, float newTime, const CollisionInput& input)
{
    m_childAgent->warpTime(oldTime, newTime, input);
}

// @func 0x008D9964 hkpTransformAgent::removePoint
void TransformAgent::removePoint(ContactPointId id) { m_childAgent->removePoint(id); }

// @func 0x008D99A8 hkpTransformAgent::commitPotential
void TransformAgent::commitPotential(ContactPointId id) { m_childAgent->commitPotential(id); }

// @func 0x008D99EC hkpTransformAgent::createZombie
void TransformAgent::createZombie(ContactPointId id) { m_childAgent->createZombie(id); }

// --- hkpBvAgent ---------------------------------------------------------------------

// @func 0x008D5AB4 hkpBvAgent::cleanup
void BvAgent::cleanup(CollisionConstraintOwner& owner)
{
    m_boundingVolumeAgent->cleanup(owner);
    if (m_childAgent) {
        m_childAgent->cleanup(owner);
        m_childAgent = nullptr;
    }
    delete this;
}

// @func 0x008D5B80 hkpBvAgent::invalidateTim
void BvAgent::invalidateTim(const CollisionInput& input)
{
    m_boundingVolumeAgent->invalidateTim(input);
    if (m_childAgent)
        m_childAgent->invalidateTim(input);
}

// @func 0x008D5C14 hkpBvAgent::warpTime
void BvAgent::warpTime(float oldTime, float newTime, const CollisionInput& input)
{
    m_boundingVolumeAgent->warpTime(oldTime, newTime, input);
    if (m_childAgent)
        m_childAgent->warpTime(oldTime, newTime, input);
}

// Contact points only come from the child agent.
// @func 0x008D5CC8 hkpBvAgent::removePoint
void BvAgent::removePoint(ContactPointId id)
{
    if (m_childAgent)
        m_childAgent->removePoint(id);
}

// @func 0x008D5D1C hkpBvAgent::commitPotential
void BvAgent::commitPotential(ContactPointId id)
{
    if (m_childAgent)
        m_childAgent->commitPotential(id);
}

// @func 0x008D5D70 hkpBvAgent::createZombie
void BvAgent::createZombie(ContactPointId id)
{
    if (m_childAgent)
        m_childAgent->createZombie(id);
}

// --- hkpMapPointsToSubShapeContactMgr ---------------------------------------------------

// @func 0x008CDC24 hkpMapPointsToSubShapeContactMgr::reserveContactPoints
Result MapPointsToSubShapeContactMgr::reserveContactPoints(int numPoints)
{
    return m_contactMgr->reserveContactPoints(numPoints);
}

// @func 0x008CDC6C hkpMapPointsToSubShapeContactMgr::removeContactPoint
void MapPointsToSubShapeContactMgr::removeContactPoint(ContactPointId id, ConstraintOwner& owner)
{
    m_contactMgr->removeContactPoint(id, owner);
}

// @func 0x008CDCB0 hkpMapPointsToSubShapeContactMgr::processContact
void MapPointsToSubShapeContactMgr::processContact(const void* collidableA, const void* collidableB,
                                                   const ProcessCollisionInput& input, void* collisionData)
{
    m_contactMgr->processContact(collidableA, collidableB, input, collisionData);
}

// @func 0x008CE680 hkpMapPointsToSubShapeContactMgr::removeToi
void MapPointsToSubShapeContactMgr::removeToi(ConstraintOwner& owner, ContactPointProperties& properties)
{
    m_contactMgr->removeToi(owner, properties);
}

// @func 0x008CDCF4 hkpMapPointsToSubShapeContactMgr::cleanup
void MapPointsToSubShapeContactMgr::cleanup() { m_contactMgr->cleanup(); }

} // namespace hk

namespace hk {

// --- hkpShapeCollectionAgent ----------------------------------------------------------

// The child body shares A's motion and has A as its parent; its shape is built in a
// scratch buffer when the container needs one.
// NOTE: the console wraps each query in a "TtShapeCollection" monitor timer.
template <class Fn>
void ShapeCollectionAgent::forEachChild(const CdBody& a, Fn&& fn) const
{
    const ShapeContainer* container = static_cast<const Shape*>(a.m_shape)->getContainer();
    CdBody child{};
    child.m_motion = a.m_motion;
    child.m_parent = &a;
    ShapeBuffer buffer;
    for (const KeyAgentPair& pair : m_agents) {
        child.m_shape = container->getChildShape(pair.key, buffer);
        child.m_shapeKey = pair.key;
        if (!fn(child, *pair.agent))
            break;
    }
}

// Stops at the first child once the collector asks for an early out.
// @func 0x008C5548 hkpShapeCollectionAgent::getPenetrations
void ShapeCollectionAgent::getPenetrations(const CdBody& a, const CdBody& b, const CollisionInput& input,
                                           CdBodyPairCollector& collector)
{
    forEachChild(a, [&](const CdBody& child, CollisionAgent& agent) {
        agent.getPenetrations(child, b, input, collector);
        return !collector.m_earlyOut;
    });
}

// @func 0x008C4B88 hkpShapeCollectionAgent::getClosestPoints
void ShapeCollectionAgent::getClosestPoints(const CdBody& a, const CdBody& b, const CollisionInput& input,
                                            CdPointCollector& collector)
{
    forEachChild(a, [&](const CdBody& child, CollisionAgent& agent) {
        agent.getClosestPoints(child, b, input, collector);
        return true;
    });
}

// @func 0x008C5050 hkpShapeCollectionAgent::linearCast
void ShapeCollectionAgent::linearCast(const CdBody& a, const CdBody& b, const LinearCastCollisionInput& input,
                                      CdPointCollector& collector, CdPointCollector* startCollector)
{
    forEachChild(a, [&](const CdBody& child, CollisionAgent& agent) {
        agent.linearCast(child, b, input, collector, startCollector);
        return true;
    });
}

// @func 0x008C49A8 hkpShapeCollectionAgent::updateShapeCollectionFilter
void ShapeCollectionAgent::updateShapeCollectionFilter(const CdBody& a, const CdBody& b,
                                                       const CollisionInput& input,
                                                       CollisionConstraintOwner& owner)
{
    forEachChild(a, [&](const CdBody& child, CollisionAgent& agent) {
        agent.updateShapeCollectionFilter(child, b, input, owner);
        return true;
    });
}

// @func 0x008C5D78 hkpShapeCollectionAgent::cleanup
void ShapeCollectionAgent::cleanup(CollisionConstraintOwner& owner)
{
    for (KeyAgentPair& pair : m_agents)
        pair.agent->cleanup(owner);
    delete this;
}

// @func 0x008C5F10 hkpShapeCollectionAgent::invalidateTim
void ShapeCollectionAgent::invalidateTim(const CollisionInput& input)
{
    for (KeyAgentPair& pair : m_agents)
        pair.agent->invalidateTim(input);
}

// @func 0x008C5E58 hkpShapeCollectionAgent::warpTime
void ShapeCollectionAgent::warpTime(float oldTime, float newTime, const CollisionInput& input)
{
    for (KeyAgentPair& pair : m_agents)
        pair.agent->warpTime(oldTime, newTime, input);
}

} // namespace hk

namespace hk {

// @func 0x008C1080 hkpSymmetricAgent<hkpShapeCollectionAgent>::getPenetrations
void SymmetricShapeCollectionAgent::getPenetrations(const CdBody& a, const CdBody& b, const CollisionInput& input,
                                                    CdBodyPairCollector& collector)
{
    SymmetricAgentFlipBodyCollector flipped(collector);
    ShapeCollectionAgent::getPenetrations(b, a, input, flipped);
}

// @func 0x008C1134 hkpSymmetricAgent<hkpShapeCollectionAgent>::getClosestPoints
void SymmetricShapeCollectionAgent::getClosestPoints(const CdBody& a, const CdBody& b, const CollisionInput& input,
                                                     CdPointCollector& collector)
{
    SymmetricAgentFlipCollector flipped(collector);
    ShapeCollectionAgent::getClosestPoints(b, a, input, flipped);
}

} // namespace hk

namespace hk::NullAgent3 {

// @func 0x008809AC hkNullAgent3::create
void* create(const void* input, AgentEntry* entry, void* freeMemory)
{
    (void)input;
    entry->streamCommand = 0;
    return freeMemory;
}

// @func 0x008809BC hkNullAgent3::destroy
void destroy(AgentEntry*, void*, void*, void*, void*) {}

// The agent data is left as it is: the next agent's data starts right here.
// @func 0x008809C0 hkNullAgent3::process
void* process(const void* input, AgentEntry* entry, void* agentData)
{
    (void)input;
    (void)entry;
    return agentData;
}

} // namespace hk::NullAgent3

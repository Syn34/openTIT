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
    const auto* shape = static_cast<const TransformShapeView*>(a.shape);
    Transform childTransform;
    childTransform.setMul(*a.transform, shape->transform);

    CdBody child;
    child.shape = shape->childShape;
    child.shapeKey = 0;
    child.transform = &childTransform;
    child.parent = &a;
    m_childAgent->processCollision(child, b, input, output);
}

void TransformAgent::makeChildBody(const CdBody& a, ChildBody& out)
{
    const auto* shape = static_cast<const TransformShapeView*>(a.shape);
    out.transform.setMul(*a.transform, shape->transform);
    out.body.shape = shape->childShape;
    out.body.shapeKey = 0;
    out.body.transform = &out.transform;
    out.body.parent = &a;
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

// @func 0x008D98DC hkpTransformAgent::removePoint
void TransformAgent::removePoint(ContactPointId id) { m_childAgent->removePoint(id); }

// @func 0x008D9920 hkpTransformAgent::commitPotential
void TransformAgent::commitPotential(ContactPointId id) { m_childAgent->commitPotential(id); }

// @func 0x008D9964 hkpTransformAgent::createZombie
void TransformAgent::createZombie(ContactPointId id) { m_childAgent->createZombie(id); }

// @func 0x008D99A8 hkpTransformAgent::updateShapeCollectionFilter
void TransformAgent::updateShapeCollectionFilter(const CdBody& a, const CdBody& b, const CollisionInput& input,
                                                 CollisionConstraintOwner& owner)
{
    m_childAgent->updateShapeCollectionFilter(a, b, input, owner);
}

// @func 0x008D99EC hkpTransformAgent::invalidateTim
void TransformAgent::invalidateTim(const CollisionInput& input) { m_childAgent->invalidateTim(input); }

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

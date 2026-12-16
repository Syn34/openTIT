// See hkPhantomAgent.h.
#include "middleware/havok/hkPhantomAgent.h"

#include "middleware/havok/hkCollidable.h"
#include "middleware/havok/hkTrivialVirtuals.h"

namespace hk {

namespace {
const Collidable& rootOf(const CdBody& body) { return static_cast<const Collidable&>(body.root()); }
std::uint8_t typeOf(const CdBody& body) { return static_cast<const Shape*>(body.m_shape)->m_type; }
PhantomCallbackShape* phantomShapeOf(const CdBody& body)
{
    return const_cast<PhantomCallbackShape*>(static_cast<const PhantomCallbackShape*>(body.m_shape));
}
void phantomGetPenetrations(const CdBody& a, const CdBody& b, const CollisionInput& input,
                            CdBodyPairCollector& collector)
{
    phantomAgentGetPenetrations(a, b, input, collector);
}
void noClosestPoints(const CdBody&, const CdBody&, const CollisionInput&, CdPointCollector&) {}
void noLinearCast(const CdBody&, const CdBody&, const LinearCastCollisionInput&, CdPointCollector&,
                  CdPointCollector*) {}
} // namespace

// @func 0x008D95B0 hkpPhantomAgent::createPhantomAgent
CollisionAgent* PhantomAgent::create(const CdBody& a, const CdBody& b, const CollisionInput& input,
                                     ContactMgr* mgr)
{
    auto* agent = new PhantomAgent();
    agent->m_contactMgr = mgr;
    agent->m_collidableA = &rootOf(a);
    agent->m_collidableB = &rootOf(b);
    agent->m_shapeTypeA = typeOf(a);
    agent->m_shapeTypeB = typeOf(b);
    if (agent->m_shapeTypeA == PhantomCallbackShape::kShapeType) {
        agent->m_phantomShapeA = phantomShapeOf(a);
        agent->m_phantomShapeA->phantomEnterEvent(*agent->m_collidableA, *agent->m_collidableB, input);
    }
    if (agent->m_shapeTypeB == PhantomCallbackShape::kShapeType) {
        agent->m_phantomShapeB = phantomShapeOf(b);
        agent->m_phantomShapeB->phantomEnterEvent(*agent->m_collidableB, *agent->m_collidableA, input);
    }
    return agent;
}

// @func 0x008D9360 hkpPhantomAgent::cleanup
void PhantomAgent::cleanup(CollisionConstraintOwner& owner)
{
    (void)owner;
    if (m_shapeTypeA == PhantomCallbackShape::kShapeType)
        m_phantomShapeA->phantomLeaveEvent(*m_collidableA, *m_collidableB);
    if (m_shapeTypeB == PhantomCallbackShape::kShapeType)
        m_phantomShapeB->phantomLeaveEvent(*m_collidableB, *m_collidableA);
    delete this;
}

// NOTE: the console registers hkpPhantomAgent::staticGetClosestPoints / staticLinearCast
// (0x008D9504 / 0x008D950C, empty) for the other two queries.
// @func 0x008D9510 hkpPhantomAgent::registerAgent
void PhantomAgent::registerAgent(CollisionDispatcher& dispatcher)
{
    CollisionDispatcher::AgentFuncs funcs;
    funcs.create = &create;
    funcs.getPenetrations = &phantomGetPenetrations;
    funcs.getClosestPoints = &noClosestPoints;
    funcs.linearCast = &noLinearCast;
    funcs.isPredictive = true;
    dispatcher.registerCollisionAgent(funcs, PhantomCallbackShape::kShapeType, CollisionDispatcher::kAllShapeTypes);
    dispatcher.registerCollisionAgent(funcs, CollisionDispatcher::kAllShapeTypes, PhantomCallbackShape::kShapeType);
}

} // namespace hk

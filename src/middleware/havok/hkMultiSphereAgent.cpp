// See hkMultiSphereAgent.h.
#include "middleware/havok/hkMultiSphereAgent.h"

#include "middleware/havok/hkForwarders.h"
#include "middleware/havok/hkSphereShape.h"
#include "middleware/havok/hkSweptTransformUtil.h"
#include "middleware/havok/hkSymmetricAgentUtil.h"

namespace hk {

namespace {

const MultiSphereShape& multiSphereOf(const CdBody& body) { return *static_cast<const MultiSphereShape*>(body.m_shape); }
std::uint8_t typeOf(const CdBody& body) { return static_cast<const Shape*>(body.m_shape)->m_type; }

// One sphere of a multi-sphere body as a body of its own: a sphere shape of the sphere's
// radius at A's pose moved to the sphere's centre, under A in the body hierarchy.
// NOTE: the console copies A's whole motion state so the child agents also see its
// swept transform; the port's agents read that from the root body.
struct SphereBody {
    SphereBody(const CdBody& a, const Vector4& sphere) : shape(sphere.w)
    {
        motion = *static_cast<const MotionState*>(a.m_motion);
        motion.transform.translation = transformedPos(bodyTransform(a), sphere);
        motion.transform.translation.w = 0.0f;
        body = CdBody{&shape, kInvalidShapeKey, &motion, &a};
    }
    SphereShape shape;
    MotionState motion;
    CdBody body;
};

template <class Fn>
void forEachSphere(const CdBody& a, Fn&& fn)
{
    const MultiSphereShape& shape = multiSphereOf(a);
    for (int i = 0; i < shape.m_numSpheres; ++i) {
        const SphereBody sphere(a, shape.m_spheres[i]);
        if (!fn(i, sphere.body))
            break;
    }
}

} // namespace

void MultiSphereAgent::createSphereAgents(const CdBody& a, const CdBody& b, const CollisionInput& input)
{
    m_agents.reserve(std::size_t(multiSphereOf(a).m_numSpheres));
    forEachSphere(a, [&](int index, const CdBody& sphere) {
        m_agents.push_back({ShapeKey(index), createChildAgent(sphere, b, input, static_cast<ContactMgr*>(m_contactMgr))});
        return true;
    });
}

// @func 0x008D3144 hkpMultiSphereAgent::createAgent
CollisionAgent* MultiSphereAgent::create(const CdBody& a, const CdBody& b, const CollisionInput& input,
                                         ContactMgr* mgr)
{
    auto* agent = new MultiSphereAgent();
    agent->m_contactMgr = mgr;
    agent->createSphereAgents(a, b, input);
    return agent;
}

// @func 0x008D5718 hkpSymmetricAgent<hkpMultiSphereAgent>::createAgent
CollisionAgent* SymmetricMultiSphereAgent::create(const CdBody& a, const CdBody& b, const CollisionInput& input,
                                                  ContactMgr* mgr)
{
    auto* agent = new SymmetricMultiSphereAgent();
    agent->m_contactMgr = mgr;
    agent->createSphereAgents(b, a, input);
    return agent;
}

// @func 0x008D3CF0 hkpMultiSphereAgent::processCollision
void MultiSphereAgent::processCollision(const CdBody& a, const CdBody& b, const ProcessCollisionInput& input,
                                        ProcessCollisionOutput& output)
{
    const MultiSphereShape& shape = multiSphereOf(a);
    for (const KeyAgentPair& pair : m_agents) {
        const SphereBody sphere(a, shape.m_spheres[pair.key]);
        pair.agent->processCollision(sphere.body, b, input, output);
    }
}

// @func 0x008D3F18 hkpMultiSphereAgent::getPenetrations
void MultiSphereAgent::getPenetrations(const CdBody& a, const CdBody& b, const CollisionInput& input,
                                       CdBodyPairCollector& collector)
{
    const MultiSphereShape& shape = multiSphereOf(a);
    for (const KeyAgentPair& pair : m_agents) {
        const SphereBody sphere(a, shape.m_spheres[pair.key]);
        pair.agent->getPenetrations(sphere.body, b, input, collector);
        if (collector.m_earlyOut)
            break;
    }
}

// @func 0x008D3B10 hkpMultiSphereAgent::getClosestPoints
void MultiSphereAgent::getClosestPoints(const CdBody& a, const CdBody& b, const CollisionInput& input,
                                        CdPointCollector& collector)
{
    const MultiSphereShape& shape = multiSphereOf(a);
    for (const KeyAgentPair& pair : m_agents) {
        const SphereBody sphere(a, shape.m_spheres[pair.key]);
        pair.agent->getClosestPoints(sphere.body, b, input, collector);
    }
}

// @func 0x008D3700 hkpMultiSphereAgent::linearCast
void MultiSphereAgent::linearCast(const CdBody& a, const CdBody& b, const LinearCastCollisionInput& input,
                                  CdPointCollector& collector, CdPointCollector* startCollector)
{
    const MultiSphereShape& shape = multiSphereOf(a);
    for (const KeyAgentPair& pair : m_agents) {
        const SphereBody sphere(a, shape.m_spheres[pair.key]);
        pair.agent->linearCast(sphere.body, b, input, collector, startCollector);
    }
}

// @func 0x008D34CC hkpMultiSphereAgent::staticGetPenetrations
void MultiSphereAgent::staticGetPenetrations(const CdBody& a, const CdBody& b, const CollisionInput& input,
                                             CdBodyPairCollector& collector)
{
    forEachSphere(a, [&](int, const CdBody& sphere) {
        input.m_dispatcher->funcsFor(typeOf(sphere), typeOf(b)).getPenetrations(sphere, b, input, collector);
        return !collector.m_earlyOut;
    });
}

// @func 0x008D38F0 hkpMultiSphereAgent::staticGetClosestPoints
void MultiSphereAgent::staticGetClosestPoints(const CdBody& a, const CdBody& b, const CollisionInput& input,
                                              CdPointCollector& collector)
{
    forEachSphere(a, [&](int, const CdBody& sphere) {
        input.m_dispatcher->funcsFor(typeOf(sphere), typeOf(b)).getClosestPoints(sphere, b, input, collector);
        return true;
    });
}

// @func 0x008D4110 hkpMultiSphereAgent::staticLinearCast
void MultiSphereAgent::staticLinearCast(const CdBody& a, const CdBody& b, const LinearCastCollisionInput& input,
                                        CdPointCollector& collector, CdPointCollector* startCollector)
{
    forEachSphere(a, [&](int, const CdBody& sphere) {
        input.m_dispatcher->funcsFor(typeOf(sphere), typeOf(b)).linearCast(sphere, b, input, collector, startCollector);
        return true;
    });
}

// --- the multi-sphere as body B -------------------------------------------------------

// @func 0x008D51B8 hkpSymmetricAgent<hkpMultiSphereAgent>::processCollision
void SymmetricMultiSphereAgent::processCollision(const CdBody& a, const CdBody& b, const ProcessCollisionInput& input,
                                                 ProcessCollisionOutput& output)
{
    MultiSphereAgent::processCollision(b, a, input, output);
}

// @func 0x008D5510 hkpSymmetricAgent<hkpMultiSphereAgent>::getPenetrations
void SymmetricMultiSphereAgent::getPenetrations(const CdBody& a, const CdBody& b, const CollisionInput& input,
                                                CdBodyPairCollector& collector)
{
    SymmetricAgentFlipBodyCollector flipped(collector);
    MultiSphereAgent::getPenetrations(b, a, input, flipped);
}

// @func 0x008D4D78 hkpSymmetricAgent<hkpMultiSphereAgent>::getClosestPoints
void SymmetricMultiSphereAgent::getClosestPoints(const CdBody& a, const CdBody& b, const CollisionInput& input,
                                                 CdPointCollector& collector)
{
    SymmetricAgentFlipCollector flipped(collector);
    MultiSphereAgent::getClosestPoints(b, a, input, flipped);
}

// @func 0x008D4770 hkpSymmetricAgent<hkpMultiSphereAgent>::linearCast
void SymmetricMultiSphereAgent::linearCast(const CdBody& a, const CdBody& b, const LinearCastCollisionInput& input,
                                           CdPointCollector& collector, CdPointCollector* startCollector)
{
    castWithBodiesSwapped(input, collector, startCollector,
                          [&](const LinearCastCollisionInput& reversed, CdPointCollector& cast, CdPointCollector* start) {
                              MultiSphereAgent::linearCast(b, a, reversed, cast, start);
                          });
}

// @func 0x008D4F70 hkpSymmetricAgent<hkpMultiSphereAgent>::staticGetPenetrations
void SymmetricMultiSphereAgent::staticGetPenetrations(const CdBody& a, const CdBody& b, const CollisionInput& input,
                                                      CdBodyPairCollector& collector)
{
    SymmetricAgentFlipBodyCollector flipped(collector);
    MultiSphereAgent::staticGetPenetrations(b, a, input, flipped);
}

// @func 0x008D4B40 hkpSymmetricAgent<hkpMultiSphereAgent>::staticGetClosestPoints
void SymmetricMultiSphereAgent::staticGetClosestPoints(const CdBody& a, const CdBody& b, const CollisionInput& input,
                                                       CdPointCollector& collector)
{
    SymmetricAgentFlipCollector flipped(collector);
    MultiSphereAgent::staticGetClosestPoints(b, a, input, flipped);
}

// @func 0x008D4348 hkpSymmetricAgent<hkpMultiSphereAgent>::staticLinearCast
void SymmetricMultiSphereAgent::staticLinearCast(const CdBody& a, const CdBody& b, const LinearCastCollisionInput& input,
                                                 CdPointCollector& collector, CdPointCollector* startCollector)
{
    castWithBodiesSwapped(input, collector, startCollector,
                          [&](const LinearCastCollisionInput& reversed, CdPointCollector& cast, CdPointCollector* start) {
                              MultiSphereAgent::staticLinearCast(b, a, reversed, cast, start);
                          });
}

// @func 0x008D2B90 hkpMultiSphereAgent::registerAgent
void MultiSphereAgent::registerAgent(CollisionDispatcher& dispatcher)
{
    CollisionDispatcher::AgentFuncs flipped;
    flipped.create = &SymmetricMultiSphereAgent::create;
    flipped.getPenetrations = &SymmetricMultiSphereAgent::staticGetPenetrations;
    flipped.getClosestPoints = &SymmetricMultiSphereAgent::staticGetClosestPoints;
    flipped.linearCast = &SymmetricMultiSphereAgent::staticLinearCast;
    flipped.isFlipped = true;
    flipped.isPredictive = true;
    dispatcher.registerCollisionAgent(flipped, CollisionDispatcher::kAllShapeTypes, kShapeType);

    CollisionDispatcher::AgentFuncs direct;
    direct.create = &MultiSphereAgent::create;
    direct.getPenetrations = &MultiSphereAgent::staticGetPenetrations;
    direct.getClosestPoints = &MultiSphereAgent::staticGetClosestPoints;
    direct.linearCast = &MultiSphereAgent::staticLinearCast;
    direct.isPredictive = true;
    dispatcher.registerCollisionAgent(direct, kShapeType, CollisionDispatcher::kAllShapeTypes);
}

} // namespace hk

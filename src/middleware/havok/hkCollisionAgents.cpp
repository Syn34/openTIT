// Child-forwarding collision agents and contact managers; see hkCollisionAgents.h.
#include "middleware/havok/hkCollisionAgents.h"

#include <algorithm>
#include "middleware/havok/hkConvexListShape.h"
#include "middleware/havok/hkGsk.h"
#include "middleware/havok/hkPairCollisionFilter.h"
#include "middleware/havok/hkShapeFinish.h"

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
// NOTE: the console wraps the step in a "TtTransform" monitor timer.
// @func 0x008DB0A4 hkpTransformAgent::processCollision
void TransformAgent::processCollision(const CdBody& a, const CdBody& b, const ProcessCollisionInput& input,
                                      ProcessCollisionOutput& output)
{
    ChildBody child;
    makeChildBody(a, child);
    m_childAgent->processCollision(child.body, b, input, output);
}

// @func 0x008D9A30 hkpTransformAgent::updateShapeCollectionFilter
void TransformAgent::updateShapeCollectionFilter(const CdBody& a, const CdBody& b, const CollisionInput& input,
                                                 CollisionConstraintOwner& owner)
{
    ChildBody child;
    makeChildBody(a, child);
    m_childAgent->updateShapeCollectionFilter(child.body, b, input, owner);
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
// @func 0x008DB3B8 hkpSymmetricAgent<hkpTransformAgent>::processCollision
void SymmetricTransformAgent::processCollision(const CdBody& a, const CdBody& b, const ProcessCollisionInput& input,
                                               ProcessCollisionOutput& output)
{
    ChildBody child;
    makeChildBody(b, child);
    childAgent().processCollision(child.body, a, input, output);
}

// @func 0x008DAA88 hkpSymmetricAgent<hkpTransformAgent>::updateShapeCollectionFilter
void SymmetricTransformAgent::updateShapeCollectionFilter(const CdBody& a, const CdBody& b,
                                                          const CollisionInput& input,
                                                          CollisionConstraintOwner& owner)
{
    ChildBody child;
    makeChildBody(b, child);
    childAgent().updateShapeCollectionFilter(child.body, a, input, owner);
}

// The agent's own cast: B's child cast along the reversed path against A through the
// child agent, the points turned back round.
// @func 0x008DADFC hkpSymmetricAgent<hkpTransformAgent>::linearCast
void SymmetricTransformAgent::linearCast(const CdBody& a, const CdBody& b, const LinearCastCollisionInput& input,
                                         CdPointCollector& collector, CdPointCollector* startCollector)
{
    ChildBody child;
    makeChildBody(b, child);
    LinearCastCollisionInput reversed = input;
    reversed.m_path = Vector4{} - input.m_path;
    SymmetricAgentFlipCastCollector flippedCast(input.m_path, collector);
    if (startCollector) {
        SymmetricAgentFlipCollector flippedStart(*startCollector);
        childAgent().linearCast(child.body, a, reversed, flippedCast, &flippedStart);
    } else {
        childAgent().linearCast(child.body, a, reversed, flippedCast, nullptr);
    }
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

namespace {
std::uint8_t shapeTypeOf(const CdBody& body) { return static_cast<const Shape*>(body.m_shape)->m_type; }
} // namespace

// @func 0x008DA29C hkpTransformAgent::registerAgent
void TransformAgent::registerAgent(CollisionDispatcher& dispatcher)
{
    const int transform = static_cast<int>(ShapeType::Transform);
    CollisionDispatcher::AgentFuncs flipped;
    flipped.create = &SymmetricTransformAgent::create;
    flipped.getPenetrations = &SymmetricTransformAgent::staticGetPenetrations;
    flipped.getClosestPoints = &SymmetricTransformAgent::staticGetClosestPoints;
    flipped.linearCast = &SymmetricTransformAgent::staticLinearCast;
    flipped.isFlipped = true;
    flipped.isPredictive = true;
    dispatcher.registerCollisionAgent(flipped, CollisionDispatcher::kAllShapeTypes, transform);

    CollisionDispatcher::AgentFuncs direct;
    direct.create = &TransformAgent::create;
    direct.getPenetrations = &TransformAgent::staticGetPenetrations;
    direct.getClosestPoints = &TransformAgent::staticGetClosestPoints;
    direct.linearCast = &TransformAgent::staticLinearCast;
    direct.isPredictive = true;
    dispatcher.registerCollisionAgent(direct, transform, CollisionDispatcher::kAllShapeTypes);
}

// @func 0x008DA0B4 hkpTransformAgent::createTransformAgent
CollisionAgent* TransformAgent::create(const CdBody& a, const CdBody& b, const CollisionInput& input,
                                       ContactMgr* mgr)
{
    auto* agent = new TransformAgent();
    agent->m_contactMgr = mgr;
    ChildBody child;
    makeChildBody(a, child);
    agent->m_childAgent = input.m_dispatcher->getCreateFunc(shapeTypeOf(child.body), shapeTypeOf(b),
                                                            input.m_createPredictiveAgents)(child.body, b, input, mgr);
    return agent;
}

// @func 0x008D9B08 hkpTransformAgent::staticGetPenetrations
void TransformAgent::staticGetPenetrations(const CdBody& a, const CdBody& b, const CollisionInput& input,
                                           CdBodyPairCollector& collector)
{
    ChildBody child;
    makeChildBody(a, child);
    input.m_dispatcher->funcsFor(shapeTypeOf(child.body), shapeTypeOf(b)).getPenetrations(child.body, b, input, collector);
}

// @func 0x008D9CE4 hkpTransformAgent::staticGetClosestPoints
void TransformAgent::staticGetClosestPoints(const CdBody& a, const CdBody& b, const CollisionInput& input,
                                            CdPointCollector& collector)
{
    ChildBody child;
    makeChildBody(a, child);
    input.m_dispatcher->funcsFor(shapeTypeOf(child.body), shapeTypeOf(b)).getClosestPoints(child.body, b, input, collector);
}

// @func 0x008D9EC0 hkpTransformAgent::staticLinearCast
void TransformAgent::staticLinearCast(const CdBody& a, const CdBody& b, const LinearCastCollisionInput& input,
                                      CdPointCollector& collector, CdPointCollector* startCollector)
{
    ChildBody child;
    makeChildBody(a, child);
    input.m_dispatcher->funcsFor(shapeTypeOf(child.body), shapeTypeOf(b))
        .linearCast(child.body, b, input, collector, startCollector);
}

// @func 0x008DA360 hkpTransformAgent::createTransformAgent (symmetric)
CollisionAgent* SymmetricTransformAgent::create(const CdBody& a, const CdBody& b, const CollisionInput& input,
                                                ContactMgr* mgr)
{
    auto* agent = new SymmetricTransformAgent();
    agent->m_contactMgr = mgr;
    ChildBody child;
    makeChildBody(b, child);
    agent->setChildAgent(input.m_dispatcher->getCreateFunc(shapeTypeOf(child.body), shapeTypeOf(a),
                                                           input.m_createPredictiveAgents)(child.body, a, input, mgr));
    return agent;
}

// @func 0x008DA7A8 hkpSymmetricAgent<hkpTransformAgent>::staticGetPenetrations
void SymmetricTransformAgent::staticGetPenetrations(const CdBody& a, const CdBody& b, const CollisionInput& input,
                                                    CdBodyPairCollector& collector)
{
    SymmetricAgentFlipBodyCollector flipped(collector);
    TransformAgent::staticGetPenetrations(b, a, input, flipped);
}

// @func 0x008DA698 hkpSymmetricAgent<hkpTransformAgent>::staticGetClosestPoints
void SymmetricTransformAgent::staticGetClosestPoints(const CdBody& a, const CdBody& b, const CollisionInput& input,
                                                     CdPointCollector& collector)
{
    SymmetricAgentFlipCollector flipped(collector);
    TransformAgent::staticGetClosestPoints(b, a, input, flipped);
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

namespace {
std::uint8_t typeOf(const CdBody& body) { return static_cast<const Shape*>(body.m_shape)->m_type; }

// hkpFlagCdBodyPairCollector: only remembers that some pair was reported.
class FlagCdBodyPairCollector : public CdBodyPairCollector {
public:
    void addCdBodyPair(const CdBody&, const CdBody&) override
    {
        m_hasHit = true;
        m_earlyOut = true;
    }
    bool m_hasHit = false;
};

// hkpSimpleClosestContactCollector as the bv cast uses it: was anything hit at all.
class AnyHitCdPointCollector : public CdPointCollector {
public:
    void addCdPoint(const CdPoint&) override { m_hasHit = true; }
    bool m_hasHit = false;
};
} // namespace

CdBody BvAgent::boundingVolumeBody(const CdBody& a)
{
    return CdBody{static_cast<const BvShape*>(a.m_shape)->m_boundingVolumeShape, kInvalidShapeKey, a.m_motion, &a};
}

CdBody BvAgent::childBody(const CdBody& a)
{
    return CdBody{static_cast<const BvShape*>(a.m_shape)->m_childShape, 0, a.m_motion, &a};
}

bool BvAgent::boundingVolumeOverlaps(const CdBody& a, const CdBody& b, const CollisionInput& input) const
{
    FlagCdBodyPairCollector checker;
    m_boundingVolumeAgent->getPenetrations(boundingVolumeBody(a), b, input, checker);
    return checker.m_hasHit;
}

CollisionAgent& BvAgent::ensureChildAgent(const CdBody& child, const CdBody& b, const CollisionInput& input)
{
    if (!m_childAgent) {
        const CollisionDispatcher::CreateFunc create =
            input.m_dispatcher->getCreateFunc(typeOf(child), typeOf(b), input.m_createPredictiveAgents);
        m_childAgent = create(child, b, input, static_cast<ContactMgr*>(m_contactMgr));
    }
    return *m_childAgent;
}

// @func 0x008D6E54 hkpBvAgent::getPenetrations
void BvAgent::getPenetrations(const CdBody& a, const CdBody& b, const CollisionInput& input,
                              CdBodyPairCollector& collector)
{
    if (!boundingVolumeOverlaps(a, b, input))
        return;
    const CdBody child = childBody(a);
    ensureChildAgent(child, b, input).getPenetrations(child, b, input, collector);
}

// @func 0x008D75F0 hkpBvAgent::getClosestPoints
void BvAgent::getClosestPoints(const CdBody& a, const CdBody& b, const CollisionInput& input,
                               CdPointCollector& collector)
{
    if (!boundingVolumeOverlaps(a, b, input))
        return;
    const CdBody child = childBody(a);
    ensureChildAgent(child, b, input).getClosestPoints(child, b, input, collector);
}

// The bounding volume is cast first; the child only when the volume is hit at all.
// @func 0x008D6550 hkpBvAgent::linearCast
void BvAgent::linearCast(const CdBody& a, const CdBody& b, const LinearCastCollisionInput& input,
                         CdPointCollector& collector, CdPointCollector* startCollector)
{
    AnyHitCdPointCollector checker;
    m_boundingVolumeAgent->linearCast(boundingVolumeBody(a), b, input, checker, &checker);
    if (!checker.m_hasHit)
        return;
    const CdBody child = childBody(a);
    ensureChildAgent(child, b, input).linearCast(child, b, input, collector, startCollector);
}

// @func 0x008D5F8C hkpBvAgent::processCollision
void BvAgent::processCollision(const CdBody& a, const CdBody& b, const ProcessCollisionInput& input,
                               ProcessCollisionOutput& output)
{
    if (boundingVolumeOverlaps(a, b, input)) {
        const CdBody child = childBody(a);
        ensureChildAgent(child, b, input).processCollision(child, b, input, output);
    } else if (m_childAgent) {
        m_childAgent->cleanup(*output.constraintOwner);
        m_childAgent = nullptr;
    }
}

// @func 0x008D5DC4 hkpBvAgent::updateShapeCollectionFilter
void BvAgent::updateShapeCollectionFilter(const CdBody& a, const CdBody& b, const CollisionInput& input,
                                          CollisionConstraintOwner& owner)
{
    m_boundingVolumeAgent->updateShapeCollectionFilter(boundingVolumeBody(a), b, input, owner);
    if (m_childAgent)
        m_childAgent->updateShapeCollectionFilter(childBody(a), b, input, owner);
}

// @func 0x008D5EC8 hkpBvAgent::registerAgent
void BvAgent::registerAgent(CollisionDispatcher& dispatcher)
{
    const int bv = static_cast<int>(ShapeType::Bv);
    CollisionDispatcher::AgentFuncs flipped;
    flipped.create = &SymmetricBvAgent::create;
    flipped.getPenetrations = &SymmetricBvAgent::staticGetPenetrations;
    flipped.getClosestPoints = &SymmetricBvAgent::staticGetClosestPoints;
    flipped.linearCast = &SymmetricBvAgent::staticLinearCast;
    flipped.isFlipped = true;
    flipped.isPredictive = true;
    dispatcher.registerCollisionAgent(flipped, CollisionDispatcher::kAllShapeTypes, bv);

    CollisionDispatcher::AgentFuncs direct;
    direct.create = &BvAgent::create;
    direct.getPenetrations = &BvAgent::staticGetPenetrations;
    direct.getClosestPoints = &BvAgent::staticGetClosestPoints;
    direct.linearCast = &BvAgent::staticLinearCast;
    direct.isPredictive = true;
    dispatcher.registerCollisionAgent(direct, bv, CollisionDispatcher::kAllShapeTypes);
}

// @func 0x008D6A04 hkpBvAgent::createShapeBvAgent
CollisionAgent* BvAgent::create(const CdBody& a, const CdBody& b, const CollisionInput& input, ContactMgr* mgr)
{
    auto* agent = new BvAgent();
    agent->m_contactMgr = mgr;
    const CdBody volume = boundingVolumeBody(a);
    agent->m_boundingVolumeAgent =
        input.m_dispatcher->getCreateFunc(typeOf(volume), typeOf(b), input.m_createPredictiveAgents)(volume, b, input, mgr);
    return agent;
}

// @func 0x008D7390 hkpBvAgent::staticGetPenetrations
void BvAgent::staticGetPenetrations(const CdBody& a, const CdBody& b, const CollisionInput& input,
                                    CdBodyPairCollector& collector)
{
    const CdBody volume = boundingVolumeBody(a);
    FlagCdBodyPairCollector checker;
    input.m_dispatcher->funcsFor(typeOf(volume), typeOf(b)).getPenetrations(volume, b, input, checker);
    if (!checker.m_hasHit)
        return;
    const CdBody child = childBody(a);
    input.m_dispatcher->funcsFor(typeOf(child), typeOf(b)).getPenetrations(child, b, input, collector);
}

// @func 0x008D7130 hkpBvAgent::staticGetClosestPoints
void BvAgent::staticGetClosestPoints(const CdBody& a, const CdBody& b, const CollisionInput& input,
                                     CdPointCollector& collector)
{
    const CdBody volume = boundingVolumeBody(a);
    FlagCdBodyPairCollector checker;
    input.m_dispatcher->funcsFor(typeOf(volume), typeOf(b)).getPenetrations(volume, b, input, checker);
    if (!checker.m_hasHit)
        return;
    const CdBody child = childBody(a);
    input.m_dispatcher->funcsFor(typeOf(child), typeOf(b)).getClosestPoints(child, b, input, collector);
}

// @func 0x008D62C0 hkpBvAgent::staticLinearCast
void BvAgent::staticLinearCast(const CdBody& a, const CdBody& b, const LinearCastCollisionInput& input,
                               CdPointCollector& collector, CdPointCollector* startCollector)
{
    const CdBody volume = boundingVolumeBody(a);
    AnyHitCdPointCollector checker;
    input.m_dispatcher->funcsFor(typeOf(volume), typeOf(b)).linearCast(volume, b, input, checker, &checker);
    if (!checker.m_hasHit)
        return;
    const CdBody child = childBody(a);
    input.m_dispatcher->funcsFor(typeOf(child), typeOf(b)).linearCast(child, b, input, collector, startCollector);
}

// --- hkpSymmetricAgent<hkpBvAgent> -------------------------------------------------------

namespace {
// Casting A along the path against B is casting B along the reversed path against A.
template <class Cast>
void castFlipped(const LinearCastCollisionInput& input, CdPointCollector& collector,
                 CdPointCollector* startCollector, Cast&& cast)
{
    LinearCastCollisionInput reversed = input;
    reversed.m_path = Vector4{} - input.m_path;
    SymmetricAgentFlipCastCollector flippedCast(input.m_path, collector);
    if (startCollector) {
        SymmetricAgentFlipCollector flippedStart(*startCollector);
        cast(reversed, flippedCast, &flippedStart);
    } else {
        cast(reversed, flippedCast, nullptr);
    }
}
} // namespace

// @func 0x008D7DC4 hkpSymmetricAgent<hkpBvAgent>::getPenetrations
void SymmetricBvAgent::getPenetrations(const CdBody& a, const CdBody& b, const CollisionInput& input,
                                       CdBodyPairCollector& collector)
{
    SymmetricAgentFlipBodyCollector flipped(collector);
    BvAgent::getPenetrations(b, a, input, flipped);
}

// @func 0x008D80B8 hkpSymmetricAgent<hkpBvAgent>::getClosestPoints
void SymmetricBvAgent::getClosestPoints(const CdBody& a, const CdBody& b, const CollisionInput& input,
                                        CdPointCollector& collector)
{
    SymmetricAgentFlipCollector flipped(collector);
    BvAgent::getClosestPoints(b, a, input, flipped);
}

// @func 0x008D8D5C hkpSymmetricAgent<hkpBvAgent>::linearCast
void SymmetricBvAgent::linearCast(const CdBody& a, const CdBody& b, const LinearCastCollisionInput& input,
                                  CdPointCollector& collector, CdPointCollector* startCollector)
{
    castFlipped(input, collector, startCollector,
                [&](const LinearCastCollisionInput& reversed, CdPointCollector& cast, CdPointCollector* start) {
                    BvAgent::linearCast(b, a, reversed, cast, start);
                });
}

// @func 0x008D83B8 hkpSymmetricAgent<hkpBvAgent>::processCollision
void SymmetricBvAgent::processCollision(const CdBody& a, const CdBody& b, const ProcessCollisionInput& input,
                                        ProcessCollisionOutput& output)
{
    BvAgent::processCollision(b, a, input, output);
}

// @func 0x008D6D4C hkpSymmetricAgent<hkpBvAgent>::updateShapeCollectionFilter
void SymmetricBvAgent::updateShapeCollectionFilter(const CdBody& a, const CdBody& b, const CollisionInput& input,
                                                   CollisionConstraintOwner& owner)
{
    BvAgent::updateShapeCollectionFilter(b, a, input, owner);
}

// The bv shape is body B: its bounding-volume agent is made for (volume, A).
// @func 0x008D684C hkpBvAgent::createBvShapeAgent (symmetric)
CollisionAgent* SymmetricBvAgent::create(const CdBody& a, const CdBody& b, const CollisionInput& input,
                                         ContactMgr* mgr)
{
    auto* agent = new SymmetricBvAgent();
    agent->m_contactMgr = mgr;
    const CdBody volume = boundingVolumeBody(b);
    agent->m_boundingVolumeAgent =
        input.m_dispatcher->getCreateFunc(typeOf(volume), typeOf(a), input.m_createPredictiveAgents)(volume, a, input, mgr);
    return agent;
}

// @func 0x008D7B4C hkpSymmetricAgent<hkpBvAgent>::staticGetPenetrations
void SymmetricBvAgent::staticGetPenetrations(const CdBody& a, const CdBody& b, const CollisionInput& input,
                                             CdBodyPairCollector& collector)
{
    SymmetricAgentFlipBodyCollector flipped(collector);
    BvAgent::staticGetPenetrations(b, a, input, flipped);
}

// @func 0x008D78CC hkpSymmetricAgent<hkpBvAgent>::staticGetClosestPoints
void SymmetricBvAgent::staticGetClosestPoints(const CdBody& a, const CdBody& b, const CollisionInput& input,
                                              CdPointCollector& collector)
{
    SymmetricAgentFlipCollector flipped(collector);
    BvAgent::staticGetClosestPoints(b, a, input, flipped);
}

// @func 0x008D8830 hkpSymmetricAgent<hkpBvAgent>::staticLinearCast
void SymmetricBvAgent::staticLinearCast(const CdBody& a, const CdBody& b, const LinearCastCollisionInput& input,
                                        CdPointCollector& collector, CdPointCollector* startCollector)
{
    castFlipped(input, collector, startCollector,
                [&](const LinearCastCollisionInput& reversed, CdPointCollector& cast, CdPointCollector* start) {
                    BvAgent::staticLinearCast(b, a, reversed, cast, start);
                });
}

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

namespace {

// A convex-list body as the child its part of the GSK feature lies on: list vertex ids
// carry the child index in their high byte. False when the vertices span several children.
bool mapToSubShape(const CdBody& body, const std::uint16_t* vertexIds, int numIds, CdBody& childOut)
{
    const auto* shape = static_cast<const Shape*>(body.m_shape);
    if (shape->m_type != std::uint8_t(ShapeType::ConvexList)) {
        childOut = body;
        return true;
    }
    const int child = vertexIds[0] >> 8;
    for (int i = 1; i < numIds; ++i)
        if ((vertexIds[i] >> 8) != child)
            return false;
    const auto& list = *static_cast<const ConvexListShape*>(shape);
    childOut.m_shape = static_cast<const Shape*>(list.m_childShapes[child]);
    childOut.m_shapeKey = std::uint32_t(child);
    childOut.m_motion = body.m_motion;
    childOut.m_parent = &body;
    return true;
}

bool mapBothToSubShapes(const CdBody& a, const CdBody& b, const void* gskCache, CdBody& childA, CdBody& childB)
{
    const auto& feature = *static_cast<const GskFeatureCache*>(gskCache);
    return mapToSubShape(a, feature.vertices, feature.dimA, childA) &&
           mapToSubShape(b, feature.vertices + feature.dimA, feature.dimB, childB);
}

} // namespace

// @func 0x008CE18C hkpMapPointsToSubShapeContactMgr::addContactPoint
ContactPointId MapPointsToSubShapeContactMgr::addContactPoint(const CdBody& a, const CdBody& b,
                                                              const ProcessCollisionInput& input,
                                                              ProcessCollisionOutput& output, const void* gskCache,
                                                              ContactPoint& point)
{
    CdBody childA, childB;
    if (!mapBothToSubShapes(a, b, gskCache, childA, childB)) {
        m_invalidPointHit = true;
        return ContactPointId(0xFFFF);
    }
    return m_contactMgr->addContactPoint(childA, childB, input, output, gskCache, point);
}

// @func 0x008CDED4 hkpMapPointsToSubShapeContactMgr::addToi
Result MapPointsToSubShapeContactMgr::addToi(const CdBody& a, const CdBody& b, const ProcessCollisionInput& input,
                                             ProcessCollisionOutput& output, float toi, ContactPoint& point,
                                             const void* gskCache, float& projectedVelocity,
                                             ToiContactPointProperties& propertiesOut)
{
    CdBody childA, childB;
    if (!mapBothToSubShapes(a, b, gskCache, childA, childB)) {
        m_invalidPointHit = true;
        return 1;
    }
    return m_contactMgr->addToi(childA, childB, input, output, toi, point, gskCache, projectedVelocity,
                                propertiesOut);
}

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

namespace {
// Runs `fn(child)` for each child key of A's container that the filter lets collide
// with B (stopping when it returns false).
template <class Fn>
void forEachFilteredChild(const CdBody& a, const CdBody& b, const CollisionInput& input, Fn&& fn)
{
    const ShapeContainer* container = static_cast<const Shape*>(a.m_shape)->getContainer();
    ShapeBuffer buffer;
    for (ShapeKey key = container->getFirstKey(); key != kInvalidShapeKey; key = container->getNextKey(key)) {
        if (input.m_filter && !input.m_filter->isCollisionEnabled(input, b, a, *container, key))
            continue;
        const CdBody child{container->getChildShape(key, buffer), key, a.m_motion, &a};
        if (!fn(child))
            break;
    }
}
std::uint8_t childType(const CdBody& body) { return static_cast<const Shape*>(body.m_shape)->m_type; }
} // namespace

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


// @func 0x008C5740 hkpShapeCollectionAgent::staticGetPenetrations
void ShapeCollectionAgent::staticGetPenetrations(const CdBody& a, const CdBody& b, const CollisionInput& input,
                                                 CdBodyPairCollector& collector)
{
    forEachFilteredChild(a, b, input, [&](const CdBody& child) {
        input.m_dispatcher->funcsFor(childType(child), childType(b)).getPenetrations(child, b, input, collector);
        return !collector.m_earlyOut;
    });
}

// @func 0x008C4D68 hkpShapeCollectionAgent::staticGetClosestPoints
void ShapeCollectionAgent::staticGetClosestPoints(const CdBody& a, const CdBody& b, const CollisionInput& input,
                                                  CdPointCollector& collector)
{
    forEachFilteredChild(a, b, input, [&](const CdBody& child) {
        input.m_dispatcher->funcsFor(childType(child), childType(b)).getClosestPoints(child, b, input, collector);
        return true;
    });
}

// @func 0x008C5248 hkpShapeCollectionAgent::staticLinearCast
void ShapeCollectionAgent::staticLinearCast(const CdBody& a, const CdBody& b, const LinearCastCollisionInput& input,
                                            CdPointCollector& collector, CdPointCollector* startCollector)
{
    forEachFilteredChild(a, b, input, [&](const CdBody& child) {
        input.m_dispatcher->funcsFor(childType(child), childType(b))
            .linearCast(child, b, input, collector, startCollector);
        return true;
    });
}


// @func 0x008C49A8 hkpShapeCollectionAgent::processCollision
void ShapeCollectionAgent::processCollision(const CdBody& a, const CdBody& b, const ProcessCollisionInput& input,
                                            ProcessCollisionOutput& output)
{
    forEachChild(a, [&](const CdBody& child, CollisionAgent& agent) {
        agent.processCollision(child, b, input, output);
        return true;
    });
}

CollisionAgent* ShapeCollectionAgent::createChildAgent(const CdBody& child, const CdBody& b,
                                                       const CollisionInput& input, ContactMgr* mgr)
{
    const auto create = input.m_dispatcher->getCreateFunc(childType(child), childType(b), input.m_createPredictiveAgents);
    return create(child, b, input, mgr);
}

// The constructors' work: hkpSymmetricAgent<hkpShapeCollectionAgent>'s runs it with the
// bodies swapped (collection as B).
// @func 0x008C6490 hkpShapeCollectionAgent::hkpShapeCollectionAgent
// @func 0x008C5A10 hkpSymmetricAgent<hkpShapeCollectionAgent>::hkpSymmetricAgent
void ShapeCollectionAgent::createChildAgents(const CdBody& a, const CdBody& b, const CollisionInput& input)
{
    const ShapeContainer* container = static_cast<const Shape*>(a.m_shape)->getContainer();
    m_agents.reserve(std::size_t(container->getNumChildShapes()));
    forEachFilteredChild(a, b, input, [&](const CdBody& child) {
        m_agents.push_back({child.m_shapeKey, createChildAgent(child, b, input, static_cast<ContactMgr*>(m_contactMgr))});
        return true;
    });
}

// @func 0x008C6D74 hkpShapeCollectionAgent::createListAAgent
CollisionAgent* ShapeCollectionAgent::create(const CdBody& a, const CdBody& b, const CollisionInput& input,
                                             ContactMgr* mgr)
{
    auto* agent = new ShapeCollectionAgent();
    agent->m_contactMgr = mgr;
    agent->createChildAgents(a, b, input);
    return agent;
}

// @func 0x008C699C hkpSymmetricAgent<hkpShapeCollectionAgent>::createListBAgent
CollisionAgent* SymmetricShapeCollectionAgent::create(const CdBody& a, const CdBody& b, const CollisionInput& input,
                                                      ContactMgr* mgr)
{
    auto* agent = new SymmetricShapeCollectionAgent();
    agent->m_contactMgr = mgr;
    agent->createChildAgents(b, a, input);
    return agent;
}

// @func 0x008C60A0 hkpShapeCollectionAgent::updateShapeCollectionFilter
void ShapeCollectionAgent::updateShapeCollectionFilter(const CdBody& a, const CdBody& b,
                                                       const CollisionInput& input,
                                                       CollisionConstraintOwner& owner)
{
    const ShapeContainer* container = static_cast<const Shape*>(a.m_shape)->getContainer();
    ShapeBuffer buffer;
    for (ShapeKey key = container->getFirstKey(); key != kInvalidShapeKey; key = container->getNextKey(key)) {
        auto it = std::find_if(m_agents.begin(), m_agents.end(), [&](const KeyAgentPair& p) { return p.key == key; });
        const CdBody child{container->getChildShape(key, buffer), key, a.m_motion, &a};
        const bool enabled = !input.m_filter || input.m_filter->isCollisionEnabled(input, b, a, *container, key);
        if (!enabled) {
            if (it != m_agents.end()) {
                it->agent->cleanup(owner);
                *it = m_agents.back();   // order does not matter
                m_agents.pop_back();
            }
        } else if (it == m_agents.end()) {
            m_agents.push_back({key, createChildAgent(child, b, input, static_cast<ContactMgr*>(m_contactMgr))});
        } else {
            it->agent->updateShapeCollectionFilter(child, b, input, owner);
        }
    }
}

// @func 0x008C5FA8 hkpShapeCollectionAgent::registerAgent
void ShapeCollectionAgent::registerAgent(CollisionDispatcher& dispatcher)
{
    constexpr int kCollection = 0x12;              // hkcdShapeType::COLLECTION
    constexpr int kTriSampledHeightField = 0x06;   // hkcdShapeType::TRI_SAMPLED_HEIGHT_FIELD_COLLECTION
    CollisionDispatcher::AgentFuncs flipped;
    flipped.create = &SymmetricShapeCollectionAgent::create;
    flipped.getPenetrations = &SymmetricShapeCollectionAgent::staticGetPenetrations;
    flipped.getClosestPoints = &SymmetricShapeCollectionAgent::staticGetClosestPoints;
    flipped.linearCast = &SymmetricShapeCollectionAgent::staticLinearCast;
    flipped.isFlipped = true;
    flipped.isPredictive = true;
    dispatcher.registerCollisionAgent(flipped, CollisionDispatcher::kAllShapeTypes, kCollection);
    dispatcher.registerCollisionAgent(flipped, CollisionDispatcher::kAllShapeTypes, kTriSampledHeightField);

    CollisionDispatcher::AgentFuncs direct;
    direct.create = &ShapeCollectionAgent::create;
    direct.getPenetrations = &ShapeCollectionAgent::staticGetPenetrations;
    direct.getClosestPoints = &ShapeCollectionAgent::staticGetClosestPoints;
    direct.linearCast = &ShapeCollectionAgent::staticLinearCast;
    direct.isPredictive = true;
    dispatcher.registerCollisionAgent(direct, kCollection, CollisionDispatcher::kAllShapeTypes);
    dispatcher.registerCollisionAgent(direct, kTriSampledHeightField, CollisionDispatcher::kAllShapeTypes);
}

// hkpMultiSphereAgent keeps its per-sphere agents in the same key/agent list and
// cleans up the same way.
// @func 0x008C5D78 hkpShapeCollectionAgent::cleanup
// @func 0x008D2AB0 hkpMultiSphereAgent::cleanup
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

// @func 0x008D94B4 hkpPhantomAgent::staticGetPenetrations
// @func 0x008D9474 hkpPhantomAgent::getPenetrations
void phantomAgentGetPenetrations(const CdBody& a, const CdBody& b, const CollisionInput& input,
                                 CdBodyPairCollector& collector)
{
    (void)input;
    collector.addCdBodyPair(a, b);
}

// @func 0x008C0CA8 hkpSymmetricAgent<hkpShapeCollectionAgent>::processCollision
void SymmetricShapeCollectionAgent::processCollision(const CdBody& a, const CdBody& b,
                                                     const ProcessCollisionInput& input,
                                                     ProcessCollisionOutput& output)
{
    // The child agents were created for (B's children, A).
    ShapeCollectionAgent::processCollision(b, a, input, output);
}

// @func 0x008C0C78 hkpSymmetricAgent<hkpShapeCollectionAgent>::updateShapeCollectionFilter
void SymmetricShapeCollectionAgent::updateShapeCollectionFilter(const CdBody& a, const CdBody& b,
                                                                const CollisionInput& input,
                                                                CollisionConstraintOwner& owner)
{
    ShapeCollectionAgent::updateShapeCollectionFilter(b, a, input, owner);
}

// @func 0x008C25B4 hkpSymmetricAgent<hkpShapeCollectionAgent>::linearCast
void SymmetricShapeCollectionAgent::linearCast(const CdBody& a, const CdBody& b, const LinearCastCollisionInput& input,
                                               CdPointCollector& collector, CdPointCollector* startCollector)
{
    castFlipped(input, collector, startCollector,
                [&](const LinearCastCollisionInput& reversed, CdPointCollector& cast, CdPointCollector* start) {
                    ShapeCollectionAgent::linearCast(b, a, reversed, cast, start);
                });
}

// @func 0x008C3CC0 hkpSymmetricAgent<hkpShapeCollectionAgent>::staticLinearCast
// @func 0x008C45F0 hkpSymmetricAgent<hkpListAgent>::linearCast (the same through the list agent)
void SymmetricShapeCollectionAgent::staticLinearCast(const CdBody& a, const CdBody& b,
                                                     const LinearCastCollisionInput& input,
                                                     CdPointCollector& collector, CdPointCollector* startCollector)
{
    castFlipped(input, collector, startCollector,
                [&](const LinearCastCollisionInput& reversed, CdPointCollector& cast, CdPointCollector* start) {
                    ShapeCollectionAgent::staticLinearCast(b, a, reversed, cast, start);
                });
}


// hkpListAgent's own queries are the collection's static ones, so its symmetric
// variants (plain and linear-cast) are these same two routines.
// @func 0x008C37AC hkpSymmetricAgent<hkpShapeCollectionAgent>::staticGetPenetrations
// @func 0x008C3E9C hkpSymmetricAgent<hkpListAgent>::getPenetrations
// @func 0x008C41B8 hkpSymmetricAgentLinearCast<hkpListAgent>::getPenetrations
void SymmetricShapeCollectionAgent::staticGetPenetrations(const CdBody& a, const CdBody& b,
                                                          const CollisionInput& input,
                                                          CdBodyPairCollector& collector)
{
    SymmetricAgentFlipBodyCollector flipped(collector);
    ShapeCollectionAgent::staticGetPenetrations(b, a, input, flipped);
}

// @func 0x008C3750 hkpSymmetricAgent<hkpShapeCollectionAgent>::staticGetClosestPoints
// @func 0x008C3E44 hkpSymmetricAgent<hkpListAgent>::getClosestPoints
// @func 0x008C4140 hkpSymmetricAgentLinearCast<hkpListAgent>::getClosestPoints
void SymmetricShapeCollectionAgent::staticGetClosestPoints(const CdBody& a, const CdBody& b,
                                                           const CollisionInput& input, CdPointCollector& collector)
{
    SymmetricAgentFlipCollector flipped(collector);
    ShapeCollectionAgent::staticGetClosestPoints(b, a, input, flipped);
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

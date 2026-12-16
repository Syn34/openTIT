// See hkConvexListAgent.h.
#include "middleware/havok/hkConvexListAgent.h"

#include <algorithm>
#include <vector>

#include "middleware/havok/hkCollidable.h"
#include "middleware/havok/hkConstraintOwner.h"
#include "middleware/havok/hkConvexListFilter.h"
#include "middleware/havok/hkConvexListShape.h"
#include "middleware/havok/hkForwarders.h"
#include "middleware/havok/hkGskAgentUtil.h"
#include "middleware/havok/hkIterativeLinearCast.h"
#include "middleware/havok/hkSymmetricAgentUtil.h"

namespace hk {

namespace {

// Remembers whether anything was reported (the hull probe of the static queries).
class AnyPairCollector : public CdBodyPairCollector {
public:
    void addCdBodyPair(const CdBody&, const CdBody&) override
    {
        hit = true;
        m_earlyOut = true;
    }
    bool hit = false;
};

class ClosestPointProbe : public CdPointCollector {
public:
    void addCdPoint(const CdPoint& point) override
    {
        if (hasHit && point.contact.separatingNormal.w >= best.contact.separatingNormal.w)
            return;
        hasHit = true;
        best = point;
        m_earlyOutDistance = point.contact.separatingNormal.w;
    }
    bool hasHit = false;
    CdPoint best{};
};

float allowedPenetrationOf(const CdBody& body)
{
    return static_cast<const Collidable&>(body.root()).m_allowedPenetrationDepth;
}

// The input's convex list filter, or the default one when the world set none.
const DefaultConvexListFilter& convexListFilter(const CollisionInput& input)
{
    static const DefaultConvexListFilter filter;
    return input.m_convexListFilter ? *input.m_convexListFilter : filter;
}

} // namespace

ConvexListAgent::ConvexListAgent(const CdBody& convexBody, const CdBody& listBody, const CollisionInput& input,
                                 ContactMgr* mgr)
    : GskConvexConvexAgent(convexBody, listBody, mgr), m_dispatcher(input.m_dispatcher)
{
}

// --- agent-less queries ----------------------------------------------------------------------

// @func 0x008CF3F0 hkpConvexListAgent::staticGetPenetrations
// @func 0x008D0798 hkpConvexListAgent::getPenetrations
void ConvexListAgent::staticGetPenetrations(const CdBody& a, const CdBody& b, const CollisionInput& input,
                                            CdBodyPairCollector& collector)
{
    AnyPairCollector hull;
    GskBaseAgent::staticGetPenetrations(a, b, input, hull);
    if (hull.hit)
        SymmetricShapeCollectionAgent::staticGetPenetrations(a, b, input, collector);
}

// NOTE: the console compares the hull distance with the list shape's
// m_minDistanceToUseConvexHullForGetClosestPoints; the port's list shape has no such
// field, so the hull point is used whenever A is clear of the hull by the tolerance.
// @func 0x008CF590 hkpConvexListAgent::staticGetClosestPoints
// @func 0x008D1208 hkpConvexListAgent::getClosestPoints
void ConvexListAgent::staticGetClosestPoints(const CdBody& a, const CdBody& b, const CollisionInput& input,
                                             CdPointCollector& collector)
{
    AnyPairCollector hull;
    GskBaseAgent::staticGetPenetrations(a, b, input, hull);
    if (!hull.hit) {
        ClosestPointProbe probe;
        GskBaseAgent::staticGetClosestPoints(a, b, input, probe);
        if (!probe.hasHit)
            return;
        if (probe.best.contact.separatingNormal.w > input.m_tolerance) {
            collector.addCdPoint(probe.best);
            return;
        }
    }
    SymmetricShapeCollectionAgent::staticGetClosestPoints(a, b, input, collector);
}

// @func 0x008D0364 hkpConvexListAgent::staticLinearCast
// @func 0x008D0DA4 hkpConvexListAgent::linearCast
void ConvexListAgent::staticLinearCast(const CdBody& a, const CdBody& b, const LinearCastCollisionInput& input,
                                       CdPointCollector& collector, CdPointCollector* startCollector)
{
    // Cast against the hull first; only a path that reaches it is cast against the children.
    ClosestPointProbe hull;
    IterativeLinearCast::staticLinearCast(a, b, input, hull, nullptr);
    if (hull.hasHit)
        SymmetricShapeCollectionAgent::staticLinearCast(a, b, input, collector, startCollector);
}

// @func 0x008D05DC hkpSymmetricAgent<hkpConvexListAgent>::staticGetPenetrations
// @func 0x008D101C hkpSymmetricAgent<hkpConvexListAgent>::getPenetrations
void ConvexListAgent::symmetricStaticGetPenetrations(const CdBody& a, const CdBody& b, const CollisionInput& input,
                                                     CdBodyPairCollector& collector)
{
    SymmetricAgentFlipBodyCollector flipped(collector);
    staticGetPenetrations(b, a, input, flipped);
}

// @func 0x008D152C hkpSymmetricAgent<hkpConvexListAgent>::staticGetClosestPoints
// @func 0x008D2318 hkpSymmetricAgent<hkpConvexListAgent>::getClosestPoints
void ConvexListAgent::symmetricStaticGetClosestPoints(const CdBody& a, const CdBody& b, const CollisionInput& input,
                                                      CdPointCollector& collector)
{
    SymmetricAgentFlipCollector flipped(collector);
    staticGetClosestPoints(b, a, input, flipped);
}

// @func 0x008D0938 hkpSymmetricAgent<hkpConvexListAgent>::staticLinearCast
// @func 0x008D2644 hkpSymmetricAgent<hkpConvexListAgent>::linearCast
void ConvexListAgent::symmetricStaticLinearCast(const CdBody& a, const CdBody& b, const LinearCastCollisionInput& input,
                                                CdPointCollector& collector, CdPointCollector* startCollector)
{
    castWithBodiesSwapped(input, collector, startCollector,
                          [&](const LinearCastCollisionInput& reversed, CdPointCollector& cast, CdPointCollector* start) {
                              staticLinearCast(b, a, reversed, cast, start);
                          });
}

void ConvexListAgent::getPenetrations(const CdBody& a, const CdBody& b, const CollisionInput& input,
                                      CdBodyPairCollector& collector)
{
    staticGetPenetrations(a, b, input, collector);
}
void ConvexListAgent::getClosestPoints(const CdBody& a, const CdBody& b, const CollisionInput& input,
                                       CdPointCollector& collector)
{
    staticGetClosestPoints(a, b, input, collector);
}
void ConvexListAgent::linearCast(const CdBody& a, const CdBody& b, const LinearCastCollisionInput& input,
                                 CdPointCollector& collector, CdPointCollector* startCollector)
{
    staticLinearCast(a, b, input, collector, startCollector);
}
void SymmetricConvexListAgent::getPenetrations(const CdBody& a, const CdBody& b, const CollisionInput& input,
                                               CdBodyPairCollector& collector)
{
    symmetricStaticGetPenetrations(a, b, input, collector);
}
void SymmetricConvexListAgent::getClosestPoints(const CdBody& a, const CdBody& b, const CollisionInput& input,
                                                CdPointCollector& collector)
{
    symmetricStaticGetClosestPoints(a, b, input, collector);
}
void SymmetricConvexListAgent::linearCast(const CdBody& a, const CdBody& b, const LinearCastCollisionInput& input,
                                          CdPointCollector& collector, CdPointCollector* startCollector)
{
    symmetricStaticLinearCast(a, b, input, collector, startCollector);
}

// --- mode switching ----------------------------------------------------------------------------

void ConvexListAgent::switchToListMode(CollisionConstraintOwner& owner)
{
    if (m_manifold.m_numContactPoints)
        releaseManifoldPoints(m_manifold, contactMgr(), owner);
    m_manifold.m_numVertsA = m_manifold.m_numVertsB = m_manifold.m_numContactPoints = 0;
    agent1nMachineCreate(m_agentTrack);
    m_inGskMode = false;
}

void ConvexListAgent::switchToGskMode(CollisionConstraintOwner& owner)
{
    agent1nMachineDestroy(m_agentTrack, *m_dispatcher, &contactMgr(), owner);
    m_manifold.m_numVertsA = m_manifold.m_numVertsB = m_manifold.m_numContactPoints = 0;
    m_separatingNormal.w = -1.0f;
    m_timeOfSeparatingNormal = -1.0f;
    m_inGskMode = true;
}

// NOTE: the console retests the hull only every few steps in list mode and also rolls back
// a time of impact the GSK step reported before leaving GSK mode; the port retests every
// step and rolls back the contact points only.
void ConvexListAgent::process(const CdBody& convexBody, const CdBody& listBody, const ProcessCollisionInput& input,
                              ProcessCollisionOutput& output)
{
    if (!m_inGskMode) {
        Vector4 hullNormal;
        calcSeparatingNormal(convexBody, listBody, 0.0f, m_cache, hullNormal);
        if (hullNormal.w > input.m_tolerance)
            switchToGskMode(*output.constraintOwner);   // A has left the hull
    }

    if (m_inGskMode) {
        ProcessCdPoint* const firstPoint = output.firstFreeContactPoint;
        MapPointsToSubShapeContactMgr mapper(&contactMgr());
        void* const realMgr = m_contactMgr;
        m_contactMgr = &mapper;
        GskConvexConvexAgent::processCollision(convexBody, listBody, input, output);
        m_contactMgr = realMgr;

        bool leaveGsk = mapper.invalidPointHit();
        if (!leaveGsk && m_manifold.m_numContactPoints) {
            const float limit = std::min(allowedPenetrationOf(convexBody), allowedPenetrationOf(listBody));
            leaveGsk = m_separatingNormal.w < -2.0f * limit;
        }
        if (!leaveGsk)
            return;
        output.firstFreeContactPoint = firstPoint;
        switchToListMode(*output.constraintOwner);
    }

    const ShapeContainer& container = *static_cast<const Shape*>(listBody.m_shape)->getContainer();
    std::vector<ShapeKey> hits;
    for (ShapeKey key = container.getFirstKey(); key != kInvalidShapeKey; key = container.getNextKey(key))
        hits.push_back(key);
    hits.push_back(kInvalidShapeKey);
    Agent3ProcessInput agentInput;
    initAgent3Input(agentInput, convexBody, listBody, input, &contactMgr());
    agent1nMachineProcess(m_agentTrack, agentInput, container, hits.data(), output);
}

// @func 0x008CEA58 hkpConvexListAgent::processCollision
void ConvexListAgent::processCollision(const CdBody& a, const CdBody& b, const ProcessCollisionInput& input,
                                       ProcessCollisionOutput& output)
{
    process(a, b, input, output);
}

// @func 0x008D1860 hkpSymmetricAgent<hkpConvexListAgent>::processCollision
void SymmetricConvexListAgent::processCollision(const CdBody& a, const CdBody& b, const ProcessCollisionInput& input,
                                                ProcessCollisionOutput& output)
{
    process(b, a, input, output);
}

void ConvexListAgent::updateFilter(const CdBody& convexBody, const CdBody& listBody, const CollisionInput& input,
                                   CollisionConstraintOwner& owner)
{
    if (m_inGskMode)
        return;   // the hull has no children to filter
    Agent1nFilterUpdate update;
    update.bodyA = &convexBody;
    update.bodyB = &listBody;
    update.containerB = static_cast<const Shape*>(listBody.m_shape)->getContainer();
    update.input = &input;
    update.contactMgr = &contactMgr();
    update.constraintOwner = &owner;
    agent1nMachineUpdateShapeCollectionFilter(m_agentTrack, update);
}

// @func 0x008CDD70 hkpConvexListAgent::updateShapeCollectionFilter
void ConvexListAgent::updateShapeCollectionFilter(const CdBody& a, const CdBody& b, const CollisionInput& input,
                                                  CollisionConstraintOwner& owner)
{
    updateFilter(a, b, input, owner);
}

// @func 0x008CE9C8 hkpSymmetricAgent<hkpConvexListAgent>::updateShapeCollectionFilter
void SymmetricConvexListAgent::updateShapeCollectionFilter(const CdBody& a, const CdBody& b,
                                                           const CollisionInput& input,
                                                           CollisionConstraintOwner& owner)
{
    updateFilter(b, a, input, owner);
}

// @func 0x008CE42C hkpConvexListAgent::cleanup
void ConvexListAgent::cleanup(CollisionConstraintOwner& owner)
{
    if (m_inGskMode)
        GskConvexConvexAgent::cleanup(owner);   // gives the manifold's points back, deletes
    else {
        agent1nMachineDestroy(m_agentTrack, *m_dispatcher, &contactMgr(), owner);
        delete this;
    }
}

// @func 0x008CDDFC hkpConvexListAgent::invalidateTim
void ConvexListAgent::invalidateTim(const CollisionInput& input)
{
    if (m_inGskMode)
        m_timeOfSeparatingNormal = -1.0f;   // hkpGskBaseAgent::invalidateTim
    else
        agent1nMachineInvalidateTim(m_agentTrack, input);
}

// @func 0x008CE500 hkpConvexListAgent::warpTime
void ConvexListAgent::warpTime(float oldTime, float newTime, const CollisionInput& input)
{
    if (m_inGskMode) {
        if (m_timeOfSeparatingNormal == oldTime)   // hkpGskBaseAgent::warpTime
            m_timeOfSeparatingNormal = newTime;
        else
            m_timeOfSeparatingNormal = -1.0f;
    } else {
        agent1nMachineWarpTime(m_agentTrack, oldTime, newTime, input);
    }
}

// --- create -----------------------------------------------------------------------------------

// The convex list filter of the collision input decides how the pair is handled.
// @func 0x008CFBC4 hkpConvexListAgent::createConvexConvexListAgent
CollisionAgent* ConvexListAgent::create(const CdBody& a, const CdBody& b, const CollisionInput& input,
                                        ContactMgr* mgr)
{
    if (!mgr)
        return SymmetricShapeCollectionAgent::create(a, b, input, mgr);
    switch (convexListFilter(input).getConvexListCollisionType(b, a, input)) {
    case DefaultConvexListFilter::TreatAsNormal:
        return new ConvexListAgent(a, b, input, mgr);
    case DefaultConvexListFilter::TreatAsList:
        return SymmetricShapeCollectionAgent::create(a, b, input, mgr);
    case DefaultConvexListFilter::TreatAsConvex:
    default:
        return new PredGskfAgent(a, b, mgr);
    }
}

// @func 0x008CF8B8 hkpSymmetricAgent<hkpConvexListAgent>::createConvexListConvexAgent
CollisionAgent* ConvexListAgent::createSymmetric(const CdBody& a, const CdBody& b, const CollisionInput& input,
                                                 ContactMgr* mgr)
{
    if (!mgr)
        return ShapeCollectionAgent::create(a, b, input, mgr);
    switch (convexListFilter(input).getConvexListCollisionType(a, b, input)) {
    case DefaultConvexListFilter::TreatAsNormal:
        return new SymmetricConvexListAgent(b, a, input, mgr);
    case DefaultConvexListFilter::TreatAsList:
        return ShapeCollectionAgent::create(a, b, input, mgr);
    case DefaultConvexListFilter::TreatAsConvex:
    default:
        return new PredGskfAgent(a, b, mgr);
    }
}

// Two lists: as a convex list agent with A as the convex side, unless the filter says
// to take A child by child.
// @func 0x008CFEB8 hkpConvexListAgent::createConvexListConvexListAgent
CollisionAgent* ConvexListAgent::createListList(const CdBody& a, const CdBody& b, const CollisionInput& input,
                                                ContactMgr* mgr)
{
    if (!mgr)
        return ShapeCollectionAgent::create(a, b, input, mgr);
    switch (convexListFilter(input).getConvexListCollisionType(a, b, input)) {
    case DefaultConvexListFilter::TreatAsList:
        return ShapeCollectionAgent::create(a, b, input, mgr);
    case DefaultConvexListFilter::TreatAsConvex:
        return create(a, b, input, mgr);
    case DefaultConvexListFilter::TreatAsNormal:
    default:
        return new ConvexListAgent(a, b, input, mgr);
    }
}

// @func 0x008CE568 hkpConvexListAgent::registerAgent
void ConvexListAgent::registerAgent(CollisionDispatcher& dispatcher)
{
    CollisionDispatcher::AgentFuncs flipped;
    flipped.create = &createSymmetric;
    flipped.getPenetrations = &symmetricStaticGetPenetrations;
    flipped.getClosestPoints = &symmetricStaticGetClosestPoints;
    flipped.linearCast = &symmetricStaticLinearCast;
    flipped.isFlipped = true;
    flipped.isPredictive = true;
    dispatcher.registerCollisionAgent(flipped, kConvexListType, kConvexType);

    CollisionDispatcher::AgentFuncs direct;
    direct.create = &create;
    direct.getPenetrations = &staticGetPenetrations;
    direct.getClosestPoints = &staticGetClosestPoints;
    direct.linearCast = &staticLinearCast;
    direct.isPredictive = true;
    dispatcher.registerCollisionAgent(direct, kConvexType, kConvexListType);

    CollisionDispatcher::AgentFuncs both = direct;
    both.create = &createListList;
    dispatcher.registerCollisionAgent(both, kConvexListType, kConvexListType);
}

} // namespace hk

// See hkIterativeLinearCast.h.
#include "middleware/havok/hkIterativeLinearCast.h"

#include "middleware/havok/hkForwarders.h"
#include "middleware/havok/hkGskBaseAgent.h"

namespace hk {

namespace {

constexpr int kConvexType = 0x17;   // hkcdShapeType::CONVEX

std::uint8_t shapeTypeOfBody(const CdBody& body) { return static_cast<const Shape*>(body.m_shape)->m_type; }

// Keeps the closest point reported (hkpSimpleClosestContactCollector).
class ClosestPoint : public CdPointCollector {
public:
    void addCdPoint(const CdPoint& point) override
    {
        const float distance = point.contact.separatingNormal.w;
        if (hasHit && distance >= hit.separatingNormal.w)
            return;
        hasHit = true;
        hit = point.contact;
        m_earlyOutDistance = distance;
    }
    void reset()
    {
        hasHit = false;
        m_earlyOutDistance = 3.40282e38f;
    }

    bool hasHit = false;
    ContactPoint hit{};
};

void report(CdPointCollector& collector, const CdBody& a, const CdBody& b, const ContactPoint& contact)
{
    CdPoint point{};
    point.contact = contact;
    point.unweldedNormal = contact.separatingNormal;
    point.cdBodyA = &a;
    point.cdBodyB = &b;
    collector.addCdPoint(point);
}

// hkpGskBaseAgent used for queries only (no contact manager, nothing to process).
class QueryGskAgent : public GskBaseAgent {
public:
    using GskBaseAgent::GskBaseAgent;
    void cleanup(CollisionConstraintOwner&) override { delete this; }
    void processCollision(const CdBody&, const CdBody&, const ProcessCollisionInput&,
                          ProcessCollisionOutput&) override {}
};

} // namespace

// NOTE: the console keeps the reported point's normal from the first query but its
// w from the last when the input asks for it (+0x220 flag); the port reports the last
// query's normal with the hit fraction in w.
void IterativeLinearCast::castWith(const ClosestPointsFn& getClosestPoints, const CdBody& a, const CdBody& b,
                                        const LinearCastCollisionInput& input, CdPointCollector& castCollector,
                                        CdPointCollector* startCollector)
{
    static const LinearCastCollisionInput::CastConfig kDefaultConfig;
    const LinearCastCollisionInput::CastConfig& config = input.m_castConfig ? *input.m_castConfig : kDefaultConfig;

    // First query: tolerance grown by the path length, so anything the path reaches shows up.
    CollisionInput startInput = input;
    startInput.m_tolerance += input.m_cachedPathLength;
    ClosestPoint closest;
    getClosestPoints(a, b, startInput, closest);
    if (!closest.hasHit)
        return;

    ContactPoint contact = closest.hit;
    if (startCollector && contact.separatingNormal.w < input.m_tolerance)
        report(*startCollector, a, b, contact);

    float distance = contact.separatingNormal.w;
    float approach = contact.separatingNormal.dot3(input.m_path);   // change of the gap over the path
    if (distance + approach > 0.0f)
        return;   // still apart at the end of the path
    if (approach + input.m_maxExtraPenetration >= 0.0f)
        return;   // not moving into B fast enough to matter

    float fraction = 0.0f;
    if (distance > config.earlyOutDistance) {
        // Advance A until the gap closes.
        Transform moved = bodyTransform(a);
        const Vector4 start = moved.translation;
        CdBody movedA = a;
        movedA.m_motion = &moved;
        fraction = distance / (distance - (distance + approach));
        for (int i = 0; i < config.maxIterations; ++i) {
            moved.translation = start + input.m_path * fraction;
            moved.translation.w = start.w;
            closest.reset();
            getClosestPoints(movedA, b, input, closest);
            if (!closest.hasHit)
                return;
            contact = closest.hit;
            distance = contact.separatingNormal.w;
            const float closing = -contact.separatingNormal.dot3(input.m_path);
            if (closing <= 0.0f)
                return;   // moving apart here
            if (distance > closing * (1.0f - fraction))
                return;   // the rest of the path cannot close the gap
            if (distance <= config.earlyOutDistance)
                break;
            fraction += distance / closing;
            if (fraction > castCollector.m_earlyOutDistance)
                return;
        }
        // Out of iterations: the last position counts as the hit.
    } else if (distance > 0.0f && (distance - (distance + approach)) * castCollector.m_earlyOutDistance < distance) {
        return;   // the hit lies beyond what the collector still wants
    }

    contact.separatingNormal.w = fraction;
    report(castCollector, a, b, contact);
}

// @func 0x008DB878 hkpIterativeLinearCastAgent::staticLinearCast
void IterativeLinearCast::staticLinearCast(const CdBody& a, const CdBody& b,
                                                const LinearCastCollisionInput& input,
                                                CdPointCollector& castCollector, CdPointCollector* startCollector)
{
    const auto getClosestPoints = input.m_dispatcher->funcsFor(shapeTypeOfBody(a), shapeTypeOfBody(b)).getClosestPoints;
    castWith([&](const CdBody& bodyA, const CdBody& bodyB, const CollisionInput& in,
                 CdPointCollector& collector) { getClosestPoints(bodyA, bodyB, in, collector); },
             a, b, input, castCollector, startCollector);
}

// @func 0x008CABE0 hkpPredGskfAgent::createPredGskfAgent
CollisionAgent* GskConvexConvexRegistration::create(const CdBody& a, const CdBody& b, const CollisionInput& input,
                                                    ContactMgr* mgr)
{
    (void)input;
    if (mgr)
        return new PredGskfAgent(a, b, mgr);
    return new QueryGskAgent(a, b, nullptr);
}

// @func 0x008CAD28 hkpPredGskfAgent::registerAgent
void GskConvexConvexRegistration::registerAgent(CollisionDispatcher& dispatcher)
{
    CollisionDispatcher::AgentFuncs funcs;
    funcs.create = &create;
    funcs.getPenetrations = &GskBaseAgent::staticGetPenetrations;
    funcs.getClosestPoints = &GskBaseAgent::staticGetClosestPoints;
    funcs.linearCast = &IterativeLinearCast::staticLinearCast;
    funcs.isPredictive = true;
    dispatcher.registerCollisionAgent(funcs, kConvexType, kConvexType);
}

} // namespace hk

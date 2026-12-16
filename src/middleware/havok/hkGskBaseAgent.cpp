// hkpGskBaseAgent / hkpGskConvexConvexAgent; see hkGskBaseAgent.h.
#include "middleware/havok/hkGskBaseAgent.h"

#include <algorithm>

#include "middleware/havok/hkAgent3Bridge.h"
#include "middleware/havok/hkConstraintOwner.h"
#include "middleware/havok/hkGskAgentUtil.h"
#include "middleware/havok/hkSweptTransformUtil.h"
#include "middleware/havok/hkForwarders.h"

namespace hk {

namespace {

constexpr std::uint8_t kShapeTypeTriangle = 2;   // hkcdShapeType::TRIANGLE

const ConvexShape& convexShapeOf(const CdBody& body) { return *static_cast<const ConvexShape*>(body.m_shape); }

Transform bTransformInA(const CdBody& bodyA, const CdBody& bodyB)
{
    Transform aTb;
    aTb.setMulInverseMul(bodyTransform(bodyA), bodyTransform(bodyB));
    return aTb;
}

GskFeatureCache freshCache(const ConvexShape& shapeA, const ConvexShape& shapeB, const Transform& aTb)
{
    GskFeatureCache cache;
    if (shapeB.m_type == kShapeTypeTriangle)
        cache.initForTriangle(shapeA, shapeB, aTb);
    else
        cache.init(shapeA, shapeB, aTb);
    return cache;
}

// Runs the closest-feature solve from `cache` (updated when the feature moves) and tells
// whether the two surfaces touch or overlap. `separatingNormalOut` (optional) gets the
// world normal with the surface distance, or zero when the cores overlap.
bool surfacesOverlap(const CdBody& bodyA, const CdBody& bodyB, GskFeatureCache& cache, bool storeChanges,
                     Vector4* separatingNormalOut)
{
    const ConvexShape& shapeA = convexShapeOf(bodyA);
    const ConvexShape& shapeB = convexShapeOf(bodyB);
    const Transform aTb = bTransformInA(bodyA, bodyB);
    gsk::Simplex simplex;
    simplex.load(cache, shapeA, shapeB);
    simplex.computePenetration = true;
    Vector4 local;
    const int status = gsk::getClosestFeature(simplex, shapeA, shapeB, aTb, local);
    if (storeChanges && simplex.featureChanged)
        gsk::storeFeature(simplex, cache);
    if (status != gsk::kStatusOk) {
        if (separatingNormalOut)
            *separatingNormalOut = Vector4{0.0f, 0.0f, 0.0f, 0.0f};
        return true;
    }
    const float distance = local.w - shapeA.m_radius - shapeB.m_radius;
    if (separatingNormalOut) {
        *separatingNormalOut = bodyTransform(bodyA).rotation.multiply(local);
        separatingNormalOut->w = distance;
    }
    return distance < 0.0f;
}

void reportPoint(const CdBody& a, const CdBody& b, const Vector4& normal, const Vector4& point,
                 CdPointCollector& collector)
{
    CdPoint hit{};
    hit.contact.position = point;
    hit.contact.separatingNormal = normal;
    hit.unweldedNormal = normal;
    hit.cdBodyA = &a;
    hit.cdBodyB = &b;
    collector.addCdPoint(hit);
}

} // namespace

// @func 0x008F1558 hkpGskBaseAgent::hkpGskBaseAgent
// NOTE: 0x008F1558 is the copy that installs the concrete hkpGskBaseAgent vtable
// (0x00F20360); 0x008F1240 is the one its subclasses run.
// @func 0x008F1240 hkpGskBaseAgent::hkpGskBaseAgent
GskBaseAgent::GskBaseAgent(const CdBody& bodyA, const CdBody& bodyB, ContactMgr* mgr)
{
    m_contactMgr = mgr;
    const ConvexShape& shapeA = convexShapeOf(bodyA);
    const ConvexShape& shapeB = convexShapeOf(bodyB);
    const Transform aTb = bTransformInA(bodyA, bodyB);
    if (shapeB.m_type == kShapeTypeTriangle)
        m_cache.initForTriangle(shapeA, shapeB, aTb);
    else
        m_cache.init(shapeA, shapeB, aTb);
    m_separatingNormal = Vector4{0.0f, 0.0f, 0.0f, -1.0f};
    m_timeOfSeparatingNormal = -1.0f;
    m_allowedPenetration = std::min(rootCollidable(bodyA).m_allowedPenetrationDepth,
                                    rootCollidable(bodyB).m_allowedPenetrationDepth);
}

// @func 0x008F1100 hkpGskBaseAgent::calcSeparatingNormal
void GskBaseAgent::calcSeparatingNormal(const CdBody& bodyA, const CdBody& bodyB, float earlyOutTolerance,
                                        GskFeatureCache& cache, Vector4& separatingNormalOut)
{
    (void)earlyOutTolerance;
    const ConvexShape& shapeA = convexShapeOf(bodyA);
    const ConvexShape& shapeB = convexShapeOf(bodyB);
    const Transform aTb = bTransformInA(bodyA, bodyB);

    gsk::Simplex simplex;
    simplex.load(cache, shapeA, shapeB);
    Vector4 local;
    gsk::getClosestFeature(simplex, shapeA, shapeB, aTb, local);
    if (simplex.featureChanged)
        gsk::storeFeature(simplex, cache);

    separatingNormalOut = bodyTransform(bodyA).rotation.multiply(local);
    separatingNormalOut.w = local.w - shapeA.m_radius - shapeB.m_radius;
}

// @func 0x008F1FB0 hkpGskBaseAgent::getPenetrations
void GskBaseAgent::getPenetrations(const CdBody& a, const CdBody& b, const CollisionInput& input,
                                   CdBodyPairCollector& collector)
{
    (void)input;
    if (surfacesOverlap(a, b, m_cache, true, &m_separatingNormal))
        collector.addCdBodyPair(a, b);
}

// @func 0x008F13B0 hkpGskBaseAgent::getClosestPoints
void GskBaseAgent::getClosestPoints(const CdBody& a, const CdBody& b, const CollisionInput& input,
                                    CdPointCollector& collector)
{
    const Transform aTb = bTransformInA(a, b);
    gsk::ClosestPointInput query;
    query.aTb = &aTb;
    query.transformA = &bodyTransform(a);
    query.shapeA = &convexShapeOf(a);
    query.shapeB = &convexShapeOf(b);
    query.tolerance = input.m_tolerance;
    Vector4 normal;
    Vector4 point;
    if (gsk::getClosestPoint(query, m_cache, normal, point))
        reportPoint(a, b, normal, point, collector);
}

// @func 0x008F1CF8 hkpGskBaseAgent::staticGetPenetrations
void GskBaseAgent::staticGetPenetrations(const CdBody& a, const CdBody& b, const CollisionInput& input,
                                         CdBodyPairCollector& collector)
{
    (void)input;
    GskFeatureCache cache = freshCache(convexShapeOf(a), convexShapeOf(b), bTransformInA(a, b));
    if (surfacesOverlap(a, b, cache, false, nullptr))
        collector.addCdBodyPair(a, b);
}

// @func 0x008F16C8 hkpGskBaseAgent::staticGetClosestPoints
void GskBaseAgent::staticGetClosestPoints(const CdBody& a, const CdBody& b, const CollisionInput& input,
                                          CdPointCollector& collector)
{
    const ConvexShape& shapeA = convexShapeOf(a);
    const ConvexShape& shapeB = convexShapeOf(b);
    const Transform aTb = bTransformInA(a, b);
    const GskFeatureCache cache = freshCache(shapeA, shapeB, aTb);

    gsk::Simplex simplex;
    simplex.load(cache, shapeA, shapeB);
    simplex.computePenetration = false;
    Vector4 local;
    Vector4 onA;
    if (gsk::getClosestFeature(simplex, shapeA, shapeB, aTb, local, onA) != gsk::kStatusOk)
        return;   // overlapping cores: nothing reported

    const float distance = local.w - shapeA.m_radius - shapeB.m_radius;
    if (!(input.m_tolerance > distance))
        return;
    const Transform& transformA = bodyTransform(a);
    Vector4 normal = transformA.rotation.multiply(local);
    normal.w = distance;
    // Point on B's surface: from A's core out by A's radius, then across the gap.
    Vector4 point = transformedPos(transformA, onA - local * (shapeA.m_radius + distance));
    point.w = 0.0f;
    reportPoint(a, b, normal, point, collector);
}

// @func 0x008F2590 hkpGskConvexConvexAgent::hkpGskConvexConvexAgent
GskConvexConvexAgent::GskConvexConvexAgent(const CdBody& bodyA, const CdBody& bodyB, ContactMgr* mgr)
    : GskBaseAgent(bodyA, bodyB, mgr)
{
    m_manifold.m_numVertsA = 0;
    m_manifold.m_numVertsB = 0;
    m_manifold.m_numContactPoints = 0;
}

// @func 0x008F2520 hkpGskConvexConvexAgent::cleanup
void GskConvexConvexAgent::cleanup(CollisionConstraintOwner& owner)
{
    releaseManifoldPoints(m_manifold, contactMgr(), owner);
    delete this;
}

// @func 0x008F23D8 hkpGskConvexConvexAgent::processCollisionNoTim
void GskConvexConvexAgent::processCollisionNoTim(const CdBody& a, const CdBody& b, const ProcessCollisionInput& input,
                                                 bool forceAdd, ProcessCollisionOutput& output)
{
    Agent3ProcessInput agentInput{};
    agentInput.bodyA = &a;
    agentInput.bodyB = &b;
    agentInput.input = &input;
    agentInput.contactMgr = &contactMgr();
    agentInput.aTb = bTransformInA(a, b);
    // An object agent has no stream entry: its new points never wait as potential contacts.
    processGskCollisionNoTim(agentInput, nullptr, nullptr, m_cache, m_manifold, m_separatingNormal, forceAdd, output);
}

// @func 0x008F2660 hkpGskConvexConvexAgent::processCollision
void GskConvexConvexAgent::processCollision(const CdBody& a, const CdBody& b, const ProcessCollisionInput& input,
                                            ProcessCollisionOutput& output)
{
    // NOTE: as on the console, the estimate runs when the stored normal is not from the end
    // of the previous full update (after creation or a time warp).
    if (m_timeOfSeparatingNormal != input.m_stepInfo.startTime && m_separatingNormal.w > input.m_tolerance) {
        m_separatingNormal.w -= maxApproachDuringStep(a, b, input, m_separatingNormal);
        if (m_separatingNormal.w > input.m_tolerance)
            return;   // still apart at the step's end
    }
    m_timeOfSeparatingNormal = input.m_stepInfo.endTime;
    processCollisionNoTim(a, b, input, false, output);
}

// @func 0x008CAD88 hkpPredGskfAgent::processCollision
void PredGskfAgent::processCollision(const CdBody& a, const CdBody& b, const ProcessCollisionInput& input,
                                     ProcessCollisionOutput& output)
{
    const ProcessCollisionInput::AgentConfig& config = *input.m_config;
    const ProcessCollisionInput::StepInfo& step = input.m_stepInfo;
    constexpr std::uint8_t kAgentFlag = 0x80;   // m_cache.flags: a point may leave its feature

    if (m_timeOfSeparatingNormal != step.startTime) {
        if (!config.enablePredictive) {
            m_timeOfSeparatingNormal = step.endTime;
            processCollisionNoTim(a, b, input, false, output);
            return;
        }
        // The normal at the start of the step, from the bodies' poses at that time.
        Transform startA, startB;
        approxTransformAt(static_cast<const MotionState*>(a.m_motion)->sweptTransform, step.startTime, startA);
        approxTransformAt(static_cast<const MotionState*>(b.m_motion)->sweptTransform, step.startTime, startB);
        CdBody bodyAtStartA = a, bodyAtStartB = b;
        bodyAtStartA.m_motion = &startA;
        bodyAtStartB.m_motion = &startB;
        calcSeparatingNormal(bodyAtStartA, bodyAtStartB, config.keepManifoldDistance, m_cache, m_separatingNormal);
    }
    m_timeOfSeparatingNormal = step.endTime;

    const float distAtT1 = m_separatingNormal.w - maxApproachDuringStep(a, b, input, m_separatingNormal);
    if (distAtT1 > config.keepManifoldDistance && distAtT1 > 0.5f * m_allowedPenetration) {
        // Far apart for the whole step: the manifold's points go.
        m_separatingNormal.w = distAtT1;
        if (m_manifold.m_numContactPoints)
            releaseManifoldPoints(m_manifold, contactMgr(), *output.constraintOwner);
        return;
    }

    Agent3ProcessInput agentInput{};
    agentInput.bodyA = &a;
    agentInput.bodyB = &b;
    agentInput.input = &input;
    agentInput.contactMgr = &contactMgr();
    agentInput.aTb = bTransformInA(a, b);
    agentInput.distAtT1 = distAtT1;

    const float allowed = m_allowedPenetration;
    const float limit = std::min(allowed * config.toiPenetrationFactor,
                                 allowed * config.toiDistanceFactor + m_separatingNormal.w);
    if (distAtT1 < limit) {
        // Sinking deeper than allowed by the step's end: look for the time of impact first.
        const float target = std::min(allowed * config.toiTargetPenetrationFactor,
                                      allowed * config.toiTargetDistanceFactor + m_separatingNormal.w);
        calcTimeOfImpact(agentInput, allowed, limit, target, m_cache, m_separatingNormal, output);
        processCollisionNoTim(a, b, input, false, output);
        return;
    }
    if (distAtT1 <= config.maxDistanceForTim) {
        processCollisionNoTim(a, b, input, false, output);
        return;
    }

    // Apart for the step: keep the estimate and refresh the manifold points only.
    m_separatingNormal.w = distAtT1;
    if (!m_manifold.m_numContactPoints)
        return;
    const ConvexShape& shapeA = convexShapeOf(a);
    const ConvexShape& shapeB = convexShapeOf(b);
    const Transform& transformA = bodyTransform(a);
    const float reach = shapeA.m_radius + shapeB.m_radius + input.m_tolerance;
    Vector4 vertices[GskManifold::kMaxVertices];
    auto loadVertices = [&] {
        const int numA = m_manifold.m_numVertsA, numB = m_manifold.m_numVertsB;
        if (numA)
            shapeA.convertVertexIdsToVertices(m_manifold.m_vertices, numA, vertices);
        if (numB)
            shapeB.convertVertexIdsToVertices(m_manifold.m_vertices + numA, numB, vertices + numA);
        for (int i = numA; i < numA + numB; ++i)
            vertices[i] = transformedPos(agentInput.aTb, vertices[i]);
    };
    loadVertices();
    const bool lost = verifyManifold(m_manifold, vertices, reach * reach, 0, contactMgr(), *output.constraintOwner);
    loadVertices();
    const int written = m_manifold.m_numContactPoints;
    writeManifoldContactPoints(m_manifold, 0, vertices, transformA.rotation.multiplyTransposed(m_separatingNormal),
                               shapeA.m_radius, shapeB.m_radius, transformA, output.firstFreeContactPoint);
    output.firstFreeContactPoint += written;
    if (lost && (m_cache.flags & kAgentFlag)) {
        // A point left its feature: redo the step in full.
        output.firstFreeContactPoint -= written;
        processCollisionNoTim(a, b, input, true, output);
    }
}

} // namespace hk

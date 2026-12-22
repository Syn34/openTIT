// hkpGskAgentUtil; see hkGskAgentUtil.h.
#include "middleware/havok/hkGskAgentUtil.h"

#include "middleware/havok/hkConstraintOwner.h"
#include "middleware/havok/hkMeshShapes.h"
#include "middleware/havok/hkSweptTransformUtil.h"
#include "middleware/havok/hkWeldingUtility.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace hk {

namespace {

constexpr std::uint8_t kFlagWelded = 0x10;   // featureCache.flags: the point was welded

const ConvexShape& convexShapeOf(const CdBody& body) { return *static_cast<const ConvexShape*>(body.m_shape); }

// The manifold's vertex list as positions in A's space.
void manifoldVertices(const GskManifold& manifold, const ConvexShape& shapeA, const ConvexShape& shapeB,
                      const Transform& aTb, Vector4* out)
{
    const int numA = manifold.m_numVertsA;
    const int numB = manifold.m_numVertsB;
    if (numA)
        shapeA.convertVertexIdsToVertices(manifold.m_vertices, numA, out);
    if (numB) {
        shapeB.convertVertexIdsToVertices(manifold.m_vertices + numA, numB, out + numA);
        for (int i = numA; i < numA + numB; ++i) {
            const float w = out[i].w;
            out[i] = transformedPos(aTb, out[i]);
            out[i].w = w;
        }
    }
}

} // namespace

// The closest point is welded against a triangle's neighbours first: a normal that would only push the shape
// against the seam between two triangles is turned back or, when the neighbour has the contact, dropped.
// NOTE: only two-sided welding, the kind the port's meshes make, is looked at here.
// @func 0x009A7CD0 hkpGskAgentUtil_processCollisionNoTim
void processGskCollisionNoTim(const Agent3ProcessInput& input, AgentEntry* entry, void* agentData,
                              GskFeatureCache& featureCache, GskManifold& manifold, Vector4& separatingNormal,
                              bool forceAdd, ProcessCollisionOutput& output)
{
    const CdBody& bodyA = *input.bodyA;
    const CdBody& bodyB = *input.bodyB;
    const ConvexShape& shapeA = convexShapeOf(bodyA);
    const ConvexShape& shapeB = convexShapeOf(bodyB);
    const ProcessCollisionInput& processInput = *input.input;
    ContactMgr& mgr = *input.contactMgr;
    ConstraintOwner& owner = *output.constraintOwner;
    const Transform& transformA = bodyTransform(bodyA);

    gsk::ClosestPointInput query;
    query.aTb = &input.aTb;
    query.transformA = &transformA;
    query.shapeA = &shapeA;
    query.shapeB = &shapeB;
    query.tolerance = processInput.m_tolerance;
    featureCache.flags &= std::uint8_t(~kFlagWelded);

    Vector4 point;
    if (!gsk::getClosestPoint(query, featureCache, separatingNormal, point)) {
        // Out of reach: the pair has no contact points any more.
        if (manifold.m_numContactPoints)
            releaseManifoldPoints(manifold, mgr, owner);
        return;
    }
    if (shapeB.m_type == kShapeTypeTriangle) {
        const auto& triangle = static_cast<const TriangleShape&>(shapeB);
        if (triangle.m_weldingType == WeldingUtility::WeldingTypeTwoSided) {
            std::uint16_t ids[3] = {};
            std::uint8_t numIds = std::uint8_t(std::min<int>(featureCache.dimB, 3));
            std::copy_n(featureCache.vertices + featureCache.dimA, numIds, ids);
            const auto welded = triangle.weldContactPoint(ids, numIds, point, bodyTransform(bodyB), &shapeA,
                                                          &transformA, separatingNormal);
            if (welded == TriangleShape::WeldResult::Reject) {
                if (manifold.m_numContactPoints)
                    releaseManifoldPoints(manifold, mgr, owner);
                return;
            }
            if (welded == TriangleShape::WeldResult::AcceptModified)
                featureCache.flags |= kFlagWelded;
        }
    }

    const ManifoldMatch match = matchManifoldPoint(manifold, featureCache);
    const int firstPoint = match == ManifoldMatch::kFound ? 1 : 0;
    bool featureLost = forceAdd || match == ManifoldMatch::kZombified;

    // Refresh the other points; those that drifted apart or off their feature go.
    ProcessCdPoint* const agentPoints = output.firstFreeContactPoint;
    if (manifold.m_numContactPoints > firstPoint) {
        Vector4 vertices[GskManifold::kMaxVertices];
        manifoldVertices(manifold, shapeA, shapeB, input.aTb, vertices);
        const float reach = shapeA.m_radius + shapeB.m_radius + processInput.m_tolerance;
        featureLost = verifyManifold(manifold, vertices, reach * reach, firstPoint, mgr, owner) || featureLost;
        // verifyManifold may have compacted the vertex list.
        manifoldVertices(manifold, shapeA, shapeB, input.aTb, vertices);
        Vector4 localNormal = transformA.rotation.multiplyTransposed(separatingNormal);
        writeManifoldContactPoints(manifold, firstPoint, vertices, localNormal, shapeA.m_radius, shapeB.m_radius,
                                   transformA, output.firstFreeContactPoint);
        output.firstFreeContactPoint += manifold.m_numContactPoints - firstPoint;
    }

    ProcessCdPoint* const newPoint = output.firstFreeContactPoint;
    newPoint->contact.position = point;
    newPoint->contact.separatingNormal = separatingNormal;
    ProcessCdPoint* representative = newPoint;

    if (firstPoint == 1) {
        // The closest point is a known manifold point.
        newPoint->contactPointId = manifold.m_points[0].id;
        ++output.firstFreeContactPoint;
    } else {
        const ProcessCollisionInput::AgentConfig& config = *processInput.m_config;
        const bool fullFeature = featureCache.dimA + featureCache.dimB == 4;
        const float addDistance = fullFeature ? config.manifoldAddDistanceFullFeature : config.manifoldAddDistance;
        if (separatingNormal.w < addDistance || featureLost) {
            const int result = addManifoldPoint(manifold, bodyA, bodyB, processInput, output, featureCache, *newPoint,
                                                agentPoints, mgr, processInput.m_allowPotentialContacts);
            if (result == kManifoldPointAdded) {
                if (newPoint->contactPointId != GskBaseAgentPoints::kPotentialId) {
                    ++output.firstFreeContactPoint;
                } else if (output.potentialContacts && entry) {
                    // The point waits for an id; the manager reserves room for it.
                    if (mgr.reserveContactPoints(1) == 0) {
                        ProcessCollisionOutput::PotentialContact& pending =
                            *output.potentialContacts->firstFreePotentialContact++;
                        pending = {newPoint, entry, agentData};
                        ++output.firstFreeContactPoint;
                    } else {
                        manifold.removePoint(0);
                    }
                } else {
                    // No potential contacts in this pass: ask for the id now.
                    const GskManifold::ContactPointId id =
                        mgr.addContactPoint(bodyA, bodyB, processInput, output, &featureCache, newPoint->contact);
                    newPoint->contactPointId = id;
                    if (id == GskBaseAgentPoints::kPotentialId) {
                        manifold.removePoint(0);
                    } else {
                        manifold.m_points[0].id = id;
                        ++output.firstFreeContactPoint;
                    }
                }
            } else if (result == kManifoldPointLost) {
                --output.firstFreeContactPoint;
                representative = agentPoints;
            } else if (result == kManifoldPointRejected) {
                representative = agentPoints;
            } else {
                representative = agentPoints + result;
            }
        }
    }

    // One representative contact per agent.
    if (output.potentialContacts && output.firstFreeContactPoint > representative)
        *output.potentialContacts->firstFreeRepresentativeContact++ = representative;
}

namespace {

const MotionState& motionStateOf(const CdBody& body) { return *static_cast<const MotionState*>(body.m_motion); }

} // namespace

float maxApproachDuringStep(const CdBody& bodyA, const CdBody& bodyB, const ProcessCollisionInput& input,
                            const Vector4& normal)
{
    const MotionState& a = motionStateOf(bodyA);
    const MotionState& b = motionStateOf(bodyB);
    // Each body's swept transform may span a different time than the collision step.
    const float scaleA = input.m_stepInfo.deltaTime * a.sweptTransform.invDeltaTime();
    const float scaleB = input.m_stepInfo.deltaTime * b.sweptTransform.invDeltaTime();
    const Vector4 travelA = (a.sweptTransform.centerOfMass1 - a.sweptTransform.centerOfMass0) * scaleA;
    const Vector4 travelB = (b.sweptTransform.centerOfMass1 - b.sweptTransform.centerOfMass0) * scaleB;
    const float linear = (travelB - travelA).dot3(normal);
    const float angular = scaleA * a.deltaAngle.w * a.objectRadius + scaleB * b.deltaAngle.w * b.objectRadius;
    return linear + angular;
}

void initAgent3Input(Agent3ProcessInput& out, const CdBody& bodyA, const CdBody& bodyB,
                     const ProcessCollisionInput& input, ContactMgr* contactMgr)
{
    out = Agent3ProcessInput{};
    out.bodyA = &bodyA;
    out.bodyB = &bodyB;
    out.input = &input;
    out.contactMgr = contactMgr;
    out.aTb.setMulInverseMul(bodyTransform(bodyA), bodyTransform(bodyB));
    const MotionState& a = motionStateOf(bodyA.root());
    const MotionState& b = motionStateOf(bodyB.root());
    const float scaleA = input.m_stepInfo.deltaTime * a.sweptTransform.invDeltaTime();
    const float scaleB = input.m_stepInfo.deltaTime * b.sweptTransform.invDeltaTime();
    const Vector4 travelA = (a.sweptTransform.centerOfMass1 - a.sweptTransform.centerOfMass0) * scaleA;
    const Vector4 travelB = (b.sweptTransform.centerOfMass1 - b.sweptTransform.centerOfMass0) * scaleB;
    out.linearTimInfo = travelA - travelB;
    out.linearTimInfo.w = scaleA * a.deltaAngle.w * a.objectRadius + scaleB * b.deltaAngle.w * b.objectRadius;
}

// NOTE: the console also predicts each manifold vertex's path separately (a cheaper bound
// for points already in contact) and works in 4D (time as a fourth coordinate of the GSK
// simplex); the port advances on the closest-feature distance alone, which finds the same
// impacts, possibly with a few more iterations.
// @func 0x009A8548 hk4dGskCollideCalcToi
void calcTimeOfImpact(const Agent3ProcessInput& input, float allowedPenetration, float minSeparation,
                      float toiSeparation, GskFeatureCache& featureCache, Vector4& separatingNormal,
                      ProcessCollisionOutput& output)
{
    constexpr int kMaxIterations = 32;   // safety cap; the step's end normally stops the walk first

    const CdBody& bodyA = *input.bodyA;
    const CdBody& bodyB = *input.bodyB;
    const ProcessCollisionInput& collisionInput = *input.input;
    const ProcessCollisionInput::AgentConfig& config = *collisionInput.m_config;
    const MotionState& motionA = motionStateOf(bodyA);
    const MotionState& motionB = motionStateOf(bodyB);
    const ConvexShape& shapeA = convexShapeOf(bodyA);
    const ConvexShape& shapeB = convexShapeOf(bodyB);
    const float radii = shapeA.m_radius + shapeB.m_radius;

    const float startTime = collisionInput.m_stepInfo.startTime;
    const float endTime = collisionInput.m_stepInfo.endTime;
    const float stepLength = collisionInput.m_stepInfo.deltaTime;
    // The walk stops once the surfaces are this close to the target separation.
    const float accuracy = std::max(allowedPenetration * config.toiAccuracyFactor, config.minToiAccuracy);

    Vector4 normal = separatingNormal;
    float distance = normal.w;
    if (distance <= minSeparation)
        return;   // already as close as allowed at the start: the regular contact handles it

    float time = startTime;
    Transform transformA = bodyTransform(bodyA);
    Vector4 closestOnA;   // A's space, core
    bool haveClosest = false;
    bool impact = false;
    for (int iteration = 0; iteration < kMaxIterations; ++iteration) {
        const float approach = maxApproachDuringStep(bodyA, bodyB, collisionInput, normal);
        if (approach <= 0.0f)
            break;   // not closing along the current normal
        const float advance = (distance - toiSeparation) / approach * stepLength;
        time += advance;
        if (time >= endTime)
            break;

        Transform transformB;
        approxTransformAt(motionA.sweptTransform, startTime, time - startTime, transformA);
        approxTransformAt(motionB.sweptTransform, startTime, time - startTime, transformB);
        Transform aTb;
        aTb.setMulInverseMul(transformA, transformB);

        gsk::Simplex simplex;
        simplex.load(featureCache, shapeA, shapeB);
        Vector4 local;
        const int status = gsk::getClosestFeature(simplex, shapeA, shapeB, aTb, local, closestOnA);
        if (simplex.featureChanged)
            gsk::storeFeature(simplex, featureCache);
        if (status != gsk::kStatusPenetrating) {
            // From the feature itself rather than from the search, which stops a little early.
            Vector4 verticesB[4];
            for (int i = 0; i < simplex.dimB; ++i)
                verticesB[i] = transformedPos(aTb, simplex.verticesB[i]);
            Vector4 exact, onA;
            if (gsk::featureSeparation(simplex.dimA, simplex.dimB, simplex.verticesA, verticesB, local, exact, onA)
                && std::fabs(exact.w - local.w) < 1e-3f) {
                local = exact;
                closestOnA = onA;
            }
        }
        if (status == gsk::kStatusPenetrating) {
            // Overshot into the cores: report the impact here with the last normal.
            impact = true;
            haveClosest = false;
            break;
        }
        normal = transformA.rotation.multiply(local);
        distance = local.w - radii;
        normal.w = distance;
        haveClosest = true;
        if (distance < toiSeparation + accuracy) {
            impact = true;
            break;
        }
    }
    separatingNormal = normal;
    if (!impact || !(time < output.toi.time))
        return;

    // The contact point on B's surface, the normal from B to A.
    ContactPoint point;
    Vector4 worldNormal = normal;
    worldNormal.w = 0.0f;
    if (haveClosest) {
        const Vector4 coreA = transformedPos(transformA, closestOnA);
        point.position = coreA - worldNormal * (shapeA.m_radius + distance);
    } else {
        point.position = transformA.translation;
    }
    point.separatingNormal = worldNormal;
    point.separatingNormal.w = distance;

    // Closing speed along the normal at the impact (negative while approaching).
    const Vector4 travelA = motionA.sweptTransform.centerOfMass1 - motionA.sweptTransform.centerOfMass0;
    const Vector4 travelB = motionB.sweptTransform.centerOfMass1 - motionB.sweptTransform.centerOfMass0;
    float projectedVelocity = (travelA - travelB).dot3(worldNormal) * collisionInput.m_stepInfo.invDeltaTime;

    ToiContactPointProperties properties;
    if (input.contactMgr->addToi(bodyA, bodyB, collisionInput, output, time, point, &featureCache,
                                 projectedVelocity, properties) != 0)
        return;
    if (output.toi.time != ProcessCollisionOutput::ToiInfo().time)
        input.contactMgr->removeToi(*output.constraintOwner, output.toi.properties);
    output.toi.contactPoint = point;
    output.toi.time = time;
    output.toi.separatingVelocity = projectedVelocity;
    static_assert(sizeof(GskFeatureCache) <= sizeof(output.toi.gskCache));
    std::memcpy(output.toi.gskCache, &featureCache, sizeof(GskFeatureCache));
    output.toi.properties = properties;
}

} // namespace hk

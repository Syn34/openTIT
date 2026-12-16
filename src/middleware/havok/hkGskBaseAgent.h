// hkpGskBaseAgent / hkpGskConvexConvexAgent: the GSK convex-convex pair agent in its
// object ("agent2") form. The agent keeps the pair's closest-feature cache, the last
// separating normal (for the time-of-impact early-out) and the contact manifold.
#pragma once
#include "middleware/havok/hkCollisionAgents.h"
#include "middleware/havok/hkGsk.h"

namespace hk {

class GskBaseAgent : public CollisionAgent {
public:
    // Starts the feature cache for the pair (a triangle B is taken whole) and marks the
    // separating normal as unknown.
    GskBaseAgent(const CdBody& bodyA, const CdBody& bodyB, ContactMgr* mgr);

    // The pair's separating normal (world, w = surface distance) from `cache`, which is
    // updated to the new closest feature. `earlyOutTolerance` is not used.
    static void calcSeparatingNormal(const CdBody& bodyA, const CdBody& bodyB, float earlyOutTolerance,
                                     GskFeatureCache& cache, Vector4& separatingNormalOut);

    // One-off queries (agent form, slots 4/5): they reuse and update the pair's cache.
    // getPenetrations also refreshes the separating normal.
    void getPenetrations(const CdBody& a, const CdBody& b, const CollisionInput& input,
                         CdBodyPairCollector& collector) override;
    void getClosestPoints(const CdBody& a, const CdBody& b, const CollisionInput& input,
                          CdPointCollector& collector) override;

    // The same queries without an agent: a fresh feature cache per call.
    static void staticGetPenetrations(const CdBody& a, const CdBody& b, const CollisionInput& input,
                                      CdBodyPairCollector& collector);
    // NOTE: overlapping cores report no point here (the console runs the solver without
    // penetration resolution). Triangle welding of the normal (shape vslot 0x38) is not
    // done: the port's triangle shapes carry no welding data.
    static void staticGetClosestPoints(const CdBody& a, const CdBody& b, const CollisionInput& input,
                                       CdPointCollector& collector);

protected:
    ContactMgr& contactMgr() const { return *static_cast<ContactMgr*>(m_contactMgr); }

    GskFeatureCache m_cache;                  // +0x0C
    float m_timeOfSeparatingNormal = -1.0f;   // +0x18
    float m_allowedPenetration = 0.0f;        // +0x1C the smaller of the two bodies' values
    Vector4 m_separatingNormal;               // +0x20 w = -1 until computed
};

class GskConvexConvexAgent : public GskBaseAgent {
public:
    GskConvexConvexAgent(const CdBody& bodyA, const CdBody& bodyB, ContactMgr* mgr);

    // Gives the manifold's points back to the contact manager and deletes the agent.
    void cleanup(CollisionConstraintOwner& owner) override;
    // Skips the GSK update while the separating normal, moved by the bodies' motion over
    // the step, keeps the pair beyond the collision tolerance; otherwise a full update.
    void processCollision(const CdBody& a, const CdBody& b, const ProcessCollisionInput& input,
                          ProcessCollisionOutput& output) override;
    // One full GSK update of the manifold (no time-of-impact early-out).
    void processCollisionNoTim(const CdBody& a, const CdBody& b, const ProcessCollisionInput& input, bool forceAdd,
                               ProcessCollisionOutput& output);

protected:
    GskManifold m_manifold;   // +0x30
};

// hkpPredGskfAgent: the GSK convex-convex agent with time-of-impact handling. Before the
// regular update it estimates the pair's distance at the step's end; a pair that would
// sink deeper than allowed gets the predictive step (a time-of-impact event), a pair that
// stays clearly apart only refreshes its manifold points, and one far apart drops them.
class PredGskfAgent : public GskConvexConvexAgent {
public:
    using GskConvexConvexAgent::GskConvexConvexAgent;

    void processCollision(const CdBody& a, const CdBody& b, const ProcessCollisionInput& input,
                          ProcessCollisionOutput& output) override;
};

} // namespace hk

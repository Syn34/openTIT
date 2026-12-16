// hkpConvexListAgent: a convex body (A) against a convex list shape (B). While A stays
// outside the list's hull the pair runs as a GSK convex-convex agent on the hull (points
// renamed to the child they lie on); once A sinks into the hull, or a point cannot be
// given to a single child, the agent switches to list mode and runs A against every
// child in an agent1n stream track, testing every step whether A has left the hull again.
// hkpSymmetricAgent<hkpConvexListAgent> handles the list as body A.
#pragma once
#include "middleware/havok/hkAgent1nMachine.h"
#include "middleware/havok/hkGskBaseAgent.h"

namespace hk {

class ConvexListAgent : public GskConvexConvexAgent {
public:
    static constexpr int kConvexListType = 0x1A;   // hkcdShapeType::CONVEX_LIST
    static constexpr int kConvexType = 0x17;

    ConvexListAgent(const CdBody& convexBody, const CdBody& listBody, const CollisionInput& input, ContactMgr* mgr);

    void getPenetrations(const CdBody& a, const CdBody& b, const CollisionInput& input,
                         CdBodyPairCollector& collector) override;
    void getClosestPoints(const CdBody& a, const CdBody& b, const CollisionInput& input,
                          CdPointCollector& collector) override;
    void linearCast(const CdBody& a, const CdBody& b, const LinearCastCollisionInput& input,
                    CdPointCollector& collector, CdPointCollector* startCollector) override;
    void processCollision(const CdBody& a, const CdBody& b, const ProcessCollisionInput& input,
                          ProcessCollisionOutput& output) override;
    void updateShapeCollectionFilter(const CdBody& a, const CdBody& b, const CollisionInput& input,
                                     CollisionConstraintOwner& owner) override;
    void cleanup(CollisionConstraintOwner& owner) override;
    void invalidateTim(const CollisionInput& input) override;
    void warpTime(float oldTime, float newTime, const CollisionInput& input) override;

    // Agent-less queries with the list as B: the hull first, the children only when the
    // hull is reached.
    static void staticGetPenetrations(const CdBody& a, const CdBody& b, const CollisionInput& input,
                                      CdBodyPairCollector& collector);
    static void staticGetClosestPoints(const CdBody& a, const CdBody& b, const CollisionInput& input,
                                       CdPointCollector& collector);
    static void staticLinearCast(const CdBody& a, const CdBody& b, const LinearCastCollisionInput& input,
                                 CdPointCollector& collector, CdPointCollector* startCollector);
    // The same with the list as A.
    static void symmetricStaticGetPenetrations(const CdBody& a, const CdBody& b, const CollisionInput& input,
                                               CdBodyPairCollector& collector);
    static void symmetricStaticGetClosestPoints(const CdBody& a, const CdBody& b, const CollisionInput& input,
                                                CdPointCollector& collector);
    static void symmetricStaticLinearCast(const CdBody& a, const CdBody& b, const LinearCastCollisionInput& input,
                                          CdPointCollector& collector, CdPointCollector* startCollector);

    // Create functions for (convex, list), (list, convex) and (list, list). Without a
    // contact manager (queries only) the pair gets a shape collection agent; the convex
    // list filter may also ask for the list to be handled child by child, or as a plain
    // convex shape.
    static CollisionAgent* create(const CdBody& a, const CdBody& b, const CollisionInput& input, ContactMgr* mgr);
    static CollisionAgent* createSymmetric(const CdBody& a, const CdBody& b, const CollisionInput& input,
                                           ContactMgr* mgr);
    static CollisionAgent* createListList(const CdBody& a, const CdBody& b, const CollisionInput& input,
                                          ContactMgr* mgr);
    static void registerAgent(CollisionDispatcher& dispatcher);

protected:
    void process(const CdBody& convexBody, const CdBody& listBody, const ProcessCollisionInput& input,
                 ProcessCollisionOutput& output);
    void switchToListMode(CollisionConstraintOwner& owner);
    void switchToGskMode(CollisionConstraintOwner& owner);
    void updateFilter(const CdBody& convexBody, const CdBody& listBody, const CollisionInput& input,
                      CollisionConstraintOwner& owner);

    const CollisionDispatcher* m_dispatcher = nullptr;   // +0x74
    bool m_inGskMode = true;                             // +0x78
    Agent1nTrack m_agentTrack;                           // list mode (shares the manifold's space on the console)
};

class SymmetricConvexListAgent : public ConvexListAgent {
public:
    using ConvexListAgent::ConvexListAgent;
    void getPenetrations(const CdBody& a, const CdBody& b, const CollisionInput& input,
                         CdBodyPairCollector& collector) override;
    void getClosestPoints(const CdBody& a, const CdBody& b, const CollisionInput& input,
                          CdPointCollector& collector) override;
    void linearCast(const CdBody& a, const CdBody& b, const LinearCastCollisionInput& input,
                    CdPointCollector& collector, CdPointCollector* startCollector) override;
    void processCollision(const CdBody& a, const CdBody& b, const ProcessCollisionInput& input,
                          ProcessCollisionOutput& output) override;
    void updateShapeCollectionFilter(const CdBody& a, const CdBody& b, const CollisionInput& input,
                                     CollisionConstraintOwner& owner) override;
};

} // namespace hk

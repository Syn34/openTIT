// hkpBvTreeAgent and its relatives: agents for a shape with a bounding-volume tree
// (MOPP, bv-compressed mesh, static compound, tri-sampled height field bv tree) as body
// B against anything. Each step A's box (in B's frame, grown by the tolerance and the
// motion of the step) is looked up in the tree; children entering the box get a child
// agent (or a filtered placeholder), children leaving it lose theirs.
//
// hkpSymmetricAgent<...> handles the tree as body A. hkpMoppAgent,
// hkpBvCompressedMeshAgent and hkpStaticCompoundAgent only differ from the plain tree
// agent in how the console casts A's box through their trees for a linear cast; the
// port's trees all answer box queries (BvTreeShape::queryAabb), so they share the
// generic cast. hkpBvTreeStreamAgent keeps its children in an agent1n stream track.
#pragma once
#include <vector>

#include "middleware/havok/hkAgent1nMachine.h"
#include "middleware/havok/hkCollisionAgents.h"
#include "middleware/havok/hkConvexShape.h"

namespace hk {

class BvTreeAgent : public CollisionAgent {
public:
    static constexpr int kBvTreeType = 0x16;                  // hkcdShapeType::BV_TREE
    static constexpr int kTriSampledHeightFieldBvTree = 0x07;
    static constexpr int kMoppType = 0x09;
    static constexpr int kStaticCompoundType = 0x10;
    static constexpr int kBvCompressedMeshType = 0x11;
    static constexpr int kConvexType = 0x17;

    // One child of the tree the agent currently follows; a null agent marks a child the
    // collision filter rejected (kept so it is not asked again every step).
    struct Partner {
        ShapeKey key;
        CollisionAgent* agent;
    };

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

    // Agent-less queries with the tree as B: every child under A's box (in B's frame,
    // grown by the tolerance) the filter lets collide with A is queried through the
    // dispatcher.
    static void staticGetPenetrations(const CdBody& a, const CdBody& b, const CollisionInput& input,
                                      CdBodyPairCollector& collector);
    static void staticGetClosestPoints(const CdBody& a, const CdBody& b, const CollisionInput& input,
                                       CdPointCollector& collector);
    // Every child under the box A sweeps along the path is cast against.
    static void staticLinearCast(const CdBody& a, const CdBody& b, const LinearCastCollisionInput& input,
                                 CdPointCollector& collector, CdPointCollector* startCollector);
    // The same with the tree as body A (results turned back round).
    static void symmetricStaticGetPenetrations(const CdBody& a, const CdBody& b, const CollisionInput& input,
                                               CdBodyPairCollector& collector);
    static void symmetricStaticGetClosestPoints(const CdBody& a, const CdBody& b, const CollisionInput& input,
                                                CdPointCollector& collector);
    static void symmetricStaticLinearCast(const CdBody& a, const CdBody& b, const LinearCastCollisionInput& input,
                                          CdPointCollector& collector, CdPointCollector* startCollector);

    // Create functions: tree as B, tree as A, and two trees (the body with the larger
    // object radius is taken as the tree).
    static CollisionAgent* create(const CdBody& a, const CdBody& b, const CollisionInput& input, ContactMgr* mgr);
    static CollisionAgent* createSymmetric(const CdBody& a, const CdBody& b, const CollisionInput& input,
                                           ContactMgr* mgr);
    static CollisionAgent* createTreeTree(const CdBody& a, const CdBody& b, const CollisionInput& input,
                                          ContactMgr* mgr);

    // The registrations: bv tree / tri-sampled height field bv tree, MOPP, bv-compressed
    // mesh, static compound.
    static void registerAgent(CollisionDispatcher& dispatcher);
    static void registerMoppAgent(CollisionDispatcher& dispatcher);
    static void registerBvCompressedMeshAgent(CollisionDispatcher& dispatcher);
    static void registerStaticCompoundAgent(CollisionDispatcher& dispatcher);

    explicit BvTreeAgent(ContactMgr* mgr);

protected:
    // Brings the partner list in line with the sorted `hits` of this step.
    void updatePartners(const CdBody& a, const CdBody& b, const CollisionInput& input,
                        const std::vector<ShapeKey>& hits, CollisionConstraintOwner& owner);

    std::vector<Partner> m_partners;   // +0x0C, ascending keys
    Aabb m_cachedAabb;                 // +0x20 the box the partner list was built for (in B's frame)
};

class SymmetricBvTreeAgent : public BvTreeAgent {
public:
    using BvTreeAgent::BvTreeAgent;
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

// hkpBvTreeStreamAgent: a tree (B) against a convex body (A) whose children run in an
// agent1n stream track.
class BvTreeStreamAgent : public CollisionAgent {
public:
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

    static CollisionAgent* create(const CdBody& a, const CdBody& b, const CollisionInput& input, ContactMgr* mgr);
    static CollisionAgent* createSymmetric(const CdBody& a, const CdBody& b, const CollisionInput& input,
                                           ContactMgr* mgr);
    // (tree, convex) flipped and (convex, tree) for bv trees / MOPPs.
    static void registerAgent(CollisionDispatcher& dispatcher);
    static void registerMoppAgent(CollisionDispatcher& dispatcher);

    BvTreeStreamAgent(const CollisionInput& input, ContactMgr* mgr);

protected:
    void processTrack(const CdBody& a, const CdBody& b, const ProcessCollisionInput& input,
                      ProcessCollisionOutput& output);
    void updateTrackFilter(const CdBody& a, const CdBody& b, const CollisionInput& input,
                           CollisionConstraintOwner& owner);

    const CollisionDispatcher* m_dispatcher = nullptr;   // +0x0C
    Agent1nTrack m_agentTrack;                           // +0x10
    Aabb m_cachedAabb;                                   // +0x20
};

class SymmetricBvTreeStreamAgent : public BvTreeStreamAgent {
public:
    using BvTreeStreamAgent::BvTreeStreamAgent;
    void linearCast(const CdBody& a, const CdBody& b, const LinearCastCollisionInput& input,
                    CdPointCollector& collector, CdPointCollector* startCollector) override;
    void processCollision(const CdBody& a, const CdBody& b, const ProcessCollisionInput& input,
                          ProcessCollisionOutput& output) override;
    void updateShapeCollectionFilter(const CdBody& a, const CdBody& b, const CollisionInput& input,
                                     CollisionConstraintOwner& owner) override;
    void getPenetrations(const CdBody& a, const CdBody& b, const CollisionInput& input,
                         CdBodyPairCollector& collector) override;
    void getClosestPoints(const CdBody& a, const CdBody& b, const CollisionInput& input,
                          CdPointCollector& collector) override;
};

} // namespace hk

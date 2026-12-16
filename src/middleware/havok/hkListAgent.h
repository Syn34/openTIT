// hkpListAgent: the agent2 for a list shape (body B) against anything. Unlike the
// shape collection agent it keeps its child agents in an agent1n stream track, so the
// children are run by the stream machine (with TIMs, welding of potential contacts and
// filtering placeholders). hkpSymmetricAgent<hkpListAgent> handles the list as body A.
#pragma once
#include "middleware/havok/hkAgent1nMachine.h"
#include "middleware/havok/hkCollisionAgents.h"

namespace hk {

class ListAgent : public CollisionAgent {
public:
    static constexpr int kListShapeType = 0x08;   // hkcdShapeType::LIST

    void processCollision(const CdBody& a, const CdBody& b, const ProcessCollisionInput& input,
                          ProcessCollisionOutput& output) override;
    void updateShapeCollectionFilter(const CdBody& a, const CdBody& b, const CollisionInput& input,
                                     CollisionConstraintOwner& owner) override;
    void cleanup(CollisionConstraintOwner& owner) override;
    void invalidateTim(const CollisionInput& input) override;
    void warpTime(float oldTime, float newTime, const CollisionInput& input) override;
    // The one-off queries are the collection agent's agent-less ones (list as B).
    void getPenetrations(const CdBody& a, const CdBody& b, const CollisionInput& input,
                         CdBodyPairCollector& collector) override;
    void getClosestPoints(const CdBody& a, const CdBody& b, const CollisionInput& input,
                          CdPointCollector& collector) override;
    void linearCast(const CdBody& a, const CdBody& b, const LinearCastCollisionInput& input,
                    CdPointCollector& collector, CdPointCollector* startCollector) override;

    static CollisionAgent* create(const CdBody& a, const CdBody& b, const CollisionInput& input, ContactMgr* mgr);
    // Registers (list, any) flipped and (any, list).
    static void registerAgent(CollisionDispatcher& dispatcher);

protected:
    ListAgent(const CollisionInput& input, ContactMgr* mgr);
    // One step of A against the enabled children of list B.
    void processTrack(const CdBody& a, const CdBody& b, const ProcessCollisionInput& input,
                      ProcessCollisionOutput& output);
    void updateTrackFilter(const CdBody& a, const CdBody& b, const CollisionInput& input,
                           CollisionConstraintOwner& owner);

    const CollisionDispatcher* m_dispatcher = nullptr;   // +0x0C
    Agent1nTrack m_agentTrack;                           // +0x10
};

// The list is body A: the track holds (A's children, B) run with the bodies swapped.
class SymmetricListAgent : public ListAgent {
public:
    using ListAgent::ListAgent;
    void processCollision(const CdBody& a, const CdBody& b, const ProcessCollisionInput& input,
                          ProcessCollisionOutput& output) override;
    void updateShapeCollectionFilter(const CdBody& a, const CdBody& b, const CollisionInput& input,
                                     CollisionConstraintOwner& owner) override;
    void getPenetrations(const CdBody& a, const CdBody& b, const CollisionInput& input,
                         CdBodyPairCollector& collector) override;
    void getClosestPoints(const CdBody& a, const CdBody& b, const CollisionInput& input,
                          CdPointCollector& collector) override;
    void linearCast(const CdBody& a, const CdBody& b, const LinearCastCollisionInput& input,
                    CdPointCollector& collector, CdPointCollector* startCollector) override;

    static CollisionAgent* create(const CdBody& a, const CdBody& b, const CollisionInput& input, ContactMgr* mgr);
};

} // namespace hk

// hkpHeightFieldAgent: a convex shape (A), seen as its collision spheres, against a height
// field (B).
#pragma once
#include <vector>

#include "middleware/havok/hkCollisionAgents.h"

namespace hk {

class HeightFieldAgent : public CollisionAgent {
public:
    // Keeps one contact id per collision sphere of A.
    HeightFieldAgent(const CdBody& convex, ContactMgr* mgr);

    // The pair overlaps when one sphere does.
    void getPenetrations(const CdBody& a, const CdBody& b, const CollisionInput& input,
                         CdBodyPairCollector& collector) override;
    // One point per sphere within the tolerance.
    void getClosestPoints(const CdBody& a, const CdBody& b, const CollisionInput& input,
                          CdPointCollector& collector) override;
    void linearCast(const CdBody& a, const CdBody& b, const LinearCastCollisionInput& input,
                    CdPointCollector& collector, CdPointCollector* startCollector) override;
    void processCollision(const CdBody& a, const CdBody& b, const ProcessCollisionInput& input,
                          ProcessCollisionOutput& output) override;
    void cleanup(CollisionConstraintOwner& owner) override;

    static void staticGetPenetrations(const CdBody& a, const CdBody& b, const CollisionInput& input,
                                      CdBodyPairCollector& collector);
    static void staticGetClosestPoints(const CdBody& a, const CdBody& b, const CollisionInput& input,
                                       CdPointCollector& collector);
    static void staticLinearCast(const CdBody& a, const CdBody& b, const LinearCastCollisionInput& input,
                                 CdPointCollector& collector, CdPointCollector* startCollector);
    static CollisionAgent* create(const CdBody& a, const CdBody& b, const CollisionInput& input, ContactMgr* mgr);
    // (height field, sphere rep) flipped and (sphere rep, height field).
    static void registerAgent(CollisionDispatcher& dispatcher);

protected:
    void process(const CdBody& convex, const CdBody& heightField, const ProcessCollisionInput& input,
                 ProcessCollisionOutput& output, bool flipped);

private:
    std::vector<ContactPointId> m_contactPointIds;   // +0x0C
};

// The same with the height field as body A (hkpSymmetricAgentLinearCast).
class SymmetricHeightFieldAgent : public HeightFieldAgent {
public:
    using HeightFieldAgent::HeightFieldAgent;

    void getPenetrations(const CdBody& a, const CdBody& b, const CollisionInput& input,
                         CdBodyPairCollector& collector) override;
    void getClosestPoints(const CdBody& a, const CdBody& b, const CollisionInput& input,
                          CdPointCollector& collector) override;
    void linearCast(const CdBody& a, const CdBody& b, const LinearCastCollisionInput& input,
                    CdPointCollector& collector, CdPointCollector* startCollector) override;
    void processCollision(const CdBody& a, const CdBody& b, const ProcessCollisionInput& input,
                          ProcessCollisionOutput& output) override;

    static void staticGetPenetrations(const CdBody& a, const CdBody& b, const CollisionInput& input,
                                      CdBodyPairCollector& collector);
    static void staticGetClosestPoints(const CdBody& a, const CdBody& b, const CollisionInput& input,
                                       CdPointCollector& collector);
    static void staticLinearCast(const CdBody& a, const CdBody& b, const LinearCastCollisionInput& input,
                                 CdPointCollector& collector, CdPointCollector* startCollector);
    static CollisionAgent* create(const CdBody& a, const CdBody& b, const CollisionInput& input, ContactMgr* mgr);
};

} // namespace hk

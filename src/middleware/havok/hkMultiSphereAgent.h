// hkpMultiSphereAgent: body A is a multi-sphere shape; each of its spheres becomes a
// sphere body (A's motion moved to the sphere's centre) with its own child agent against
// B. hkpSymmetricAgent<hkpMultiSphereAgent> handles the multi-sphere as body B.
#pragma once
#include "middleware/havok/hkCollisionAgents.h"

namespace hk {

class MultiSphereAgent : public ShapeCollectionAgent {
public:
    static constexpr int kShapeType = 0x19;   // hkcdShapeType::MULTI_SPHERE

    void processCollision(const CdBody& a, const CdBody& b, const ProcessCollisionInput& input,
                          ProcessCollisionOutput& output) override;
    void getPenetrations(const CdBody& a, const CdBody& b, const CollisionInput& input,
                         CdBodyPairCollector& collector) override;
    void getClosestPoints(const CdBody& a, const CdBody& b, const CollisionInput& input,
                          CdPointCollector& collector) override;
    void linearCast(const CdBody& a, const CdBody& b, const LinearCastCollisionInput& input,
                    CdPointCollector& collector, CdPointCollector* startCollector) override;
    // The spheres are not filtered, so there is nothing to update; no TIMs are kept.
    void updateShapeCollectionFilter(const CdBody&, const CdBody&, const CollisionInput&,
                                     CollisionConstraintOwner&) override {}
    void invalidateTim(const CollisionInput&) override {}
    void warpTime(float, float, const CollisionInput&) override {}

    static CollisionAgent* create(const CdBody& a, const CdBody& b, const CollisionInput& input, ContactMgr* mgr);
    static void staticGetPenetrations(const CdBody& a, const CdBody& b, const CollisionInput& input,
                                      CdBodyPairCollector& collector);
    static void staticGetClosestPoints(const CdBody& a, const CdBody& b, const CollisionInput& input,
                                       CdPointCollector& collector);
    static void staticLinearCast(const CdBody& a, const CdBody& b, const LinearCastCollisionInput& input,
                                 CdPointCollector& collector, CdPointCollector* startCollector);

    // Registers (any, multi-sphere) flipped and (multi-sphere, any).
    static void registerAgent(CollisionDispatcher& dispatcher);

protected:
    void createSphereAgents(const CdBody& a, const CdBody& b, const CollisionInput& input);
};

class SymmetricMultiSphereAgent : public MultiSphereAgent {
public:
    void processCollision(const CdBody& a, const CdBody& b, const ProcessCollisionInput& input,
                          ProcessCollisionOutput& output) override;
    void getPenetrations(const CdBody& a, const CdBody& b, const CollisionInput& input,
                         CdBodyPairCollector& collector) override;
    void getClosestPoints(const CdBody& a, const CdBody& b, const CollisionInput& input,
                          CdPointCollector& collector) override;
    void linearCast(const CdBody& a, const CdBody& b, const LinearCastCollisionInput& input,
                    CdPointCollector& collector, CdPointCollector* startCollector) override;

    static CollisionAgent* create(const CdBody& a, const CdBody& b, const CollisionInput& input, ContactMgr* mgr);
    static void staticGetPenetrations(const CdBody& a, const CdBody& b, const CollisionInput& input,
                                      CdBodyPairCollector& collector);
    static void staticGetClosestPoints(const CdBody& a, const CdBody& b, const CollisionInput& input,
                                       CdPointCollector& collector);
    static void staticLinearCast(const CdBody& a, const CdBody& b, const LinearCastCollisionInput& input,
                                 CdPointCollector& collector, CdPointCollector* startCollector);
};

} // namespace hk

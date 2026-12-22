// The specialised agents for primitive pairs the dispatcher registers on top of the GSK
// convex-convex agent: hkpSphereTriangleAgent and hkpCapsuleTriangleAgent (and their
// hkpSymmetricAgentLinearCast versions with the triangle as body A), on the
// hkpIterativeLinearCastAgent base that casts by repeated closest-point queries.
//
// Contact points follow the agents' convention: the position on B's surface, the normal
// from B towards A, w the signed distance between the surfaces.
#pragma once
#include "middleware/havok/hkAgent3Bridge.h"
#include "middleware/havok/hkCollisionAgents.h"

namespace hk {

// hkpIterativeLinearCastAgent: an agent whose linear cast advances A along the path by
// repeated getClosestPoints calls of its own.
class IterativeLinearCastAgent : public CollisionAgent {
public:
    void linearCast(const CdBody& a, const CdBody& b, const LinearCastCollisionInput& input,
                    CdPointCollector& collector, CdPointCollector* startCollector) override;
};

// A sphere (A) against a triangle (B): one contact point, kept while the sphere is within
// the tolerance of the triangle.
class SphereTriangleAgent : public IterativeLinearCastAgent {
public:
    void getPenetrations(const CdBody& a, const CdBody& b, const CollisionInput& input,
                         CdBodyPairCollector& collector) override;
    void getClosestPoints(const CdBody& a, const CdBody& b, const CollisionInput& input,
                          CdPointCollector& collector) override;
    void processCollision(const CdBody& a, const CdBody& b, const ProcessCollisionInput& input,
                          ProcessCollisionOutput& output) override;
    void cleanup(CollisionConstraintOwner& owner) override;

    static void staticGetPenetrations(const CdBody& a, const CdBody& b, const CollisionInput& input,
                                      CdBodyPairCollector& collector);
    static void staticGetClosestPoints(const CdBody& a, const CdBody& b, const CollisionInput& input,
                                       CdPointCollector& collector);
    static CollisionAgent* create(const CdBody& a, const CdBody& b, const CollisionInput& input, ContactMgr* mgr);
    // (triangle, sphere) flipped and (sphere, triangle), agent2 tables only.
    static void registerAgent(CollisionDispatcher& dispatcher);

protected:
    void process(const CdBody& sphere, const CdBody& triangle, const ProcessCollisionInput& input,
                 ProcessCollisionOutput& output, bool flipped);

    ContactPointId m_contactPointId = 0xFFFF;   // +0x0C
};

class SymmetricSphereTriangleAgent : public SphereTriangleAgent {
public:
    void getPenetrations(const CdBody& a, const CdBody& b, const CollisionInput& input,
                         CdBodyPairCollector& collector) override;
    void getClosestPoints(const CdBody& a, const CdBody& b, const CollisionInput& input,
                          CdPointCollector& collector) override;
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

// A capsule (A) against a triangle (B): up to three contact points (each end of the
// capsule's segment and the segment's closest point).
class CapsuleTriangleAgent : public IterativeLinearCastAgent {
public:
    static constexpr int kMaxPoints = 3;

    void getPenetrations(const CdBody& a, const CdBody& b, const CollisionInput& input,
                         CdBodyPairCollector& collector) override;
    void getClosestPoints(const CdBody& a, const CdBody& b, const CollisionInput& input,
                          CdPointCollector& collector) override;
    void processCollision(const CdBody& a, const CdBody& b, const ProcessCollisionInput& input,
                          ProcessCollisionOutput& output) override;
    void cleanup(CollisionConstraintOwner& owner) override;

    static void staticGetPenetrations(const CdBody& a, const CdBody& b, const CollisionInput& input,
                                      CdBodyPairCollector& collector);
    static void staticGetClosestPoints(const CdBody& a, const CdBody& b, const CollisionInput& input,
                                       CdPointCollector& collector);
    static CollisionAgent* create(const CdBody& a, const CdBody& b, const CollisionInput& input, ContactMgr* mgr);
    // (triangle, capsule) flipped and (capsule, triangle), agent2 tables only.
    static void registerAgent(CollisionDispatcher& dispatcher);

protected:
    void process(const CdBody& capsule, const CdBody& triangle, const ProcessCollisionInput& input,
                 ProcessCollisionOutput& output, bool flipped);

    ContactPointId m_contactPointIds[kMaxPoints] = {0xFFFF, 0xFFFF, 0xFFFF};   // +0x0C
};

class SymmetricCapsuleTriangleAgent : public CapsuleTriangleAgent {
public:
    void getPenetrations(const CdBody& a, const CdBody& b, const CollisionInput& input,
                         CdBodyPairCollector& collector) override;
    void getClosestPoints(const CdBody& a, const CdBody& b, const CollisionInput& input,
                          CdPointCollector& collector) override;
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

// hkpCapsuleTriangleAgent3: the same pair as an agent3 (a stream entry instead of a heap
// object).
namespace CapsuleTriangleAgent3 {
struct Data {
    ContactPointId contactPointIds[CapsuleTriangleAgent::kMaxPoints] = {0xFFFF, 0xFFFF, 0xFFFF};   // +0x00
};
void* process(const Agent3ProcessInput& input, AgentEntry* entry, void* agentData, Vector4* separatingNormal,
              ProcessCollisionOutput& output);
} // namespace CapsuleTriangleAgent3

} // namespace hk

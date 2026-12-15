// Collision agents and contact managers that wrap a child: hkpTransformAgent (and its
// hkpSymmetricAgent instantiation) and hkpMapPointsToSubShapeContactMgr.
//
// The port's narrow phase lives in sly::physics; these classes model the Havok agent
// interfaces so the wrappers' forwarding behaviour is kept: every call a wrapper does
// not need to change is passed straight to the child it owns.
#pragma once
#include <cstdint>

#include "middleware/havok/hkMath.h"
#include "middleware/havok/hkReferencedObject.h"

namespace hk {

// Opaque narrow-phase context types (only passed through).
struct CollisionConstraintOwner;
struct CollisionInput;
struct ProcessCollisionInput;
struct ProcessCollisionOutput;
struct ContactPoint;
struct ContactPointProperties;
struct ToiProperties;
struct ConstraintOwner;
struct LinearCastCollisionInput;
class CdPointCollector;

// hkpCdBodyPairCollector: receives overlapping body pairs; m_earlyOut stops the query.
class CdBodyPairCollector {
public:
    virtual ~CdBodyPairCollector() = default;
    virtual void addCdBodyPair(const struct CdBody& a, const struct CdBody& b) = 0;

    bool m_earlyOut = false;
};
using ContactPointId = std::uint16_t;
using Result = int;   // hkResult: 0 = success

// hkpCdBody: a shape in the collision tree with its world transform and parent.
struct CdBody {
    const void* shape = nullptr;
    std::uint32_t shapeKey = 0;
    const Transform* transform = nullptr;
    const CdBody* parent = nullptr;
};

// hkpTransformShape members the agent reads.
struct TransformShapeView {
    std::uint8_t shapeHeader[0x14];
    const void* childShape;     // +0x14 (single-shape container)
    std::uint8_t pad18[0x30 - 0x18];
    Transform transform;        // +0x30
};

// hkpCollisionAgent: the virtual interface wrappers forward through.
// NOTE: slot names follow the Havok 2011 header order as far as the forwarders show it.
class CollisionAgent : public ReferencedObject {
public:
    // Tells the agent its pair is going away; the agent deletes itself.
    virtual void cleanup(CollisionConstraintOwner& owner) = 0;
    virtual void processCollision(const CdBody& a, const CdBody& b, const ProcessCollisionInput& input,
                                  ProcessCollisionOutput& output) = 0;
    virtual void removePoint(ContactPointId id) {}
    virtual void commitPotential(ContactPointId id) {}
    virtual void createZombie(ContactPointId id) {}
    virtual void updateShapeCollectionFilter(const CdBody& a, const CdBody& b, const CollisionInput& input,
                                             CollisionConstraintOwner& owner) {}
    virtual void invalidateTim(const CollisionInput& input) {}
    // One-off queries between the two bodies: overlapping pairs, closest points and a
    // linear cast of A along its path.
    virtual void getPenetrations(const CdBody& a, const CdBody& b, const CollisionInput& input,
                                 CdBodyPairCollector& collector) {}
    virtual void getClosestPoints(const CdBody& a, const CdBody& b, const CollisionInput& input,
                                  CdPointCollector& collector) {}
    virtual void linearCast(const CdBody& a, const CdBody& b, const LinearCastCollisionInput& input,
                            CdPointCollector& collector, CdPointCollector* startCollector) {}

protected:
    void* m_contactMgr = nullptr;
};

// hkpTransformAgent: collides a transform shape by colliding its child shape in the
// combined frame.
class TransformAgent : public CollisionAgent {
public:
    void cleanup(CollisionConstraintOwner& owner) override;
    void processCollision(const CdBody& a, const CdBody& b, const ProcessCollisionInput& input,
                          ProcessCollisionOutput& output) override;
    void removePoint(ContactPointId id) override;
    void commitPotential(ContactPointId id) override;
    void createZombie(ContactPointId id) override;
    void updateShapeCollectionFilter(const CdBody& a, const CdBody& b, const CollisionInput& input,
                                     CollisionConstraintOwner& owner) override;
    void invalidateTim(const CollisionInput& input) override;
    void getPenetrations(const CdBody& a, const CdBody& b, const CollisionInput& input,
                         CdBodyPairCollector& collector) override;
    void getClosestPoints(const CdBody& a, const CdBody& b, const CollisionInput& input,
                          CdPointCollector& collector) override;
    void linearCast(const CdBody& a, const CdBody& b, const LinearCastCollisionInput& input,
                    CdPointCollector& collector, CdPointCollector* startCollector) override;

protected:
    // Body A's transform shape child, placed by A's transform and the shape's own.
    struct ChildBody {
        Transform transform;
        CdBody body;
    };
    static void makeChildBody(const CdBody& a, ChildBody& out);
    CollisionAgent& childAgent() const { return *m_childAgent; }

private:

    CollisionAgent* m_childAgent = nullptr;
};

// hkpSymmetricAgentFlipBodyCollector: for agents run with the bodies swapped, reports
// each pair the right way round to the real collector and adopts its early-out.
class SymmetricAgentFlipBodyCollector : public CdBodyPairCollector {
public:
    explicit SymmetricAgentFlipBodyCollector(CdBodyPairCollector& collector) : m_collector(collector) {}
    void addCdBodyPair(const CdBody& a, const CdBody& b) override;

private:
    CdBodyPairCollector& m_collector;
};

// hkpSymmetricAgent<hkpTransformAgent>: the transform shape is body B; the transform
// agent runs with the bodies swapped.
class SymmetricTransformAgent : public TransformAgent {
public:
    void getPenetrations(const CdBody& a, const CdBody& b, const CollisionInput& input,
                         CdBodyPairCollector& collector) override;
};

// hkpContactMgr: receives the contact points an agent produces.
class ContactMgr : public ReferencedObject {
public:
    virtual ContactPointId addContactPoint(const CdBody& a, const CdBody& b, const ProcessCollisionInput& input,
                                           ProcessCollisionOutput& output, const void* gskCache,
                                           ContactPoint& point) = 0;
    virtual Result reserveContactPoints(int numPoints) = 0;
    virtual void removeContactPoint(ContactPointId id, ConstraintOwner& owner) = 0;
    virtual void processContact(const void* collidableA, const void* collidableB,
                                const ProcessCollisionInput& input, void* collisionData) = 0;
    virtual void removeToi(ConstraintOwner& owner, ContactPointProperties& properties) = 0;
    // NOTE: name uncertain (slot after removeToi).
    virtual void cleanup() = 0;

protected:
    std::uint8_t m_type = 0;
};

// hkpMapPointsToSubShapeContactMgr: renames the shape keys of the points a convex-list
// agent reports, then hands them to the real contact manager.
class MapPointsToSubShapeContactMgr : public ContactMgr {
public:
    Result reserveContactPoints(int numPoints) override;
    void removeContactPoint(ContactPointId id, ConstraintOwner& owner) override;
    void processContact(const void* collidableA, const void* collidableB, const ProcessCollisionInput& input,
                        void* collisionData) override;
    void removeToi(ConstraintOwner& owner, ContactPointProperties& properties) override;
    void cleanup() override;

private:
    ContactMgr* m_contactMgr = nullptr;
};

} // namespace hk

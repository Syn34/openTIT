// Collision agents and contact managers that wrap a child: hkpTransformAgent (and its
// hkpSymmetricAgent instantiation) and hkpMapPointsToSubShapeContactMgr.
//
// The port's narrow phase lives in sly::physics; these classes model the Havok agent
// interfaces so the wrappers' forwarding behaviour is kept: every call a wrapper does
// not need to change is passed straight to the child it owns.
#pragma once
#include <cstdint>
#include <vector>

#include "middleware/havok/hkCollidable.h"
#include "middleware/havok/hkCollisionInput.h"
#include "middleware/havok/hkForwarders.h"
#include "middleware/havok/hkMath.h"
#include "middleware/havok/hkReferencedObject.h"

namespace hk {

// Opaque narrow-phase context types (only passed through).
struct CollisionConstraintOwner;
// hkpProcessCollisionInput: the collision input plus the step being simulated.
struct ProcessCollisionInput : CollisionInput {
    // hkStepInfo (console +0xB0)
    struct StepInfo {
        float startTime = 0.0f;
        float endTime = 0.0f;
        float deltaTime = 0.0f;
        float invDeltaTime = 0.0f;
    } m_stepInfo;
};
// hkpProcessCollisionOutput as the agents see it.
struct ProcessCollisionOutput {
    CollisionConstraintOwner* constraintOwner = nullptr;
};
struct ContactPoint;
struct ContactPointProperties;
struct ToiProperties;
struct ConstraintOwner;

// hkpCdBodyPairCollector: receives overlapping body pairs; m_earlyOut stops the query.
class CdBodyPairCollector {
public:
    virtual ~CdBodyPairCollector() = default;
    virtual void addCdBodyPair(const struct CdBody& a, const struct CdBody& b) = 0;

    bool m_earlyOut = false;
};
using ContactPointId = std::uint16_t;
using Result = int;   // hkResult: 0 = success

// hkpCdBody is hk::CdBody (hkCollidable.h); for agents its motion is the body's world
// transform.
inline const Transform& bodyTransform(const CdBody& body)
{
    return *static_cast<const Transform*>(body.m_motion);
}

// hkpTransformShape members the agent reads.
struct TransformShapeView {
    static constexpr std::uint8_t kShapeType = 0x0E;  // hkcdShapeType::TRANSFORM
    std::uint8_t shapeHeader[0x08];
    std::uint8_t type;          // +0x08 hkcdShapeType
    std::uint8_t pad09[0x14 - 0x09];
    const void* childShape;     // +0x14 (single-shape container)
    std::uint8_t pad18[0x20 - 0x18];
    Quaternion rotation;        // +0x20 the transform's rotation as a quaternion
    Transform transform;        // +0x30
};

// hkpCollisionAgent: the virtual interface wrappers forward through.
// NOTE: slot names follow the Havok 2011 header order as far as the forwarders show it.
class CollisionAgent : public ReferencedObject {
public:
    // One-off queries between the two bodies: overlapping pairs, closest points and a
    // linear cast of A along its path (slots 4-6).
    virtual void getPenetrations(const CdBody& a, const CdBody& b, const CollisionInput& input,
                                 CdBodyPairCollector& collector) {}
    virtual void getClosestPoints(const CdBody& a, const CdBody& b, const CollisionInput& input,
                                  CdPointCollector& collector) {}
    virtual void linearCast(const CdBody& a, const CdBody& b, const LinearCastCollisionInput& input,
                            CdPointCollector& collector, CdPointCollector* startCollector) {}
    // NOTE: on the console slot 7 is processCollision and slot 9 updateShapeCollectionFilter
    // (confirmed by the hkAgent3Bridge forwarders); the port's declaration order differs and
    // does not matter.
    virtual void updateShapeCollectionFilter(const CdBody& a, const CdBody& b, const CollisionInput& input,
                                             CollisionConstraintOwner& owner) {}
    // Tells the agent its pair is going away; the agent deletes itself (slot 8).
    virtual void cleanup(CollisionConstraintOwner& owner) = 0;
    virtual void processCollision(const CdBody& a, const CdBody& b, const ProcessCollisionInput& input,
                                  ProcessCollisionOutput& output) = 0;
    // Slots 10-14, as the hkpBvAgent forwarders show them: the time-of-impact state
    // calls take the collision input, the contact point calls a 16-bit point id.
    virtual void invalidateTim(const CollisionInput& input) {}
    virtual void warpTime(float oldTime, float newTime, const CollisionInput& input) {}
    virtual void removePoint(ContactPointId id) {}
    virtual void commitPotential(ContactPointId id) {}
    virtual void createZombie(ContactPointId id) {}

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
    void invalidateTim(const CollisionInput& input) override;
    void warpTime(float oldTime, float newTime, const CollisionInput& input) override;
    void removePoint(ContactPointId id) override;
    void commitPotential(ContactPointId id) override;
    void createZombie(ContactPointId id) override;
    void getPenetrations(const CdBody& a, const CdBody& b, const CollisionInput& input,
                         CdBodyPairCollector& collector) override;
    void getClosestPoints(const CdBody& a, const CdBody& b, const CollisionInput& input,
                          CdPointCollector& collector) override;
    void linearCast(const CdBody& a, const CdBody& b, const LinearCastCollisionInput& input,
                    CdPointCollector& collector, CdPointCollector* startCollector) override;

    // Registers the agent for (transform, any) and, flipped, (any, transform).
    static void registerAgent(CollisionDispatcher& dispatcher);
    // The dispatcher's create function: the child agent is made right away.
    static CollisionAgent* create(const CdBody& a, const CdBody& b, const CollisionInput& input, ContactMgr* mgr);
    // Agent-less versions: the dispatcher's static function for the child's type.
    static void staticGetPenetrations(const CdBody& a, const CdBody& b, const CollisionInput& input,
                                      CdBodyPairCollector& collector);
    static void staticGetClosestPoints(const CdBody& a, const CdBody& b, const CollisionInput& input,
                                       CdPointCollector& collector);
    static void staticLinearCast(const CdBody& a, const CdBody& b, const LinearCastCollisionInput& input,
                                 CdPointCollector& collector, CdPointCollector* startCollector);

protected:
    // Body A's transform shape child, placed by A's transform and the shape's own.
    struct ChildBody {
        Transform transform;
        CdBody body;
    };
    static void makeChildBody(const CdBody& a, ChildBody& out);
    CollisionAgent& childAgent() const { return *m_childAgent; }
    void setChildAgent(CollisionAgent* agent) { m_childAgent = agent; }

private:

    CollisionAgent* m_childAgent = nullptr;
};

// hkpBvAgent: tests the bounding volume shape of body A first; the child agent for the
// real shape exists only while the bounding volumes overlap.
class BvAgent : public CollisionAgent {
public:
    // Each query first asks whether B overlaps the bounding volume; only then is the
    // child agent (created on first use) asked the real question.
    void getPenetrations(const CdBody& a, const CdBody& b, const CollisionInput& input,
                         CdBodyPairCollector& collector) override;
    void getClosestPoints(const CdBody& a, const CdBody& b, const CollisionInput& input,
                          CdPointCollector& collector) override;
    void linearCast(const CdBody& a, const CdBody& b, const LinearCastCollisionInput& input,
                    CdPointCollector& collector, CdPointCollector* startCollector) override;
    // Apart, the child agent is dropped (its contacts go with it).
    void processCollision(const CdBody& a, const CdBody& b, const ProcessCollisionInput& input,
                          ProcessCollisionOutput& output) override;
    void updateShapeCollectionFilter(const CdBody& a, const CdBody& b, const CollisionInput& input,
                                     CollisionConstraintOwner& owner) override;
    void cleanup(CollisionConstraintOwner& owner) override;

    // Registers the agent for (bv, any) and, flipped, (any, bv).
    static void registerAgent(CollisionDispatcher& dispatcher);
    // The dispatcher's create function: an agent for the bounding volume right away,
    // none for the child yet.
    static CollisionAgent* create(const CdBody& a, const CdBody& b, const CollisionInput& input, ContactMgr* mgr);
    void invalidateTim(const CollisionInput& input) override;
    void warpTime(float oldTime, float newTime, const CollisionInput& input) override;
    void removePoint(ContactPointId id) override;
    void commitPotential(ContactPointId id) override;
    void createZombie(ContactPointId id) override;

    // The dispatcher's agent-less versions (no agents kept between calls).
    static void staticGetPenetrations(const CdBody& a, const CdBody& b, const CollisionInput& input,
                                      CdBodyPairCollector& collector);
    static void staticGetClosestPoints(const CdBody& a, const CdBody& b, const CollisionInput& input,
                                       CdPointCollector& collector);
    static void staticLinearCast(const CdBody& a, const CdBody& b, const LinearCastCollisionInput& input,
                                 CdPointCollector& collector, CdPointCollector* startCollector);

    // Bodies for the bounding volume (invalid key) and the child (key 0) of a bv shape
    // body, in its frame.
    static CdBody boundingVolumeBody(const CdBody& a);
    static CdBody childBody(const CdBody& a);

protected:
    bool boundingVolumeOverlaps(const CdBody& a, const CdBody& b, const CollisionInput& input) const;
    CollisionAgent& ensureChildAgent(const CdBody& child, const CdBody& b, const CollisionInput& input);

    CollisionAgent* m_boundingVolumeAgent = nullptr;   // +0x0C
    CollisionAgent* m_childAgent = nullptr;            // +0x10, null while apart
};

// hkpSymmetricAgent<hkpBvAgent>: the bv shape is body B; the bv agent runs with the
// bodies swapped and the results are turned back round.
class SymmetricBvAgent : public BvAgent {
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

    static CollisionAgent* create(const CdBody& a, const CdBody& b, const CollisionInput& input, ContactMgr* mgr);
    static void staticGetPenetrations(const CdBody& a, const CdBody& b, const CollisionInput& input,
                                      CdBodyPairCollector& collector);
    static void staticGetClosestPoints(const CdBody& a, const CdBody& b, const CollisionInput& input,
                                       CdPointCollector& collector);
    static void staticLinearCast(const CdBody& a, const CdBody& b, const LinearCastCollisionInput& input,
                                 CdPointCollector& collector, CdPointCollector* startCollector);
};

// hkpShapeCollectionAgent: body A is a shape collection; one child agent per child key
// collides that child (in A's frame, under A in the body hierarchy) against B.
class ShapeCollectionAgent : public CollisionAgent {
public:
    struct KeyAgentPair {
        ShapeKey key;
        CollisionAgent* agent;
    };

    void getPenetrations(const CdBody& a, const CdBody& b, const CollisionInput& input,
                         CdBodyPairCollector& collector) override;
    void getClosestPoints(const CdBody& a, const CdBody& b, const CollisionInput& input,
                          CdPointCollector& collector) override;
    void linearCast(const CdBody& a, const CdBody& b, const LinearCastCollisionInput& input,
                    CdPointCollector& collector, CdPointCollector* startCollector) override;
    void updateShapeCollectionFilter(const CdBody& a, const CdBody& b, const CollisionInput& input,
                                     CollisionConstraintOwner& owner) override;
    void cleanup(CollisionConstraintOwner& owner) override;
    void invalidateTim(const CollisionInput& input) override;
    void warpTime(float oldTime, float newTime, const CollisionInput& input) override;

    // The dispatcher's agent-less versions: every child key of A the input's filter
    // lets collide with B is queried through the dispatcher's static function for
    // the child's shape type.
    static void staticGetPenetrations(const CdBody& a, const CdBody& b, const CollisionInput& input,
                                      CdBodyPairCollector& collector);
    static void staticGetClosestPoints(const CdBody& a, const CdBody& b, const CollisionInput& input,
                                       CdPointCollector& collector);
    static void staticLinearCast(const CdBody& a, const CdBody& b, const LinearCastCollisionInput& input,
                                 CdPointCollector& collector, CdPointCollector* startCollector);

    std::vector<KeyAgentPair> m_agents;   // +0x0C

private:
    // Runs `fn(childBody, agent)` for each child agent (stopping when it returns false).
    template <class Fn>
    void forEachChild(const CdBody& a, Fn&& fn) const;
};

// hkpPhantomAgent's overlap query: the phantom callback shape overlaps whatever
// the broad phase brought to its agent, so the pair is reported as it stands.
void phantomAgentGetPenetrations(const CdBody& a, const CdBody& b, const CollisionInput& input,
                                 CdBodyPairCollector& collector);

// hkpBvTreeShape as its agent sees it: a shape container whose children are found
// through a bounding-volume tree.
class BvTreeShape : public Shape {
public:
    // Keys of the children whose bounding volumes overlap `aabb` (in the tree's frame).
    virtual void queryAabb(const Aabb& aabb, std::vector<ShapeKey>& hits) const = 0;
};

// hkpBvTreeAgent's agent-less queries: B's box (moved into A's frame, grown by the
// input's tolerance) picks A's candidate children from the tree; each one the filter
// lets collide with B is queried through the dispatcher.
namespace BvTreeAgent {
void staticGetPenetrations(const CdBody& a, const CdBody& b, const CollisionInput& input,
                           CdBodyPairCollector& collector);
void staticGetClosestPoints(const CdBody& a, const CdBody& b, const CollisionInput& input,
                            CdPointCollector& collector);
// The same with the tree as body B (results turned back round).
void symmetricStaticGetPenetrations(const CdBody& a, const CdBody& b, const CollisionInput& input,
                                    CdBodyPairCollector& collector);
void symmetricStaticGetClosestPoints(const CdBody& a, const CdBody& b, const CollisionInput& input,
                                     CdPointCollector& collector);
} // namespace BvTreeAgent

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
    void processCollision(const CdBody& a, const CdBody& b, const ProcessCollisionInput& input,
                          ProcessCollisionOutput& output) override;
    void getClosestPoints(const CdBody& a, const CdBody& b, const CollisionInput& input,
                          CdPointCollector& collector) override;
    void getPenetrations(const CdBody& a, const CdBody& b, const CollisionInput& input,
                         CdBodyPairCollector& collector) override;

    // The transform shape is body B: the child agent is made for (B's child, A).
    static CollisionAgent* create(const CdBody& a, const CdBody& b, const CollisionInput& input, ContactMgr* mgr);
    static void staticGetPenetrations(const CdBody& a, const CdBody& b, const CollisionInput& input,
                                      CdBodyPairCollector& collector);
    static void staticGetClosestPoints(const CdBody& a, const CdBody& b, const CollisionInput& input,
                                       CdPointCollector& collector);

    // The dispatcher's agent-less cast with the transform shape as body B: B's child is
    // cast along the reversed path against A, and the points are turned back round.
    static void staticLinearCast(const CdBody& a, const CdBody& b, const LinearCastCollisionInput& input,
                                 CdPointCollector& castCollector, CdPointCollector* startCollector);
};

// hkpSymmetricAgent<hkpShapeCollectionAgent>: the collection is body B; the collection
// agent runs with the bodies swapped and the results are turned back round.
class SymmetricShapeCollectionAgent : public ShapeCollectionAgent {
public:
    void linearCast(const CdBody& a, const CdBody& b, const LinearCastCollisionInput& input,
                    CdPointCollector& collector, CdPointCollector* startCollector) override;
    void updateShapeCollectionFilter(const CdBody& a, const CdBody& b, const CollisionInput& input,
                                     CollisionConstraintOwner& owner) override;

    // The agent-less versions with the collection as body B.
    static void staticLinearCast(const CdBody& a, const CdBody& b, const LinearCastCollisionInput& input,
                                 CdPointCollector& collector, CdPointCollector* startCollector);
    static void staticGetPenetrations(const CdBody& a, const CdBody& b, const CollisionInput& input,
                                      CdBodyPairCollector& collector);
    static void staticGetClosestPoints(const CdBody& a, const CdBody& b, const CollisionInput& input,
                                       CdPointCollector& collector);

    void getPenetrations(const CdBody& a, const CdBody& b, const CollisionInput& input,
                         CdBodyPairCollector& collector) override;
    void getClosestPoints(const CdBody& a, const CdBody& b, const CollisionInput& input,
                          CdPointCollector& collector) override;
};

// The agent3 (agent stream) entry points the collision dispatcher registers for pairs
// that never collide: the entry gets no stream command and takes no data.
// NOTE: names follow the hkAgent3 function slots they fill (create / destroy / process).
namespace NullAgent3 {
struct AgentEntry {
    std::uint8_t streamCommand;
};
void* create(const void* input, AgentEntry* entry, void* freeMemory);
void destroy(AgentEntry* entry, void* agentData, void* contactMgr, void* constraintOwner, void* dispatcher);
void* process(const void* input, AgentEntry* entry, void* agentData);
} // namespace NullAgent3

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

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
#include "middleware/havok/hkContactEvents.h"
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
    // hkpCollisionAgentConfig (console m_config at +0xF0).
    // NOTE: the member names are the port's, from how the GSK agents use them.
    struct AgentConfig {
        float keepManifoldDistance = 0.0f;         // +0x00 predictive agents drop their points beyond it (and beyond half the allowed penetration)
        float manifoldAddDistanceFullFeature = 0.0f;   // +0x04 feature with four vertices
        float manifoldAddDistance = 0.0f;          // +0x08 any other feature
        float maxDistanceForTim = 0.0f;            // +0x0C beyond it a predictive GSK agent only refreshes its manifold
        std::int32_t enablePredictive = 0;         // +0x10 time-of-impact handling in the predictive agents
        float reserved14[4] = {};                  // +0x14
        float toiPenetrationFactor = 0.0f;         // +0x24 x allowed penetration: the predictive limit
        float toiDistanceFactor = 0.0f;            // +0x28 x allowed penetration, plus the current distance
        float toiAccuracyFactor = 0.0f;            // +0x2C x allowed penetration: how close the predictive step must get
        float minToiAccuracy = 0.0f;               // +0x30 lower bound of that accuracy
        float toiTargetPenetrationFactor = 0.0f;   // +0x34 x allowed penetration: the predictive step's target
        float toiTargetDistanceFactor = 0.0f;      // +0x38 x allowed penetration, plus the current distance
    };
    const AgentConfig* m_config = nullptr;
    // hkpSolverInfo::m_contactRestingVelocity (the console reaches it through m_dynamicsInfo,
    // +0x114): slower contacts are brought to rest by the solver.
    float m_contactRestingVelocity = 1.0f;
    // Console +0x119: a new contact point without restitution and without listeners needs no
    // callback from the solver.
    bool m_allowToSkipConfirmedCallbacks = false;
    // Console +0x118: new GSK points may wait as potential contacts (id 0xFFFF) instead of
    // going to the contact manager at once. NOTE: name is the port's.
    bool m_allowPotentialContacts = false;
};

// hkpProcessCdPoint: a contact point as the agents write it into the process output,
// with the id the contact manager gave it.
struct ProcessCdPoint {
    ContactPoint contact;                 // +0x00
    std::uint32_t contactPointId = 0;     // +0x20
    std::uint32_t reserved[3] = {};       // +0x24
};
static_assert(sizeof(ProcessCdPoint) == 0x30, "hkpProcessCdPoint is 0x30 bytes");

// hkpProcessCollisionOutput as the agents see it.
struct ProcessCollisionOutput {
    // A contact that still waits for its id (potential contact): the point and the agent
    // that owns it, so the id can be committed later.
    struct PotentialContact {
        ProcessCdPoint* contactPoint;
        AgentEntry* agentEntry;
        void* agentData;
    };
    // hkpProcessCollisionOutput::PotentialInfo (console +0xCA0, optional).
    struct PotentialInfo {
        static constexpr int kMaxContacts = 64;
        PotentialContact* firstFreePotentialContact = nullptr;    // +0x00
        ProcessCdPoint** firstFreeRepresentativeContact = nullptr;   // +0x04 one per agent
        ProcessCdPoint* representativeContacts[kMaxContacts] = {};   // +0x08
        PotentialContact potentialContacts[kMaxContacts] = {};       // +0x108 (0xC each)

        // Empties both lists.
        void reset()
        {
            firstFreePotentialContact = potentialContacts;
            firstFreeRepresentativeContact = representativeContacts;
        }
    };

    // hkpProcessCollisionOutput::ToiInfo (console +0xC20): the earliest time of impact
    // the agents found this step.
    struct ToiInfo {
        ContactPoint contactPoint;                       // +0x00 on B's surface, normal B to A
        float time = 3.40282e38f;                        // +0x20 FLT_MAX: none
        float separatingVelocity = 0.0f;                 // +0x30 along the normal (negative: closing)
        std::uint8_t gskCache[0x10] = {};                // +0x40 the pair's hkpGskCache at the impact
        ToiContactPointProperties properties;            // +0x50 filled by the contact manager
    };

    static constexpr int kMaxContactPoints = 64;

    ProcessCdPoint* firstFreeContactPoint = nullptr;     // +0x00
    CollisionConstraintOwner* constraintOwner = nullptr; // +0x10
    ProcessCdPoint contactPoints[kMaxContactPoints] = {};   // +0x20

    // hkpProcessCollisionOutput::reset: no contacts, no time of impact, no potential
    // contact info.
    void reset()
    {
        firstFreeContactPoint = contactPoints;
        toi.time = 3.40282e38f;
        potentialContacts = nullptr;
    }
    int numContactPoints() const { return firstFreeContactPoint ? int(firstFreeContactPoint - contactPoints) : 0; }
    ToiInfo toi;                                         // +0xC20
    PotentialInfo* potentialContacts = nullptr;          // +0xCA0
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
    void updateShapeCollectionFilter(const CdBody& a, const CdBody& b, const CollisionInput& input,
                                     CollisionConstraintOwner& owner) override;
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
    // Each child agent collides its child against B.
    void processCollision(const CdBody& a, const CdBody& b, const ProcessCollisionInput& input,
                          ProcessCollisionOutput& output) override;
    // Re-asks the filter about every child: newly disabled children lose their agent,
    // newly enabled ones get one, the rest pass the update on.
    void updateShapeCollectionFilter(const CdBody& a, const CdBody& b, const CollisionInput& input,
                                     CollisionConstraintOwner& owner) override;
    void cleanup(CollisionConstraintOwner& owner) override;
    void invalidateTim(const CollisionInput& input) override;
    void warpTime(float oldTime, float newTime, const CollisionInput& input) override;

    // The dispatcher's create function: one child agent per child key the filter lets
    // collide with B.
    static CollisionAgent* create(const CdBody& a, const CdBody& b, const CollisionInput& input, ContactMgr* mgr);
    // Registers the collection agents: (collection / tri-sampled height field, any) and,
    // flipped, (any, collection / height field).
    static void registerAgent(CollisionDispatcher& dispatcher);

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

protected:
    // Fills m_agents for (A's children, B).
    void createChildAgents(const CdBody& a, const CdBody& b, const CollisionInput& input);
    // Child agent for (child, B), from the dispatcher's predictive or normal table.
    static CollisionAgent* createChildAgent(const CdBody& child, const CdBody& b, const CollisionInput& input,
                                            ContactMgr* mgr);

private:
    // Runs `fn(childBody, agent)` for each child agent (stopping when it returns false).
    template <class Fn>
    void forEachChild(const CdBody& a, Fn&& fn) const;
};

// hkpPhantomAgent's overlap query: the phantom callback shape overlaps whatever
// the broad phase brought to its agent, so the pair is reported as it stands.
void phantomAgentGetPenetrations(const CdBody& a, const CdBody& b, const CollisionInput& input,
                                 CdBodyPairCollector& collector);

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
    void updateShapeCollectionFilter(const CdBody& a, const CdBody& b, const CollisionInput& input,
                                     CollisionConstraintOwner& owner) override;
    void linearCast(const CdBody& a, const CdBody& b, const LinearCastCollisionInput& input,
                    CdPointCollector& collector, CdPointCollector* startCollector) override;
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
    void processCollision(const CdBody& a, const CdBody& b, const ProcessCollisionInput& input,
                          ProcessCollisionOutput& output) override;
    // The collection is B: child agents for (A, B's children).
    static CollisionAgent* create(const CdBody& a, const CdBody& b, const CollisionInput& input, ContactMgr* mgr);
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
    // A time of impact found by a predictive agent; success (0) when the manager takes
    // it, filling the point's properties.
    virtual Result addToi(const CdBody& a, const CdBody& b, const ProcessCollisionInput& input,
                          ProcessCollisionOutput& output, float toi, ContactPoint& point, const void* gskCache,
                          float& projectedVelocity, ToiContactPointProperties& propertiesOut) = 0;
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
    MapPointsToSubShapeContactMgr() = default;
    explicit MapPointsToSubShapeContactMgr(ContactMgr* contactMgr) : m_contactMgr(contactMgr) {}
    // True once a reported point could not be given to a single child.
    bool invalidPointHit() const { return m_invalidPointHit; }

    // Both forward with each convex-list body replaced by the child its feature lies on.
    ContactPointId addContactPoint(const CdBody& a, const CdBody& b, const ProcessCollisionInput& input,
                                   ProcessCollisionOutput& output, const void* gskCache,
                                   ContactPoint& point) override;
    Result addToi(const CdBody& a, const CdBody& b, const ProcessCollisionInput& input,
                  ProcessCollisionOutput& output, float toi, ContactPoint& point, const void* gskCache,
                  float& projectedVelocity, ToiContactPointProperties& propertiesOut) override;
    Result reserveContactPoints(int numPoints) override;
    void removeContactPoint(ContactPointId id, ConstraintOwner& owner) override;
    void processContact(const void* collidableA, const void* collidableB, const ProcessCollisionInput& input,
                        void* collisionData) override;
    void removeToi(ConstraintOwner& owner, ContactPointProperties& properties) override;
    void cleanup() override;

private:
    ContactMgr* m_contactMgr = nullptr;   // +0x0C
    bool m_invalidPointHit = false;       // +0x10 a feature spanned several children
};

} // namespace hk

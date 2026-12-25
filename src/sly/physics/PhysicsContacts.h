// openTIT - Contacts between the bodies of a world, kept from step to step
// (hkpSimpleConstraintContactMgr and the collision agents it works with).
//
// Every pair of bodies that come close has a ContactPair. Havok's collision routines keep its contact points: up to
// eight for two boxes (hkpBoxBoxAgent3), up to four for any two convex shapes (hkpGskManifold), and as many for each
// triangle of a mesh that is near, or for each pair of near triangles of two meshes. The points sit in the atom of a contact constraint, which joins the solver's
// other constraints: a row for each point and friction for the whole. What the solver finds for them stays with
// the points, so that a stack starts every step with the forces that held it in the last one.
//
// Points exist before the bodies meet; the listeners hear of a pair once its bodies are about to touch.
#pragma once

#include "sly/physics/PhysicsWorld.h"

#include "middleware/havok/hkBoxBoxAgent3.h"
#include "middleware/havok/hkCollisionAgents.h"
#include "middleware/havok/hkConstraintOwner.h"
#include "middleware/havok/hkContactAtomUtil.h"
#include "middleware/havok/hkGsk.h"
#include "middleware/havok/hkConstraintSolverSetup.h"

#include <cstdint>
#include <memory>
#include <vector>

namespace sly {
namespace physics {

// The points of one contact constraint, known by ids that stay the same while others come and go
// (hkpSimpleContactConstraintData). NOTE: that class takes its memory from the Havok heap, which not every
// thread that steps a world has.
class ContactPoints {
public:
    static constexpr hk::ContactPointId kNoPoint = 0xFFFF;
    static constexpr int kMaxPoints = 96;

    ContactPoints();
    hk::ContactPointId Add(const hk::ContactPoint& point);   // kNoPoint: no room
    void Remove(hk::ContactPointId id);
    int Count() const { return Atom().numContactPoints; }
    int SlotOf(hk::ContactPointId id) const { return m_slots[id]; }
    // Every id in use.
    std::vector<hk::ContactPointId> Ids() const;
    hk::SimpleContactConstraintAtom& Atom() const { return *m_atom; }

private:
    void Reserve(int numPoints);

    static constexpr int kPropertiesSize = 0x20;
    struct alignas(16) Block {
        unsigned char bytes[16];
    };
    std::unique_ptr<Block[]> m_memory;
    hk::SimpleContactConstraintAtom* m_atom = nullptr;
    std::vector<std::uint16_t> m_slots;   // by id, kNoPoint when free
};

class ContactPair final : public hk::ContactMgr {
public:
    // The settings of the world's collisions, and room to work in.
    struct Settings {
        float tolerance = 0.1f;   // points are kept up to this distance
        const hk::CollisionQualityInfo* quality = nullptr;
        hk::ProcessCollisionOutput* output = nullptr;   // the calling thread's
    };

    // A mesh, or a compound with one, is always the second body; when both have one, a body that can be pushed
    // comes first.
    ContactPair(Body& a, Body& b);
    ~ContactPair() override;

    Body* BodyA() const { return m_bodies[0]; }
    Body* BodyB() const { return m_bodies[1]; }
    Body* Other(const Body& body) const { return m_bodies[0] == &body ? m_bodies[1] : m_bodies[0]; }

    // Brings the points up to date for the bodies where they are, or as if they were at these frames.
    void Update(const Settings& settings);
    void Update(const ape::Matrix34& frameA, const ape::Matrix34& frameB, const Settings& settings);
    // Forgets all points: a shape is another one, or they mean nothing any more.
    void DropPoints();
    // The search for the closest features starts afresh; the points stay for as long as they are good.
    void ForgetFeatures();
    int NumPoints() const { return m_points.Count(); }

    // Where the bodies meet first, going on with the velocities they have.
    struct Approach {
        ape::Vec3 position{};
        ape::Vec3 normal{};           // from B towards A
        float distance = 0.0f;
        float separatingVelocity = 0.0f;
        float distanceAhead = 0.0f;   // after the step
    };
    bool FindApproach(float dt, Approach& out) const;

    // The points for the bodies' solver hooks, and what those made of them.
    void WriteTo(SolverContact& contact) const;
    void TakeOver(const SolverContact& contact);

    // Gives the points a material other than the bodies' own (negative: theirs).
    void SetMaterial(float friction, float restitution);
    // The first response to new points whose bodies are about to touch: a fast and elastic impact bounces at once
    // (that changes the bodies' velocities), others get values for the solver to start with.
    void RespondToNewPoints(const hk::SolverInfo& solverInfo, const hk::StepInfo& stepInfo);

    // The pair as a constraint; the caller names the bodies' slots.
    hk::solver::SolverConstraint MakeSolverConstraint();
    // What the solver wrote to the points, for solutions that must leave no trace.
    std::vector<hk::ContactPointProperties> SaveResults() const;
    void RestoreResults(const std::vector<hk::ContactPointProperties>& results);

    // hkpContactMgr, for the collision routines.
    hk::ContactPointId addContactPoint(const hk::CdBody& a, const hk::CdBody& b, const hk::ProcessCollisionInput& input,
                                       hk::ProcessCollisionOutput& output, const void* gskCache,
                                       hk::ContactPoint& point) override;
    hk::Result reserveContactPoints(int numPoints) override;
    void removeContactPoint(hk::ContactPointId id, hk::ConstraintOwner& owner) override;
    void processContact(const void*, const void*, const hk::ProcessCollisionInput&, void*) override {}
    hk::Result addToi(const hk::CdBody&, const hk::CdBody&, const hk::ProcessCollisionInput&,
                      hk::ProcessCollisionOutput&, float, hk::ContactPoint&, const void*, float&,
                      hk::ToiContactPointProperties&) override { return 1; }   // (PhysicsContinuous.h)
    void removeToi(hk::ConstraintOwner&, hk::ContactPointProperties&) override {}
    void cleanup() override {}

    // --- kept by the world
    bool isTouching = false;
    bool isRefused = false;       // a listener did not let the contact come about
    bool isAnswered = true;       // the solver holds the bodies apart (no listener said otherwise)
    bool isReported = false;      // the listeners will hear of the end, too
    ContactPointEvent firstEvent;   // what they heard at the start
    float invMassScale[2] = { 1.0f, 1.0f };
    float turnScale[2] = { 1.0f, 1.0f };   // on top of it, for the inertia only
    uint32_t lastUpdate = 0;
    bool isOver = false;          // in the manager's bin

private:
    friend class ContactManager;
    static constexpr hk::ContactPointId kNoPoint = ContactPoints::kNoPoint;

    struct ConvexAgent {   // two convex shapes, or one and a triangle
        hk::GskFeatureCache cache;
        hk::GskManifold manifold;
        bool isNew = true;
    };
    struct TriangleAgent : ConvexAgent {
        size_t triangle = 0;
        hk::ContactPointId deepPoint = kNoPoint;
        bool isNear = false;
    };
    struct MeshAgent {   // a triangle of A's mesh against B's
        size_t triangle = 0;
        std::vector<TriangleAgent> triangles;
        bool isNear = false;
    };
    struct PartsAgent {   // a part of each body
        size_t parts[2] = { 0, 0 };
        ConvexAgent convex;
        std::vector<TriangleAgent> triangles;   // when B's part is a mesh
        std::vector<MeshAgent> meshes;          // when both are
        bool isNear = false;
    };

    void UpdateConvex(ConvexAgent& agent, const hk::Agent3ProcessInput& input, const Settings& settings);
    void ExpandManifold(ConvexAgent& agent, const hk::Agent3ProcessInput& input, const hk::ContactPoint& first,
                        const Settings& settings);
    void UpdateBoxes(const hk::Agent3ProcessInput& input, const Settings& settings);
    // `mesh`: the shape of kind Mesh behind input.bodyB. `childOfA`: the filter word of A's side.
    void UpdateMesh(const Shape& mesh, uint32_t childOfA, std::vector<TriangleAgent>& agents,
                    hk::Agent3ProcessInput input, const Settings& settings);
    // Two meshes, triangle by triangle.
    void UpdateMeshes(const Shape& meshA, const Shape& meshB, std::vector<MeshAgent>& agents,
                      const hk::Agent3ProcessInput& input, const Settings& settings);
    // A mesh of A against the convex shape behind input.bodyB.
    void UpdateTrianglesOf(const Shape& meshA, uint32_t childOfB, std::vector<TriangleAgent>& agents,
                           hk::Agent3ProcessInput input, const Settings& settings);
    void DropFar(std::vector<TriangleAgent>& agents);
    // Whether children with these filter words may touch.
    bool Accepts(uint32_t childOfA, uint32_t childOfB) const;
    // Two shapes of which at least one is a compound: part by part.
    void UpdateParts(const ape::Matrix34& frameA, const ape::Matrix34& frameB, hk::Agent3ProcessInput& input,
                     const Settings& settings);
    // `middle`: a point in the world on the outside of A's shape, when its own middle does not tell.
    bool UpdateDeepPoint(TriangleAgent& agent, const hk::Agent3ProcessInput& input, const hk::Vector4* middle);
    void ReleaseAgent(TriangleAgent& agent);
    void ReleaseAgent(MeshAgent& agent);
    void ReleaseAgent(PartsAgent& agent);
    // Moves the points the routines wrote into the constraint.
    void StorePoints(hk::ProcessCollisionOutput& output);
    // Two triangles that got into each other: whether the way out that was found is out of both bodies.
    bool LeadsOut(const hk::Agent3ProcessInput& input, const hk::ContactPoint& point) const;

    // A new point (kNoPoint when there is no room).
    hk::ContactPointId NewPoint(const hk::ContactPoint& point);
    hk::ContactPoint& PointOf(hk::ContactPointId id) const { return m_points.Atom().point(m_points.SlotOf(id)); }
    hk::ContactPointProperties& PropertiesOf(hk::ContactPointId id) const
    {
        return m_points.Atom().pointProperties(m_points.SlotOf(id));
    }
    void MassScales(float (&scales)[2]) const;
    void SetPointMaterial(hk::ContactPointProperties& properties, float friction, float restitution) const;

    Body* m_bodies[2];
    size_t m_indexInBody[2] = { 0, 0 };
    size_t m_index = 0;   // in the manager
    const hk::ConvexShape* m_shapes[2] = { nullptr, nullptr };   // what the points were made for
    const TriangleMesh* m_meshes[2] = { nullptr, nullptr };
    ContactPoints m_points;
    hk::CollisionConstraintOwner m_owner;
    ConvexAgent m_convex;
    hk::BoxBoxAgent3::Data m_boxes;
    std::vector<TriangleAgent> m_triangles;
    std::vector<MeshAgent> m_meshAgents;
    // While two meshes are looked at: the middle of A, and what their triangles are padded with.
    const hk::Vector4* m_middleOfA = nullptr;
    float m_paddings[2] = { 0.0f, 0.0f };
    const CompoundShape* m_compounds[2] = { nullptr, nullptr };
    std::vector<PartsAgent> m_parts;
    std::vector<hk::ContactPointId> m_addedPoints;   // by solver hooks
    bool m_hasNewPoints = false;
};

// The pairs of a world.
class ContactManager {
public:
    explicit ContactManager(World& world);
    ~ContactManager();

    ContactPair* Find(const Body& a, const Body& b) const;
    ContactPair& FindOrMake(Body& a, Body& b);
    // The pair is over. It stays valid until EmptyBin.
    void Remove(ContactPair& pair);
    void EmptyBin() { m_bin.clear(); }

    const std::vector<std::unique_ptr<ContactPair>>& Pairs() const { return m_pairs; }
    ContactPair::Settings SettingsFor(const ContactPair& pair) const;
    void Update(ContactPair& pair) { pair.Update(SettingsFor(pair)); }
    // The points of a body whose shape changed.
    void DropPointsOf(const Body& body);

    uint32_t updateCount = 0;

private:
    World& m_world;
    std::vector<std::unique_ptr<ContactPair>> m_pairs;
    std::vector<std::unique_ptr<ContactPair>> m_bin;
};

// The quality type a body's pairs are looked up by.
int CollisionQualityOf(const Body& body);

} // namespace physics
} // namespace sly

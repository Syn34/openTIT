// openTIT - The PC physics world.
//
// On the console the game runs on Havok 2011.3 (hkpWorld, hkpRigidBody,
// hkpAabbPhantom / hkpSimpleShapePhantom, hkpGroupFilter). The game code only
// uses a small part of it through the hook layers (sly/entity/PhysicsHooks.h,
// sly/objects/ObjectsHooks.h, sly/physics/PhysicsQuery.h, ...):
//   * rigid bodies with a transform, velocities, material values, a motion
//     type, a collision filter word, user properties and listeners;
//   * phantoms (trigger volumes) that report the bodies entering and leaving
//     them;
//   * ray casts, box queries and linear sweeps.
// This module is a small implementation of exactly that, so that ported game
// logic runs on the PC. It uses the Havok parts of middleware/havok where they
// fit: the broad phase tree, the contact manifolds, the integration, the
// constraint solver and the collision response. Every step looks for contacts
// first (PhysicsContacts.h), solves them together with the constraints and moves
// the bodies; fast bodies are stopped at their time of impact
// (PhysicsContinuous.h). Phantoms test overlap against body shapes.
//
// Objects are reference counted like hkReferencedObject: a new object holds
// one reference for its creator; the world holds another while the object is
// in it.
#pragma once

#include "ape/math/ApeBounds.h"
#include "ape/math/ApeMath.h"

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <utility>
#include <mutex>
#include <vector>

namespace hk {
struct CollisionDispatcher;
class ConvexShape;
struct StepInfo;
struct SolverInfo;
struct WorldCinfo;
} // namespace hk

namespace sly {
namespace physics {

class World;
class WorldBroadPhase;
class ContinuousSimulation;
class ContactManager;
class ContactPair;
class StepJobs;
class SimulationIsland;
class IslandManager;
class Body;
class Phantom;

// -- shapes -------------------------------------------------------------------

enum class ShapeKind : uint8_t {
    None,     // collides with nothing (bodies used only for their transform)
    Sphere,   // `radius` around the shape origin
    Box,      // `halfExtents` around the shape origin
    // `radius` around the segment from (0, -halfExtents.y, 0) to
    // (0, +halfExtents.y, 0) (hkpCapsuleShape; MakeCapsule places a capsule
    // between any two points with `offset`).
    Capsule,
    // A static triangle mesh (`mesh`; hkpMoppBvTreeShape over an
    // hkpSimpleMeshShape / hkpStorageExtendedMeshShape on the console).
    Mesh,
    // `radius` around the y axis between y = -halfExtents.y and +halfExtents.y
    // (hkpCylinderShape; MakeCylinder places one between any two points).
    Cylinder,
    // A convex hull (`hull`; hkpConvexVerticesShape), rounded outwards by
    // `radius`.
    ConvexHull,
    // Several of the shapes above, each with its own `offset` (`compound`;
    // hkpListShape, hkpConvexListShape, hkpStaticCompoundShape, ...).
    Compound,
};

// A convex hull in the shape's local space: its corners, the outward face
// planes (normal in xyz, w the offset: dot(n, p) + w <= 0 inside) and the
// faces cut into triangles (index triples, for closest points and the wind).
struct ConvexHull {
    std::vector<ape::Vec3> vertices;
    std::vector<ape::Vec4> planes;
    std::vector<uint32_t> triangles;
    ape::Aabb bounds{};
    float radius = 0.0f;   // largest vertex distance from the origin

    // Fills `triangles` (from `planes`, or from the vertices alone when no
    // planes are given; then `planes` too), `bounds` and `radius`. False
    // when the corners do not make a solid hull.
    bool Finish();

private:
    void BuildFaces(float tolerance);
};

// The filter word of a shape that is no child of another one: its owner's counts.
constexpr uint32_t kOwnersFilterInfo = 0xFFFFFFFFu;

// Triangles of a mesh shape in the shape's local space. Each triangle keeps
// the Havok shape key of the console mesh, which the edge-grab data refers to.
struct TriangleMesh {
    struct Triangle {
        uint32_t v[3] = {};
        uint32_t key = 0;
    };
    std::vector<ape::Vec3> vertices;
    std::vector<Triangle> triangles;
    ape::Aabb bounds{};
    float radius = 0.0f;   // largest vertex distance from the origin
    // Per triangle, how the surface goes on over its three edges: codes of hk::WeldingUtility, five
    // bits each (hkpExtendedMeshShape's m_weldingInfo).
    std::vector<uint16_t> welding;
    // Filter words of the triangles (from their materials); empty when all are 0, the word of a child that
    // goes with everything.
    std::vector<uint32_t> filterInfos;

    // Recomputes everything above from the vertices and triangles, and the search tree below. Must
    // follow every change of them.
    void Finish();
    // Calls `visit(index)` for the triangles whose boxes may touch `box`, until it answers false.
    template <class Visit>
    void ForEachNear(const ape::Aabb& box, Visit&& visit) const
    {
        Walk([&box](const ape::Aabb& b) {
            return b.min.x <= box.max.x && b.max.x >= box.min.x && b.min.y <= box.max.y && b.max.y >= box.min.y
                && b.min.z <= box.max.z && b.max.z >= box.min.z;
        }, visit);
    }
    // The same for those the segment may touch. `end` is how much of it counts, from 0 to 1; `visit` may
    // bring it closer.
    template <class Visit>
    void ForEachAlong(const ape::Vec3& from, const ape::Vec3& to, const float& end, Visit&& visit) const
    {
        Walk([&](const ape::Aabb& b) { return SegmentMeets(b, from, to, end); }, visit);
    }
    // Calls `visit(index)` for triangles from near to far while their boxes are within `distanceSquared` of
    // the point; `visit` may bring that closer.
    template <class Visit>
    void ForEachAround(const ape::Vec3& point, const float& distanceSquared, Visit&& visit) const
    {
        Walk([&](const ape::Aabb& b) { return DistanceSquared(b, point) < distanceSquared; },
             [&](size_t index) { visit(index); return true; }, &point);
    }
    // Corners of triangle `index`.
    void Corners(size_t index, ape::Vec3& a, ape::Vec3& b, ape::Vec3& c) const;
    // Index of the triangle with shape key `key` (-1 when none).
    int FindKey(uint32_t key) const;

private:
    // A tree of boxes over the triangles (the job of the console's MOPP code).
    struct Node {
        ape::Aabb box;
        uint32_t first = 0;   // leaves: into m_order; others: the second child (the first one follows the node)
        uint32_t count = 0;   // triangles of a leaf, 0 for others
    };
    static constexpr int kMaxDepth = 64;
    static bool SegmentMeets(const ape::Aabb& box, const ape::Vec3& from, const ape::Vec3& to, float end);
    static float DistanceSquared(const ape::Aabb& box, const ape::Vec3& point);
    void BuildTree();
    void BuildWelding();

    // Goes down where `isWanted(box)`; the nearer child of `point` first, when there is one.
    template <class IsWanted, class Visit>
    void Walk(const IsWanted& isWanted, Visit&& visit, const ape::Vec3* point = nullptr) const
    {
        if (m_nodes.empty())
            return;
        uint32_t open[kMaxDepth];
        int numOpen = 0;
        open[numOpen++] = 0;
        while (numOpen > 0) {
            const uint32_t index = open[--numOpen];
            const Node& node = m_nodes[index];
            if (!isWanted(node.box))
                continue;
            if (node.count > 0) {
                for (uint32_t i = 0; i < node.count; ++i)
                    if (!visit(size_t(m_order[node.first + i])))
                        return;
                continue;
            }
            uint32_t next = index + 1, later = node.first;
            if (point && DistanceSquared(m_nodes[later].box, *point) < DistanceSquared(m_nodes[next].box, *point))
                std::swap(next, later);
            open[numOpen++] = later;
            open[numOpen++] = next;
        }
    }

    std::vector<Node> m_nodes;
    std::vector<uint32_t> m_order;
};

struct CompoundShape;

// A collision shape in the local space of its owner. `offset` places the
// shape (hkpTransformShape / hkpConvexTranslateShape on the console);
// `hasOffset` is false for shapes centred on the owner's origin.
struct Shape {
    ShapeKind kind = ShapeKind::None;
    float radius = 0.0f;
    ape::Vec3 halfExtents{ 0.0f, 0.0f, 0.0f, 0.0f };
    bool hasOffset = false;
    std::shared_ptr<const TriangleMesh> mesh;   // ShapeKind::Mesh only
    std::shared_ptr<const ConvexHull> hull;     // ShapeKind::ConvexHull only
    std::shared_ptr<const CompoundShape> compound;   // ShapeKind::Compound only
    ape::Matrix34 offset{ { 1.0f, 0.0f, 0.0f, 0.0f }, { 0.0f, 1.0f, 0.0f, 0.0f },
                          { 0.0f, 0.0f, 1.0f, 0.0f }, { 0.0f, 0.0f, 0.0f, 0.0f } };
    // A child of a list or compound has a filter word of its own (hkpShapeContainer::getCollisionFilterInfo),
    // which stands in for its body's when contacts are looked for.
    uint32_t filterInfo = kOwnersFilterInfo;

    static Shape MakeSphere(float radius);
    static Shape MakeBox(const ape::Vec3& halfExtents);
    // A capsule of `radius` around the segment from `a` to `b` (local space).
    static Shape MakeCapsule(const ape::Vec3& a, const ape::Vec3& b, float radius);
    // A static mesh shape (none for an empty mesh). Its triangles may be given a
    // thickness with `radius`.
    static Shape MakeMesh(std::shared_ptr<const TriangleMesh> mesh);
    // A cylinder of `radius` whose axis runs from `a` to `b` (local space).
    static Shape MakeCylinder(const ape::Vec3& a, const ape::Vec3& b, float radius);
    // A convex hull shape (none for a hull without triangles).
    static Shape MakeConvexHull(std::shared_ptr<const ConvexHull> hull);
    // All of `parts` together: those of compounds among them one by one, empty
    // ones left out. A single part is handed back as it is; none: no shape.
    static Shape MakeCompound(const std::vector<Shape>& parts);
    // This shape moved along with `frame`.
    Shape PlacedBy(const ape::Matrix34& frame) const;
    // Whether it is a mesh or has one among its parts.
    bool HasMesh() const;
    // Bounds of the shape placed at `frame` (the owner's world transform).
    ape::Aabb WorldBounds(const ape::Matrix34& frame) const;
    // Bounds in the owner's local space.
    ape::Aabb LocalBounds() const;
    // Radius of a sphere around the owner's origin enclosing the shape.
    float BoundingRadius() const;
};

// The parts of a compound shape; none of them is a compound itself.
struct CompoundShape {
    std::vector<Shape> parts;
    std::vector<ape::Aabb> boxes;   // of the parts, in the compound's space
    // The convex parts as the contacts use them; null for meshes.
    std::vector<std::shared_ptr<const hk::ConvexShape>> contactShapes;
    ape::Aabb bounds{};
    float radius = 0.0f;   // of a sphere around the origin that encloses all parts

    // Calls `visit(index)` for the parts whose boxes meet `box`, until it answers false.
    template <class Visit>
    void ForEachNear(const ape::Aabb& box, Visit&& visit) const
    {
        for (size_t i = 0; i < parts.size(); ++i) {
            const ape::Aabb& b = boxes[i];
            if (b.min.x <= box.max.x && b.max.x >= box.min.x && b.min.y <= box.max.y && b.max.y >= box.min.y
                && b.min.z <= box.max.z && b.max.z >= box.min.z && !visit(i))
                return;
        }
    }
};

// -- small matrix helpers (row vectors, see ApeMatrixOps.h) -----------------

ape::Matrix34 IdentityFrame();
ape::Vec3 TransformPoint(const ape::Matrix34& m, const ape::Vec3& p);
ape::Vec3 RotateVector(const ape::Matrix34& m, const ape::Vec3& v);
// Local space of an orthonormal frame.
ape::Vec3 InverseTransformPoint(const ape::Matrix34& m, const ape::Vec3& p);
ape::Vec3 InverseRotateVector(const ape::Matrix34& m, const ape::Vec3& v);
// a then b: (p * a) * b.
ape::Matrix34 Concatenate(const ape::Matrix34& a, const ape::Matrix34& b);

// -- collision filter (hkpGroupFilter) ----------------------------------------
// The collision layer named by a definition's layer attribute (a name
// hash); 23 for names not in the table (0x003557B8).
uint32_t CollisionLayerFromName(uint32_t nameHash);

// Filter words carry the collision layer in bits 0-4 and the system group in
// bits 16-31. Two objects collide unless the layer pair is disabled in the
// world's layer table; within a non-zero group only the sub-systems decide.
constexpr uint32_t FilterLayer(uint32_t info) { return info & 0x1Fu; }
constexpr uint32_t FilterGroup(uint32_t info) { return info >> 16; }
constexpr uint32_t MakeFilterInfo(uint32_t layer, uint32_t group) { return (layer & 0x1Fu) | (group << 16); }
// The full filter word (hkpGroupFilter::calcFilterInfo): the layer, the
// system group (bits 16-31), the sub-system id (bits 5-9) and the sub-system
// it does not collide with (bits 10-14).
// @func 0x0074E3E0 CalcFilterInfo
constexpr uint32_t CalcFilterInfo(uint32_t layer, uint32_t systemGroup, uint32_t subSystemId,
                                  uint32_t subSystemDontCollideWith)
{
    return layer | (systemGroup << 16) | (subSystemId << 5) | (subSystemDontCollideWith << 10);
}

// -- world objects ---------------------------------------------------------------

enum class ObjectType : uint8_t {
    Body    = 1,   // hkpCollidable type 1 (an hkpEntity)
    Phantom = 2,   // hkpCollidable type 2
};

// Base of bodies and phantoms (hkpWorldObject): name, filter word, the
// user property list and the world the object is in. A WorldObject pointer
// is what the hook layers hand around as a "collidable".
class Constraint;
class WorldMemoryWatchDog;

class WorldObject {
public:
    virtual ~WorldObject();

    ObjectType Type() const { return m_type; }
    Body* AsBody();
    Phantom* AsPhantom();

    void AddReference() { ++m_refCount; }
    // Drops a reference; the object is deleted with the last one.
    void RemoveReference();

    const char* Name() const { return m_name.c_str(); }
    void SetName(const char* name) { m_name = name ? name : ""; }

    World* GetWorld() const { return m_world; }
    bool InWorld() const { return m_world != nullptr; }

    uint32_t FilterInfo() const { return m_filterInfo; }
    void SetFilterInfo(uint32_t info);

    // hkpWorldObject properties: 64-bit values keyed by name hashes.
    bool HasProperty(uint32_t key) const;
    // The value stored under `key`, null when the object has none.
    const uint64_t* FindProperty(uint32_t key) const;
    uint64_t GetProperty(uint32_t key, uint64_t fallback = 0) const;
    // Adds or replaces.
    void SetProperty(uint32_t key, uint64_t value);
    void RemoveProperty(uint32_t key);
    const std::vector<std::pair<uint32_t, uint64_t>>& Properties() const { return m_properties; }

    const Shape& GetShape() const { return m_shape; }
    void SetShape(const Shape& shape)
    {
        m_shape = shape;
        m_contactShape.reset();
        BoundsChanged();
    }
    // The shape as the contacts use it; null for meshes and empty shapes.
    const hk::ConvexShape* ContactShape() const;

    // World-space bounds of the object.
    virtual ape::Aabb WorldBounds() const = 0;
    // Tells the world's broad phase that they are others now.
    void BoundsChanged();

    // The object's place in its world's broad phase (kept by WorldBroadPhase).
    size_t BroadPhaseIndex() const { return m_broadPhaseIndex; }
    void SetBroadPhaseIndex(size_t index) { m_broadPhaseIndex = index; }

protected:
    // @func 0x0093FFA0 hkpWorldObject::hkpWorldObject
    explicit WorldObject(ObjectType type) : m_type(type) {}

    friend class World;
    friend class Phantom;
    ObjectType m_type;
    int m_refCount = 1;
    World* m_world = nullptr;
    uint32_t m_filterInfo = 0;
    std::string m_name;
    Shape m_shape;
    mutable std::shared_ptr<const hk::ConvexShape> m_contactShape;   // made from m_shape when needed
    std::vector<std::pair<uint32_t, uint64_t>> m_properties;
    size_t m_broadPhaseIndex = size_t(-1);
    uint32_t m_overlapMark = 0;   // of Phantom::UpdateOverlaps
};

// -- contact and entity listeners ----------------------------------------------

// One contact between two bodies found during a step (hkpContactPointEvent).
struct ContactPointEvent {
    Body* bodies[2] = { nullptr, nullptr };
    ape::Vec3 position{ 0.0f, 0.0f, 0.0f, 0.0f };
    ape::Vec3 normal{ 0.0f, 1.0f, 0.0f, 0.0f };   // from body 1 towards body 0
    float separatingVelocity = 0.0f;   // relative velocity along the normal (negative: approaching)
    // The two bodies were not touching in the previous step
    // (hkpContactPointAddedEvent on the console).
    bool firstContact = false;
    // The contact is offered to the listeners: it is the first one, or it was
    // refused before (a refused contact is never kept, so it is offered again
    // for as long as the bodies meet).
    bool isOffered = false;
    // A listener refused the contact when it was offered.
    bool isRefused = false;
    // A listener disabled the contact: the bodies are not pushed apart.
    bool disabled = false;
    // Per-contact material set by a listener (hkpContactPointEvent's
    // contact-point properties: setFriction / setRestitution). Negative: the
    // bodies' combined values are used.
    float friction = -1.0f;
    // Factor on each body's inverse mass in the response (a listener makes a
    // body harder to push; hkpResponseModifier::setInvMassScalingForContact),
    // and a further one on its inverse inertia (0: the contact does not turn it).
    float invMassScale[2] = { 1.0f, 1.0f };
    float turnScale[2] = { 1.0f, 1.0f };
    float restitution = -1.0f;
    // Signed distance between the two surfaces at the contact point
    // (hkContactPoint::getDistance): negative while the shapes penetrate.
    float distance = 0.0f;
    // PC: the character model ran into it (World::ReportCharacterContact), before the world's step.
    bool isFromMove = false;
};

class ContactListener {
public:
    virtual ~ContactListener() = default;
    virtual void ContactPointAdded(ContactPointEvent& event) = 0;
    // The two bodies stopped touching (hkpContactPointRemovedEvent): `event`
    // names them with the position and normal they first met at. Contacts a
    // listener disabled when they began are not reported.
    virtual void ContactPointRemoved(ContactPointEvent& event) { (void)event; }
};

class EntityListener {
public:
    virtual ~EntityListener() = default;
    // The body is being deleted (hkpEntityListener::entityDeletedCallback).
    virtual void BodyDeleted(Body& body) = 0;
};

// Motion types (hkpMotion::MotionType values the game uses).
enum class MotionType : uint8_t {
    Dynamic   = 1,
    Keyframed = 4,
    Fixed     = 5,
};

// Construction values of a body (hkpRigidBodyCinfo).
struct BodyInfo {
    // Havok's defaults: a unit-mass dynamic body at the origin, friction 0.5,
    // restitution 0.4, angular damping 0.05, full gravity, no filter.
    // @func 0x0091FB50 hkpRigidBodyCinfo::hkpRigidBodyCinfo
    BodyInfo() = default;

    Shape shape;
    ape::Matrix34 transform = IdentityFrame();
    MotionType motionType = MotionType::Dynamic;
    float mass = 1.0f;
    float friction = 0.5f;
    float restitution = 0.4f;
    float linearDamping = 0.0f;
    float angularDamping = 0.05f;
    float gravityFactor = 1.0f;
    uint32_t filterInfo = 0;
    uint8_t qualityType = 0;
    // Speed limits (+0xAC, +0xB0). A body with turning limit 0 never turns.
    float maxLinearVelocity = 200.0f;
    float maxAngularVelocity = 200.0f;

    // @func 0x0091FB10 hkpRigidBodyCinfo::setTransform
    void SetTransform(const ape::Matrix34& frame) { transform = frame; }
};

class Body : public WorldObject {
public:
    explicit Body(const BodyInfo& info);
    ~Body() override;

    // Construction info of this body (hkpRigidBody::getCinfo), for clones.
    BodyInfo Info() const;

    const ape::Matrix34& Transform() const { return m_transform; }
    void SetTransform(const ape::Matrix34& transform);
    // Moves the body, keeping its rotation (wakes it, like SetTransform).
    void SetPosition(const ape::Vec3& position);
    // Moves and turns the body in one go (rotation as a quaternion); wakes it.
    void SetPositionAndRotation(const ape::Vec3& position, const ape::Vec4& rotation);
    // Replaces the body's collision shape (hkpRigidBody::setShape). The world sees
    // the new bounds at its next broad-phase update; the body is woken so its
    // contacts are rebuilt against the new shape.
    void ReplaceShape(const Shape& shape);
    // Changes the shape in place (hkpRigidBody::updateShape). Both are queued while the world is locked.
    void UpdateShape(const std::function<void(Shape& shape)>& modify);
    const ape::Vec3& Position() const { return m_transform.translation; }

    MotionType GetMotionType() const { return m_motionType; }
    // Queued while the world is locked.
    void SetMotionType(MotionType type);
    // The island the body is simulated in; null for bodies nothing can push and outside a world.
    SimulationIsland* Island() const { return m_island; }
    bool IsStatic() const { return m_motionType == MotionType::Fixed; }
    bool IsKeyframed() const { return m_motionType == MotionType::Keyframed; }
    bool IsDynamic() const { return m_motionType != MotionType::Fixed && m_motionType != MotionType::Keyframed; }

    const ape::Vec3& LinearVelocity() const { return m_linearVelocity; }
    const ape::Vec3& AngularVelocity() const { return m_angularVelocity; }
    void SetLinearVelocity(const ape::Vec3& v) { m_linearVelocity = v; Activate(); }
    void SetAngularVelocity(const ape::Vec3& v) { m_angularVelocity = v; Activate(); }
    // Velocities a solver worked out for the body: unlike the setters above, they do not wake it.
    void SetSolvedVelocities(const ape::Vec3& linear, const ape::Vec3& angular)
    {
        m_linearVelocity = linear;
        m_angularVelocity = angular;
    }
    // The same for where the step took it.
    void SetSolvedTransform(const ape::Matrix34& transform) { m_transform = transform; }
    void ApplyLinearImpulse(const ape::Vec3& impulse);
    // An impulse at a world point: linear part plus the turn it gives about
    // the centre of mass.
    void ApplyPointImpulse(const ape::Vec3& impulse, const ape::Vec3& point);
    // An angular impulse (world space) about the centre of mass (hkpRigidBody::applyAngularImpulse).
    void ApplyAngularImpulse(const ape::Vec3& impulse);
    // The moments of inertia about the body's axes through its centre of mass, which are taken for the
    // principal ones; unless some were set, those of a solid of the shape's kind and size.
    ape::Vec3 LocalInertia() const;
    // The angular velocity an angular impulse gives (both in world space); nothing for bodies that cannot turn.
    ape::Vec3 InverseInertiaTimes(const ape::Vec3& impulse) const;
    // Velocities that take the body to `position`/`rotation` in 1/invDt seconds
    // (hkpKeyFrameUtility::applyHardKeyFrame).
    void ApplyHardKeyFrame(const ape::Vec3& position, const ape::Vec4& rotation, float invDt);

    // Wakes a sleeping body (its island wakes with it at the next island check).
    // @func 0x0091A4C8 hkpEntity::activate
    void Activate() { m_sleepTime = 0.0f; m_active = true; }
    // Closing speed of two bodies at a contact: the normal component of A's point
    // velocity minus B's (each body's linear velocity plus its spin about its centre of
    // mass `comA` / `comB`). Negative when the bodies approach along the normal.
    static float SeparatingVelocity(const Body& a, const Body& b, const ape::Vec3& comA, const ape::Vec3& comB,
                                    const ape::Vec3& contactPosition, const ape::Vec3& contactNormal);
    // Marks the body as rested, so its island may go to sleep at the next check
    // (it still stays awake if it is moving or another body of the island is awake).
    void RequestDeactivation();
    // Marks every body of the body's (active) island as rested and queues the island
    // for the end-of-step check, so the whole island goes to sleep together.
    void Deactivate();
    // @func 0x0091A2A0 hkpEntity::isActive
    bool IsActive() const { return m_active; }

    float Mass() const { return m_mass; }
    // @func 0x0091D618 hkpRigidBody::setMass
    void SetMass(float mass) { m_mass = mass > 0.0f ? mass : 1.0f; }
    // A new body with the same shape, state, material and properties, outside any world and
    // without listeners. The caller owns the reference.
    Body* Clone() const;
    // hkpRigidBody::setMassInv: the motion takes the inverse mass (0 = immovable,
    // which the PC body keeps as its unit-mass fallback).
    // @func 0x0091D5D4 hkpRigidBody::setMassInv
    void SetMassInv(float massInv) { SetMass(massInv > 0.0f ? 1.0f / massInv : 0.0f); }
    // hkpRigidBody::setInertiaLocal / setInertiaInvLocal: the body-space inertia tensor, or its inverse, in
    // place of the one made from the shape. NOTE: only its diagonal is used (see LocalInertia).
    // The parts of the construction info that BodyInfo leaves out: inertia tensor, centre of mass, speed limits
    // and allowed penetration (for bodies made from another one's Info()).
    void TakeMassProperties(const Body& source);
    // @func 0x0091D590 hkpRigidBody::setInertiaLocal
    void SetInertiaLocal(const ape::Matrix34& inertia) { m_inertiaLocal = inertia; m_inertiaKind = InertiaKind::Tensor; }
    // @func 0x0091D54C hkpRigidBody::setInertiaInvLocal
    void SetInertiaInvLocal(const ape::Matrix34& inertiaInv) { m_inertiaLocal = inertiaInv; m_inertiaKind = InertiaKind::Inverse; }
    float Friction() const { return m_friction; }
    // @func 0x0091D694 hkpEntity::setFriction
    void SetFriction(float value) { m_friction = value; }
    float Restitution() const { return m_restitution; }
    // @func 0x0091D69C hkpEntity::setRestitution
    void SetRestitution(float value) { m_restitution = value; }
    float LinearDamping() const { return m_linearDamping; }
    void SetLinearDamping(float value) { m_linearDamping = value; }
    float AngularDamping() const { return m_angularDamping; }
    void SetAngularDamping(float value) { m_angularDamping = value; }
    float GravityFactor() const { return m_gravityFactor; }
    void SetGravityFactor(float value) { m_gravityFactor = value; }
    uint8_t QualityType() const { return m_qualityType; }
    void SetQualityType(uint8_t value);
    // How far another body may sink into this one before the continuous simulation steps in: no more than
    // a part of its thinnest side, unless a depth was set; without limit for fixed bodies.
    float AllowedPenetrationDepth() const;
    void SetAllowedPenetrationDepth(float depth) { m_allowedPenetrationDepth = depth; }
    // Speed limits applied every step (hkpMotion's hkUFloat8 limits).
    float MaxLinearVelocity() const { return m_maxLinearVelocity; }
    void SetMaxLinearVelocity(float value) { m_maxLinearVelocity = value; }
    float MaxAngularVelocity() const { return m_maxAngularVelocity; }
    void SetMaxAngularVelocity(float value) { m_maxAngularVelocity = value; }

    // Centre of mass in world space: the shape centre unless a local centre
    // of mass was set (hkpRigidBody::setCenterOfMassLocal).
    ape::Vec3 CenterOfMass() const;
    // Centre of mass in the body's frame.
    ape::Vec3 LocalCenterOfMass() const;
    void SetLocalCenterOfMass(const ape::Vec3& local) { m_localCom = local; m_hasLocalCom = true; }
    void ClearLocalCenterOfMass() { m_hasLocalCom = false; }
    // How far the shape reaches from the centre of mass: the distance of the further of the
    // two extreme corners of its box (hkpMotion's object radius, which bounds how far any
    // point of the body moves when it turns).
    float ObjectRadius() const;

    ape::Aabb WorldBounds() const override;

    // Listeners are owned by the body; `key` identifies the listener for
    // removal (the hook layers use the address of the listening object).
    void AddContactListener(const void* key, std::unique_ptr<ContactListener> listener);
    void RemoveContactListener(const void* key);
    void AddEntityListener(const void* key, std::unique_ptr<EntityListener> listener);
    void RemoveEntityListener(const void* key);
    void FireContact(ContactPointEvent& event, bool removed = false);

    // The constraints of the world that act on this body (hkpEntity's master and
    // slave constraint lists together), in world order; none outside a world.
    int NumConstraints() const;
    Constraint* GetConstraint(int index) const;

    // Opaque per-body word the game sets but this world does not use
    // (Havok field +0xA6 of hkpRigidBody).
    uint16_t field_A6 = 0;

    // hkpEntity::m_autoRemoveLevel (+0xCC): when the heap runs short, the world's memory
    // watchdog removes bodies with the highest level first; 0 means never.
    int8_t autoRemoveLevel = 0;
    // hkpEntity::m_uid (+0xD0): handed out by the world on add, in add order; sorting
    // by it keeps callback order independent of memory addresses.
    uint32_t uid = 0xFFFFFFFFu;
    // The body of a character (hkpMotion type 7, MOTION_CHARACTER, on the console): physics::CharacterBody moves it.
    bool isCharacter = false;

    // Releases the storage of empty listener lists.
    void DeallocateInternalArrays();

private:
    // Follows up a change of the body's transform from outside the step.
    void Moved();
    friend class World;
    friend class ContinuousSimulation;
    friend class IslandManager;
    friend class SimulationIsland;
    friend class ContactManager;
    SimulationIsland* m_island = nullptr;
    int m_islandIndex = -1;   // among the island's entities (hkpEntity::m_storageIndex, +0xA4)
    std::vector<ContactPair*> m_contactPairs;   // of its world (hkpEntity's linked collidable)
    int m_solverSlot = -1;                       // its number while the world solves a step
    uint32_t m_collideMark = 0;                  // of the continuous simulation: it had its turn
    ape::Matrix34 m_transform;
    ape::Matrix34 m_stepStart = IdentityFrame();   // where the last step found it
    ape::Vec3 m_linearVelocity{ 0.0f, 0.0f, 0.0f, 0.0f };
    ape::Vec3 m_angularVelocity{ 0.0f, 0.0f, 0.0f, 0.0f };
    MotionType m_motionType;
    float m_mass, m_friction, m_restitution, m_linearDamping, m_angularDamping, m_gravityFactor;
    ape::Matrix34 m_inertiaLocal = IdentityFrame();
    enum class InertiaKind : uint8_t { FromShape, Tensor, Inverse };
    InertiaKind m_inertiaKind = InertiaKind::FromShape;
    uint8_t m_qualityType;
    float m_allowedPenetrationDepth = -1.0f;   // negative: not set
    float m_maxLinearVelocity = 200.0f;
    float m_maxAngularVelocity = 200.0f;
    bool m_active = true;
    float m_sleepTime = 0.0f;
    bool m_hasLocalCom = false;
    ape::Vec3 m_localCom{ 0.0f, 0.0f, 0.0f, 0.0f };
    std::vector<std::pair<const void*, std::unique_ptr<ContactListener>>> m_contactListeners;
    std::vector<std::pair<const void*, std::unique_ptr<EntityListener>>> m_entityListeners;
};

// One contact of a linear shape cast (an hkpRootCdPoint of the all-hits
// collector hkpAllCdPointCollector on the console).
struct ShapeCastResult {
    float fraction = 1.0f;                        // along the cast where the shape first touches
    ape::Vec3 position{ 0.0f, 0.0f, 0.0f, 0.0f }; // contact point on the hit object
    ape::Vec3 normal{ 0.0f, 1.0f, 0.0f, 0.0f };   // from the hit object towards the cast shape
    WorldObject* object = nullptr;                // the hit body
};

// -- phantoms ----------------------------------------------------------------------

class PhantomListener {
public:
    virtual ~PhantomListener() = default;
    virtual void OverlapAdded(Phantom& phantom, WorldObject& other) = 0;
    virtual void OverlapRemoved(Phantom& phantom, WorldObject& other) = 0;
    // The phantom is being destroyed (hkpPhantomListener::phantomDeletedCallback).
    virtual void PhantomDeleted(Phantom& phantom) { (void)phantom; }
};

enum class PhantomKind : uint8_t {
    Aabb  = 0,   // hkpAabbPhantom
    Shape = 1,   // hkpSimpleShapePhantom
};

struct RayResult;
struct ClosestPoint;

class Phantom : public WorldObject {
public:
    // An AABB phantom.
    explicit Phantom(const ape::Aabb& box);
    // A shape phantom at `transform`.
    Phantom(const Shape& shape, const ape::Matrix34& transform);
    ~Phantom() override;

    PhantomKind Kind() const { return m_kind; }
    const ape::Aabb& Box() const { return m_box; }
    // @func 0x00924B90 hkpAabbPhantom::setAabb
    void SetBox(const ape::Aabb& box) { m_box = box; BoundsChanged(); }
    const ape::Matrix34& Transform() const { return m_transform; }
    // @func 0x00929E98 hkpShapePhantom::setTransform
    void SetTransform(const ape::Matrix34& transform) { m_transform = transform; BoundsChanged(); }
    // Moves a shape phantom, keeping its rotation (the overlaps follow at the next step;
    // the console's extra AABB tolerance has no use here).
    // @func 0x00929FDC hkpShapePhantom::setPosition
    void SetPosition(const ape::Vec3& position) { m_transform.translation = position; BoundsChanged(); }

    ape::Aabb WorldBounds() const override;

    // Objects overlapping the phantom after the last update.
    const std::vector<WorldObject*>& Overlaps() const { return m_overlaps; }
    // Whether `object` is in the overlap list.
    bool IsOverlapping(const WorldObject* object) const;

    // Volume growth of the sound triggers (their phantoms take in the
    // sound's falloff). On the console the phantom leaves its world, gets a
    // new shape and enters again; here the overlaps follow at the next step.
    // A sphere phantom in a world grows by `extra` (nothing below 1e-5);
    // returns its old radius, 0 when it is no sphere phantom in a world
    // (0x0044DD50).
    float GrowSphere(float extra);
    // A box phantom in a world: `oldMin`/`oldMax` receive its box (-/+ the
    // half extents); unless both offsets are (nearly) zero the box grows by
    // `minOffset` (added to the minimum corner) and `maxOffset`, keeping
    // the rest in place, with the phantom moved to the new centre
    // (0x0044DED8). False when it is no box phantom in a world.
    bool GrowBox(const ape::Vec3& minOffset, const ape::Vec3& maxOffset, ape::Vec3& oldMin, ape::Vec3& oldMax);

    // Moves the phantom to `position` and sweeps its shape from there to `to`
    // against the bodies of its world its filter word accepts, collecting
    // every contact (nearest first); returns the count, 0 when the phantom is
    // not in a world (hkpShapePhantom::setPositionAndLinearCast with an
    // hkpAllCdPointCollector).
    // `withStart` also reports what it overlaps before it moves (the console's start collector), at fraction 0.
    int LinearCastAll(const ape::Vec3& position, const ape::Vec3& to, std::vector<ShapeCastResult>& out,
                      bool withStart = false);
    // The same, taking over a new rotation too (hkpShapePhantom::setTransformAndLinearCast).
    int SetTransformAndLinearCastAll(const ape::Matrix34& transform, const ape::Vec3& to,
                                     std::vector<ShapeCastResult>& out);
    // Sweeps `object`'s shape, placed at `from`, to the position `to` against only the
    // bodies overlapping the phantom (hkpAabbPhantom::linearCast); same results.
    int LinearCastOverlaps(const WorldObject& object, const ape::Matrix34& from, const ape::Vec3& to,
                           std::vector<ShapeCastResult>& out) const;
    // Calls `onPenetration` for the overlapping bodies whose shapes meet the phantom's,
    // until it answers false.
    void GetPenetrations(const std::function<bool(WorldObject& other)>& onPenetration) const;
    // Reports where the phantom's shape (A) is nearest to each body (B) whose box meets the phantom's, as
    // far as the surfaces are less than `tolerance` apart (negative: the world's collision tolerance).
    void GetClosestPoints(const std::function<void(WorldObject& other, const ClosestPoint& point)>& onPoint,
                          float tolerance = -1.0f) const;

    // Gives a shape phantom another shape; its overlaps follow at once. Queued while the
    // world is locked.
    void ReplaceShape(const Shape& shape);

    // A new phantom of the same kind, place, filter word and properties, outside any
    // world and without listeners. The caller owns the reference.
    Phantom* Clone() const;

    // Ray casts against only the bodies overlapping the phantom (whose filter
    // word the world's filter accepts against `filterInfo`; 0 accepts all).
    // CastRay keeps the nearest hit (false when none); CastRayAll collects
    // every hit, nearest first, and returns the count.
    bool CastRay(const ape::Vec3& from, const ape::Vec3& to, uint32_t filterInfo, RayResult& out) const;
    int CastRayAll(const ape::Vec3& from, const ape::Vec3& to, uint32_t filterInfo, std::vector<RayResult>& out) const;

    // Releases the storage of empty listener / overlap lists.
    void DeallocateInternalArrays();
    // Sorts the overlap list into an order that does not depend on memory addresses
    // (bodies by uid; the console sorts by broad-phase handle id).
    void EnsureDeterministicOrder();

    void SetListener(const void* key, std::unique_ptr<PhantomListener> listener);
    void RemoveListener(const void* key);
    void RemoveAllListeners() { m_listeners.clear(); }

private:
    friend class World;
    // Recomputes the overlap list against the world's bodies, reporting the changes.
    void UpdateOverlaps(World& world);
    // Adds `object` to the overlap list and tells the listeners (the console's
    // listeners could veto the add; the port's cannot).
    void AddOverlap(WorldObject* object);
    // Removes `object` from the overlap list (if there) and tells the listeners.
    void DropOverlap(WorldObject* object);

    PhantomKind m_kind;
    ape::Aabb m_box{};
    ape::Matrix34 m_transform = IdentityFrame();
    std::vector<WorldObject*> m_overlaps;
    std::vector<std::pair<const void*, std::unique_ptr<PhantomListener>>> m_listeners;
};

// -- actions --------------------------------------------------------------------------

// Something applied to bodies every step (hkpAction).
class Action {
public:
    virtual ~Action() = default;
    virtual void Apply(World& world, float dt) = 0;
};

// -- queries ----------------------------------------------------------------------------

struct RayResult {
    float fraction = 1.0f;
    ape::Vec3 normal{ 0.0f, 0.0f, 0.0f, 0.0f };
    WorldObject* object = nullptr;

    // Back to "nothing hit": full fraction, no object (the normal is left as
    // it is; it means nothing without a hit).
    // @func 0x00736A50 hkpWorldRayCastOutput::reset
    void Reset()
    {
        fraction = 1.0f;
        object = nullptr;
    }
};

// One body touching another right now (an hkpRootCdPoint of the
// character body's contact collector on the console).
struct BodyContact {
    ape::Vec3 position{ 0.0f, 0.0f, 0.0f, 0.0f };  // on the queried body's surface
    ape::Vec3 normal{ 0.0f, 1.0f, 0.0f, 0.0f };    // from the other body towards the queried one
    float depth = 0.0f;                            // penetration
    Body* other = nullptr;
};

// The contact points the solver is about to work on for one touching pair
// (the points of an hkpSimpleConstraintContactMgr on the console). A solver
// hook installed for one of the bodies may move, re-aim or add points and
// scale how heavy each body appears to this contact before they are solved.
struct SolverPoint {
    ape::Vec3 position{ 0.0f, 0.0f, 0.0f, 0.0f };
    ape::Vec3 normal{ 0.0f, 1.0f, 0.0f, 0.0f };   // from bodies[1] towards bodies[0]
    float distance = 0.0f;                        // signed, negative while penetrating
    bool added = false;                           // made by a hook, not by the collision
};
struct SolverContact {
    Body* bodies[2] = { nullptr, nullptr };
    std::vector<SolverPoint> points;
    // Inverse-mass factors (hkpResponseModifier::setInvMassScalingForContact):
    // above 1 a body yields more readily to this contact. turnScale is a
    // further factor on the inverse inertia.
    float invMassScale[2] = { 1.0f, 1.0f };
    float turnScale[2] = { 1.0f, 1.0f };
};

// -- the world ---------------------------------------------------------------------------

class World {
public:
    // A world with Havok's default settings, and one made from a description.
    World();
    explicit World(const hk::WorldCinfo& info);
    ~World();

    // What the world was made from (without what changed since; see hk::getWorldCinfo).
    const hk::WorldCinfo& CreationInfo() const { return *m_cinfo; }
    // The part of space the world is meant for, which only its border looks at (hkBroadPhaseBorder.h).
    void SetBroadPhaseBox(const ape::Aabb& box);
    const hk::SolverInfo& SolverSettings() const { return *m_solverInfo; }

    // Gives up bodies when a step would run out of memory (hkpWorld::m_memoryWatchDog); none
    // by default. The world does not own it.
    void SetMemoryWatchDog(const WorldMemoryWatchDog* watchDog) { m_memoryWatchDog = watchDog; }
    const WorldMemoryWatchDog* MemoryWatchDog() const { return m_memoryWatchDog; }

    // What joins bodies into islands: the contacts of the last step and the constraints.
    std::vector<std::pair<const Body*, const Body*>> IslandEdges() const;

    // hkpWorld::addEntity / removeEntity, addPhantom / removePhantom.
    // With `activate` false a body goes in asleep.
    void Add(WorldObject* object, bool activate = true);
    void Remove(WorldObject* object);
    void AddAction(Action* action);       // the world takes ownership
    void RemoveAction(Action* action);
    // Constraints (PhysicsConstraints.h): the world holds a reference while
    // one is in it; a body leaving the world takes its constraints along.
    void AddConstraint(Constraint* constraint);
    void RemoveConstraint(Constraint* constraint);
    const std::vector<Constraint*>& Constraints() const { return m_constraints; }
    // How the constraints are solved (see PhysicsConstraints.h).
    enum class ConstraintMethod { Iterative, Direct };
    ConstraintMethod GetConstraintMethod() const { return m_constraintMethod; }
    void SetConstraintMethod(ConstraintMethod method) { m_constraintMethod = method; }

    // What is near what (PhysicsBroadPhase.h).
    const WorldBroadPhase& BroadPhase() const { return *m_broadPhase; }
    // How carefully two bodies are collided, by their quality types.
    const hk::CollisionDispatcher& Dispatcher() const { return *m_dispatcher; }

    const std::vector<Body*>& Bodies() const { return m_bodies; }
    const std::vector<Phantom*>& Phantoms() const { return m_phantoms; }
    // Wakes every body whose bounds overlap `region` (hkpWorld::activateRegion).
    void ActivateRegion(const ape::Aabb& region);
    // Lets two bodies collide again after a filter stopped them
    // (hkpWorld::reenableCollisionBetweenEntityPair). Queued while the world is
    // locked. The console re-adds the broad-phase pair and agent at once; the PC
    // world pairs overlapping bodies each step, so the pair is picked up by the
    // next Step once the filter accepts it.
    void ReenableCollisionBetween(Body* a, Body* b);
    // The other way round: the bodies collide no more. Their contact is over, and so are impacts that were
    // still to come.
    void DropCollisionBetween(Body* a, Body* b);
    // Asks the filters again about everything `body` touches, or everything there is (null).
    void RefilterContacts(Body* body);

    // hkpWorld::reintegrateAndRecollideEntities: takes bodies that something changed after the step back to
    // its start and lets them do it again with the velocities they have now.
    enum RecollideStages : uint32_t { kReintegrate = 1, kBroadPhase = 2, kNarrowPhase = 4, kAllStages = 7 };
    void ReintegrateAndRecollide(const std::vector<Body*>& bodies, uint32_t stages = kAllStages);
    // The contacts of these bodies where they are now (hkpSimulation::collideEntitiesDiscrete).
    void CollideEntities(const std::vector<Body*>& bodies);
    // Re-runs a phantom's overlap query now (after its filter word changed),
    // firing its enter/leave listeners for objects it gained or lost.
    void RefreshPhantom(Phantom* phantom);

    // Gravity along the world's up axis (y); negative pulls down.
    float Gravity() const { return m_gravity; }
    void SetGravity(float g) { m_gravity = g; m_sideGravity = {0.0f, 0.0f, 0.0f, 0.0f}; }
    // The whole vector (hkpWorld::setGravity): a tilted board pulls sideways too.
    void SetGravity(const ape::Vec3& g) { m_gravity = g.y; m_sideGravity = {g.x, 0.0f, g.z, 0.0f}; }

    // Collision layer table: whether objects on layers a and b collide.
    bool LayersCollide(uint32_t a, uint32_t b) const;
    // Whether children with these words (kOwnersFilterInfo: none of their own) of two objects that may
    // collide do so, too.
    bool ChildrenAccept(const WorldObject& a, uint32_t childOfA, const WorldObject& b, uint32_t childOfB) const;
    void EnableLayerPair(uint32_t a, uint32_t b, bool enable);
    // To be called after EnableLayerPair on a world with objects in it (the next step does it otherwise).
    void RefilterObjects();
    // Full filter test (groups and layers).
    bool FilterAccepts(uint32_t infoA, uint32_t infoB) const;
    // An extra pair test the game can install (an hkpCollisionFilter of its own
    // set with hkpWorld::setCollisionFilter, e.g. the System Cracker filter at
    // 0x003E2B00). It is asked after the group/layer test for every pair of
    // world objects that may collide or overlap; an empty filter accepts all.
    using PairFilter = std::function<bool(const WorldObject& a, const WorldObject& b)>;
    void SetPairFilter(PairFilter filter) { m_pairFilter = std::move(filter); }
    bool HasPairFilter() const { return static_cast<bool>(m_pairFilter); }
    // What the two bodies' quality types say: false for two that nobody can push, unless one of them asks to be
    // told what it runs into (keyframed reporting: push blocks, some movers).
    bool QualitiesMeet(const Body& a, const Body& b) const;
    // FilterAccepts on the objects' filter words, then the pair filter.
    bool PairAccepts(const WorldObject& a, const WorldObject& b) const;

    // Per-body contact solver hook: called during Step for every contact of
    // `body` that is about to be solved, before any impulse is applied
    // (`self` is the hooked body's index in contact.bodies). An empty hook
    // removes it; a body leaving the world loses its hook.
    using ContactSolverHook = std::function<void(World& world, int self, SolverContact& contact)>;
    void SetContactSolverHook(Body* body, ContactSolverHook hook);

    // A fresh system group (the group filter's counter).
    uint32_t NewCollisionGroup() { return ++m_lastGroup; }

    // Runs every action of the world for this step (before integration).
    void ApplyActions(float dt);
    // Advances the simulation: contacts, actions, solving and moving, times of impact, phantoms.
    void Step(float dt);
    // The level's per-frame physics update (0x00345EB8): a character body
    // of this frame's list that moves towards another character body it
    // touches loses the velocity along their contact normals (characters do
    // not shove one another), then the world steps in equal sub-steps of at
    // most 1/15 s, and the frame list is emptied. Nothing below 1e-5 s.
    void StepFrame(float dt);
    bool Stepping() const { return m_stepping; }

    // Simulation clock: seconds simulated so far. The console world can step
    // asynchronously, so its "current time" may run ahead of the last physics
    // synchronisation instant (PSI); the PC world steps synchronously and both
    // advance together at the end of every Step.
    // @func 0x0092D318 hkpWorld::getCurrentTime
    float CurrentTime() const { return m_currentTime; }
    // @func 0x0092D324 hkpWorld::getCurrentPsiTime
    float CurrentPsiTime() const { return m_currentPsiTime; }

    // Deferred world changes (hkpWorld's pending-operation queue). Code that must
    // not change the world while it is being iterated (callbacks during a step,
    // or inside LockCriticalOperations) queues the change instead; the queue runs
    // once the last lock is released or the step ends.
    void LockCriticalOperations() { ++m_criticalLock; }
    void UnlockCriticalOperations();
    bool CriticalOperationsLocked() const { return m_criticalLock > 0 || m_stepping; }
    void QueueOperation(std::function<void()> operation);
    void ExecutePendingOperations();
    bool HasPendingOperations() const { return !m_pendingOperations.empty() || !m_pendingIslandMerges.empty(); }
    // Body changes (motion type, shape, mass) deferred while the world is
    // locked (hkpWorld's pending body operations): run together when the world is
    // unlocked.
    // Order: by the body's uid; for one body the highest priority first, then as queued.
    void QueueBodyOperation(Body* body, int priority, std::function<void(Body& body)> operation);
    void ExecutePendingBodyOperations();

    // Multithreading lock around world access (hkpWorld::lock / unlock): a
    // recursive lock, plus the count of how deep the calling code holds it.
    void Lock();
    void Unlock();
    int LockCount() const { return m_lockCount; }

    // Nearest object hit by the ray [from, to] whose filter word is accepted
    // against `filterInfo` (0 accepts everything).
    bool CastRayClosest(const ape::Vec3& from, const ape::Vec3& to, uint32_t filterInfo, RayResult& out) const;
    // Every object hit, at most `maxHits`, nearest first; returns the count.
    int CastRayAll(const ape::Vec3& from, const ape::Vec3& to, uint32_t filterInfo, RayResult* out, int maxHits) const;
    // Objects whose bounds overlap the box (phantoms only with `includePhantoms`).
    void QueryAabb(const ape::Aabb& box, bool includePhantoms, std::vector<WorldObject*>& out) const;
    // Moves `body`'s shape from `from` towards `to` against the other bodies;
    // returns the reached fraction (1 when the way is free). Dynamic bodies
    // lighter than `minMass` and those in `passed` are not in the way; `met`
    // gets the body that is.
    float LinearCast(const Body& body, const ape::Matrix34& from, const ape::Vec3& to, float minMass = 0.0f,
                     ape::Vec3* normal = nullptr, Body** met = nullptr,
                     const std::vector<Body*>* passed = nullptr) const;
    // A character's body runs into `other` (`normal` points from that one towards the character): both bodies'
    // listeners hear of it as in a step, and the hits they give wait for the end of the next one. False when one
    // of them does not want the contact answered. Nothing happens for bodies that the step itself reports.
    bool ReportCharacterContact(Body& character, Body& other, const ape::Vec3& position, const ape::Vec3& normal,
                                float separatingVelocity, bool isFirst);
    // Moves `shape` (placed with its owner's frame `from`) to the position
    // `to` and reports every body it touches on the way whose filter word is
    // accepted against `filterInfo` (0 accepts everything), one contact per
    // body at its first touch, nearest first; `ignore` is skipped. Returns the
    // number of contacts (hkpShapePhantom::setPositionAndLinearCast with an
    // all-hits collector on the console).
    int CastShapeAll(const Shape& shape, const ape::Matrix34& from, const ape::Vec3& to, uint32_t filterInfo,
                     const WorldObject* ignore, std::vector<ShapeCastResult>& out, bool withStart = false) const;

    // Calls `onPenetration` for every object whose shape meets `object`'s (placed where it
    // is) and that the filter lets collide with it, until it answers false. `object` need
    // not be in the world.
    void GetPenetrations(const WorldObject& object, const std::function<bool(WorldObject& other)>& onPenetration) const;

    // Deferred ray casts (an hkpWorldRayCastCommand batch run as one
    // collision query job on the console). `results` receives up to
    // `capacity` hits, nearest first, when the queue runs; unused entries
    // are reset. With `firstHitOnly` only the nearest hit is kept.
    // `shapeCollectionFilter` and `userData` are stored with the command
    // (hkpWorldRayCastInput) but not used by the PC queries (0x00346734).
    void QueueRayCast(const ape::Vec3& from, const ape::Vec3& to, bool shapeCollectionFilter, uint32_t filterInfo,
                      uint32_t userData, RayResult* results, int capacity, bool firstHitOnly);
    // Runs the queued casts and empties the queue (0x0034688C).
    void RunQueuedRayCasts();

    // The bodies `body` overlaps now, filtered by the collision filter
    // (contact points of hkpCharacterRigidBody on the console), and those it
    // touched in the last step and still rests against, with a depth of 0.
    // Appends to `out` and returns the number found.
    int ContactsOf(const Body& body, std::vector<BodyContact>& out) const;

    // Template bodies of the level's physics data, by name (the bodies of the
    // level's Havok packfile on the console).
    void RegisterNamedBody(Body* body);
    Body* FindNamedBody(const char* name) const;

    // Character bodies driven this frame (the game physics world's list,
    // +0x20 on the console): each character component adds its body every
    // update and takes it off when it goes away.
    void AddFrameBody(Body* body);
    void RemoveFrameBody(Body* body);
    const std::vector<Body*>& FrameBodies() const { return m_frameBodies; }

private:
    friend class Phantom;
    friend class Body;
    friend class WorldObject;
    friend class ContinuousSimulation;
    // Runs the actions and moves the awake bodies over the step.
    void Integrate(float dt);
    // Runs what is queued now, each operation followed by whatever it queued itself.
    void RunQueuedOperations();
    // Sorts the bodies that constraints and contacts with an awake body hold together into groups, which `jobs`
    // is to solve and move. `grouped` gets the bodies.
    void AddSolverGroups(StepJobs& jobs, std::vector<Body*>& grouped);
    // Reports a contact (`contact` names its bodies, normal, distance and place) to the listeners. False when it
    // is not to be answered.
    bool ReportContact(ContactPointEvent& contact, ContactPair& pair);
    // The bodies' solver hooks have their way with the points.
    bool HasSolverHook(const Body* body) const;
    void RunSolverHooks(SolverContact& contact);
    // A pair whose points are up to date: tells the listeners when its bodies touch or part.
    void MeetPair(ContactPair& pair, float dt);
    // The bodies touch no more.
    void EndContact(ContactPair& pair);
    // The contacts at the start of the step: brings all pairs up to date and drops those that are over.
    void Collide(float dt);
    // Finds the pairs of `a` with its partners - all, or those added after it - and appends them to `pairs`.
    void FindPairs(Body& a, bool allPartners, std::vector<ContactPair*>& pairs);
    // Their contact points.
    void UpdatePairs(const std::vector<ContactPair*>& pairs, float dt);
    void DropPairs(const std::vector<ContactPair*>& pairs);
    // Joins the islands of two bodies that act on each other from now on; put off while the world is locked.
    void JoinIslands(Body* a, Body* b);
    // Wakes the sleeping bodies near one that goes away or is put elsewhere.
    void WakePartners(const Body& body);
    // Which bodies came to rest and which must run on.
    void UpdateSleeping(float dt);

    std::unique_ptr<hk::WorldCinfo> m_cinfo;
    std::unique_ptr<hk::SolverInfo> m_solverInfo;
    std::unique_ptr<hk::CollisionDispatcher> m_dispatcher;
    std::unique_ptr<WorldBroadPhase> m_broadPhase;
    std::unique_ptr<ContinuousSimulation> m_continuous;   // null: contacts are only looked for once per step
    const WorldMemoryWatchDog* m_memoryWatchDog = nullptr;
    std::vector<Body*> m_bodies;
    std::vector<Phantom*> m_phantoms;
    std::vector<std::unique_ptr<Action>> m_actions;
    std::vector<Constraint*> m_constraints;
    ConstraintMethod m_constraintMethod = ConstraintMethod::Iterative;
    std::vector<Body*> m_namedBodies;
    std::vector<Body*> m_frameBodies;
    struct QueuedRayCast {
        ape::Vec3 from, to;                  // +0x00 / +0x10
        bool shapeCollectionFilter = false;  // +0x20
        uint32_t filterInfo = 0;             // +0x24
        uint32_t userData = 0;               // +0x28
        RayResult* results = nullptr;        // +0x30
        int capacity = 0;                    // +0x34
        bool firstHitOnly = false;           // +0x3D (+0x3C holds the opposite)
    };
    std::vector<QueuedRayCast> m_rayQueue;   // +0x38 (0x40-byte commands)
    std::unique_ptr<ContactManager> m_contacts;
    float m_gravity = -9.81f;
    ape::Vec3 m_sideGravity{ 0.0f, 0.0f, 0.0f, 0.0f };   // the x and z of the gravity
    float m_lastDeltaTime = 1.0f / 60.0f;
    float m_currentTime = 0.0f;
    float m_currentPsiTime = 0.0f;
    int m_criticalLock = 0;
    bool m_executingPending = false;
    std::vector<std::function<void()>> m_pendingOperations;
    // Islands to join once the world is unlocked (hkpWorldOperationQueue::m_islandMerges); keeps references.
    std::vector<std::pair<Body*, Body*>> m_pendingIslandMerges;
    struct PendingBodyOperation {   // hkpBodyOperationEntry; keeps a reference on the body
        Body* body;
        int priority;
        std::function<void(Body& body)> run;
    };
    std::vector<PendingBodyOperation> m_pendingBodyOperations;
    std::recursive_mutex m_worldLock;
    int m_lockCount = 0;
    uint32_t m_lastGroup = 0;
    uint32_t m_lastEntityUid = 0;   // hkpWorld::m_lastEntityUid
    uint32_t m_layerMask[32];
    bool m_layersChanged = false;
    uint32_t m_overlapMark = 0;              // of Phantom::UpdateOverlaps
    PairFilter m_pairFilter;
    std::vector<std::pair<Body*, ContactSolverHook>> m_solverHooks;
    bool m_stepping = false;
};

// The level's physics world (game world +0x1281D4 on the console). It is
// created on first use and lives until DestroyWorld (level teardown).
World* CurrentWorld();
World& EnsureWorld();
// The same, with these settings for a new one.
World& EnsureWorld(const hk::WorldCinfo& info);
void DestroyWorld();

// Shape tests used by the world and the hook layers.
bool ShapesOverlap(const Shape& a, const ape::Matrix34& frameA, const Shape& b, const ape::Matrix34& frameB,
                   ape::Vec3* normal = nullptr, float* depth = nullptr);
bool ShapeOverlapsAabb(const Shape& shape, const ape::Matrix34& frame, const ape::Aabb& box);
// Point of the placed shape closest to `point` (the point itself when inside).
ape::Vec3 ClosestPointOnShape(const Shape& shape, const ape::Matrix34& frame, const ape::Vec3& point);
// Ray [from, to] against a placed shape; fraction and normal of the entry point.
bool RayShape(const ape::Vec3& from, const ape::Vec3& to, const Shape& shape, const ape::Matrix34& frame,
              float& fraction, ape::Vec3& normal);
bool RayAabb(const ape::Vec3& from, const ape::Vec3& to, const ape::Aabb& box, float& fraction, ape::Vec3& normal);

} // namespace physics
} // namespace sly

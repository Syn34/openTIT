// openTIT - Contacts between bodies; see PhysicsContacts.h.
#include "sly/physics/PhysicsContacts.h"

#include "sly/physics/PhysicsClosestPoints.h"

#include "middleware/havok/hkAgent3Bridge.h"
#include "middleware/havok/hkConstraintJacobians.h"
#include "middleware/havok/hkConvexShape.h"
#include "middleware/havok/hkGskAgentUtil.h"
#include "middleware/havok/hkBvCompressedMesh.h"
#include "middleware/havok/hkMeshShapes.h"
#include "middleware/havok/hkResponseModifier.h"
#include "middleware/havok/hkRigidMotionUtil.h"
#include "middleware/havok/hkSimpleConstraintUtil.h"
#include "middleware/havok/hkSolverInfo.h"
#include "middleware/havok/hkWeldingUtility.h"
#include "middleware/havok/hkWorldCinfo.h"
#include "middleware/havok/hkWorldComponents.h"

#include <algorithm>
#include <cmath>

namespace sly {
namespace physics {

namespace {

ape::Vec3 V(float x, float y, float z) { return { x, y, z, 0.0f }; }
hk::Vector4 ToHk(const ape::Vec3& v) { return { v.x, v.y, v.z, 0.0f }; }
ape::Vec3 FromHk(const hk::Vector4& v) { return { v.x, v.y, v.z, 0.0f }; }

hk::Transform ToHk(const ape::Matrix34& frame)
{
    hk::Transform out;
    out.rotation.col[0] = ToHk(frame.xAxis);
    out.rotation.col[1] = ToHk(frame.yAxis);
    out.rotation.col[2] = ToHk(frame.zAxis);
    out.translation = ToHk(frame.translation);
    return out;
}

// The agent settings of a quality.
// NOTE: on the console hkpCollisionQualityInfo starts with them.
hk::ProcessCollisionInput::AgentConfig ConfigOf(const hk::CollisionQualityInfo& quality)
{
    hk::ProcessCollisionInput::AgentConfig config;
    config.keepManifoldDistance = quality.keepContact;
    config.manifoldAddDistanceFullFeature = quality.create4dContact;
    config.manifoldAddDistance = quality.createContact;
    config.maxDistanceForTim = quality.manifoldTimDistance;
    return config;
}

float CombinedFriction(const Body& a, const Body& b)
{
    return std::sqrt(std::max(a.Friction(), 0.0f) * std::max(b.Friction(), 0.0f));
}
float CombinedRestitution(const Body& a, const Body& b)
{
    return std::sqrt(std::max(a.Restitution(), 0.0f) * std::max(b.Restitution(), 0.0f));
}

float InverseMassOf(const Body& body) { return body.IsDynamic() ? 1.0f / body.Mass() : 0.0f; }

} // namespace

// NOTE: the port's bodies start with quality 0, which is the one of fixed bodies; on others it stands for "not
// set", and those become keyframed and debris bodies as the console's constructor makes them.
int CollisionQualityOf(const Body& body)
{
    using Dispatcher = hk::CollisionDispatcher;
    if (body.IsStatic())
        return Dispatcher::kQualityFixed;
    if (body.QualityType() == 0 || body.QualityType() >= Dispatcher::kMaxCollidableQualities)
        return body.IsKeyframed() ? Dispatcher::kQualityKeyframed : Dispatcher::kQualityDebris;
    return body.QualityType();
}

const hk::ConvexShape* WorldObject::ContactShape() const
{
    // (Nothing is written for shapes without one: several threads may ask.)
    if (m_shape.kind == ShapeKind::None || m_shape.kind == ShapeKind::Mesh || m_shape.kind == ShapeKind::Compound)
        return nullptr;
    if (!m_contactShape)
        m_contactShape = MakeConvexShape(m_shape, kContactRounding);
    return m_contactShape.get();
}

// ---- ContactPoints

ContactPoints::ContactPoints() { Reserve(4); }

void ContactPoints::Reserve(int numPoints)
{
    using Atom = hk::SimpleContactConstraintAtom;
    const std::size_t size = std::size_t(Atom::kHeaderSize + numPoints * (Atom::kContactPointSize + kPropertiesSize));
    std::unique_ptr<Block[]> memory(new Block[(size + sizeof(Block) - 1) / sizeof(Block)]());
    auto* const atom = new (memory.get()) Atom;
    atom->sizeOfAllAtoms = std::uint16_t(size);
    atom->numReservedContactPoints = std::uint16_t(numPoints);
    atom->maxNumContactPoints = std::uint16_t(kMaxPoints);
    atom->contactPointPropertiesStriding = std::uint8_t(kPropertiesSize);
    if (m_atom) {
        atom->info = m_atom->info;
        atom->numContactPoints = m_atom->numContactPoints;
        for (int i = 0; i < m_atom->numContactPoints; ++i) {
            atom->point(i) = m_atom->point(i);
            atom->pointProperties(i) = m_atom->pointProperties(i);
        }
    }
    m_memory = std::move(memory);
    m_atom = atom;
}

constexpr std::uint16_t kPointsChanged = 4;   // SimpleContactConstraintDataInfo::flags

hk::ContactPointId ContactPoints::Add(const hk::ContactPoint& point)
{
    const int slot = m_atom->numContactPoints;
    if (slot == kMaxPoints)
        return kNoPoint;
    if (slot == m_atom->numReservedContactPoints)
        Reserve(std::min(2 * slot, kMaxPoints));
    ++m_atom->numContactPoints;
    m_atom->info.flags |= kPointsChanged;
    m_atom->point(slot) = point;
    hk::ContactPointProperties& properties = m_atom->pointProperties(slot);
    properties = {};
    properties.m_flags = hk::ContactPointProperties::kIsNew;
    // Every second point is solved together with the one before it.
    constexpr std::uint8_t kPaired = hk::ContactPointProperties::kUsesSolverPath2;
    if (slot > 0 && !(m_atom->pointProperties(slot - 1).m_flags & kPaired))
        properties.m_flags |= kPaired;
    const auto free = std::find(m_slots.begin(), m_slots.end(), kNoPoint);
    const auto id = hk::ContactPointId(free - m_slots.begin());
    if (free == m_slots.end())
        m_slots.push_back(std::uint16_t(slot));
    else
        *free = std::uint16_t(slot);
    return id;
}

// The points behind it move up, which leaves their order to the solver as it was.
void ContactPoints::Remove(hk::ContactPointId id)
{
    const int slot = m_slots[id];
    const int last = --m_atom->numContactPoints;
    m_atom->info.flags |= kPointsChanged;
    for (int i = slot; i < last; ++i) {
        m_atom->point(i) = m_atom->point(i + 1);
        m_atom->pointProperties(i) = m_atom->pointProperties(i + 1);
    }
    m_slots[id] = kNoPoint;
    for (std::uint16_t& other : m_slots)
        if (other != kNoPoint && other > slot)
            --other;
    constexpr std::uint8_t kPaired = hk::ContactPointProperties::kUsesSolverPath2;
    for (int i = slot; i < last; ++i) {
        std::uint8_t& flags = m_atom->pointProperties(i).m_flags;
        const bool isSecond = i > 0 && !(m_atom->pointProperties(i - 1).m_flags & kPaired);
        flags = std::uint8_t(isSecond ? flags | kPaired : flags & ~kPaired);
    }
}

std::vector<hk::ContactPointId> ContactPoints::Ids() const
{
    std::vector<hk::ContactPointId> ids;
    for (std::size_t id = 0; id < m_slots.size(); ++id)
        if (m_slots[id] != kNoPoint)
            ids.push_back(hk::ContactPointId(id));
    return ids;
}

// ---- ContactPair

ContactPair::ContactPair(Body& a, Body& b) : m_bodies{ &a, &b }
{
    const bool isMeshA = a.GetShape().HasMesh(), isMeshB = b.GetShape().HasMesh();
    if (isMeshA && (!isMeshB || (!a.IsDynamic() && b.IsDynamic())))
        std::swap(m_bodies[0], m_bodies[1]);
}

ContactPair::~ContactPair() = default;

void ContactPair::DropPoints()
{
    for (TriangleAgent& agent : m_triangles)
        ReleaseAgent(agent);
    m_triangles.clear();
    for (MeshAgent& agent : m_meshAgents)
        ReleaseAgent(agent);
    m_meshAgents.clear();
    for (PartsAgent& agent : m_parts)
        ReleaseAgent(agent);
    m_parts.clear();
    m_compounds[0] = m_compounds[1] = nullptr;
    hk::releaseManifoldPoints(m_convex.manifold, *this, m_owner);
    m_convex = ConvexAgent{};
    hk::AgentEntry entry{};
    hk::BoxBoxAgent3::destroy(&entry, &m_boxes, this, m_owner, nullptr);
    for (const hk::ContactPointId id : m_addedPoints)
        removeContactPoint(id, m_owner);
    m_addedPoints.clear();
    m_meshes[0] = m_meshes[1] = nullptr;
    m_shapes[0] = m_shapes[1] = nullptr;
}

void ContactPair::ForgetFeatures()
{
    const auto forget = [](std::vector<TriangleAgent>& agents) {
        for (TriangleAgent& agent : agents)
            agent.isNew = true;
    };
    m_convex.isNew = true;
    forget(m_triangles);
    for (MeshAgent& agent : m_meshAgents)
        forget(agent.triangles);
    for (PartsAgent& parts : m_parts) {
        parts.convex.isNew = true;
        forget(parts.triangles);
        for (MeshAgent& agent : parts.meshes)
            forget(agent.triangles);
    }
}

void ContactPair::Update(const Settings& settings)
{
    Update(m_bodies[0]->Transform(), m_bodies[1]->Transform(), settings);
}

void ContactPair::Update(const ape::Matrix34& frameA, const ape::Matrix34& frameB, const Settings& settings)
{
    const Shape &shapeA = m_bodies[0]->GetShape(), &shapeB = m_bodies[1]->GetShape();
    const hk::ConvexShape* const convexA = m_bodies[0]->ContactShape();
    const hk::ConvexShape* const convexB = m_bodies[1]->ContactShape();
    const TriangleMesh* const meshA = shapeA.kind == ShapeKind::Mesh ? shapeA.mesh.get() : nullptr;
    const TriangleMesh* const meshB = shapeB.kind == ShapeKind::Mesh ? shapeB.mesh.get() : nullptr;
    const CompoundShape* const compoundA = shapeA.kind == ShapeKind::Compound ? shapeA.compound.get() : nullptr;
    const CompoundShape* const compoundB = shapeB.kind == ShapeKind::Compound ? shapeB.compound.get() : nullptr;
    if (convexA != m_shapes[0] || convexB != m_shapes[1] || meshA != m_meshes[0] || meshB != m_meshes[1]
        || compoundA != m_compounds[0] || compoundB != m_compounds[1]) {
        DropPoints();
        m_compounds[0] = compoundA;
        m_compounds[1] = compoundB;
        m_shapes[0] = convexA;
        m_shapes[1] = convexB;
        m_meshes[0] = meshA;
        m_meshes[1] = meshB;
    }
    if ((!convexA && !meshA && !compoundA) || (!convexB && !meshB && !compoundB))
        return;
    // Of a compound it is the parts that have filter words.
    if (!compoundA && !compoundB && !Accepts(shapeA.filterInfo, shapeB.filterInfo)) {
        DropPoints();
        return;
    }

    const hk::Transform transforms[2] = { ToHk(WorldFrame(shapeA, frameA)), ToHk(WorldFrame(shapeB, frameB)) };
    const hk::CdBody cdBodies[2] = { { convexA, kNoTriangleKey, &transforms[0], nullptr },
                                     { convexB, kNoTriangleKey, &transforms[1], nullptr } };
    hk::ProcessCollisionInput::AgentConfig config = ConfigOf(*settings.quality);
    // NOTE: the console waits with points of a corner on a corner or an edge until the shapes overlap, as they may
    // be there by mistake while two faces come down on each other; it has agents of their own for round shapes. Here
    // the welding and ExpandManifold see to that.
    config.manifoldAddDistance = config.manifoldAddDistanceFullFeature;
    hk::ProcessCollisionInput collisionInput;
    collisionInput.m_tolerance = settings.tolerance;
    collisionInput.m_config = &config;

    hk::Agent3ProcessInput input{};
    input.bodyA = &cdBodies[0];
    input.bodyB = &cdBodies[1];
    input.input = &collisionInput;
    input.contactMgr = this;
    input.aTb.setMulInverseMul(transforms[0], transforms[1]);
    settings.output->reset();
    settings.output->constraintOwner = &m_owner;

    if (compoundA || compoundB)
        UpdateParts(frameA, frameB, input, settings);
    else if (meshA && meshB)
        UpdateMeshes(shapeA, shapeB, m_meshAgents, input, settings);
    else if (meshB)
        UpdateMesh(shapeB, shapeA.filterInfo, m_triangles, input, settings);
    else if (shapeA.kind == ShapeKind::Box && shapeB.kind == ShapeKind::Box)
        UpdateBoxes(input, settings);
    else
        UpdateConvex(m_convex, input, settings);
}

void ContactPair::StorePoints(hk::ProcessCollisionOutput& output)
{
    for (int i = 0; i < output.numContactPoints(); ++i) {
        const hk::ProcessCdPoint& point = output.contactPoints[i];
        PointOf(hk::ContactPointId(point.contactPointId)) = point.contact;
    }
    output.firstFreeContactPoint = output.contactPoints;
}

bool ContactPair::LeadsOut(const hk::Agent3ProcessInput& input, const hk::ContactPoint& point) const
{
    constexpr float kSideways = 0.1f;
    const auto alongFace = [&point](const hk::CdBody& body) {
        const hk::Vector4* const v = static_cast<const hk::TriangleShape*>(body.m_shape)->m_vertices;
        const hk::Vector4 face = hk::rotatedDir(hk::bodyTransform(body).rotation, (v[1] - v[0]).cross(v[2] - v[0]));
        const float size = std::sqrt(face.lengthSquared3());
        return size > 0.0f ? face.dot3(point.separatingNormal) / size : 0.0f;
    };
    return alongFace(*input.bodyA) < kSideways && alongFace(*input.bodyB) > -kSideways;
}

void ContactPair::UpdateBoxes(const hk::Agent3ProcessInput& input, const Settings& settings)
{
    hk::AgentEntry entry{};
    hk::BoxBoxAgent3::process(input, &entry, &m_boxes, nullptr, *settings.output);
    StorePoints(*settings.output);
}

void ContactPair::UpdateConvex(ConvexAgent& agent, const hk::Agent3ProcessInput& input, const Settings& settings)
{
    const auto& a = *static_cast<const hk::ConvexShape*>(input.bodyA->m_shape);
    const auto& b = *static_cast<const hk::ConvexShape*>(input.bodyB->m_shape);
    if (agent.isNew) {
        if (b.m_type == hk::kShapeTypeTriangle)
            agent.cache.initForTriangle(a, b, input.aTb);
        else
            agent.cache.init(a, b, input.aTb);
        agent.isNew = false;
    }
    const int numBefore = agent.manifold.m_numContactPoints;
    hk::Vector4 normal;
    hk::processGskCollisionNoTim(input, nullptr, nullptr, agent.cache, agent.manifold, normal, false, *settings.output);
    if (numBefore == 0 && agent.manifold.m_numContactPoints == 1 && a.getNumCollisionSpheres() > 1
        && b.getNumCollisionSpheres() > 1) {
        const hk::ContactPoint first = settings.output->contactPoints[0].contact;
        settings.output->firstFreeContactPoint = settings.output->contactPoints;
        ExpandManifold(agent, input, first, settings);
        hk::processGskCollisionNoTim(input, nullptr, nullptr, agent.cache, agent.manifold, normal, false,
                                     *settings.output);
    }
    if (m_middleOfA) {
        const float touching = -(a.m_radius + b.m_radius) * 0.5f;   // deeper: the triangles cross
        for (int i = 0; i < settings.output->numContactPoints(); ++i) {
            const hk::ContactPoint& point = settings.output->contactPoints[i].contact;
            if (point.separatingNormal.w < touching && !LeadsOut(input, point)) {
                settings.output->firstFreeContactPoint = settings.output->contactPoints;
                hk::releaseManifoldPoints(agent.manifold, *this, m_owner);
                agent.manifold = {};
                agent.isNew = true;
                return;
            }
        }
    }
    StorePoints(*settings.output);
}

// The search gives one point at a time. A shape that lands flat would tilt over its first one, so the others are
// found at once: by turning the shape a little about it, to each side.
// NOTE: on the console the points gather over the next steps, unless the pair is looked at outside of one: then the
// simulation turns the body about its lone contact point, one way and the other. It goes by the direction of the
// body's middle and by the collision tolerance for how far.
// @func 0x00944228 hkpSimulation::collideEntitiesNarrowPhaseDiscrete (NOTE: name from its role)
void ContactPair::ExpandManifold(ConvexAgent& agent, const hk::Agent3ProcessInput& input, const hk::ContactPoint& first,
                                 const Settings& settings)
{
    constexpr float kTurn = 0.02f;
    const hk::Transform& frameA = hk::bodyTransform(*input.bodyA);
    const hk::Vector4 normal{ first.separatingNormal.x, first.separatingNormal.y, first.separatingNormal.z, 0.0f };
    const hk::Matrix3 frame = hk::simple_constraint::contactFrame(normal);
    for (int i = 0; i < 4; ++i) {
        // An axis half way between the tangents, so that a face comes down on its corners.
        const float s = i & 1 ? 1.0f : -1.0f, t = i & 2 ? 1.0f : -1.0f;
        const hk::Vector4 axis = frame.col[1] * (s * std::sqrt(0.5f)) + frame.col[2] * (t * std::sqrt(0.5f));
        const auto turned = [&](const hk::Vector4& v) {
            return v * std::cos(kTurn) + axis.cross(v) * std::sin(kTurn)
                 + axis * (axis.dot3(v) * (1.0f - std::cos(kTurn)));
        };
        hk::Transform frameOfTurned;
        for (int c = 0; c < 3; ++c)
            frameOfTurned.rotation.col[c] = turned(frameA.rotation.col[c]);
        frameOfTurned.translation = first.position + turned(frameA.translation - first.position);
        frameOfTurned.translation.w = 0.0f;

        hk::CdBody bodyA = *input.bodyA;
        bodyA.m_motion = &frameOfTurned;
        hk::Agent3ProcessInput turnedInput = input;
        turnedInput.bodyA = &bodyA;
        turnedInput.aTb.setMulInverseMul(frameOfTurned, hk::bodyTransform(*input.bodyB));
        hk::Vector4 ignored;
        hk::processGskCollisionNoTim(turnedInput, nullptr, nullptr, agent.cache, agent.manifold, ignored, false,
                                     *settings.output);
        settings.output->firstFreeContactPoint = settings.output->contactPoints;
    }
}

void ContactPair::ReleaseAgent(TriangleAgent& agent)
{
    hk::releaseManifoldPoints(agent.manifold, *this, m_owner);
    if (agent.deepPoint != kNoPoint)
        removeContactPoint(agent.deepPoint, m_owner);
    agent.deepPoint = kNoPoint;
}

void ContactPair::ReleaseAgent(PartsAgent& agent)
{
    hk::releaseManifoldPoints(agent.convex.manifold, *this, m_owner);
    for (TriangleAgent& triangle : agent.triangles)
        ReleaseAgent(triangle);
    for (MeshAgent& mesh : agent.meshes)
        ReleaseAgent(mesh);
}

void ContactPair::ReleaseAgent(MeshAgent& agent)
{
    for (TriangleAgent& triangle : agent.triangles)
        ReleaseAgent(triangle);
}

bool ContactPair::Accepts(uint32_t childOfA, uint32_t childOfB) const
{
    const World* const world = m_bodies[0]->GetWorld();
    return !world || world->ChildrenAccept(*m_bodies[0], childOfA, *m_bodies[1], childOfB);
}

void ContactPair::UpdateParts(const ape::Matrix34& frameA, const ape::Matrix34& frameB, hk::Agent3ProcessInput& input,
                              const Settings& settings)
{
    // One shape as the parts of a body: a compound's, or the shape itself.
    struct Parts {
        const Shape& shape;
        ape::Matrix34 frame;   // the one the offsets of the parts count from
        const CompoundShape* compound;
        const hk::ConvexShape* convex;
        Parts(const Body& body, const ape::Matrix34& owner)
            : shape(body.GetShape()), frame(owner),
              compound(shape.kind == ShapeKind::Compound ? shape.compound.get() : nullptr), convex(body.ContactShape())
        {
            if (compound)
                frame = WorldFrame(shape, owner);
        }
        size_t Count() const { return compound ? compound->parts.size() : 1; }
        const Shape& Part(size_t i) const { return compound ? compound->parts[i] : shape; }
        const hk::ConvexShape* Convex(size_t i) const { return compound ? compound->contactShapes[i].get() : convex; }
    };
    const Parts a(*m_bodies[0], frameA), b(*m_bodies[1], frameB);
    std::vector<ape::Aabb> boxesOfB(b.Count());
    for (size_t i = 0; i < b.Count(); ++i)
        boxesOfB[i] = b.Part(i).WorldBounds(b.frame);

    for (PartsAgent& agent : m_parts)
        agent.isNear = false;
    for (size_t i = 0; i < a.Count(); ++i) {
        const Shape& partA = a.Part(i);
        const hk::ConvexShape* const convexA = a.Convex(i);
        const bool isMeshA = partA.kind == ShapeKind::Mesh && partA.mesh;
        if (!convexA && !isMeshA)
            continue;
        const ape::Aabb boxA = partA.WorldBounds(a.frame);
        const hk::Transform transformA = ToHk(WorldFrame(partA, a.frame));
        for (size_t k = 0; k < b.Count(); ++k) {
            const ape::Aabb& boxB = boxesOfB[k];
            const float reach = settings.tolerance;
            if (boxA.min.x - reach > boxB.max.x || boxA.max.x + reach < boxB.min.x || boxA.min.y - reach > boxB.max.y
                || boxA.max.y + reach < boxB.min.y || boxA.min.z - reach > boxB.max.z
                || boxA.max.z + reach < boxB.min.z)
                continue;
            const Shape& partB = b.Part(k);
            const hk::ConvexShape* const convexB = b.Convex(k);
            const bool isMeshB = partB.kind == ShapeKind::Mesh && partB.mesh;
            if ((!convexB && !isMeshB) || !Accepts(partA.filterInfo, partB.filterInfo))
                continue;
            auto agent = std::find_if(m_parts.begin(), m_parts.end(), [i, k](const PartsAgent& known) {
                return known.parts[0] == i && known.parts[1] == k;
            });
            if (agent == m_parts.end()) {
                agent = m_parts.emplace(m_parts.end());
                agent->parts[0] = i;
                agent->parts[1] = k;
            }
            agent->isNear = true;

            const hk::Transform transformB = ToHk(WorldFrame(partB, b.frame));
            const hk::CdBody bodyA{ convexA, kNoTriangleKey, &transformA, nullptr };
            const hk::CdBody bodyB{ convexB, kNoTriangleKey, &transformB, nullptr };
            input.bodyA = &bodyA;
            input.bodyB = &bodyB;
            input.aTb.setMulInverseMul(transformA, transformB);
            settings.output->firstFreeContactPoint = settings.output->contactPoints;
            if (isMeshA && isMeshB) {
                UpdateMeshes(partA, partB, agent->meshes, input, settings);
            } else if (isMeshB) {
                UpdateMesh(partB, partA.filterInfo, agent->triangles, input, settings);
            } else if (isMeshA) {
                UpdateTrianglesOf(partA, partB.filterInfo, agent->triangles, input, settings);
            } else {
                UpdateConvex(agent->convex, input, settings);
            }
        }
    }
    m_parts.erase(std::remove_if(m_parts.begin(), m_parts.end(),
                                 [this](PartsAgent& agent) {
                                     if (!agent.isNear)
                                         ReleaseAgent(agent);
                                     return !agent.isNear;
                                 }),
                  m_parts.end());
}

// Triangles have no inside, so a shape that got well through one is pushed back to the side its middle is on.
bool ContactPair::UpdateDeepPoint(TriangleAgent& agent, const hk::Agent3ProcessInput& input, const hk::Vector4* middle)
{
    constexpr float kDeep = 0.02f;   // beyond the rounding
    const auto& shape = *static_cast<const hk::ConvexShape*>(input.bodyA->m_shape);
    const auto& triangle = *static_cast<const hk::TriangleShape*>(input.bodyB->m_shape);
    const hk::Vector4* const corners = triangle.m_vertices;
    hk::Vector4 face = (corners[1] - corners[0]).cross(corners[2] - corners[0]);
    const float size = std::sqrt(face.lengthSquared3());
    if (size <= 0.0f)
        return false;
    face = face * (1.0f / size);

    // In the triangle's space.
    const hk::Transform& frameA = hk::bodyTransform(*input.bodyA);
    const hk::Transform& frameB = hk::bodyTransform(*input.bodyB);
    hk::Transform shapeInMesh;
    shapeInMesh.setMulInverseMul(frameB, frameA);
    hk::Vector4 centre;
    shape.getCentre(centre);
    centre.w = 0.0f;
    centre = middle ? hk::transformedInversePos(frameB, *middle) : hk::transformedPos(shapeInMesh, centre);
    if ((centre - corners[0]).dot3(face) < 0.0f) {
        // From a mesh's point of view that is the back of the triangle: what sticks out there next to the other
        // body did not get through it.
        if (middle)
            return false;
        face = face * -1.0f;
    }
    hk::Vector4 support;
    shape.getSupportingVertex(hk::rotatedInverseDir(shapeInMesh.rotation, face * -1.0f), support);
    const hk::Vector4 lowest = hk::transformedPos(shapeInMesh, support);
    const float height = (lowest - corners[0]).dot3(face);
    if (height > -kDeep)
        return false;
    const float winding = face.dot3((corners[1] - corners[0]).cross(corners[2] - corners[0])) < 0.0f ? -1.0f : 1.0f;
    for (int i = 0; i < 3; ++i) {
        const hk::Vector4 edge = corners[(i + 1) % 3] - corners[i];
        if (edge.cross(lowest - corners[i]).dot3(face) * winding < 0.0f)
            return false;
    }

    hk::releaseManifoldPoints(agent.manifold, *this, m_owner);
    hk::ContactPoint point;
    point.position = hk::transformedPos(frameB, lowest - face * height);
    point.position.w = 0.0f;
    point.separatingNormal = hk::rotatedDir(frameB.rotation, face);
    point.separatingNormal.w = height - shape.m_radius - triangle.m_radius;
    if (agent.deepPoint == kNoPoint)
        agent.deepPoint = NewPoint(point);
    if (agent.deepPoint != kNoPoint)
        PointOf(agent.deepPoint) = point;
    return true;
}

void ContactPair::UpdateMesh(const Shape& meshShape, uint32_t childOfA, std::vector<TriangleAgent>& agents,
                             hk::Agent3ProcessInput input, const Settings& settings)
{
    const TriangleMesh& mesh = *meshShape.mesh;
    const float thickness = meshShape.radius;   // how far the surface lies around the triangles
    const auto& shape = *static_cast<const hk::ConvexShape*>(input.bodyA->m_shape);
    hk::Transform shapeInMesh;
    shapeInMesh.setMulInverseMul(hk::bodyTransform(*input.bodyB), hk::bodyTransform(*input.bodyA));
    hk::Aabb reach;
    shape.getAabb(shapeInMesh, settings.tolerance + thickness + m_paddings[1], reach);

    hk::TriangleShape triangle;
    triangle.m_type = hk::kShapeTypeTriangle;
    triangle.m_radius = thickness + m_paddings[1];
    triangle.m_weldingType = hk::WeldingUtility::WeldingTypeTwoSided;
    hk::CdBody body = *input.bodyB;
    body.m_shape = &triangle;
    input.bodyB = &body;

    for (TriangleAgent& agent : agents)
        agent.isNear = false;
    mesh.ForEachNear({ FromHk(reach.min), FromHk(reach.max) }, [&](size_t index) {
        ape::Vec3 corners[3];
        mesh.Corners(index, corners[0], corners[1], corners[2]);
        const auto [lowX, highX] = std::minmax({ corners[0].x, corners[1].x, corners[2].x });
        const auto [lowY, highY] = std::minmax({ corners[0].y, corners[1].y, corners[2].y });
        const auto [lowZ, highZ] = std::minmax({ corners[0].z, corners[1].z, corners[2].z });
        if (lowX > reach.max.x || highX < reach.min.x || lowY > reach.max.y || highY < reach.min.y
            || lowZ > reach.max.z || highZ < reach.min.z)
            return true;
        if (!mesh.filterInfos.empty() && !Accepts(childOfA, mesh.filterInfos[index]))
            return true;
        for (int corner = 0; corner < 3; ++corner)
            triangle.m_vertices[corner] = ToHk(corners[corner]);
        triangle.m_weldingInfo = mesh.welding[index];
        body.m_shapeKey = mesh.triangles[index].key;

        auto agent = std::find_if(agents.begin(), agents.end(),
                                  [index](const TriangleAgent& a) { return a.triangle == index; });
        if (agent == agents.end()) {
            agent = agents.emplace(agents.end());
            agent->triangle = index;
        }
        agent->isNear = true;
        if (UpdateDeepPoint(*agent, input, m_middleOfA))
            return true;
        if (agent->deepPoint != kNoPoint) {
            removeContactPoint(agent->deepPoint, m_owner);
            agent->deepPoint = kNoPoint;
        }
        UpdateConvex(*agent, input, settings);
        return true;
    });
    DropFar(agents);
}

// Only what is near the other mesh's box is looked at one triangle at a time; those are convex shapes like any other.
void ContactPair::UpdateMeshes(const Shape& meshA, const Shape& meshB, std::vector<MeshAgent>& agents,
                               const hk::Agent3ProcessInput& input, const Settings& settings)
{
    hk::Transform bInA;
    bInA.setMulInverseMul(hk::bodyTransform(*input.bodyA), hk::bodyTransform(*input.bodyB));
    const ape::Aabb& box = meshB.mesh->bounds;
    // The search for the closest features needs the triangles themselves apart from each other, which only their
    // rounding makes sure of; thin ones get some for that.
    // NOTE: the console has no such lower bound; the bodies end up that much apart here.
    constexpr float kLeastRounding = 0.0075f;
    m_paddings[0] = std::max(kLeastRounding - meshA.radius, 0.0f);
    m_paddings[1] = std::max(kLeastRounding - meshB.radius, 0.0f);
    const float grown = settings.tolerance + 2.0f * kLeastRounding + meshA.radius + meshB.radius;
    const hk::Aabb reach = hk::calcAabb(bInA, { ToHk(box.min), ToHk(box.max) }, { grown, grown, grown, 0.0f });
    const hk::Vector4 middle = ToHk(m_bodies[0]->CenterOfMass());

    hk::TriangleShape triangle;
    triangle.m_type = hk::kShapeTypeTriangle;
    triangle.m_radius = meshA.radius + m_paddings[0];
    triangle.m_weldingType = hk::WeldingUtility::WeldingTypeTwoSided;
    hk::CdBody body = *input.bodyA;
    body.m_shape = &triangle;
    hk::Agent3ProcessInput triangleInput = input;
    triangleInput.bodyA = &body;

    for (MeshAgent& agent : agents)
        agent.isNear = false;
    meshA.mesh->ForEachNear({ FromHk(reach.min), FromHk(reach.max) }, [&](size_t index) {
        ape::Vec3 corners[3];
        meshA.mesh->Corners(index, corners[0], corners[1], corners[2]);
        for (int corner = 0; corner < 3; ++corner)
            triangle.m_vertices[corner] = ToHk(corners[corner]);
        triangle.m_weldingInfo = meshA.mesh->welding[index];
        body.m_shapeKey = meshA.mesh->triangles[index].key;
        auto agent = std::find_if(agents.begin(), agents.end(),
                                  [index](const MeshAgent& a) { return a.triangle == index; });
        if (agent == agents.end()) {
            agent = agents.emplace(agents.end());
            agent->triangle = index;
        }
        agent->isNear = true;
        const std::vector<uint32_t>& infos = meshA.mesh->filterInfos;
        m_middleOfA = &middle;
        UpdateMesh(meshB, infos.empty() ? 0 : infos[index], agent->triangles, triangleInput, settings);
        m_middleOfA = nullptr;
        return true;
    });
    m_paddings[0] = m_paddings[1] = 0.0f;
    agents.erase(std::remove_if(agents.begin(), agents.end(),
                                [this](MeshAgent& agent) {
                                    if (!agent.isNear)
                                        ReleaseAgent(agent);
                                    return !agent.isNear;
                                }),
                 agents.end());
}

// NOTE: a shape that got well through a triangle is only pushed back when the mesh is B's (UpdateDeepPoint).
void ContactPair::UpdateTrianglesOf(const Shape& meshA, uint32_t childOfB, std::vector<TriangleAgent>& agents,
                                    hk::Agent3ProcessInput input, const Settings& settings)
{
    const TriangleMesh& mesh = *meshA.mesh;
    hk::Transform bInA;
    bInA.setMulInverseMul(hk::bodyTransform(*input.bodyA), hk::bodyTransform(*input.bodyB));
    hk::Aabb reach;
    static_cast<const hk::ConvexShape*>(input.bodyB->m_shape)->getAabb(bInA, settings.tolerance + meshA.radius, reach);

    hk::TriangleShape triangle;
    triangle.m_type = hk::kShapeTypeTriangle;
    triangle.m_radius = meshA.radius;
    triangle.m_weldingType = hk::WeldingUtility::WeldingTypeTwoSided;
    hk::CdBody body = *input.bodyA;
    body.m_shape = &triangle;
    input.bodyA = &body;

    for (TriangleAgent& agent : agents)
        agent.isNear = false;
    mesh.ForEachNear({ FromHk(reach.min), FromHk(reach.max) }, [&](size_t index) {
        if (!mesh.filterInfos.empty() && !Accepts(mesh.filterInfos[index], childOfB))
            return true;
        ape::Vec3 corners[3];
        mesh.Corners(index, corners[0], corners[1], corners[2]);
        for (int corner = 0; corner < 3; ++corner)
            triangle.m_vertices[corner] = ToHk(corners[corner]);
        triangle.m_weldingInfo = mesh.welding[index];
        body.m_shapeKey = mesh.triangles[index].key;
        auto agent = std::find_if(agents.begin(), agents.end(),
                                  [index](const TriangleAgent& a) { return a.triangle == index; });
        if (agent == agents.end()) {
            agent = agents.emplace(agents.end());
            agent->triangle = index;
        }
        agent->isNear = true;
        UpdateConvex(*agent, input, settings);
        return true;
    });
    DropFar(agents);
}

void ContactPair::DropFar(std::vector<TriangleAgent>& agents)
{
    agents.erase(std::remove_if(agents.begin(), agents.end(),
                                     [this](TriangleAgent& agent) {
                                         if (!agent.isNear)
                                             ReleaseAgent(agent);
                                         return !agent.isNear;
                                     }),
                      agents.end());
}

// ---- points

hk::ContactPointId ContactPair::addContactPoint(const hk::CdBody&, const hk::CdBody&, const hk::ProcessCollisionInput&,
                                                hk::ProcessCollisionOutput&, const void*, hk::ContactPoint& point)
{
    return NewPoint(point);
}

hk::ContactPointId ContactPair::NewPoint(const hk::ContactPoint& point)
{
    const hk::ContactPointId id = m_points.Add(point);
    if (id == kNoPoint)
        return kNoPoint;
    SetPointMaterial(PropertiesOf(id), -1.0f, -1.0f);
    m_hasNewPoints = true;
    return id;
}

hk::Result ContactPair::reserveContactPoints(int numPoints)
{
    return NumPoints() + numPoints > ContactPoints::kMaxPoints ? 1 : 0;
}

void ContactPair::removeContactPoint(hk::ContactPointId id, hk::ConstraintOwner&) { m_points.Remove(id); }

void ContactPair::SetPointMaterial(hk::ContactPointProperties& properties, float friction, float restitution) const
{
    properties.m_friction = friction >= 0.0f ? friction : CombinedFriction(*m_bodies[0], *m_bodies[1]);
    const float bounce = restitution >= 0.0f ? restitution : CombinedRestitution(*m_bodies[0], *m_bodies[1]);
    properties.m_restitution =
        std::uint8_t(std::clamp(bounce / hk::ContactPointProperties::kRestitutionUnit, 0.0f, 255.0f));
}

void ContactPair::SetMaterial(float friction, float restitution)
{
    for (int i = 0; i < NumPoints(); ++i)
        SetPointMaterial(m_points.Atom().pointProperties(i), friction, restitution);
}

bool ContactPair::FindApproach(float dt, Approach& out) const
{
    const Body &a = *m_bodies[0], &b = *m_bodies[1];
    const ape::Vec3 comA = a.CenterOfMass(), comB = b.CenterOfMass();
    bool found = false;
    for (int i = 0; i < NumPoints(); ++i) {
        const hk::ContactPoint& point = m_points.Atom().point(i);
        const ape::Vec3 position = FromHk(point.position), normal = FromHk(point.separatingNormal);
        const float velocity = Body::SeparatingVelocity(a, b, comA, comB, position, normal);
        const float ahead = point.separatingNormal.w + velocity * dt;
        if (found && ahead >= out.distanceAhead)
            continue;
        out = { position, normal, point.separatingNormal.w, velocity, ahead };
        found = true;
    }
    return found;
}

// ---- solver hooks

void ContactPair::WriteTo(SolverContact& contact) const
{
    contact.bodies[0] = m_bodies[0];
    contact.bodies[1] = m_bodies[1];
    contact.points.clear();
    for (const hk::ContactPointId id : m_points.Ids()) {
        if (std::find(m_addedPoints.begin(), m_addedPoints.end(), id) != m_addedPoints.end())
            continue;
        const hk::ContactPoint& from = PointOf(id);
        SolverPoint& to = contact.points.emplace_back();
        to.position = FromHk(from.position);
        to.normal = FromHk(from.separatingNormal);
        to.distance = from.separatingNormal.w;
    }
}

// Points come back in the order in which they were given out, then the added ones; those keep their results from
// step to step as well.
void ContactPair::TakeOver(const SolverContact& contact)
{
    std::vector<hk::ContactPointId> ids;
    for (const hk::ContactPointId id : m_points.Ids())
        if (std::find(m_addedPoints.begin(), m_addedPoints.end(), id) == m_addedPoints.end())
            ids.push_back(id);

    constexpr std::uint8_t kDisabled = hk::ContactPointProperties::kContactIsDisabled;
    std::size_t numAdded = 0, numOwn = 0;
    for (const SolverPoint& from : contact.points) {
        hk::ContactPoint point;
        point.position = ToHk(from.position);
        point.separatingNormal = { from.normal.x, from.normal.y, from.normal.z, from.distance };
        hk::ContactPointId id = kNoPoint;
        if (!from.added && numOwn < ids.size()) {
            id = ids[numOwn++];
        } else {
            if (numAdded == m_addedPoints.size()) {
                id = NewPoint(point);
                if (id == kNoPoint)
                    continue;
                m_addedPoints.push_back(id);
            }
            id = m_addedPoints[numAdded++];
        }
        PointOf(id) = point;
        PropertiesOf(id).m_flags &= std::uint8_t(~kDisabled);
    }
    for (; numOwn < ids.size(); ++numOwn)   // left out by a hook
        PropertiesOf(ids[numOwn]).m_flags |= kDisabled;
    while (m_addedPoints.size() > numAdded) {
        removeContactPoint(m_addedPoints.back(), m_owner);
        m_addedPoints.pop_back();
    }
    invMassScale[0] = contact.invMassScale[0];
    invMassScale[1] = contact.invMassScale[1];
}

// ---- solving

// NOTE: the console bounces the bodies at one new point after the other, which sets a box that lands flat turning;
// here they bounce once, at the middle of the points. It leaves restitutions up to 0.3 to the solver, which here
// has them bounce as well. How deep a point is when it is made is always tolerated at first, so that bodies made
// inside each other come apart slowly.
// See hk::SimpleConstraintContactMgr::respondToNewPoint for the console's way.
void ContactPair::RespondToNewPoints(const hk::SolverInfo& solverInfo, const hk::StepInfo& stepInfo)
{
    if (!m_hasNewPoints)
        return;
    m_hasNewPoints = false;
    constexpr float kMinRestitutionToBounceNow = 0.02f;
    constexpr float kFirstImpulseShare = 0.2f;
    constexpr float kBounceSurplus = 1.3f;
    constexpr std::uint8_t kIsNew = hk::ContactPointProperties::kIsNew;
    hk::SimpleContactConstraintAtom& atom = m_points.Atom();
    Body &a = *m_bodies[0], &b = *m_bodies[1];
    const float inverseMassA = InverseMassOf(a) * invMassScale[0], inverseMassB = InverseMassOf(b) * invMassScale[1];
    const float inverseMass = inverseMassA + inverseMassB;
    const float mass = inverseMass > 0.0f ? 1.0f / inverseMass : 0.0f;
    const ape::Vec3 comA = a.CenterOfMass(), comB = b.CenterOfMass();

    hk::Vector4 position{}, normal{};
    float restitution = 0.0f, friction = 0.0f, slowest = 0.0f;
    int numBouncing = 0;
    for (int i = 0; i < atom.numContactPoints; ++i) {
        hk::ContactPointProperties& properties = atom.pointProperties(i);
        if (!(properties.m_flags & kIsNew))
            continue;
        const hk::ContactPoint& point = atom.point(i);
        const float velocity = Body::SeparatingVelocity(a, b, comA, comB, FromHk(point.position),
                                                        FromHk(point.separatingNormal));
        const float distance = point.separatingNormal.w;
        const bool isFast = velocity < -solverInfo.contactRestingVelocity;
        const float bounce = properties.restitution();
        if (bounce > kMinRestitutionToBounceNow && isFast) {
            if (distance + velocity * stepInfo.deltaTime > 0.0f) {
                m_hasNewPoints = true;   // its turn comes when it gets there
                continue;
            }
            position = position + point.position;
            normal = normal + hk::Vector4{ point.separatingNormal.x, point.separatingNormal.y,
                                           point.separatingNormal.z, 0.0f };
            restitution = std::max(restitution, bounce);
            friction = std::max(friction, properties.m_friction.toFloat());
            slowest = numBouncing == 0 ? velocity : std::max(slowest, velocity);
            ++numBouncing;
            properties.m_impulseApplied = 0.0f;
            properties.m_internalSolverData = 0.0f;
            properties.m_internalDataA = 0.0f;
        } else {
            const float approach = std::min(velocity, 0.0f);
            const float bounceDistance = -kBounceSurplus * bounce * approach * solverInfo.deltaTime;
            properties.m_impulseApplied = -kFirstImpulseShare * mass * approach * (1.0f + bounce);
            properties.m_internalSolverData = bounceDistance;
            properties.m_internalDataA = std::min(distance - bounceDistance, 0.0f);
        }
        properties.m_flags &= std::uint8_t(~kIsNew);
    }
    const float length = std::sqrt(normal.lengthSquared3());
    if (numBouncing == 0 || length <= 0.0f || inverseMass <= 0.0f)
        return;

    namespace sc = hk::simple_constraint;
    position = position * (1.0f / float(numBouncing));
    normal = normal * (1.0f / length);
    sc::BodyInput inputs[2]{};
    sc::BodyVelocity velocities[2];
    for (int i = 0; i < 2; ++i) {
        const Body& body = *m_bodies[i];
        inputs[i].massRelPos = position - ToHk(i == 0 ? comA : comB);
        for (int axis = 0; axis < 3; ++axis) {
            const ape::Vec3 unit = V(axis == 0 ? 1.0f : 0.0f, axis == 1 ? 1.0f : 0.0f, axis == 2 ? 1.0f : 0.0f);
            inputs[i].invInertia.col[axis] = ToHk(body.InverseInertiaTimes(unit)) * (invMassScale[i] * turnScale[i]);
        }
        inputs[i].invMasses.w = i == 0 ? inverseMassA : inverseMassB;
        velocities[i].linear = ToHk(body.LinearVelocity());
        velocities[i].angular = ToHk(body.AngularVelocity());
    }
    sc::CollideParams params;
    params.restitution = std::min(restitution, 1.0f);
    params.friction = friction;
    params.externalSeparatingVelocity = slowest;
    sc::Info info;
    sc::initInfo(inputs[0], inputs[1], sc::contactFrame(normal), info);
    sc::collide(info, params, velocities[0], velocities[1]);
    for (int i = 0; i < 2; ++i)
        if (m_bodies[i]->IsDynamic())
            m_bodies[i]->SetSolvedVelocities(FromHk(velocities[i].linear), FromHk(velocities[i].angular));
}

// A few walks over the rows cannot make a light body carry one that is a great deal heavier: it would sink into it.
// While they rest on each other the heavy one counts as less heavy than it is.
// NOTE: the console has the bodies sink.
void ContactPair::MassScales(float (&scales)[2]) const
{
    constexpr float kMaxRatio = 50.0f;
    constexpr float kResting = 1.0f;
    scales[0] = invMassScale[0];
    scales[1] = invMassScale[1];
    const float a = InverseMassOf(*m_bodies[0]), b = InverseMassOf(*m_bodies[1]);
    if (a <= 0.0f || b <= 0.0f || (a <= kMaxRatio * b && b <= kMaxRatio * a))
        return;
    Approach at;
    if (!FindApproach(0.0f, at) || at.separatingVelocity < -kResting)
        return;
    const int heavy = a < b ? 0 : 1;
    scales[heavy] *= std::max(a, b) / (kMaxRatio * std::min(a, b));
}

hk::solver::SolverConstraint ContactPair::MakeSolverConstraint()
{
    hk::solver::SolverConstraint constraint;
    constraint.instance = this;
    constraint.build = [this](const hk::solver::SchemaBuildInfo& info, hk::solver::SchemaStream& stream) {
        hk::SimpleContactConstraintAtom& atom = m_points.Atom();
        if (atom.numContactPoints == 0)
            return;
        float scales[2];
        MassScales(scales);
        if (scales[0] == 1.0f && scales[1] == 1.0f && turnScale[0] == 1.0f && turnScale[1] == 1.0f) {
            hk::solver::buildContactJacobian(atom, info, stream);
            return;
        }
        const auto factors = [](float mass, float turn) { return hk::Vector4{ mass * turn, mass * turn, mass * turn, mass }; };
        hk::solver::ConstraintModifier modifier{};
        modifier.type = hk::atoms::kModifierMassChanger;
        modifier.first = factors(scales[0], turnScale[0]);
        modifier.second = factors(scales[1], turnScale[1]);
        hk::solver::buildConstraintJacobian({ &atom, nullptr }, &modifier, info, nullptr, stream);
    };
    return constraint;
}

std::vector<hk::ContactPointProperties> ContactPair::SaveResults() const
{
    std::vector<hk::ContactPointProperties> results;
    for (int i = 0; i < NumPoints(); ++i)
        results.push_back(m_points.Atom().pointProperties(i));
    return results;
}

void ContactPair::RestoreResults(const std::vector<hk::ContactPointProperties>& results)
{
    for (int i = 0; i < NumPoints() && i < int(results.size()); ++i)
        m_points.Atom().pointProperties(i) = results[std::size_t(i)];
}

// ---- ContactManager

ContactManager::ContactManager(World& world) : m_world(world) {}

ContactManager::~ContactManager()
{
    for (const auto& pair : m_pairs)
        for (Body* body : pair->m_bodies)
            body->m_contactPairs.clear();
}

ContactPair* ContactManager::Find(const Body& a, const Body& b) const
{
    const Body& fewer = a.m_contactPairs.size() <= b.m_contactPairs.size() ? a : b;
    const Body* const other = &fewer == &a ? &b : &a;
    for (ContactPair* pair : fewer.m_contactPairs)
        if (pair->Other(fewer) == other)
            return pair;
    return nullptr;
}

ContactPair& ContactManager::FindOrMake(Body& a, Body& b)
{
    if (ContactPair* const pair = Find(a, b))
        return *pair;
    ContactPair& pair = *m_pairs.emplace_back(std::make_unique<ContactPair>(a, b));
    pair.m_index = m_pairs.size() - 1;
    for (int i = 0; i < 2; ++i) {
        std::vector<ContactPair*>& ofBody = pair.m_bodies[i]->m_contactPairs;
        pair.m_indexInBody[i] = ofBody.size();
        ofBody.push_back(&pair);
    }
    return pair;
}

void ContactManager::Remove(ContactPair& pair)
{
    pair.isOver = true;
    for (int i = 0; i < 2; ++i) {
        std::vector<ContactPair*>& ofBody = pair.m_bodies[i]->m_contactPairs;
        const size_t index = pair.m_indexInBody[i];
        ContactPair* const last = ofBody.back();
        ofBody[index] = last;
        last->m_indexInBody[last->m_bodies[0] == pair.m_bodies[i] ? 0 : 1] = index;
        ofBody.pop_back();
    }
    const size_t index = pair.m_index;
    m_bin.push_back(std::move(m_pairs[index]));
    if (index + 1 != m_pairs.size()) {
        m_pairs[index] = std::move(m_pairs.back());
        m_pairs[index]->m_index = index;
    }
    m_pairs.pop_back();
}

ContactPair::Settings ContactManager::SettingsFor(const ContactPair& pair) const
{
    ContactPair::Settings settings;
    settings.tolerance = m_world.CreationInfo().m_collisionTolerance;
    settings.quality = &m_world.Dispatcher().collisionQualityOf(CollisionQualityOf(*pair.BodyA()),
                                                                CollisionQualityOf(*pair.BodyB()));
    static thread_local const std::unique_ptr<hk::ProcessCollisionOutput> output(new hk::ProcessCollisionOutput);
    settings.output = output.get();
    return settings;
}

void ContactManager::DropPointsOf(const Body& body)
{
    for (ContactPair* pair : body.m_contactPairs)
        pair->DropPoints();
}

} // namespace physics
} // namespace sly

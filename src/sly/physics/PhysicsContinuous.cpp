// openTIT - Continuous simulation; see PhysicsContinuous.h.
#include "sly/physics/PhysicsContinuous.h"

#include "sly/physics/PhysicsBroadPhase.h"
#include "sly/physics/PhysicsClosestPoints.h"
#include "sly/physics/PhysicsConstraints.h"

#include "middleware/havok/hkBodyMotion.h"
#include "middleware/havok/hkCollisionInput.h"
#include "middleware/havok/hkConstraintJacobians.h"
#include "middleware/havok/hkConstraintSolverSetup.h"
#include "middleware/havok/hkContactAtomUtil.h"
#include "middleware/havok/hkRigidMotionUtil.h"
#include "middleware/havok/hkSimpleConstraintUtil.h"
#include "middleware/havok/hkSolverInfo.h"

#include <algorithm>
#include <cmath>
#include <memory>
#include <new>

namespace sly {
namespace physics {

namespace {

ape::Vec3 V(float x, float y, float z) { return { x, y, z, 0.0f }; }
hk::Vector4 ToHk(const ape::Vec3& v) { return { v.x, v.y, v.z, 0.0f }; }
float Length(const ape::Vec3& v) { return std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z); }

ape::Aabb Union(const ape::Aabb& a, const ape::Aabb& b)
{
    return { V(std::min(a.min.x, b.min.x), std::min(a.min.y, b.min.y), std::min(a.min.z, b.min.z)),
             V(std::max(a.max.x, b.max.x), std::max(a.max.y, b.max.y), std::max(a.max.z, b.max.z)) };
}

// The centre of mass during the motion's last stretch, and how far through it a time is.
float FractionOf(const hk::Motion& motion, float time)
{
    const auto& state = motion.m_motionState;
    return std::clamp((time - state.centerOfMass0_40.w) * state.centerOfMass1_50.w, 0.0f, 1.0f);
}
ape::Vec3 CenterAt(const hk::Motion& motion, float time)
{
    const float t = FractionOf(motion, time);
    const auto& from = motion.m_motionState.centerOfMass0_40;
    const auto& to = motion.m_motionState.centerOfMass1_50;
    return V(from.x + t * (to.x - from.x), from.y + t * (to.y - from.y), from.z + t * (to.z - from.z));
}
float TurnOf(const hk::Motion& motion) { return motion.m_motionState.deltaAngle_90.w; }   // its angle

// The quality type a pair is looked up by. NOTE: the port's bodies start with quality 0, which is the one of
// fixed bodies; on others it stands for "not set", and those become keyframed and debris bodies as the console's
// constructor makes them.
int QualityOf(const Body& body)
{
    using Dispatcher = hk::CollisionDispatcher;
    if (body.IsStatic())
        return Dispatcher::kQualityFixed;
    if (body.QualityType() == 0 || body.QualityType() >= Dispatcher::kMaxCollidableQualities)
        return body.IsKeyframed() ? Dispatcher::kQualityKeyframed : Dispatcher::kQualityDebris;
    return body.QualityType();
}

bool IsRunning(const Body& body) { return body.IsActive() && !body.IsStatic(); }

} // namespace

// The thinnest side of the shape's box decides.
// NOTE: set by the console's rigid body constructor (0x0091E100) unless the description has a value of its own.
float Body::AllowedPenetrationDepth() const
{
    constexpr float kShareOfThickness = 0.2f;
    constexpr float kThick = 0.5f;
    constexpr float kMaxDepth = 0.1f;
    if (IsStatic())
        return 3.40282e38f;
    const ape::Aabb box = m_shape.LocalBounds();
    const float thickness = std::min({ box.max.x - box.min.x, box.max.y - box.min.y, box.max.z - box.min.z });
    return thickness >= kThick ? kMaxDepth : thickness * kShareOfThickness;
}

// --- the bodies' ways ------------------------------------------------------------------------------

void ContinuousSimulation::BeginStep(const hk::StepInfo& stepInfo)
{
    m_stepInfo = { 0.0f, stepInfo.deltaTime, stepInfo.deltaTime, stepInfo.invDeltaTime };
    for (Body* body : m_world.m_bodies) {
        if (!IsRunning(*body))
            continue;
        m_wayIndex[body] = m_ways.size();
        Way& way = m_ways.emplace_back();
        way.body = body;
        way.startFrame = body->m_transform;
        body->AddReference();
    }
}

void ContinuousSimulation::EndStep()
{
    std::vector<Way> ways;
    ways.swap(m_ways);
    m_wayIndex.clear();
    m_events.clear();
    m_impactsOfPair.clear();
    m_ignoredPairs.clear();
    for (const Way& way : ways)
        way.body->RemoveReference();
}

ContinuousSimulation::Way* ContinuousSimulation::WayOf(const Body& body)
{
    const auto it = m_wayIndex.find(&body);
    return it != m_wayIndex.end() && m_ways[it->second].isRecorded ? &m_ways[it->second] : nullptr;
}

void ContinuousSimulation::RecordWay(const Body& body, const hk::Motion& motion)
{
    const auto it = m_wayIndex.find(&body);
    if (it == m_wayIndex.end())
        return;
    Way& way = m_ways[it->second];
    way.motion = motion;
    way.startCenter = motion.m_motionState.centerOfMass0_40;
    way.isTurned = TurnOf(motion) != 0.0f;
    way.isRecorded = true;
}

ContinuousSimulation::Way& ContinuousSimulation::EnsureWay(Body& body, float time)
{
    if (Way* way = WayOf(body))
        return *way;
    const auto [it, isNew] = m_wayIndex.try_emplace(&body, m_ways.size());
    if (isNew) {
        m_ways.emplace_back().body = &body;
        body.AddReference();
    }
    Way& way = m_ways[it->second];
    way.startFrame = body.m_transform;
    way.motion = hk::motionOf(body);
    auto& state = way.motion.m_motionState;
    state.centerOfMass0_40.w = time;   // a stretch of no length: it stays there until then
    state.centerOfMass1_50.w = 0.0f;
    way.startCenter = state.centerOfMass0_40;
    way.isTurned = false;
    way.isRecorded = true;
    return way;
}

// Bodies that do not turn keep their axes exactly.
ape::Matrix34 ContinuousSimulation::FrameAt(const Way& way, float time)
{
    ape::Matrix34 frame = way.startFrame;
    if (!way.isTurned) {
        const ape::Vec3 center = CenterAt(way.motion, time);
        frame.translation = V(frame.translation.x + (center.x - way.startCenter.x),
                              frame.translation.y + (center.y - way.startCenter.y),
                              frame.translation.z + (center.z - way.startCenter.z));
        return frame;
    }
    const auto& state = way.motion.m_motionState;
    const float end = state.centerOfMass1_50.w > 0.0f
                          ? state.centerOfMass0_40.w + 1.0f / state.centerOfMass1_50.w
                          : state.centerOfMass0_40.w;
    const hk::Transform pose = hk::poseAt(way.motion, std::clamp(time, state.centerOfMass0_40.w, end));
    const auto fromHk = [](const hk::Vector4& v) { return V(v.x, v.y, v.z); };
    frame.xAxis = fromHk(pose.rotation.col[0]);
    frame.yAxis = fromHk(pose.rotation.col[1]);
    frame.zAxis = fromHk(pose.rotation.col[2]);
    frame.translation = fromHk(pose.translation);
    return frame;
}

ape::Matrix34 ContinuousSimulation::FrameAt(const Body& body, float time)
{
    const Way* const way = WayOf(body);
    return way ? FrameAt(*way, time) : body.m_transform;
}

ShapeSweep ContinuousSimulation::SweepOf(const Body& body, float from)
{
    // The blend between two rotations does not turn quite evenly.
    constexpr float kUnevenTurning = 1.1f;
    ShapeSweep sweep;
    const Way* const way = WayOf(body);
    if (!way) {
        sweep.frameAt = [frame = body.m_transform](float) { return frame; };
        return sweep;
    }
    const float length = m_stepInfo.endTime - from;
    sweep.frameAt = [way, from, length](float fraction) { return FrameAt(*way, from + fraction * length); };
    const ape::Vec3 start = CenterAt(way->motion, from), end = CenterAt(way->motion, m_stepInfo.endTime);
    sweep.travel = V(end.x - start.x, end.y - start.y, end.z - start.z);
    const float angle = TurnOf(way->motion) * (1.0f - FractionOf(way->motion, from));
    if (angle > 0.0f) {
        // A ball that turns about its middle stays the same.
        float reach = body.ObjectRadius();
        const Shape& shape = body.GetShape();
        if (shape.kind == ShapeKind::Sphere) {
            const ape::Vec3 com = body.LocalCenterOfMass();
            const ape::Vec3 middle = shape.hasOffset ? shape.offset.translation : ape::Vec3{};
            reach = Length(V(middle.x - com.x, middle.y - com.y, middle.z - com.z));
        }
        sweep.turn = angle * reach * kUnevenTurning;
    }
    return sweep;
}

ape::Aabb ContinuousSimulation::SweptBox(const Way& way, float from, float to)
{
    const Shape& shape = way.body->GetShape();
    ape::Aabb box = Union(shape.WorldBounds(FrameAt(way, from)), shape.WorldBounds(FrameAt(way, to)));
    if (TurnOf(way.motion) > 0.0f && shape.kind != ShapeKind::Sphere) {
        // In between, a turning body may stick out by as much as half its turn moves its points.
        const float extra = 0.5f * std::min(TurnOf(way.motion), 1.0f) * way.body->ObjectRadius();
        box.min = V(box.min.x - extra, box.min.y - extra, box.min.z - extra);
        box.max = V(box.max.x + extra, box.max.y + extra, box.max.z + extra);
    }
    return box;
}

// @func 0x0094B510 hkpContinuousSimulation::collideEntitiesBroadPhaseContinuous (the boxes; the broad phase
// itself is World::UpdateMovedBounds)
void ContinuousSimulation::SweptBounds(std::vector<WorldObject*>& bodies, std::vector<ape::Aabb>& boxes) const
{
    for (const Way& way : m_ways) {
        if (!way.isRecorded || way.body->GetWorld() != &m_world)
            continue;
        bodies.push_back(way.body);
        boxes.push_back(SweptBox(way, m_stepInfo.startTime, m_stepInfo.endTime));
    }
}

// --- impacts ----------------------------------------------------------------------------------------

// NOTE: the console's collision agents look for impacts while they work out the contacts; here a pair is only
// looked at when it moves far enough for one.
void ContinuousSimulation::CollidePair(Body& a, Body& b, float from)
{
    const auto cannotImpact = [](const Body& body) {
        return body.GetShape().kind == ShapeKind::None || body.GetWorld() == nullptr;
    };
    if (cannotImpact(a) || cannotImpact(b) || (!a.IsDynamic() && !b.IsDynamic()))
        return;
    const hk::CollisionQualityInfo& quality = m_world.Dispatcher().collisionQualityOf(QualityOf(a), QualityOf(b));
    if (!quality.useContinuousPhysics)
        return;
    const float depth = std::min(a.AllowedPenetrationDepth(), b.AllowedPenetrationDepth());
    const float minExtraDepth = -quality.minExtraSeparation * depth;
    const ShapeSweep sweepA = SweepOf(a, from), sweepB = SweepOf(b, from);
    const float reach = Length(V(sweepA.travel.x - sweepB.travel.x, sweepA.travel.y - sweepB.travel.y,
                                 sweepA.travel.z - sweepB.travel.z)) + sweepA.turn + sweepB.turn;
    if (!(reach > minExtraDepth) || m_ignoredPairs.count({ &a, &b }) || !m_world.PairAccepts(a, b))
        return;

    // Every impact a pair has had lets it sink in a little deeper before the next one.
    const auto count = m_impactsOfPair.find({ &a, &b });
    const float numImpacts = count == m_impactsOfPair.end() ? 0.0f : float(count->second);
    ImpactSettings settings;
    settings.minSeparation = (quality.minSeparation + numImpacts * quality.minExtraSeparation) * depth;
    settings.separation = (quality.toiSeparation + numImpacts * quality.toiExtraSeparation) * depth;
    settings.accuracy = quality.toiAccuracy * depth;
    settings.minExtraDepth = minExtraDepth;
    ShapeImpact impact;
    if (!FindImpact(a.GetShape(), sweepA, b.GetShape(), sweepB, settings, impact))
        return;
    ToiEvent event;
    event.time = from + impact.fraction * (m_stepInfo.endTime - from);
    event.bodies[0] = &a;
    event.bodies[1] = &b;
    event.position = impact.point.position;
    event.normal = impact.point.normal;
    event.distance = impact.point.distance;
    event.allowedPenetration = depth;
    m_events.push_back(event);
}

// A pair of two of the bodies is looked at once.
// @func 0x0094C520 hkpContinuousSimulation::collideEntitiesNarrowPhaseContinuous
void ContinuousSimulation::CollideBodies(const std::vector<Body*>& bodies, float from)
{
    std::set<const Body*> done;
    for (Body* body : bodies) {
        done.insert(body);
        for (WorldObject* object : m_world.m_broadPhase->Partners(*body)) {
            Body* const other = object->AsBody();
            if (!other || done.count(other))
                continue;
            // As at the end of the step, the body that was added first comes first.
            if (body->uid < other->uid)
                CollidePair(*body, *other, from);
            else
                CollidePair(*other, *body, from);
        }
    }
}

void ContinuousSimulation::RemoveEventsOf(const std::vector<Body*>& bodies)
{
    const auto isOne = [&bodies](const Body* body) {
        return std::find(bodies.begin(), bodies.end(), body) != bodies.end();
    };
    m_events.erase(std::remove_if(m_events.begin(), m_events.end(),
                                  [&](const ToiEvent& e) { return isOne(e.bodies[0]) || isOne(e.bodies[1]); }),
                   m_events.end());
}

// NOTE: the port keeps no collision data of a pair from step to step that would have to be reset, too.
// @func 0x0094BC18 hkpContinuousSimulation::resetCollisionInformationForEntities
void ContinuousSimulation::ResetCollisionInformation(const Body& body)
{
    RemoveEventsOf({ const_cast<Body*>(&body) });
    if (Way* way = WayOf(body))
        way->isRecorded = false;
}

// Impacts at the same time are taken in the order of their bodies.
bool ContinuousSimulation::TakeEarliestEvent(ToiEvent& out)
{
    const auto earlier = [](const ToiEvent& a, const ToiEvent& b) {
        if (a.time != b.time)
            return a.time < b.time;
        if (a.bodies[0]->uid != b.bodies[0]->uid)
            return a.bodies[0]->uid < b.bodies[0]->uid;
        return a.bodies[1]->uid < b.bodies[1]->uid;
    };
    const auto it = std::min_element(m_events.begin(), m_events.end(), earlier);
    if (it == m_events.end())
        return false;
    out = *it;
    *it = m_events.back();
    m_events.pop_back();
    return true;
}

// NOTE: the console can stop between two impacts, when the game asks for a time inside the step, and before
// them when memory runs out; neither happens here. Its world time is that of the impact in the meantime.
// @func 0x0094D030 hkpContinuousSimulation::advanceTime
void ContinuousSimulation::AdvanceTime(World::TouchingPairs& touching)
{
    if (!m_wantImpacts)
        return;
    std::vector<Body*> bodies;
    for (const Way& way : m_ways)
        if (way.isRecorded && way.body->GetWorld() == &m_world)
            bodies.push_back(way.body);
    CollideBodies(bodies, m_stepInfo.startTime);

    const float stepStart = m_world.m_currentTime;
    ToiEvent event;
    while (TakeEarliestEvent(event)) {
        m_world.m_currentTime = stepStart + event.time;
        HandleToi(event, touching);
        ++m_numImpacts;
    }
    m_world.m_currentTime = stepStart;
}

void ContinuousSimulation::MoveToEnd(Way& way) { way.body->m_transform = FrameAt(way, m_stepInfo.endTime); }

void ContinuousSimulation::HandleToi(const ToiEvent& event, World::TouchingPairs& touching)
{
    Body& a = *event.bodies[0];
    Body& b = *event.bodies[1];
    ++m_impactsOfPair[{ &a, &b }];
    struct KeptAlive {   // whatever the listeners do
        explicit KeptAlive(Body& kept) : body(kept) { body.AddReference(); }
        ~KeptAlive() { body.RemoveReference(); }
        Body& body;
    };
    const KeptAlive keepA(a), keepB(b);

    // The listeners see the bodies as they meet.
    a.m_transform = FrameAt(a, event.time);
    b.m_transform = FrameAt(b, event.time);
    ContactPointEvent contact;
    contact.bodies[0] = &a;
    contact.bodies[1] = &b;
    contact.position = event.position;
    contact.normal = event.normal;
    contact.distance = event.distance;
    contact.separatingVelocity =
        Body::SeparatingVelocity(a, b, a.CenterOfMass(), b.CenterOfMass(), event.position, event.normal);
    SolverContact points;
    const bool hadWay[2] = { WayOf(a) != nullptr, WayOf(b) != nullptr };
    const bool isAnswered = m_world.BeginContact(contact, touching, points);

    // They may also have taken a body away or put it elsewhere, which ends the matter.
    const auto isGone = [&](const Body& body, bool hadOne) {
        return body.GetWorld() != &m_world || (hadOne && !WayOf(body));
    };
    const bool isOver = isGone(a, hadWay[0]) || isGone(b, hadWay[1]);
    std::vector<Body*> moveOn;
    if (!isAnswered)
        m_ignoredPairs.insert({ &a, &b });
    else if (!isOver)
        Respond(event, contact, points, moveOn);

    for (Body* body : { &a, &b })
        if (Way* way = WayOf(*body); way && std::find(moveOn.begin(), moveOn.end(), body) == moveOn.end())
            MoveToEnd(*way);
    if (moveOn.empty())
        return;
    const float friction = contact.friction >= 0.0f ? contact.friction
                                                    : std::sqrt(std::max(a.m_friction, 0.0f) * std::max(b.m_friction, 0.0f));
    if (SolveToi(event, friction, moveOn))
        Recollide(moveOn, event.time);
    else
        ReintegrateAndRecollide(moveOn, event.time);
}

// NOTE: like the contacts at the end of the step, an impact does not turn the bodies: there is one point for
// what may be a whole face.
void ContinuousSimulation::Respond(const ToiEvent& event, const ContactPointEvent& contact,
                                   const SolverContact& points, std::vector<Body*>& moveOn)
{
    namespace sc = hk::simple_constraint;
    Body* const bodies[2] = { event.bodies[0], event.bodies[1] };
    const bool canMove[2] = { bodies[0]->IsDynamic(), bodies[1]->IsDynamic() };
    hk::Motion motions[2];
    for (int i = 0; i < 2; ++i) {
        const Way* const way = WayOf(*bodies[i]);
        motions[i] = way ? way->motion : hk::motionOf(*bodies[i]);
        const ape::Vec3 &linear = bodies[i]->m_linearVelocity, &angular = bodies[i]->m_angularVelocity;
        motions[i].m_linearVelocity = { linear.x, linear.y, linear.z, 0.0f };
        motions[i].m_angularVelocity = { angular.x, angular.y, angular.z, 0.0f };
        motions[i].m_inertiaAndMassInv = { 0.0f, 0.0f, 0.0f,
                                           motions[i].m_inertiaAndMassInv.w * points.invMassScale[i] };
    }

    // The slowest the bodies part by after an impact, so that they do not meet again at once.
    constexpr float kSeparatingVelocity = 0.1f;
    sc::ToiResult result;
    for (const SolverPoint& point : points.points) {
        sc::CollideParams params;
        params.restitution = contact.restitution >= 0.0f ? contact.restitution
                                                         : std::max(bodies[0]->m_restitution, bodies[1]->m_restitution);
        params.friction = contact.friction >= 0.0f ? contact.friction
                                                   : std::sqrt(std::max(bodies[0]->m_friction, 0.0f)
                                                               * std::max(bodies[1]->m_friction, 0.0f));
        params.externalSeparatingVelocity = contact.separatingVelocity;
        params.extraSeparatingVelocity = kSeparatingVelocity;
        const hk::modifiers::ContactPoint at{ ToHk(point.position), ToHk(point.normal) };
        sc::collideAtTime(nullptr, at, event.time, params, motions[0], motions[1], result);
    }
    for (int i = 0; i < 2; ++i) {
        if (!canMove[i])
            continue;
        const auto &linear = motions[i].m_linearVelocity, &angular = motions[i].m_angularVelocity;
        bodies[i]->Activate();
        EnsureWay(*bodies[i], event.time);
        bodies[i]->SetSolvedVelocities(V(linear.x, linear.y, linear.z), V(angular.x, angular.y, angular.z));
    }

    // A body whose old way does not run into the other one's new velocity may finish it; only one that would has
    // to change course now.
    const float sweptA = result.velocityOfSweptA, sweptB = result.velocityOfSweptB;
    const bool both = sweptA < 0.0f && sweptB < 0.0f;
    const bool first = !canMove[1] || (canMove[0] && sweptB >= sweptA);
    if (canMove[0] && (both || first))
        moveOn.push_back(bodies[0]);
    if (canMove[1] && (both || !first))
        moveOn.push_back(bodies[1]);
}

// @func 0x0094DD98 hkpContinuousSimulation::reintegrateAndRecollideEntities
void ContinuousSimulation::ReintegrateAndRecollide(const std::vector<Body*>& bodies, float time)
{
    // A body caught between others stays where it is for the rest of the step.
    constexpr int kMaxImpactsOfBody = 16;
    const float left = m_stepInfo.endTime - time;
    const hk::StepInfo rest{ time, m_stepInfo.endTime, left, left > 0.0f ? 1.0f / left : 0.0f };
    for (Body* body : bodies) {
        Way& way = EnsureWay(*body, time);
        if (way.motion.m_motionState.centerOfMass1_50.w > 0.0f)
            hk::backStep(way.motion, time);
        const bool isStuck = ++way.numImpacts > kMaxImpactsOfBody;
        const ape::Vec3 linear = isStuck ? ape::Vec3{} : body->m_linearVelocity;
        const ape::Vec3 angular = isStuck ? ape::Vec3{} : body->m_angularVelocity;
        way.motion.m_linearVelocity = { linear.x, linear.y, linear.z, 0.0f };
        way.motion.m_angularVelocity = { angular.x, angular.y, angular.z, 0.0f };
        hk::Motion* const motion[1] = { &way.motion };
        hk::RigidMotionUtil::step(rest, motion, 1);
    }
    Recollide(bodies, time);
}

void ContinuousSimulation::Recollide(const std::vector<Body*>& bodies, float time)
{
    std::vector<WorldObject*> objects;
    std::vector<ape::Aabb> boxes;
    for (Body* body : bodies) {
        Way* const way = WayOf(*body);
        if (!way)
            continue;
        way->isTurned |= TurnOf(way->motion) != 0.0f;
        MoveToEnd(*way);
        objects.push_back(body);
        boxes.push_back(SweptBox(*way, time, m_stepInfo.endTime));
    }
    m_world.m_broadPhase->Update(objects, boxes);
    RemoveEventsOf(bodies);
    CollideBodies(bodies, time);
}

// --- impacts of bodies under constraints --------------------------------------------------------------

namespace {

// The impact as the one contact point of a contact constraint.
class ImpactContact {
public:
    ImpactContact(const ape::Vec3& position, const ape::Vec3& normal, float distance, float friction)
        : m_atom(*new (m_storage) hk::SimpleContactConstraintAtom)
    {
        m_atom.numContactPoints = m_atom.numReservedContactPoints = m_atom.maxNumContactPoints = 1;
        m_atom.contactPointPropertiesStriding = kPropertiesSize;
        new (&m_atom.point(0)) hk::ContactPoint{ ToHk(position), { normal.x, normal.y, normal.z, distance } };
        new (&m_atom.pointProperties(0)) hk::ContactPointProperties;
        m_atom.pointProperties(0).m_friction = friction;
    }
    ImpactContact(const ImpactContact&) = delete;
    ImpactContact& operator=(const ImpactContact&) = delete;
    void AddRows(const hk::solver::SchemaBuildInfo& info, hk::solver::SchemaStream& stream)
    {
        hk::solver::buildContactJacobian(m_atom, info, stream);
    }

private:
    static constexpr int kPropertiesSize = 0x20;
    alignas(16) unsigned char m_storage[hk::SimpleContactConstraintAtom::kHeaderSize
                                        + hk::SimpleContactConstraintAtom::kContactPointSize + kPropertiesSize] = {};
    hk::SimpleContactConstraintAtom& m_atom;
};

// The solver's settings for an impact: one soft sub step as long as a whole step.
hk::SolverInfo ImpactSolverInfo(const hk::SolverInfo& world, const hk::StepInfo& stepInfo)
{
    hk::SolverInfo info = world;
    info.tau = 0.5f;
    info.damping = 1.4f;
    info.frictionTau = 0.25f;
    info.integrateVelocityFactor = info.tauDivDamp = info.tau / info.damping;
    info.invIntegrateVelocityFactor = info.dampDivTau = info.damping / info.tau;
    info.dampDivFrictionTau = info.damping / info.frictionTau;
    info.frictionTauDivDamp = info.frictionTau / info.damping;
    info.gravitySubStep = info.gravityStep = {};
    info.numSteps = info.numMicroSteps = 1;
    info.invNumSteps = info.invNumMicroSteps = 1.0f;
    info.deltaTime = stepInfo.deltaTime;
    info.invDeltaTime = stepInfo.invDeltaTime;
    return info;
}

} // namespace

// NOTE: the console solves every impact that is not of the "simplified" quality this way, together with the
// other contacts of its bodies too; here contacts are no constraints, so only bodies that are linked need it.
// @func 0x0094FC60 hkpContinuousSimulation::solveToi (NOTE: name from its timer, "StSolveToi")
bool ContinuousSimulation::SolveToi(const ToiEvent& event, float friction, std::vector<Body*>& moveOn)
{
    const auto isLinked = [this](const Body* body) {
        return std::any_of(m_world.m_constraints.begin(), m_world.m_constraints.end(),
                           [body](const Constraint* c) { return c->Involves(body); });
    };
    if (m_world.m_constraintMethod != World::ConstraintMethod::Iterative
        || std::none_of(moveOn.begin(), moveOn.end(), isLinked))
        return false;

    // hkpDefaultToiResourceMgr's numbers.
    constexpr int kNumWalks = 3;
    constexpr int kMaxRounds = 4;
    constexpr int kFinalWalks = 30;
    constexpr int kBufferSize = 128 * 1024;
    constexpr int kJointPriority = 1, kImpactPriority = 4;
    constexpr std::uint8_t kPriorityClasses[hk::solver::LocalSolver::kNumPriorities] = { 0, 0, 0, 0, 1, 2 };
    constexpr float kClassRatios[hk::solver::LocalSolver::kNumClasses] = { 0.3333f, 0.3333f, 0.3333f };

    const float left = std::max(m_stepInfo.endTime - event.time, 1e-6f);
    const hk::StepInfo rest{ event.time, m_stepInfo.endTime, left, 1.0f / left };
    const hk::SolverInfo solverInfo = ImpactSolverInfo(m_world.SolverSettings(), m_stepInfo);
    hk::solver::LocalSolver solver(solverInfo, rest, hk::solver::makeBuildInfo(solverInfo, m_stepInfo), kBufferSize,
                                   kPriorityClasses, kClassRatios);

    // Every body that takes part, as it is at the impact. Only the active ones will move on from there.
    struct Member {
        Body* body;
        hk::Motion motion;
        int slot;
        bool isActive;
    };
    std::vector<std::unique_ptr<Member>> members;
    const auto memberOf = [&](Body* body) -> Member& {
        for (const auto& member : members)
            if (member->body == body)
                return *member;
        Member& member = *members.emplace_back(std::make_unique<Member>(Member{ body, {}, 0, false }));
        if (const Way* way = WayOf(*body)) {
            member.motion = way->motion;
            if (way->motion.m_motionState.centerOfMass1_50.w > 0.0f)
                hk::backStep(member.motion, event.time);
        } else {
            member.motion = hk::motionOf(*body);
        }
        const ape::Vec3 &linear = body->m_linearVelocity, &angular = body->m_angularVelocity;
        member.motion.m_linearVelocity = { linear.x, linear.y, linear.z, 0.0f };
        member.motion.m_angularVelocity = { angular.x, angular.y, angular.z, 0.0f };
        hk::Motion* const motion[1] = { &member.motion };
        member.slot = solver.addBodies(motion, 1);
        return member;
    };
    const auto slotOf = [&](Body* body) {
        return body && !body->IsStatic() ? memberOf(body).slot : hk::solver::SolverConstraint::kFixedBody;
    };

    struct Joint {
        Constraint* constraint;
        int number;
    };
    std::vector<Joint> joints;
    const auto activate = [&](Body* body) {
        memberOf(body).isActive = true;
        for (Constraint* constraint : m_world.m_constraints) {
            const auto isThis = [constraint](const Joint& joint) { return joint.constraint == constraint; };
            if (!constraint->Involves(body) || std::any_of(joints.begin(), joints.end(), isThis))
                continue;
            hk::solver::SolverConstraint entry;
            entry.bodyA = slotOf(constraint->BodyA());
            entry.bodyB = slotOf(constraint->BodyB());
            entry.instance = constraint;
            entry.build = [constraint](const hk::solver::SchemaBuildInfo& info, hk::solver::SchemaStream& stream) {
                constraint->AddRows(info, stream);
            };
            joints.push_back({ constraint, solver.addConstraint(entry, { kJointPriority, 0, 0 }, event.allowedPenetration) });
        }
    };
    for (Body* body : moveOn)
        activate(body);

    ImpactContact impact(event.position, event.normal, event.distance, friction);
    hk::solver::SolverConstraint contact;
    contact.bodyA = slotOf(event.bodies[0]);
    contact.bodyB = slotOf(event.bodies[1]);
    contact.build = [&impact](const hk::solver::SchemaBuildInfo& info, hk::solver::SchemaStream& stream) {
        impact.AddRows(info, stream);
    };
    solver.addConstraint(contact, { kImpactPriority, 0, 0 }, event.allowedPenetration);

    // Bodies that the active ones would be torn off from become active too.
    const auto isTornAt = [&](const Joint& joint) {
        constexpr int kMaxRows = 16;
        float velocities[kMaxRows];
        const int numRows = solver.rowVelocities(joint.number, kMaxRows, velocities);
        const float limit = solver.allowedPenetration(joint.number)
                          * m_world.Dispatcher().m_collisionQualityInfo[hk::CollisionDispatcher::kCollisionQualityToi]
                                .maxConstraintViolation;
        return std::any_of(velocities, velocities + numRows,
                           [&](float v) { return std::fabs(v) * solverInfo.deltaTime > limit; });
    };
    using Restart = hk::solver::LocalSolver::Restart;
    for (int round = 0; round < kMaxRounds; ++round) {
        for (int walk = 0; walk < kNumWalks; ++walk)
            solver.solveOnce(walk == 0 && round > 0 ? Restart::OnlyNew : Restart::AllConstraints);
        std::vector<Body*> torn;
        for (const Joint& joint : joints)
            for (Body* body : { joint.constraint->BodyA(), joint.constraint->BodyB() })
                if (body && body->IsDynamic() && !memberOf(body).isActive && isTornAt(joint))
                    torn.push_back(body);
        if (torn.empty())
            break;
        for (Body* body : torn)
            activate(body);
    }
    for (int walk = 0; walk < kFinalWalks; ++walk)
        solver.solveOnce(Restart::AllConstraints);

    moveOn.clear();
    for (const auto& member : members) {
        if (!member->isActive)
            continue;
        hk::Motion* const motion[1] = { &member->motion };
        solver.moveBodies(rest, motion, member->slot, 1);
        Way& way = EnsureWay(*member->body, event.time);
        way.motion = member->motion;
        ++way.numImpacts;
        hk::copyVelocitiesTo(way.motion, *member->body);
        member->body->Activate();
        moveOn.push_back(member->body);
    }
    return true;
}

} // namespace physics
} // namespace sly

// openTIT - Continuous simulation; see PhysicsContinuous.h.
#include "sly/physics/PhysicsContinuous.h"

#include "sly/physics/PhysicsBroadPhase.h"
#include "sly/physics/PhysicsClosestPoints.h"
#include "sly/physics/PhysicsConstraints.h"
#include "sly/physics/PhysicsContacts.h"
#include "sly/physics/PhysicsStepJobs.h"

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
    if (m_allowedPenetrationDepth > 0.0f)
        return m_allowedPenetrationDepth;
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

ShapeSweep ContinuousSimulation::SweepOf(const Body& body, float from) const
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

// Runs right after the bodies moved. NOTE: the console works out the contacts for the next step in the same pass
// (World::Collide here) and tells the islands' post-collide listeners, which the game has none of.
// @func 0x0094E9C0 hkpContinuousSimulation::collideInternal (NOTE: name from its place in the interface)
// @func 0x0095CDF0 hkpMultiThreadedSimulation broad phase job (NOTE: name from its timer, "TtBroadphase")
void ContinuousSimulation::Collide()
{
    std::vector<Body*> bodies;
    std::vector<WorldObject*> objects;
    std::vector<ape::Aabb> boxes;
    for (const Way& way : m_ways) {
        if (!way.isRecorded || way.body->GetWorld() != &m_world)
            continue;
        bodies.push_back(way.body);
        objects.push_back(way.body);
        boxes.push_back(SweptBox(way, m_stepInfo.startTime, m_stepInfo.endTime));
    }
    m_world.m_broadPhase->Update(objects, boxes);
    if (m_wantImpacts)
        CollideBodies(bodies, m_stepInfo.startTime);
}

// --- impacts ----------------------------------------------------------------------------------------

// NOTE: the console's collision agents look for impacts while they work out the contacts; here a pair is only
// looked at when it moves far enough for one.
// @func 0x0094CCD8 hkpContinuousSimulation::processAgentCollideContinuous (NOTE: name from its role)
bool ContinuousSimulation::FindImpactOf(Body& a, Body& b, float from, ToiEvent& event) const
{
    const hk::CollisionQualityInfo& quality = m_world.Dispatcher().collisionQualityOf(CollisionQualityOf(a), CollisionQualityOf(b));
    const float depth = std::min(a.AllowedPenetrationDepth(), b.AllowedPenetrationDepth());
    const float minExtraDepth = -quality.minExtraSeparation * depth;
    const ShapeSweep sweepA = SweepOf(a, from), sweepB = SweepOf(b, from);
    const float reach = Length(V(sweepA.travel.x - sweepB.travel.x, sweepA.travel.y - sweepB.travel.y,
                                 sweepA.travel.z - sweepB.travel.z)) + sweepA.turn + sweepB.turn;
    if (!(reach > minExtraDepth))
        return false;

    // Every impact a pair has had lets it sink in a little deeper before the next one.
    const auto count = m_impactsOfPair.find({ &a, &b });
    const float numImpacts = count == m_impactsOfPair.end() ? 0.0f : float(count->second);
    ImpactSettings settings;
    settings.minSeparation = (quality.minSeparation + numImpacts * quality.minExtraSeparation) * depth;
    settings.separation = (quality.toiSeparation + numImpacts * quality.toiExtraSeparation) * depth;
    settings.accuracy = quality.toiAccuracy * depth;
    settings.minExtraDepth = minExtraDepth;
    const std::function<bool(uint32_t, uint32_t)> accepts = [&](uint32_t childOfA, uint32_t childOfB) {
        return m_world.ChildrenAccept(a, childOfA, b, childOfB);
    };
    settings.accepts = &accepts;
    ShapeImpact impact;
    if (!FindImpact(a.GetShape(), sweepA, b.GetShape(), sweepB, settings, impact))
        return false;
    event.time = from + impact.fraction * (m_stepInfo.endTime - from);
    event.bodies[0] = &a;
    event.bodies[1] = &b;
    event.position = impact.point.position;
    event.normal = impact.point.normal;
    event.distance = impact.point.distance;
    event.allowedPenetration = depth;
    return true;
}

bool ContinuousSimulation::CanImpact(const Body& a, const Body& b) const
{
    const auto cannotImpact = [](const Body& body) {
        return body.GetShape().kind == ShapeKind::None || body.GetWorld() == nullptr;
    };
    if (cannotImpact(a) || cannotImpact(b) || (!a.IsDynamic() && !b.IsDynamic()))
        return false;
    if (!m_world.Dispatcher().collisionQualityOf(CollisionQualityOf(a), CollisionQualityOf(b)).useContinuousPhysics)
        return false;
    return !m_ignoredPairs.count({ &a, &b }) && m_world.PairAccepts(a, b);
}

// Spread over the threads; the impacts found come in the order of the pairs.
// @func 0x0094C050 hkpContinuousSimulation::processAgentNnEntriesNarrowPhaseContinuous (NOTE: name from its role)
// @func 0x00956BE0 hkpMultiThreadedSimulation, adding a job's impacts to the queue ("TtAgentJob.addToi")
void ContinuousSimulation::CollidePairs(const std::vector<BodyPair>& pairs, float from)
{
    constexpr int kPairsPerJob = 8;
    std::vector<ToiEvent> events(pairs.size());
    std::vector<char> isImpact(pairs.size(), 0);
    StepJobs jobs;
    jobs.AddRange(int(pairs.size()), kPairsPerJob, [&](int first, int last) {
        for (int i = first; i < last; ++i) {
            const std::size_t at = std::size_t(i);
            isImpact[at] = FindImpactOf(*pairs[at].first, *pairs[at].second, from, events[at]);
        }
    });
    jobs.Run();
    for (std::size_t i = 0; i < pairs.size(); ++i)
        if (isImpact[i])
            m_events.push_back(events[i]);
}

// A pair of two of the bodies is looked at once.
// @func 0x0094C520 hkpContinuousSimulation::collideEntitiesNarrowPhaseContinuous
// @func 0x00959EA8 hkpMultiThreadedSimulation::collideEntitiesNarrowPhaseContinuous
void ContinuousSimulation::CollideBodies(const std::vector<Body*>& bodies, float from)
{
    std::vector<BodyPair> pairs;
    const uint32_t mark = ++m_lastMark;
    for (Body* body : bodies) {
        body->m_collideMark = mark;
        for (WorldObject* object : m_world.m_broadPhase->Partners(*body)) {
            Body* const other = object->AsBody();
            if (!other || other->m_collideMark == mark)
                continue;
            // As at the end of the step, the body that was added first comes first.
            const BodyPair pair = body->uid < other->uid ? BodyPair(body, other) : BodyPair(other, body);
            if (CanImpact(*pair.first, *pair.second))
                pairs.push_back(pair);
        }
    }
    CollidePairs(pairs, from);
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

void ContinuousSimulation::RemoveEventsOfPair(const Body& a, const Body& b)
{
    m_events.erase(std::remove_if(m_events.begin(), m_events.end(),
                                  [&](const ToiEvent& e) {
                                      return (e.bodies[0] == &a && e.bodies[1] == &b)
                                          || (e.bodies[0] == &b && e.bodies[1] == &a);
                                  }),
                   m_events.end());
}

// The closest features of the body's pairs are looked for afresh, too.
// @func 0x009470C0 hkpSimulation::resetCollisionInformationForEntities
// @func 0x0094BC18 hkpContinuousSimulation::resetCollisionInformationForEntities
void ContinuousSimulation::ResetCollisionInformation(const Body& body)
{
    RemoveEventsOf({ const_cast<Body*>(&body) });
    for (ContactPair* pair : body.m_contactPairs)
        pair->ForgetFeatures();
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
void ContinuousSimulation::AdvanceTime()
{
    if (!m_wantImpacts)
        return;
    const float stepStart = m_world.m_currentTime;
    ToiEvent event;
    while (TakeEarliestEvent(event)) {
        m_world.m_currentTime = stepStart + event.time;
        HandleToi(event);
        ++m_numImpacts;
    }
    m_world.m_currentTime = stepStart;
}

void ContinuousSimulation::MoveToEnd(Way& way) { way.body->m_transform = FrameAt(way, m_stepInfo.endTime); }

void ContinuousSimulation::HandleToi(const ToiEvent& event)
{
    Body& a = *event.bodies[0];
    Body& b = *event.bodies[1];
    // Bodies that cannot be got apart are left to the contacts of the next step.
    constexpr int kMaxImpactsOfPair = 20;
    if (++m_impactsOfPair[{ &a, &b }] > kMaxImpactsOfPair) {
        m_ignoredPairs.insert({ &a, &b });
        return;
    }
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
    ContactPair& pair = m_world.m_contacts->FindOrMake(a, b);
    const bool isAnswered = m_world.ReportContact(contact, pair);
    if (isAnswered) {
        points.bodies[0] = &a;
        points.bodies[1] = &b;
        points.invMassScale[0] = contact.invMassScale[0];
        points.invMassScale[1] = contact.invMassScale[1];
        points.turnScale[0] = contact.turnScale[0];
        points.turnScale[1] = contact.turnScale[1];
        SolverPoint& point = points.points.emplace_back();
        point.position = contact.position;
        point.normal = contact.normal;
        point.distance = contact.distance;
        if (m_world.HasSolverHook(&a) || m_world.HasSolverHook(&b))
            m_world.RunSolverHooks(points);
        else if (a.GetWorld() == &m_world && b.GetWorld() == &m_world && m_world.m_contacts->Find(a, b) == &pair)
            AddPointsAround(event, pair, points);
    }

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

namespace {

// Two bodies that hit each other at several points at once. Every point the bodies approach each other at is thrown
// back by the restitution; the impulses are found by going round the points until they agree, so that a face that
// comes down flat stays flat and an edge makes its body turn.
class ImpactResponse {
public:
    // With `isStill` the bodies stop turning, and the impact does not turn them either.
    ImpactResponse(Body* const (&bodies)[2], const SolverContact& contact, bool isStill) : m_isStill(isStill)
    {
        for (int i = 0; i < 2; ++i) {
            m_sides[i].body = bodies[i];
            m_sides[i].scale = contact.invMassScale[i];
            m_sides[i].turnScale = contact.turnScale[i];
            m_sides[i].linear = bodies[i]->LinearVelocity();
            m_sides[i].angular = isStill && bodies[i]->IsDynamic() ? V(0.0f, 0.0f, 0.0f) : bodies[i]->AngularVelocity();
            m_sides[i].centre = bodies[i]->CenterOfMass();
        }
    }
    const ape::Vec3& Linear(int side) const { return m_sides[side].linear; }
    const ape::Vec3& Angular(int side) const { return m_sides[side].angular; }

    void Run(const std::vector<SolverPoint>& points, float restitution, float friction, float slowest)
    {
        struct Row {
            const SolverPoint* point;
            float target, impulse = 0.0f;
            ape::Vec3 sideways{};   // friction impulse
        };
        std::vector<Row> rows;
        for (const SolverPoint& point : points)
            rows.push_back({ &point, std::max(-restitution * Along(RelativeVelocity(point.position), point.normal), 0.0f) });
        for (Row& row : rows)
            if (Along(RelativeVelocity(row.point->position), row.point->normal) < 0.0f)
                row.target = std::max(row.target, slowest);

        constexpr int kRounds = 12;
        for (int round = 0; round < kRounds; ++round)
            for (Row& row : rows) {
                const ape::Vec3 &at = row.point->position, &normal = row.point->normal;
                const float missing = row.target - Along(RelativeVelocity(at), normal);
                const float before = row.impulse;
                row.impulse = std::max(before + missing * MassAt(at, normal), 0.0f);
                Apply(at, normal, row.impulse - before);

                const ape::Vec3 velocity = RelativeVelocity(at);
                const float along = Along(velocity, normal);
                const ape::Vec3 slide = V(velocity.x - normal.x * along, velocity.y - normal.y * along,
                                          velocity.z - normal.z * along);
                const float speed = Length(slide);
                if (!(speed > 1e-5f))
                    continue;
                const ape::Vec3 direction = V(slide.x / speed, slide.y / speed, slide.z / speed);
                const float stop = -speed * MassAt(at, direction);
                const ape::Vec3 old = row.sideways;
                ape::Vec3 sum = V(old.x + direction.x * stop, old.y + direction.y * stop, old.z + direction.z * stop);
                const float size = Length(sum), most = friction * row.impulse;
                if (size > most)
                    sum = size > 0.0f ? V(sum.x * most / size, sum.y * most / size, sum.z * most / size) : V(0.0f, 0.0f, 0.0f);
                row.sideways = sum;
                Apply(at, V(sum.x - old.x, sum.y - old.y, sum.z - old.z), 1.0f);
            }
    }

private:
    struct Side {
        Body* body = nullptr;
        float scale = 1.0f;       // on its inverse mass and inertia
        float turnScale = 1.0f;   // on its inverse inertia only
        ape::Vec3 linear{}, angular{}, centre{};
    };

    static float Along(const ape::Vec3& a, const ape::Vec3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
    static ape::Vec3 Cross(const ape::Vec3& a, const ape::Vec3& b)
    {
        return V(a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x);
    }
    static ape::Vec3 Arm(const Side& side, const ape::Vec3& at)
    {
        return V(at.x - side.centre.x, at.y - side.centre.y, at.z - side.centre.z);
    }

    ape::Vec3 Turn(const Side& side, const ape::Vec3& torque) const
    {
        if (m_isStill || side.turnScale == 0.0f)
            return V(0.0f, 0.0f, 0.0f);
        const ape::Vec3 turn = side.body->InverseInertiaTimes(torque);
        return V(turn.x * side.turnScale, turn.y * side.turnScale, turn.z * side.turnScale);
    }

    // Of the first body as the second one sees it.
    ape::Vec3 RelativeVelocity(const ape::Vec3& at) const
    {
        const ape::Vec3 turnA = Cross(m_sides[0].angular, Arm(m_sides[0], at));
        const ape::Vec3 turnB = Cross(m_sides[1].angular, Arm(m_sides[1], at));
        const ape::Vec3 &a = m_sides[0].linear, &b = m_sides[1].linear;
        return V(a.x + turnA.x - b.x - turnB.x, a.y + turnA.y - b.y - turnB.y, a.z + turnA.z - b.z - turnB.z);
    }
    // The impulse along `direction` that changes the relative velocity there by one.
    float MassAt(const ape::Vec3& at, const ape::Vec3& direction) const
    {
        float inverse = 0.0f;
        for (const Side& side : m_sides) {
            if (!side.body->IsDynamic())
                continue;
            const ape::Vec3 torque = Cross(Arm(side, at), direction);
            inverse += side.scale * (1.0f / side.body->Mass() + Along(torque, Turn(side, torque)));
        }
        return inverse > 0.0f ? 1.0f / inverse : 0.0f;
    }
    void Apply(const ape::Vec3& at, const ape::Vec3& direction, float impulse)
    {
        for (int i = 0; i < 2; ++i) {
            Side& side = m_sides[i];
            if (!side.body->IsDynamic())
                continue;
            const float size = (i == 0 ? impulse : -impulse) * side.scale, change = size / side.body->Mass();
            const ape::Vec3 torque = Cross(Arm(side, at), direction);
            const ape::Vec3 turn = Turn(side, V(torque.x * size, torque.y * size, torque.z * size));
            side.linear = V(side.linear.x + direction.x * change, side.linear.y + direction.y * change,
                            side.linear.z + direction.z * change);
            side.angular = V(side.angular.x + turn.x, side.angular.y + turn.y, side.angular.z + turn.z);
        }
    }

    Side m_sides[2];
    bool m_isStill;
};

} // namespace

// All points of the pair that are about as deep as the impact's own.
// NOTE: the console answers an impact at its one point; there the next collision step's points put right what that
// makes of a face that comes down flat.
void ContinuousSimulation::AddPointsAround(const ToiEvent& event, ContactPair& pair, SolverContact& points) const
{
    constexpr float kSameDepth = 0.02f;
    pair.Update(pair.BodyA()->m_transform, pair.BodyB()->m_transform, m_world.m_contacts->SettingsFor(pair));
    SolverContact all;
    all.bodies[0] = pair.BodyA();
    all.bodies[1] = pair.BodyB();
    pair.WriteTo(all);
    std::vector<SolverPoint> found;
    const float sign = pair.BodyA() == event.bodies[0] ? 1.0f : -1.0f;
    for (SolverPoint& point : all.points) {
        point.normal = V(point.normal.x * sign, point.normal.y * sign, point.normal.z * sign);
        const float alike = point.normal.x * event.normal.x + point.normal.y * event.normal.y + point.normal.z * event.normal.z;
        if (std::fabs(point.distance - event.distance) < kSameDepth && alike > 0.9f)
            found.push_back(point);
    }
    if (found.size() > 1)
        points.points = std::move(found);
}

void ContinuousSimulation::Respond(const ToiEvent& event, const ContactPointEvent& contact,
                                   const SolverContact& points, std::vector<Body*>& moveOn)
{
    Body* const bodies[2] = { event.bodies[0], event.bodies[1] };
    const bool canMove[2] = { bodies[0]->IsDynamic(), bodies[1]->IsDynamic() };
    // The slowest the bodies part by after an impact, so that they do not meet again at once.
    constexpr float kSeparatingVelocity = 0.1f;
    const float restitution = contact.restitution >= 0.0f ? contact.restitution
                                                          : std::max(bodies[0]->m_restitution, bodies[1]->m_restitution);
    const float friction = contact.friction >= 0.0f ? contact.friction
                                                    : std::sqrt(std::max(bodies[0]->m_friction, 0.0f)
                                                                * std::max(bodies[1]->m_friction, 0.0f));
    // A fast body that lands on one end after the other would go deeper every time; it stops dead before that.
    constexpr int kImpactsBeforeStill = 2;
    const bool isStill = m_impactsOfPair[{ bodies[0], bodies[1] }] > kImpactsBeforeStill;
    ImpactResponse response(bodies, points, isStill);
    response.Run(points.points, isStill ? 0.0f : std::clamp(restitution, 0.0f, 1.0f), friction, kSeparatingVelocity);

    // How fast a body on its old way leaves the other one behind, which has its new velocity.
    const auto sweptVelocity = [&](int side) {
        ape::Vec3 linear[2], angular[2];
        for (int i = 0; i < 2; ++i) {
            linear[i] = response.Linear(i);
            angular[i] = response.Angular(i);
            const Way* const way = i == side ? WayOf(*bodies[i]) : nullptr;
            if (!way)
                continue;
            const auto& state = way->motion.m_motionState;
            const auto &from = state.centerOfMass0_40, &to = state.centerOfMass1_50, &turn = state.deltaAngle_90;
            const float rate = to.w;
            linear[i] = V((to.x - from.x) * rate, (to.y - from.y) * rate, (to.z - from.z) * rate);
            angular[i] = V(turn.x * rate, turn.y * rate, turn.z * rate);
        }
        ape::Vec3 relative{};
        for (int i = 0; i < 2; ++i) {
            const ape::Vec3 centre = bodies[i]->CenterOfMass(), &w = angular[i];
            const ape::Vec3 arm = V(event.position.x - centre.x, event.position.y - centre.y, event.position.z - centre.z);
            const float sign = i == 0 ? 1.0f : -1.0f;
            relative = V(relative.x + sign * (linear[i].x + w.y * arm.z - w.z * arm.y),
                         relative.y + sign * (linear[i].y + w.z * arm.x - w.x * arm.z),
                         relative.z + sign * (linear[i].z + w.x * arm.y - w.y * arm.x));
        }
        return relative.x * event.normal.x + relative.y * event.normal.y + relative.z * event.normal.z;
    };
    const float sweptA = sweptVelocity(0), sweptB = sweptVelocity(1);

    for (int i = 0; i < 2; ++i) {
        if (!canMove[i])
            continue;
        bodies[i]->Activate();
        EnsureWay(*bodies[i], event.time);
        bodies[i]->SetSolvedVelocities(response.Linear(i), response.Angular(i));
    }

    // A body whose old way does not run into the other one's new velocity may finish it; only one that would has
    // to change course now.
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

// In an order that does not depend on how the pairs came about.
// @func 0x00949BC8 hkpContinuousSimulation entity pair sort predicate
// @func 0x0094A8B8 hkAlgorithm::quickSortRecursive<hkpEntity*> (in solveToi)
// @func 0x0094AED8 hkAlgorithm::quickSortRecursive<hkpConstraintInstance*> (in solveToi; NOTE: element types from the use)
std::vector<ContactPair*> SortedPairs(const Body& body, std::vector<ContactPair*> pairs)
{
    std::sort(pairs.begin(), pairs.end(), [&body](const ContactPair* a, const ContactPair* b) {
        return a->Other(body)->uid < b->Other(body)->uid;
    });
    return pairs;
}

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

// NOTE: the console solves every impact that is not of the "simplified" quality this way; here only those of bodies
// that a link or another contact holds.
// @func 0x0094FC60 hkpContinuousSimulation::solveToi (NOTE: name from its timer, "StSolveToi")
bool ContinuousSimulation::SolveToi(const ToiEvent& event, float friction, std::vector<Body*>& moveOn)
{
    const auto isOther = [&event](const ContactPair* pair) {
        return pair->isTouching && pair->isAnswered && pair->NumPoints() > 0
            && !(pair->Other(*event.bodies[0]) == event.bodies[1] && pair->Other(*event.bodies[1]) == event.bodies[0]);
    };
    const auto isLinked = [&](const Body* body) {
        return std::any_of(m_world.m_constraints.begin(), m_world.m_constraints.end(),
                           [body](const Constraint* c) { return c->Involves(body); })
            || std::any_of(body->m_contactPairs.begin(), body->m_contactPairs.end(), isOther);
    };
    if (m_world.m_constraintMethod != World::ConstraintMethod::Iterative
        || std::none_of(moveOn.begin(), moveOn.end(), isLinked))
        return false;

    // hkpDefaultToiResourceMgr's numbers.
    constexpr int kNumWalks = 3;
    constexpr int kMaxRounds = 4;
    constexpr int kFinalWalks = 30;
    constexpr int kBufferSize = 128 * 1024;
    constexpr int kImpactPriority = 4;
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

    struct Joint {   // a constraint, or a contact with what the solver knew of it
        const void* instance;
        Body* bodies[2];
        int number;
        ContactPair* contact = nullptr;
        std::vector<hk::ContactPointProperties> results;
    };
    std::vector<Joint> joints;
    const auto isKnown = [&joints](const void* instance) {
        return std::any_of(joints.begin(), joints.end(),
                           [instance](const Joint& joint) { return joint.instance == instance; });
    };
    constexpr int kContactPriority = 1;
    const auto activate = [&](Body* body) {
        memberOf(body).isActive = true;
        for (Constraint* constraint : m_world.m_constraints) {
            if (!constraint->Involves(body) || isKnown(constraint))
                continue;
            hk::solver::SolverConstraint entry;
            entry.bodyA = slotOf(constraint->BodyA());
            entry.bodyB = slotOf(constraint->BodyB());
            entry.instance = constraint;
            entry.build = [constraint](const hk::solver::SchemaBuildInfo& info, hk::solver::SchemaStream& stream) {
                constraint->AddRows(info, stream);
            };
            joints.push_back({ constraint, { constraint->BodyA(), constraint->BodyB() },
                               solver.addConstraint(entry, { int(constraint->GetPriority()), 0, 0 }, event.allowedPenetration),
                               nullptr, {} });
        }
        for (ContactPair* pair : SortedPairs(*body, body->m_contactPairs)) {
            if (!isOther(pair) || isKnown(pair))
                continue;
            Body *const a = pair->BodyA(), *const b = pair->BodyB();
            pair->Update(FrameAt(*a, event.time), FrameAt(*b, event.time), m_world.m_contacts->SettingsFor(*pair));
            if (pair->NumPoints() == 0)
                continue;
            Joint joint{ pair, { a, b }, 0, pair, pair->SaveResults() };
            hk::solver::SolverConstraint entry = pair->MakeSolverConstraint();
            entry.bodyA = slotOf(a);
            entry.bodyB = slotOf(b);
            joint.number = solver.addConstraint(entry, { kContactPriority, 0, 0 }, event.allowedPenetration);
            joints.push_back(std::move(joint));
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
        constexpr int kMaxRows = 64;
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
            for (Body* body : joint.bodies)
                if (body && body->IsDynamic() && !memberOf(body).isActive && isTornAt(joint))
                    torn.push_back(body);
        if (torn.empty())
            break;
        for (Body* body : torn)
            activate(body);
    }
    for (int walk = 0; walk < kFinalWalks; ++walk)
        solver.solveOnce(Restart::AllConstraints);
    // The next step goes on from what the last one left.
    for (Joint& joint : joints)
        if (joint.contact)
            joint.contact->RestoreResults(joint.results);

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

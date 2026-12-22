// openTIT - Continuous simulation: keeps fast bodies from passing through things
// (hkpContinuousSimulation).
//
// A step first moves every body to where its velocity takes it. When two bodies would by then
// have sunk into each other further than they may (or gone right through), the time at which they
// met is worked out: their time of impact (TOI). The impacts of a step are dealt with in the order
// of their times: the bodies are taken back to the impact, answer it there, and go on for the rest
// of the step with their new velocities, which may lead to further impacts. How carefully a pair
// is looked at depends on the quality types of its bodies: debris has no impacts, for instance,
// except with bullets.
//
// What the bodies then still overlap is left to the contacts of the next step.
#pragma once

#include "sly/physics/PhysicsWorld.h"

#include "middleware/havok/hkMotion.h"
#include "middleware/havok/hkWorldComponents.h"

#include <cstddef>
#include <map>
#include <set>
#include <unordered_map>
#include <utility>
#include <vector>

namespace sly {
namespace physics {

struct ShapeSweep;

class ContinuousSimulation {
public:
    ContinuousSimulation(World& world, bool wantImpacts) : m_world(world), m_wantImpacts(wantImpacts) {}

    // The step is about to move the awake bodies. Times count from the start of the step.
    void BeginStep(const hk::StepInfo& stepInfo);
    // The step moved `body`, as the motion tells. Different bodies may be recorded at the same time.
    void RecordWay(const Body& body, const hk::Motion& motion);
    // What the bodies come near on their ways, and the first impacts of each pair.
    void Collide();
    // Deals with the impacts of the step, one after the other.
    void AdvanceTime();
    // Afterwards the ways are forgotten.
    void EndStep();

    // The body was put somewhere else, or left the world: its way so far means nothing any more.
    void ResetCollisionInformation(const Body& body);
    // The two will not collide after all.
    void RemoveEventsOfPair(const Body& a, const Body& b);

    // How many impacts there have been since the world was made.
    int NumImpacts() const { return m_numImpacts; }

private:
    // How a body moved in the step.
    struct Way {
        Body* body = nullptr;
        hk::Motion motion;            // its last stretch
        ape::Matrix34 startFrame{};   // of the body at the start of the step
        hk::Motion::Vec4 startCenter{};
        bool isRecorded = false;
        bool isTurned = false;        // some stretch turned the body
        int numImpacts = 0;
    };
    struct ToiEvent {
        float time = 0.0f;
        Body* bodies[2] = { nullptr, nullptr };
        ape::Vec3 position{};
        ape::Vec3 normal{};           // from bodies[1] towards bodies[0]
        float distance = 0.0f;
        float allowedPenetration = 0.0f;   // of the pair
    };
    using Pair = std::pair<const Body*, const Body*>;

    Way* WayOf(const Body& body);
    const Way* WayOf(const Body& body) const { return const_cast<ContinuousSimulation*>(this)->WayOf(body); }
    // The body's way; one that starts at `time`, where it is, for a body that stood still.
    Way& EnsureWay(Body& body, float time);
    ape::Matrix34 FrameAt(const Body& body, float time);
    static ape::Matrix34 FrameAt(const Way& way, float time);
    ShapeSweep SweepOf(const Body& body, float from) const;
    static ape::Aabb SweptBox(const Way& way, float from, float to);

    // Looks for the impacts of `bodies` from the time on.
    void CollideBodies(const std::vector<Body*>& bodies, float from);
    // Finds the first impact of a pair; false when there is none. Several threads may do that for different pairs.
    bool FindImpactOf(Body& a, Body& b, float from, ToiEvent& out) const;
    // A pair of bodies that may have an impact, the one that was added first in front.
    using BodyPair = std::pair<Body*, Body*>;
    bool CanImpact(const Body& a, const Body& b) const;
    void CollidePairs(const std::vector<BodyPair>& pairs, float from);
    void RemoveEventsOf(const std::vector<Body*>& bodies);
    bool TakeEarliestEvent(ToiEvent& out);

    // Answers an impact.
    void HandleToi(const ToiEvent& event);
    // Puts the points where the bodies touch at the impact in the place of its single one.
    void AddPointsAround(const ToiEvent& event, ContactPair& pair, SolverContact& points) const;
    // The velocities after the impact; `moveOn` gets the bodies whose way is another one now.
    void Respond(const ToiEvent& event, const ContactPointEvent& contact, const SolverContact& points,
                 std::vector<Body*>& moveOn);
    // The same for bodies that others hold: solves the impact together with the constraints and contacts around
    // it, taking in more bodies where those are torn at, and moves them on. False when there are none.
    bool SolveToi(const ToiEvent& event, float friction, std::vector<Body*>& moveOn);
    // Lets the bodies go on from `time` with the velocities they have, and looks for new impacts.
    void ReintegrateAndRecollide(const std::vector<Body*>& bodies, float time);
    void Recollide(const std::vector<Body*>& bodies, float time);
    // Puts the body where the rest of the step takes it.
    void MoveToEnd(Way& way);

    World& m_world;
    bool m_wantImpacts;
    hk::StepInfo m_stepInfo{};
    std::vector<Way> m_ways;
    std::unordered_map<const Body*, std::size_t> m_wayIndex;
    std::vector<ToiEvent> m_events;
    std::map<Pair, int> m_impactsOfPair;
    std::set<Pair> m_ignoredPairs;   // a listener let them pass
    int m_numImpacts = 0;
    uint32_t m_lastMark = 0;   // counts the calls of CollideBodies, for Body::m_collideMark
};

} // namespace physics
} // namespace sly

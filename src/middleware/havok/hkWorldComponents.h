// Small helper objects an hkpWorld creates for itself: the simulation driver, the
// time-overflow maintenance manager, the time-of-impact resource manager, the contact
// manager factories and the entity-entity broad-phase listener. Only their construction
// and the state they keep are modelled; the stepping itself lives in sly::physics::World.
#pragma once
#include <functional>
#include <mutex>
#include <vector>

#include "middleware/havok/hkBroadPhaseListeners.h"
#include "middleware/havok/hkReferencedObject.h"

#include <cstdint>

namespace sly::physics {
class World;
class WorldMemoryWatchDog;
} // namespace sly::physics

namespace hk {

struct WorldListenerLists;

// hkStepInfo: one step's time window.
struct StepInfo {
    float startTime = 0.0f;
    float endTime = 0.0f;
    float deltaTime = 0.0f;
    float invDeltaTime = 0.0f;
};
struct CollisionInput;
class AgentNnTrack;

// hkpSimulation: the single-threaded step driver.
class Simulation : public ReferencedObject {
public:
    explicit Simulation(sly::physics::World* world);

    // hkpStepResult
    enum StepResult : std::uint32_t {
        StepSuccess = 0,
        StepMemoryFailureBeforeIntegration = 1,
        StepMemoryFailureDuringCollide = 2,
        StepMemoryFailureDuringToiSolve = 3,
    };
    // The three stages of a step. The port's sly::physics::World does the actual
    // integration and collision work, so the base stages only report success.
    virtual StepResult integrate() { return StepSuccess; }
    // hkpSimulation::collide: runs the discrete collision stage over this step's window
    // (the PSI step, or the window from the frame time to the PSI time when it resumes
    // after a TOI memory failure). Under out-of-memory it keeps the stage's failure;
    // a collide that is resumed after its own failure finishes the step (advances the
    // PSI time, fires post-collide) before reporting success.
    virtual StepResult collide();
    // The collision work proper (hkpSimulation vslot 0x48); the port's world collides
    // bodies itself, so the base does nothing.
    virtual void collideInternal(const StepInfo& stepInfo) {}
    // Runs the remaining stages of a step, resuming at the stage that failed last time
    // (m_previousStepResult). When a stage fails for lack of memory and the world has a
    // memory watchdog, it tries to recover and finish the step; returns the final result.
    StepResult stepDeltaTime();
    // hkpWorldMemoryUtil::tryToRecoverFromMemoryErrors: up to ten times, lets the
    // watchdog free heap, clears the out-of-memory state and re-runs the failed stage.
    void tryToRecoverFromMemoryErrors();
    // Moves the frame time up to the physics time (or to the time the caller asked to
    // simulate until, when that is earlier; a target within the snap distance of the
    // physics time is taken as reached). Once the target is reached, the world's
    // post-simulation listeners are told.
    virtual StepResult advanceTime();
    // Snaps a simulate-until target that lies within m_frameMarkerPsiSnap of the physics
    // time onto it, then returns the time the frame may advance to: the physics time,
    // or the target when one is set and it is earlier.
    float snapSimulateTimeAndGetTimeToAdvanceTo();

    // hkpSimulation::create: marks the hkpSimulation component used and makes the
    // world's single-threaded simulation.
    static Simulation* create(sly::physics::World* world);

    std::uint32_t m_determinismCheckFrameCounter = 0;
    sly::physics::World* m_world = nullptr;
    std::uint8_t m_lastProcessingStep = 1;    // INTEGRATE
    float m_currentTime = 0.0f;
    float m_currentPsiTime = 0.0f;
    float m_physicsDeltaTime = 1.0f / 60.0f;  // +0x1C
    float m_simulateUntilTime = -1.0f;        // no limit
    float m_frameMarkerPsiSnap = 1.0e-4f;
    std::uint32_t m_previousStepResult = 0;   // HK_STEP_RESULT_SUCCESS
    // The world's listener lists (the console reaches them through its hkpWorld).
    WorldListenerLists* m_listeners = nullptr;
    // NOTE: hkpWorld::m_memoryWatchDog (+0x50) on the console; kept here because the
    // port's world has no Havok-side slot for it.
    const sly::physics::WorldMemoryWatchDog* m_memoryWatchDog = nullptr;
    // WorldMemoryUtil::checkHeapBeforeStep for the world, when it has a watchdog.
    void checkHeapBeforeStep();
    // hkpWorld::getMemoryWatchDog (read where the watchdog's world lives on the console).
    // @func 0x0092D4A8 hkpWorld::getMemoryWatchDog
    const sly::physics::WorldMemoryWatchDog* getMemoryWatchDog() const { return m_memoryWatchDog; }
};

// The factories hkpWorld uses to make its simulation. A simulation type's
// registerSelf() links its optional component in and installs its factory.
using SimulationFactory = Simulation* (*)(sly::physics::World* world, int toiEventQueueSize);
extern SimulationFactory g_createSimulation;            // hkpSimulation
extern SimulationFactory g_createContinuousSimulation;  // hkpContinuousSimulation
void registerSimulation();
void registerContinuousSimulation();

// hkpDefaultWorldMaintenanceMgr: rebases the simulation clock before float precision
// runs out (it resets time once it passes the maximum).
class DefaultWorldMaintenanceMgr : public ReferencedObject {
public:
    DefaultWorldMaintenanceMgr();
    // Starts the world's clock at the minimum allowed time.
    void init(Simulation& simulation) const;

    // The time state of one world that a clock rebase has to move.
    struct WorldClock {
        Simulation* simulation = nullptr;
        StepInfo* dynamicsStepInfo = nullptr;          // hkpWorld::m_dynamicsStepInfo
        StepInfo* collisionStepInfo = nullptr;         // copy in hkpProcessCollisionInput
        const CollisionInput* collisionInput = nullptr;
        std::vector<AgentNnTrack*> activeIslandTracks; // agent tracks of the active islands
        std::vector<float*> activeEntityTimes;         // swept-transform times of their bodies
        // Splits the islands marked for a split check (the port's IslandManager::Update).
        std::function<void()> splitIslands;
    };

    // resetWorldTime: once the frame start passes the maximum, restarts the world's step
    // window at the minimum allowed time (keeping its length) and shifts every stored
    // time by the same amount: simulation clocks, body swept-transform times, agent TOI
    // state and pending simulate-until target. `frameStepInfo` receives the new window.
    void resetWorldTime(WorldClock& world, StepInfo& frameStepInfo) const;
    // performMaintenance: splits islands, then resets the time if needed.
    void performMaintenance(WorldClock& world, StepInfo& frameStepInfo) const;

    float m_minAllowedTimeValue;
    float m_maxAllowedTimeValue;
};

// hkpDefaultToiResourceMgr: scratch memory for continuous (TOI) collision handling.
class DefaultToiResourceMgr : public ReferencedObject {
public:
    // hkpToiResources: the solver settings and scratch buffer of one TOI event.
    struct ToiResources {
        int numToiSolverIterations;
        int numForcedToiFinalSolverIterations;
        int maxNumActiveRigidBodiesInSubspace;
        int maxNumConstraintsInSubspace;
        int minPriorityToProcess;
        int maxNumEntities;
        void* scratchPad;
        int scratchPadSize;
        const std::uint8_t* priorityClassMap;
        const float* priorityClassRatios;
    };

    DefaultToiResourceMgr();

    // beginToiAndSetupResources: takes the scratch pad from the thread's solver
    // allocator (it may come back larger than asked for) and fills in the default
    // solver limits.
    int beginToiAndSetupResources(ToiResources& resources);
    // Returns 0 (HK_SUCCESS).
    // endToiAndFreeResources: returns the scratch pad.
    void endToiAndFreeResources(const ToiResources& resources);

    int m_scratchPadSize = 0;   // +0x08 what the last begin actually got
    int m_scratchPadCapacity;   // +0x0C
};

// hkpContinuousSimulation: the simulation with continuous (time-of-impact) collision
// handling. Besides the plain step driver it owns a TOI resource manager and the queue
// of TOI events found during a step.
class ContinuousSimulation : public Simulation {
public:
    // hkpToiEvent: a time of impact found between two bodies during the step.
    struct ToiEvent {
        float time = 0.0f;
        float separatingVelocity = 0.0f;
        bool useSimpleHandling = false;
        void* entities[2] = {nullptr, nullptr};
        float contactPosition[4] = {};
        float contactNormal[4] = {};      // w = distance
        void* contactMgr = nullptr;
    };

    // `toiEventQueueSize` is hkpWorldCinfo::m_sizeOfToiEventQueue: the queue is reserved
    // up front so a step never grows it.
    ContinuousSimulation(sly::physics::World* world, int toiEventQueueSize);
    ~ContinuousSimulation() override;
    static void destroyAndFree(ContinuousSimulation* simulation);
    // hkpContinuousSimulation::create: marks the component used and makes the simulation.
    static Simulation* create(sly::physics::World* world, int toiEventQueueSize);
    // Shifts the pending TOI events by `warpDeltaTime` when the world rebases its clock.
    void warpTime(float warpDeltaTime);
    // Drops the pending TOI events of the pair whose contact manager is `contactMgr`
    // (its agent is going away).
    void removeToiEventsOfAgent(const void* contactMgr);

    std::vector<ToiEvent> m_toiEvents;                       // +0x30
    // NOTE: an hkPointerMap on the console; only membership matters.
    std::vector<void*> m_entitiesNeedingPsiCollisionDetection; // +0x3C
    DefaultToiResourceMgr* m_toiResourceMgr = nullptr;       // +0x48
    bool m_toiResourceMgrOwned = true;                       // NOTE: +0x4C counter on the console
};

// hkpMultiThreadedSimulation: the continuous simulation whose collide and solve stages
// run as jobs. Its job queues' bookkeeping is guarded by four critical sections, and it
// keeps the pairs added/removed by the broad phase while jobs run.
// NOTE: the PC port steps on one thread; the class exists so the console's teardown
// has its counterpart (the job scheduling is not modelled).
class MultiThreadedSimulation : public ContinuousSimulation {
public:
    using ContinuousSimulation::ContinuousSimulation;
    ~MultiThreadedSimulation() override;
    static void destroyAndFree(MultiThreadedSimulation* simulation);

    struct PendingPair {
        void* a = nullptr;
        void* b = nullptr;
    };
    std::vector<PendingPair> m_addedBroadPhasePairs;     // +0x6C
    std::mutex m_addCollisionCriticalSection;            // +0x88
    std::vector<PendingPair> m_removedBroadPhasePairs;   // +0xA8
    std::mutex m_removeCollisionCriticalSection;         // +0xC8
    std::mutex m_toiQueueCriticalSection;                // +0x110
    std::mutex m_phantomCriticalSection;                 // +0x150
};

// Orderings the world operation code sorts its pending requests with, so the results do
// not depend on the order the requests were queued in.
struct IslandStorageView {
    std::uint8_t pad[0x20];
    std::uint16_t storageIndex;   // +0x20 the island's slot in the world's island list
};
struct EntityIslandView {
    std::uint8_t pad[0xC8];
    IslandStorageView* island;    // +0xC8
};
struct EntityUidView {
    std::uint8_t pad[0xD0];
    std::uint32_t uid;            // +0xD0
};
// A pending island merge: the two entities whose islands are to be joined.
struct IslandMergeRequest {
    std::uint32_t type;
    EntityIslandView* entities[2];   // +0x04
};
// NOTE: role inferred: a request on one entity with an ordering key (later keys first).
struct EntityRequest {
    EntityUidView* entity;
    std::uint32_t pad;
    std::uint32_t key;               // +0x08
};
// By the storage index of the first entity's island, then the second's.
bool islandMergeRequestLess(const IslandMergeRequest& a, const IslandMergeRequest& b);
// By entity uid; requests on the same entity by descending key.
bool entityRequestLess(const EntityRequest& a, const EntityRequest& b);

// hkpSimpleConstraintContactMgr::Factory / hkpReportContactMgr::Factory: create the
// contact managers of new collision pairs for their world.
class SimpleConstraintContactMgrFactory : public ReferencedObject {
public:
    explicit SimpleConstraintContactMgrFactory(sly::physics::World* world);
    sly::physics::World* m_world;
};

class ReportContactMgrFactory : public ReferencedObject {
public:
    explicit ReportContactMgrFactory(sly::physics::World* world);
    sly::physics::World* m_world;
};

// hkpEntityEntityBroadPhaseListener: creates collision agents for overlapping entities.
class EntityEntityBroadPhaseListener : public ReferencedObject, public BroadPhaseListener {
public:
    explicit EntityEntityBroadPhaseListener(sly::physics::World* world);
    // New and vanished overlaps create and destroy agent entries in the world's agent
    // track (hkAgentNnTrack.h).
    void addCollisionPair(const BroadPhaseHandlePair& pair) override;
    void removeCollisionPair(const BroadPhaseHandlePair& pair) override;

    sly::physics::World* m_world;
};

} // namespace hk

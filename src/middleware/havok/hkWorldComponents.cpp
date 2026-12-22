// World helper objects; see hkWorldComponents.h.
#include "middleware/havok/hkWorldComponents.h"

#include "middleware/havok/hkAgentNnTrack.h"
#include "middleware/havok/hkForwarders.h"
#include "middleware/havok/hkFreeListAllocator.h"
#include "sly/physics/PhysicsIslands.h"
#include "middleware/havok/hkMemory.h"
#include "middleware/havok/hkMemorySystem.h"
#include "middleware/havok/hkStaticState.h"
#include "middleware/havok/hkWorldCallbackUtil.h"
#include "middleware/havok/hkWorldMemoryUtil.h"

#include <algorithm>
#include <cmath>

namespace hk {

// @func 0x009436C8 hkpSimulation::hkpSimulation
Simulation::Simulation(sly::physics::World* world) : m_world(world) {}

// @func 0x00943574 hkpSimulation::snapSimulateTimeAndGetTimeToAdvanceTo
float Simulation::snapSimulateTimeAndGetTimeToAdvanceTo()
{
    constexpr float kNoLimit = -1.0f;
    if (m_simulateUntilTime == kNoLimit)
        return m_currentPsiTime;
    if (std::fabs(m_simulateUntilTime - m_currentPsiTime) < m_frameMarkerPsiSnap)
        m_simulateUntilTime = m_currentPsiTime;
    return std::min(m_simulateUntilTime, m_currentPsiTime);
}

// @func 0x00943C88 hkpSimulation::advanceTime
Simulation::StepResult Simulation::advanceTime()
{
    m_currentTime = snapSimulateTimeAndGetTimeToAdvanceTo();

    if (m_simulateUntilTime <= m_currentTime && m_listeners && !m_listeners->worldPostSimulationListeners.empty())
        WorldCallbackUtil::fireWorldPostSimulationCallback(*m_listeners);

    m_previousStepResult = StepSuccess;
    return StepSuccess;
}

void Simulation::checkHeapBeforeStep()
{
    if (m_memoryWatchDog && m_world)
        WorldMemoryUtil::checkHeapBeforeStep(*m_world, *m_memoryWatchDog);
}

// @func 0x00943740 hkpSimulation::stepDeltaTime (stage state machine)
Simulation::StepResult Simulation::stepDeltaTime()
{
    if (m_previousStepResult == StepSuccess || m_previousStepResult == StepMemoryFailureBeforeIntegration)
        integrate();
    if (m_previousStepResult == StepSuccess || m_previousStepResult == StepMemoryFailureDuringCollide)
        collide();
    if (m_previousStepResult == StepSuccess || m_previousStepResult == StepMemoryFailureDuringToiSolve)
        advanceTime();

    if (m_previousStepResult != StepSuccess && m_memoryWatchDog)
        tryToRecoverFromMemoryErrors();
    return static_cast<StepResult>(m_previousStepResult);
}

// @func 0x00943890 hkpSimulation::collide
Simulation::StepResult Simulation::collide()
{
    StepInfo step;
    if (m_previousStepResult == StepMemoryFailureDuringToiSolve) {
        step.startTime = m_currentTime;
        step.endTime = m_currentPsiTime;
    } else {
        step.startTime = m_currentPsiTime;
        step.endTime = m_currentPsiTime + m_physicsDeltaTime;
    }
    step.deltaTime = step.endTime - step.startTime;
    step.invDeltaTime = step.deltaTime == 0.0f ? 0.0f : 1.0f / step.deltaTime;

    collideInternal(step);

    if (FreeListAllocator::getOutOfMemoryState() == 1)
        return static_cast<StepResult>(m_previousStepResult);

    if (m_previousStepResult == StepMemoryFailureDuringCollide) {
        // The interrupted step is now complete.
        m_currentPsiTime += m_physicsDeltaTime;
        if (m_listeners && !m_listeners->worldPostCollideListeners.empty()) {
            WorldCallbackUtil::fireWorldPostCollideCallback(*m_listeners, step);
        }
        m_lastProcessingStep = 1;   // INTEGRATE
    }
    m_previousStepResult = StepSuccess;
    return StepSuccess;
}

// @func 0x009677B0 hkpWorldMemoryUtil::tryToRecoverFromMemoryErrors
void Simulation::tryToRecoverFromMemoryErrors()
{
    if (!m_memoryWatchDog || !m_world)
        return;
    for (int attempt = 10; attempt > 0 && m_previousStepResult != StepSuccess; --attempt) {
        m_memoryWatchDog->FreeHeapMemoryTillRequestedAmountIsAvailable(*m_world);
        FreeListAllocator::setOutOfMemoryState(0);
        if (m_previousStepResult == StepSuccess || m_previousStepResult == StepMemoryFailureDuringCollide)
            collide();
        if (m_previousStepResult == StepSuccess || m_previousStepResult == StepMemoryFailureDuringToiSolve)
            advanceTime();
    }
}

namespace {
// Using a component links it in (the console registers on first use as well).
void useComponent(OptionalComponent& component)
{
    component.isUsed = true;
    if (!component.isRegistered)
        RegisterCheckUtil::getInstance().registerComponent(component);
}

Simulation* createPlainSimulation(sly::physics::World* world, int /*toiEventQueueSize*/)
{
    return Simulation::create(world);
}
} // namespace

SimulationFactory g_createSimulation = nullptr;
SimulationFactory g_createContinuousSimulation = nullptr;

// @func 0x00943DC0 hkpSimulation::create
Simulation* Simulation::create(sly::physics::World* world)
{
    useComponent(hkpSimulationComponent);
    return ReferencedObject::create<Simulation>(world);
}

// @func 0x00943AC0 hkpSimulation::registerSelf
void registerSimulation()
{
    g_createSimulation = &createPlainSimulation;
    RegisterCheckUtil::getInstance().registerComponent(hkpSimulationComponent);
}

// @func 0x00949B30 hkpContinuousSimulation::registerSelf
void registerContinuousSimulation()
{
    RegisterCheckUtil::getInstance().registerComponent(hkpContinuousSimulationComponent);
    g_createContinuousSimulation = &ContinuousSimulation::create;
}

// @func 0x00949DC4 hkpContinuousSimulation::hkpContinuousSimulation
ContinuousSimulation::ContinuousSimulation(sly::physics::World* world, int toiEventQueueSize)
    : Simulation(world), m_toiResourceMgr(ReferencedObject::create<DefaultToiResourceMgr>())
{
    m_toiEvents.reserve(std::size_t(std::max(toiEventQueueSize, 0)));
}

// @func 0x00949CA8 hkpContinuousSimulation::~hkpContinuousSimulation
// @func 0x00949F28 hkpContinuousSimulation::~hkpContinuousSimulation (base object copy, called by the multithreaded simulation)
ContinuousSimulation::~ContinuousSimulation()
{
    if (m_toiResourceMgr)
        m_toiResourceMgr->removeReference();
}

// @func 0x0094A754 hkpContinuousSimulation::~hkpContinuousSimulation (deleting)
void ContinuousSimulation::destroyAndFree(ContinuousSimulation* simulation)
{
    const int size = simulation->m_memSizeAndFlags;
    simulation->~ContinuousSimulation();
    MemoryRouter::getInstance().heap().blockFree(simulation, size);
}

// @func 0x00967908 hkpWorldOperationUtil island merge request sort predicate
bool islandMergeRequestLess(const IslandMergeRequest& a, const IslandMergeRequest& b)
{
    const std::uint16_t a0 = a.entities[0]->island->storageIndex, b0 = b.entities[0]->island->storageIndex;
    if (a0 != b0)
        return a0 < b0;
    return a.entities[1]->island->storageIndex < b.entities[1]->island->storageIndex;
}

// @func 0x009679B4 hkpWorldOperationQueue entity request sort predicate
bool entityRequestLess(const EntityRequest& a, const EntityRequest& b)
{
    if (a.entity != b.entity)
        return a.entity->uid < b.entity->uid;
    return a.key > b.key;
}

// @func 0x00957E60 hkpMultiThreadedSimulation::~hkpMultiThreadedSimulation
// The critical sections and pair lists go with the members; the continuous simulation
// base releases the TOI resources.
MultiThreadedSimulation::~MultiThreadedSimulation() = default;

// @func 0x00957690 hkpMultiThreadedSimulation::~hkpMultiThreadedSimulation (deleting)
void MultiThreadedSimulation::destroyAndFree(MultiThreadedSimulation* simulation)
{
    const int size = simulation->m_memSizeAndFlags;
    simulation->~MultiThreadedSimulation();
    MemoryRouter::getInstance().heap().blockFree(simulation, size);
}

// @func 0x0094A658 hkpContinuousSimulation::removeToiEventsOfAgent
void ContinuousSimulation::removeToiEventsOfAgent(const void* contactMgr)
{
    // Back to front; the last event fills each hole (order is not kept).
    for (int i = int(m_toiEvents.size()) - 1; i >= 0; --i) {
        if (m_toiEvents[std::size_t(i)].contactMgr != contactMgr)
            continue;
        m_toiEvents[std::size_t(i)] = m_toiEvents.back();
        m_toiEvents.pop_back();
    }
}

// @func 0x00949C48 hkpContinuousSimulation::warpTime
void ContinuousSimulation::warpTime(float warpDeltaTime)
{
    for (ToiEvent& event : m_toiEvents)
        event.time += warpDeltaTime;
}

// @func 0x0094BA28 hkpContinuousSimulation::create
Simulation* ContinuousSimulation::create(sly::physics::World* world, int toiEventQueueSize)
{
    useComponent(hkpContinuousSimulationComponent);
    return ReferencedObject::create<ContinuousSimulation>(world, toiEventQueueSize);
}

// Times stay between 32 and 63 seconds: well inside float precision.
// @func 0x00942DD0 hkpDefaultWorldMaintenanceMgr::hkpDefaultWorldMaintenanceMgr
DefaultWorldMaintenanceMgr::DefaultWorldMaintenanceMgr() : m_minAllowedTimeValue(33.0f), m_maxAllowedTimeValue(63.0f) {}

// @func 0x00942AA0 hkpDefaultWorldMaintenanceMgr::init
void DefaultWorldMaintenanceMgr::init(Simulation& simulation) const
{
    simulation.m_currentTime = m_minAllowedTimeValue;
    simulation.m_currentPsiTime = m_minAllowedTimeValue;
}

// @func 0x00942F18 hkpDefaultWorldMaintenanceMgr::resetWorldTime
void DefaultWorldMaintenanceMgr::resetWorldTime(WorldClock& world, StepInfo& frameStepInfo) const
{
    if (frameStepInfo.startTime < m_maxAllowedTimeValue || !world.dynamicsStepInfo)
        return;

    StepInfo& step = *world.dynamicsStepInfo;
    const float length = frameStepInfo.endTime - frameStepInfo.startTime;
    step.startTime = m_minAllowedTimeValue;
    step.endTime = m_minAllowedTimeValue + length;
    step.deltaTime = length;
    step.invDeltaTime = 1.0f / length;
    const float warp = step.startTime - frameStepInfo.startTime;

    if (Simulation* simulation = world.simulation) {
        simulation->m_currentTime += warp;
        simulation->m_currentPsiTime = step.startTime;
        if (simulation->m_simulateUntilTime != -1.0f)
            simulation->m_simulateUntilTime += warp;
    }

    for (float* time : world.activeEntityTimes)
        *time += warp;
    if (world.collisionInput) {
        for (AgentNnTrack* track : world.activeIslandTracks)
            warpTime(*track, frameStepInfo.startTime, step.startTime, *world.collisionInput);
    }
    if (auto* continuous = dynamic_cast<ContinuousSimulation*>(world.simulation))
        continuous->warpTime(warp);

    frameStepInfo = step;
    if (world.collisionStepInfo)
        *world.collisionStepInfo = step;
}

// @func 0x00942AC0 hkpDefaultWorldMaintenanceMgr::performMaintenance
void DefaultWorldMaintenanceMgr::performMaintenance(WorldClock& world, StepInfo& frameStepInfo) const
{
    if (world.splitIslands)
        world.splitIslands();
    resetWorldTime(world, frameStepInfo);
}

// @func 0x009C5298 hkpDefaultToiResourceMgr::hkpDefaultToiResourceMgr
DefaultToiResourceMgr::DefaultToiResourceMgr() : m_scratchPadCapacity(128 * 1024) {}

namespace {
// Default priority class tables: the class each collidable quality type falls in,
// and the share of the TOI solver given to each class.
const std::uint8_t kDefaultPriorityClassMap[8] = {0, 0, 0, 0, 1, 2, 0, 0};
const float kDefaultPriorityClassRatios[3] = {0.3333f, 0.3333f, 0.3333f};
} // namespace

// @func 0x009C53D8 hkpDefaultToiResourceMgr::beginToiAndSetupResources
int DefaultToiResourceMgr::beginToiAndSetupResources(ToiResources& resources)
{
    resources.scratchPadSize = m_scratchPadCapacity;
    m_scratchPadSize = m_scratchPadCapacity;
    resources.scratchPad = MemoryRouter::getInstance().solver().bufAlloc(m_scratchPadSize);

    resources.numToiSolverIterations = 3;
    resources.numForcedToiFinalSolverIterations = 1000;
    resources.maxNumActiveRigidBodiesInSubspace = 1000;
    resources.maxNumConstraintsInSubspace = 1000;
    resources.minPriorityToProcess = 3;
    resources.maxNumEntities = 4;
    resources.priorityClassMap = kDefaultPriorityClassMap;
    resources.priorityClassRatios = kDefaultPriorityClassRatios;
    return 0;
}

// @func 0x009C52E4 hkpDefaultToiResourceMgr::endToiAndFreeResources
void DefaultToiResourceMgr::endToiAndFreeResources(const ToiResources& resources)
{
    MemoryRouter::getInstance().solver().bufFree(resources.scratchPad, m_scratchPadSize);
}

// @func 0x00979A04 hkpSimpleConstraintContactMgr::Factory::Factory
SimpleConstraintContactMgrFactory::SimpleConstraintContactMgrFactory(sly::physics::World* world) : m_world(world) {}

// @func 0x0097D62C hkpReportContactMgr::Factory::Factory
ReportContactMgrFactory::ReportContactMgrFactory(sly::physics::World* world) : m_world(world) {}

// @func 0x009792BC hkpEntityEntityBroadPhaseListener::hkpEntityEntityBroadPhaseListener
EntityEntityBroadPhaseListener::EntityEntityBroadPhaseListener(sly::physics::World* world) : m_world(world) {}

} // namespace hk

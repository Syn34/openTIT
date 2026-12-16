// World helper objects; see hkWorldComponents.h.
#include "middleware/havok/hkWorldComponents.h"

#include "middleware/havok/hkMemory.h"
#include "middleware/havok/hkWorldCallbackUtil.h"

#include <algorithm>
#include <cmath>

namespace hk {

// @func 0x009436C8 hkpSimulation::hkpSimulation
Simulation::Simulation(sly::physics::World* world) : m_world(world) {}

// @func 0x00943C88 hkpSimulation::advanceTime
Simulation::StepResult Simulation::advanceTime()
{
    constexpr float kNoLimit = -1.0f;
    if (m_simulateUntilTime != kNoLimit && std::fabs(m_simulateUntilTime - m_currentPsiTime) < m_frameMarkerPsiSnap)
        m_simulateUntilTime = m_currentPsiTime;

    m_currentTime =
        m_simulateUntilTime == kNoLimit ? m_currentPsiTime : std::min(m_simulateUntilTime, m_currentPsiTime);

    if (m_simulateUntilTime <= m_currentTime && m_listeners && !m_listeners->worldPostSimulationListeners.empty())
        WorldCallbackUtil::fireWorldPostSimulationCallback(*m_listeners);

    m_previousStepResult = StepSuccess;
    return StepSuccess;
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

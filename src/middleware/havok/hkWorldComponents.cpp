// World helper objects; see hkWorldComponents.h.
#include "middleware/havok/hkWorldComponents.h"

namespace hk {

// @func 0x009436C8 hkpSimulation::hkpSimulation
Simulation::Simulation(sly::physics::World* world) : m_world(world) {}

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

// @func 0x00979A04 hkpSimpleConstraintContactMgr::Factory::Factory
SimpleConstraintContactMgrFactory::SimpleConstraintContactMgrFactory(sly::physics::World* world) : m_world(world) {}

// @func 0x0097D62C hkpReportContactMgr::Factory::Factory
ReportContactMgrFactory::ReportContactMgrFactory(sly::physics::World* world) : m_world(world) {}

// @func 0x009792BC hkpEntityEntityBroadPhaseListener::hkpEntityEntityBroadPhaseListener
EntityEntityBroadPhaseListener::EntityEntityBroadPhaseListener(sly::physics::World* world) : m_world(world) {}

} // namespace hk

// hkpReportContactMgr; see hkReportContactMgr.h.
#include "middleware/havok/hkReportContactMgr.h"

namespace hk {

void ReportContactMgr::fireRemoved(ContactPointRemovedEvent& event)
{
    event.m_entityA = m_entityA;
    event.m_entityB = m_entityB;
    event.m_internalContactMgr = this;
    WorldCallbackUtil::fireContactPointRemoved(*m_world, event);
    if (!m_entityA->m_contactListeners.empty())
        EntityCallbackUtil::fireContactPointRemoved(m_entityA, event);
    if (!m_entityB->m_contactListeners.empty())
        EntityCallbackUtil::fireContactPointRemoved(m_entityB, event);
}

// @func 0x0097DF68 hkpReportContactMgr::removeContactPoint
void ReportContactMgr::removeContactPoint(std::uint16_t id, ConstraintOwner& owner)
{
    ContactPointRemovedEvent event;
    event.m_contactPointId = id;
    event.m_constraintOwner = &owner;
    fireRemoved(event);
}

// @func 0x0097D9F0 hkpReportContactMgr::removeToi
void ReportContactMgr::removeToi(ConstraintOwner& owner, ContactPointProperties& properties)
{
    ContactPointRemovedEvent event;
    event.m_contactPointProperties = &properties;
    event.m_constraintOwner = &owner;
    fireRemoved(event);
}

} // namespace hk

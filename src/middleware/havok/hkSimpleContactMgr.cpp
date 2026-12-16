// hkpSimpleConstraintContactMgr; see hkSimpleContactMgr.h.
#include "middleware/havok/hkSimpleContactMgr.h"

#include "middleware/havok/hkConstraintInstance.h"
#include "middleware/havok/hkReportContactMgr.h"
#include "middleware/havok/hkResponseModifier.h"

namespace hk {

// @func 0x009797C8 hkpSimpleConstraintContactMgr::reserveContactPoints
SimpleConstraintContactMgr::Result SimpleConstraintContactMgr::reserveContactPoints(int numPoints)
{
    const int wanted = numPoints + m_atom->numContactPoints + m_reservedContactPoints;
    if (wanted > m_atom->maxNumContactPoints - 2)
        return 1;
    m_reservedContactPoints = std::uint8_t(m_reservedContactPoints + numPoints);
    return 0;
}

// @func 0x0097980C hkpSimpleConstraintContactMgr::getContactPoint
SimpleConstraintContactMgr::ContactPoint* SimpleConstraintContactMgr::getContactPoint(ContactPointId id)
{
    return &m_atom->points[m_idToSlot[id]];
}

// @func 0x00979A30 hkpSimpleConstraintContactMgr::getContactPointProperties
void* SimpleConstraintContactMgr::getContactPointProperties(ContactPointId id)
{
    const std::uint8_t slot = m_idToSlot[id];
    if (slot == kFreeSlot)
        return nullptr;
    auto* properties = reinterpret_cast<std::uint8_t*>(&m_atom->points[m_atom->numReservedContactPoints]);
    return properties + slot * m_atom->contactPointPropertiesStriding;
}

// @func 0x0097A168 hkpSimpleConstraintContactMgr::fireCallbacksForEarliestToi
bool SimpleConstraintContactMgr::fireCallbacksForEarliestToi(ToiEvent& toi, float& rotateNormal)
{
    if (m_worldListeners)
        fireToiContactPointCallbacks(*m_worldListeners, toi, rotateNormal);
    if (m_constraintModifiers && m_constraintModifiers->type == kModifierIgnoreConstraint)
        return false;
    return (toi.m_properties.m_flags & ContactPointProperties::kContactIsDisabled) == 0;
}

} // namespace hk

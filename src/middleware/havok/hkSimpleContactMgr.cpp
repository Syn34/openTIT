// hkpSimpleConstraintContactMgr; see hkSimpleContactMgr.h.
#include "middleware/havok/hkSimpleContactMgr.h"

#include "middleware/havok/hkConstraintAtoms.h"
#include "middleware/havok/hkConstraintInstance.h"
#include "middleware/havok/hkMemory.h"

#include <memory>
#include "middleware/havok/hkReportContactMgr.h"
#include "middleware/havok/hkResponseModifier.h"

namespace hk {

// @func 0x0097AED4 hkpSimpleConstraintContactMgr::~hkpSimpleConstraintContactMgr
void SimpleConstraintContactMgr::destroy(WorldLink* world, ConstraintInstanceImpl& contactConstraint)
{
    if (m_atom->numContactPoints != 0)
        removeConstraintImmediately(world, &contactConstraint, true);
    contactConstraint.forgetUncountedMembers();
    std::destroy_at(&contactConstraint);

    MemoryAllocator& heap = MemoryRouter::getInstance().heap();
    if (m_atom)
        heap.blockFree(m_atom, atoms::roundUpToAllocatorBlockSize(m_atom->sizeOfAllAtoms));
    m_atom = nullptr;
    constexpr std::uint32_t kDontDeallocate = 0x80000000u;
    if (!(m_idCapacityAndFlags & kDontDeallocate) && m_idToSlot)
        heap.blockFree(const_cast<std::uint8_t*>(m_idToSlot), int(m_idCapacityAndFlags & 0x3FFFFFFFu));
    m_idToSlot = nullptr;
    m_numIds = 0;
    m_idCapacityAndFlags = kDontDeallocate;
}

// @func 0x0097AD04 hkpSimpleConstraintContactMgr::~hkpSimpleConstraintContactMgr (deleting)
void SimpleConstraintContactMgr::destroyAndFree(SimpleConstraintContactMgr* mgr, WorldLink* world,
                                                ConstraintInstanceImpl& contactConstraint)
{
    const int size = mgr->m_memSizeAndFlags;
    mgr->destroy(world, contactConstraint);
    MemoryRouter::getInstance().heap().blockFree(mgr, size);
}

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

// @func 0x00979928 hkpSimpleConstraintContactMgr::getAllContactPointIds
void SimpleConstraintContactMgr::getAllContactPointIds(std::vector<ContactPointId>& idsOut) const
{
    for (int id = 0; id < m_numIds; ++id) {
        if (m_idToSlot[id] != kFreeSlot)
            idsOut.push_back(ContactPointId(id));
    }
}

// @func 0x00979E60 hkpSimpleConstraintContactMgr::removeToi
void SimpleConstraintContactMgr::removeToi(ConstraintOwner& owner, ContactPointProperties& properties)
{
    ContactPointRemovedEvent event;
    event.m_contactPointProperties = &properties;
    event.m_entityA = m_entityA;
    event.m_entityB = m_entityB;
    event.m_internalContactMgr = this;
    event.m_constraintOwner = &owner;
    if (m_worldListeners)
        WorldCallbackUtil::fireContactPointRemoved(*m_worldListeners, event);
    for (EntityCallbackTarget* entity : {m_entityA, m_entityB}) {
        if (entity && !entity->m_contactListeners.empty())
            EntityCallbackUtil::fireContactPointRemoved(entity, event);
    }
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

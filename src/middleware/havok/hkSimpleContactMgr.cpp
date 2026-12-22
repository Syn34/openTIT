// hkpSimpleConstraintContactMgr; see hkSimpleContactMgr.h.
#include "middleware/havok/hkSimpleContactMgr.h"

#include <algorithm>
#include <cstring>
#include <memory>

#include "middleware/havok/hkCollisionAgents.h"
#include "middleware/havok/hkConstraintAtoms.h"
#include "middleware/havok/hkConstraintInstance.h"
#include "middleware/havok/hkMemory.h"
#include "middleware/havok/hkReportContactMgr.h"
#include "middleware/havok/hkResponseModifier.h"
#include "middleware/havok/hkSimpleConstraintUtil.h"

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

// @func 0x00979F18 hkpSimpleConstraintContactMgr::processContact
void SimpleConstraintContactMgr::processContact(const Collidable& collA, const Collidable& collB,
                                                ProcessCollisionOutput& output)
{
    constexpr std::uint8_t kRequestContactProcess = 8;   // NOTE: name a guess
    const int numPoints = output.numContactPoints();
    if (m_skipNextNprocessCallbacks == 0) {
        const auto delayOf = [](const EntityCallbackTarget* entity) {
            return entity ? entity->m_processContactCallbackDelay : std::uint16_t(0);
        };
        m_skipNextNprocessCallbacks = std::min(delayOf(m_entityA), delayOf(m_entityB));

        ProcessCollisionData data;
        data.m_numContactPoints = numPoints;
        ContactProcessEvent event;
        event.m_collidableA = &collA;
        event.m_collidableB = &collB;
        event.m_collisionData = &data;
        event.m_internalContactMgr = this;
        for (int i = 0; i < numPoints; ++i)
            event.m_contactPointProperties[i] = static_cast<ContactPointProperties*>(
                getContactPointProperties(ContactPointId(output.contactPoints[i].contactPointId)));
        if (m_worldListeners)
            WorldCallbackUtil::fireContactProcess(*m_worldListeners, event);
        for (EntityCallbackTarget* entity : {m_entityA, m_entityB}) {
            if (entity && !entity->m_contactListeners.empty())
                EntityCallbackUtil::fireContactProcess(entity, event);
        }
        // NOTE: the console asks the constraint's owner to do this, which may put it off.
        if (ConstraintInternal* internal = m_constraint ? m_constraint->getInternal() : nullptr)
            internal->callbackRequest |= kRequestContactProcess;
    } else {
        --m_skipNextNprocessCallbacks;
    }

    static_assert(sizeof(ContactPoint) == sizeof(hk::ContactPoint));
    for (int i = 0; i < numPoints; ++i) {
        const ProcessCdPoint& point = output.contactPoints[i];
        std::memcpy(getContactPoint(ContactPointId(point.contactPointId)), &point.contact, sizeof(ContactPoint));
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

// @func 0x009798FC hkpSimpleConstraintContactMgr::collisionResponseBeginCallback
void SimpleConstraintContactMgr::collisionResponseBegin(const modifiers::ContactPoint& contact,
                                                        modifiers::BodyInput& inA, modifiers::BodyVelocity& velA,
                                                        modifiers::BodyInput& inB,
                                                        modifiers::BodyVelocity& velB) const
{
    hk::collisionResponseBegin(m_constraintModifiers, contact, inA, velA, inB, velB);
}

// @func 0x009798D0 hkpSimpleConstraintContactMgr::collisionResponseEndCallback
void SimpleConstraintContactMgr::collisionResponseEnd(const modifiers::ContactPoint& contact, float impulse,
                                                      modifiers::BodyInput& inA, modifiers::BodyVelocity& velA,
                                                      modifiers::BodyInput& inB, modifiers::BodyVelocity& velB) const
{
    hk::collisionResponseEnd(m_constraintModifiers, contact, impulse, inA, velA, inB, velB);
}

} // namespace hk

// Contact constraint atoms; see hkContactAtomUtil.h.
#include "middleware/havok/hkContactAtomUtil.h"

#include <new>

#include "middleware/havok/hkConstraintAtoms.h"
#include "middleware/havok/hkMemory.h"

namespace hk {

namespace {
constexpr int kAtomHeaderSize = 0x30;   // atom header and data info
constexpr int kContactPointSize = 0x20; // hkContactPoint
constexpr int kPropertiesBaseSize = 0x14;
} // namespace

// @func 0x0097E190 hkpSimpleContactConstraintAtomUtil::allocateAtom
SimpleContactConstraintAtom* SimpleContactConstraintAtomUtil::allocateAtom(int numReservedContactPoints,
                                                                         int numUserDatasA, int numUserDatasB,
                                                                         int maxNumContactPoints)
{
    const int propertiesStride = 4 * (numUserDatasA + numUserDatasB) + kPropertiesBaseSize;
    const int size =
        (numReservedContactPoints * (propertiesStride + kContactPointSize) + kAtomHeaderSize + 0xF) & ~0xF;
    void* block = MemoryRouter::getInstance().heap().blockAlloc(atoms::roundUpToAllocatorBlockSize(size));
    auto* atom = new (block) SimpleContactConstraintAtom;
    atom->sizeOfAllAtoms = std::uint16_t(size);
    atom->numReservedContactPoints = std::uint16_t(numReservedContactPoints);
    atom->numUserDatasForBodyA = std::uint8_t(numUserDatasA);
    atom->numUserDatasForBodyB = std::uint8_t(numUserDatasB);
    atom->contactPointPropertiesStriding = std::uint8_t(propertiesStride);
    atom->maxNumContactPoints = std::uint16_t(maxNumContactPoints);
    return atom;
}

// @func 0x0097FC70 hkpSimpleContactConstraintData::hkpSimpleContactConstraintData
SimpleContactConstraintData::SimpleContactConstraintData(void* constraintInstance,
                                                         const ContactBodyView& bodyA,
                                                         const ContactBodyView& bodyB,
                                                         DynamicsContactMgr* contactMgr)
    : m_constraint(constraintInstance), m_contactMgr(contactMgr)
{
    m_idMgrA.reserve(8);
    const int userA = bodyA.numUserDatasInContactPointProperties;
    const int userB = bodyB.numUserDatasInContactPointProperties;
    const int maxPoints = 0xD00 / (4 * (userA + userB) + kPropertiesBaseSize + kContactPointSize);
    m_atom = SimpleContactConstraintAtomUtil::allocateAtom(4, userA, userB, maxPoints);
    m_atom->info = SimpleContactConstraintDataInfo{};
    m_atomSize = m_atom->sizeOfAllAtoms;
}

// @func 0x0097FD74 hkpSimpleContactConstraintData::~hkpSimpleContactConstraintData
// @func 0x0097F3A8 hkpSimpleContactConstraintData::~hkpSimpleContactConstraintData (deleting)
SimpleContactConstraintData::~SimpleContactConstraintData()
{
    if (m_atom)
        MemoryRouter::getInstance().heap().blockFree(m_atom,
                                                     atoms::roundUpToAllocatorBlockSize(m_atom->sizeOfAllAtoms));
}

} // namespace hk

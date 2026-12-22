// Contact constraint atoms; see hkContactAtomUtil.h.
#include "middleware/havok/hkContactAtomUtil.h"

#include <algorithm>
#include <cstring>
#include <new>

#include "middleware/havok/hkConstraintAtoms.h"
#include "middleware/havok/hkConstraintInstance.h"
#include "middleware/havok/hkMemory.h"

namespace hk {

namespace {
constexpr int kPropertiesBaseSize = 0x14;
constexpr int kAtomHeaderSize = SimpleContactConstraintAtom::kHeaderSize;
constexpr int kContactPointSize = SimpleContactConstraintAtom::kContactPointSize;

// hkpSimpleContactConstraintDataInfo::flags, set for every change of the points.
constexpr std::uint16_t kInfoPointsChanged = 4;   // NOTE: name a guess
// hkpContactPointProperties::flags (+0x0F). NOTE: names guesses.
constexpr std::uint8_t kPropertiesNew = 1;
constexpr std::uint8_t kPropertiesFollowsBusyPoint = 2;
constexpr int kPropertiesMaxImpulseOffset = 0xE;
constexpr int kPropertiesFlagsOffset = 0xF;

void freeAtom(SimpleContactConstraintAtom* atom)
{
    MemoryRouter::getInstance().heap().blockFree(atom, atoms::roundUpToAllocatorBlockSize(atom->sizeOfAllAtoms));
}

// The same atom with room for `numReserved` points; the old block is freed.
SimpleContactConstraintAtom* moveAtom(SimpleContactConstraintAtom* atom, int numReserved)
{
    SimpleContactConstraintAtom* moved = SimpleContactConstraintAtomUtil::allocateAtom(
        numReserved, atom->numUserDatasForBodyA, atom->numUserDatasForBodyB, atom->maxNumContactPoints);
    moved->info = atom->info;
    moved->numContactPoints = atom->numContactPoints;
    const std::size_t numPoints = atom->numContactPoints;
    std::memcpy(moved->contactPoint(0), atom->contactPoint(0), numPoints * kContactPointSize);
    std::memcpy(moved->properties(0), atom->properties(0), numPoints * atom->contactPointPropertiesStriding);
    freeAtom(atom);
    return moved;
}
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

// @func 0x0097E378 hkpSimpleContactConstraintAtomUtil::optimizeSize
SimpleContactConstraintAtom* SimpleContactConstraintAtomUtil::optimizeSize(SimpleContactConstraintAtom* atom,
                                                                          int numExtraPoints, bool& atomReallocated)
{
    const int numReserved = atom->numReservedContactPoints;
    if ((atom->numContactPoints + numExtraPoints) * 2 > numReserved)
        return atom;
    atomReallocated = true;
    return moveAtom(atom, numReserved / 2);
}

// @func 0x0097E728 hkpSimpleContactConstraintAtomUtil::expandOne
SimpleContactConstraintAtom* SimpleContactConstraintAtomUtil::expandOne(SimpleContactConstraintAtom* atom,
                                                                       bool& atomReallocated)
{
    const int index = atom->numContactPoints;
    if (atom->numReservedContactPoints <= index) {
        atom = moveAtom(atom, std::min<int>(2 * std::max(index, 2), atom->maxNumContactPoints));
        atomReallocated = true;
    }
    ++atom->numContactPoints;
    std::memset(atom->properties(index), 0, atom->contactPointPropertiesStriding);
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
        freeAtom(m_atom);
}

// @func 0x0097ED7C hkpSimpleContactConstraintData::allocateContactPoint
std::uint16_t SimpleContactConstraintData::allocateContactPoint(atoms::ConstraintInfo& infoInOut,
                                                                std::uint8_t*& contactPointOut,
                                                                std::uint8_t*& propertiesOut)
{
    m_atom->info.flags |= kInfoPointsChanged;
    const SimpleContactConstraintAtom* const oldAtom = m_atom;
    const int index = m_atom->numContactPoints;
    bool atomReallocated = false;
    m_atom = SimpleContactConstraintAtomUtil::expandOne(m_atom, atomReallocated);

    std::uint8_t* const properties = m_atom->properties(index);
    properties[kPropertiesFlagsOffset] = kPropertiesNew;
    if (index > 0) {
        const std::uint8_t* const previous = m_atom->properties(index - 1);
        if (!(previous[kPropertiesFlagsOffset] & kPropertiesFollowsBusyPoint) &&
            previous[kPropertiesMaxImpulseOffset] == 0)
            properties[kPropertiesFlagsOffset] |= kPropertiesFollowsBusyPoint;
    }
    contactPointOut = m_atom->contactPoint(index);
    propertiesOut = properties;

    // Points are solved in pairs: 0x30 bytes for the first of a pair, 0x40 for the second. The
    // second point also brings the friction that turns about the normal.
    auto* const constraint = static_cast<ConstraintInstanceImpl*>(m_constraint);
    if (ConstraintInternal* internal = constraint ? constraint->getInternal() : nullptr) {
        const int numPoints = index + 1;
        const bool firstOfPair = numPoints & 1;
        const bool bringsFriction = numPoints == 2;
        const int schema = (firstOfPair ? 0x30 : 0x40) + (bringsFriction ? 0x20 : 0);
        const int results = bringsFriction ? 2 : 1;
        const int wholeSchema = 0xA0 + (numPoints / 2) * 0x70 + (firstOfPair ? 0x30 : 0);
        infoInOut.maxSizeOfSchema = std::max({infoInOut.maxSizeOfSchema, wholeSchema, schema});
        infoInOut.sizeOfSchemas += schema;
        infoInOut.numSolverResults += results;
        infoInOut.numSolverElemTemps += results;
        internal->sizeOfSchemas = std::uint16_t(internal->sizeOfSchemas + schema);
        internal->numSolverResults = std::uint16_t(internal->numSolverResults + results);
        internal->numSolverElemTemps = std::uint16_t(internal->numSolverElemTemps + results);
        infoInOut.maxSizeOfSchema = std::max<int>(infoInOut.maxSizeOfSchema, internal->sizeOfSchemas);
    }
    if (atomReallocated) {
        if (constraint)
            constraint->updateFatherOfMovedAtom(oldAtom, m_atom, m_atom->sizeOfAllAtoms);
        m_atomSize = m_atom->sizeOfAllAtoms;
    }

    // The highest free id, or a new one.
    for (std::size_t id = m_idMgrA.size(); id-- > 0;) {
        if (m_idMgrA[id] == kFreeId) {
            m_idMgrA[id] = std::uint16_t(index);
            return std::uint16_t(id);
        }
    }
    m_idMgrA.push_back(std::uint16_t(index));
    return std::uint16_t(m_idMgrA.size() - 1);
}

} // namespace hk

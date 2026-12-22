// hkpSimpleContactConstraintAtom: the contact constraint's single atom, holding the
// contact points followed by one properties record per reserved point; and the
// hkpSimpleContactConstraintData that owns it.
#pragma once
#include <cstdint>
#include <vector>

#include "middleware/havok/hkCollectors.h"
#include "middleware/havok/hkConstraintAtoms.h"
#include "middleware/havok/hkContactEvents.h"
#include "middleware/havok/hkReferencedObject.h"

namespace hk {

class DynamicsContactMgr;
struct ConstraintRuntimeInfo;

// hkpSimpleContactConstraintDataInfo
struct SimpleContactConstraintDataInfo {
    std::uint16_t flags = 0;
    std::uint16_t biNormalAxis = 3;              // NOTE: name a guess; set to 3 on creation
    std::uint16_t rollingFrictionMultiplier = 0; // hkHalf
    std::uint16_t internalData1 = 0;
    std::uint16_t rhsRolling[2] = {0, 0};
    float contactRadius = 0.0f;
    float data[4] = {0.0f, 0.0f, 0.0f, 0.0f};
};

struct SimpleContactConstraintAtom {
    static constexpr std::uint16_t kTypeContact = 25;

    std::uint16_t type = kTypeContact;
    std::uint16_t sizeOfAllAtoms = 0;            // +0x02
    std::uint16_t numContactPoints = 0;          // +0x04
    std::uint16_t numReservedContactPoints = 0;  // +0x06
    std::uint8_t numUserDatasForBodyA = 0;       // +0x08
    std::uint8_t numUserDatasForBodyB = 0;       // +0x09
    std::uint8_t contactPointPropertiesStriding = 0; // +0x0A
    std::uint16_t maxNumContactPoints = 0;       // +0x0C
    SimpleContactConstraintDataInfo info;        // +0x10

    // The points follow the header, then one properties record per reserved point.
    static constexpr int kHeaderSize = 0x30;
    static constexpr int kContactPointSize = 0x20;
    std::uint8_t* contactPoint(int index) { return bytes() + kHeaderSize + index * kContactPointSize; }
    std::uint8_t* properties(int index)
    {
        return contactPoint(numReservedContactPoints) + index * contactPointPropertiesStriding;
    }
    // The same, typed.
    ContactPoint& point(int index) { return *reinterpret_cast<ContactPoint*>(contactPoint(index)); }
    ContactPointProperties& pointProperties(int index)
    {
        return *reinterpret_cast<ContactPointProperties*>(properties(index));
    }
    // The point's extended user data: the words for body A, then those for body B.
    std::uint32_t* extendedUserDatas(int index)
    {
        return reinterpret_cast<std::uint32_t*>(properties(index) + sizeof(ContactPointProperties));
    }

private:
    std::uint8_t* bytes() { return reinterpret_cast<std::uint8_t*>(this); }
};

namespace SimpleContactConstraintAtomUtil {
// A new atom with room for `numReservedContactPoints` points, each with a properties
// record carrying the bodies' extra user data words. The block comes from the heap in
// its size class.
SimpleContactConstraintAtom* allocateAtom(int numReservedContactPoints, int numUserDatasA,
                                          int numUserDatasB, int maxNumContactPoints);
// Moves the atom to one with half the room when that still holds its points and
// `numExtraPoints` more. Returns the atom to use from now on; `atomReallocated` is set when it
// is another one.
SimpleContactConstraintAtom* optimizeSize(SimpleContactConstraintAtom* atom, int numExtraPoints,
                                          bool& atomReallocated);
// Adds a point (its properties zero, its position not set) at the end, moving the atom to one
// with twice the room when it is full. Same results as above.
SimpleContactConstraintAtom* expandOne(SimpleContactConstraintAtom* atom, bool& atomReallocated);
} // namespace SimpleContactConstraintAtomUtil

// The bodies as the contact data reads them.
struct ContactBodyView {
    std::uint8_t pad[0xCD];
    std::uint8_t numUserDatasInContactPointProperties;   // +0xCD
};

// hkpSimpleContactConstraintData
class SimpleContactConstraintData : public ReferencedObject {
public:
    // Starts with room for 4 points; at most what fits in a 0xD00-byte atom.
    SimpleContactConstraintData(void* constraintInstance, const ContactBodyView& bodyA,
                                const ContactBodyView& bodyB, DynamicsContactMgr* contactMgr = nullptr);
    // Returns the atom block to the heap.
    ~SimpleContactConstraintData();

    // A new contact point of the constraint, with its id; `infoInOut` is what the constraint's
    // owner has to provide for all its constraints and grows by what the point needs. Fills in
    // the contact point and its properties, both of which may move with the next change.
    std::uint16_t allocateContactPoint(atoms::ConstraintInfo& infoInOut, std::uint8_t*& contactPointOut,
                                       std::uint8_t*& propertiesOut);

    // Takes a contact point out of the constraint; its id becomes free. The points after it
    // move up. `infoInOut` as above.
    void freeContactPoint(std::uint16_t id, atoms::ConstraintInfo& infoInOut);
    // Contact constraints keep nothing in the constraint's runtime.
    void getRuntimeInfo(bool wantRuntime, ConstraintRuntimeInfo& out) const;

    std::uintptr_t m_userData = 0;                   // +0x08
    static constexpr std::uint16_t kFreeId = 0xFF;
    // Contact point id -> index of the point in the atom, or kFreeId.
    std::vector<std::uint16_t> m_idMgrA;             // +0x0C (inline storage for 8)
    void* m_constraint = nullptr;                    // +0x24
    SimpleContactConstraintAtom* m_atom = nullptr;   // +0x28
    int m_atomSize = 0;                              // +0x2C
    // The contact manager this data belongs to. On the console the data is a member of
    // its hkpSimpleConstraintContactMgr (at +0x14), so the manager is found by address.
    DynamicsContactMgr* m_contactMgr = nullptr;

    // hkpSimpleContactConstraintData::getSimpleConstraintContactMgr (the console steps
    // back 0x14 bytes from the embedded data to its manager).
    // @func 0x0097EBC0 hkpSimpleContactConstraintData::getSimpleConstraintContactMgr
    DynamicsContactMgr* getContactMgr() const { return m_contactMgr; }
};

} // namespace hk

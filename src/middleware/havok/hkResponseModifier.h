// hkpResponseModifier: per-contact changes to how the solver treats a contact
// constraint (mass scaling, surface velocity, ignoring it, ...). Each change is a
// modifier atom placed in front of the constraint; the port records which modifier
// kinds a constraint instance carries.
#pragma once
#include <cstdint>

namespace hk {

struct ConstraintOwner;

// hkpConstraintAtom modifier types used here.
enum : int {
    kModifierIgnoreConstraint = 30,   // TYPE_MODIFIER_IGNORE_CONSTRAINT
};

// hkpConstraintInstance as far as response modifiers see it.
struct ConstraintInstance {
    ConstraintOwner* owner = nullptr;
    std::uint32_t modifierMask = 0;   // bit n set: a modifier of type n is attached

    bool hasModifier(int type) const { return (modifierMask >> type) & 1u; }
};

// hkpDynamicsContactMgr: a contact manager that owns a contact constraint.
// NOTE: in Havok it derives from hkpContactMgr (hkCollisionAgents.h); only the query the
// contact listeners use is modelled here.
class DynamicsContactMgr {
public:
    virtual ~DynamicsContactMgr() = default;
    virtual ConstraintInstance* getConstraintInstance() = 0;
};

namespace ResponseModifier {
// The solver stops solving the constraint (its bodies pass through each other) until
// the modifier is removed. Adding it twice has no effect.
void disableConstraint(ConstraintOwner* owner, ConstraintInstance& instance);
} // namespace ResponseModifier

} // namespace hk

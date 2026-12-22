// hkpResponseModifier: per-contact changes to how the solver treats a contact
// constraint (mass scaling, surface velocity, ignoring it, ...). Each change is a
// modifier atom placed in front of the constraint; the port records which modifier
// kinds a constraint instance carries.
#pragma once
#include <cstdint>

#include "middleware/havok/hkMath.h"

namespace sly::physics {
class Body;
} // namespace sly::physics

namespace hk {

struct ConstraintOwner;
struct ContactPointEvent;

// hkpConstraintAtom modifier types used here.
enum : int {
    kModifierMassChanger = 27,        // TYPE_MODIFIER_MASS_CHANGER
    kModifierIgnoreConstraint = 30,   // TYPE_MODIFIER_IGNORE_CONSTRAINT
};

// hkpConstraintInstance as far as response modifiers see it.
struct ConstraintInstance {
    ConstraintOwner* owner = nullptr;
    std::uint32_t modifierMask = 0;   // bit n set: a modifier of type n is attached

    // hkpMassChangerModifierConstraintAtom: factors on the inverse inertia about each body
    // axis (xyz) and on the inverse mass (w) of the two bodies.
    struct MassChanger {
        Vector4 factorA{1.0f, 1.0f, 1.0f, 1.0f};
        Vector4 factorB{1.0f, 1.0f, 1.0f, 1.0f};
    };
    const void* entityA = nullptr;    // the first body, to tell whose factor is meant
    MassChanger massChanger;          // used while the mass changer modifier is attached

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
// `body` reacts to the contacts of `manager` as if its inverse inertia (xyz) and inverse
// mass (w) were scaled by `factor`; other bodies are not affected. Zero for all: the body
// does not give at all.
void setInvMassScalingForContact(DynamicsContactMgr& manager, const void* body, ConstraintOwner* owner,
                                 const Vector4& factor);
// The same from a contact point callback, for the contacts of the event's pair.
void setInvMassScalingForContact(const ContactPointEvent& event, const sly::physics::Body* body,
                                 const Vector4& factor);
} // namespace ResponseModifier

} // namespace hk

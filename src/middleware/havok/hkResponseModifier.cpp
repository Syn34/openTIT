// hkpResponseModifier (see hkResponseModifier.h).
#include "middleware/havok/hkResponseModifier.h"

#include "middleware/havok/hkContactEvents.h"

namespace hk {

// NOTE: the original allocates the 0x20-byte modifier atom through the constraint owner
// and links it in front of the instance's atoms; `owner` is not needed for the port's
// bookkeeping.
// @func 0x00979380 hkpResponseModifier::disableConstraint
void ResponseModifier::disableConstraint(ConstraintOwner* /*owner*/, ConstraintInstance& instance)
{
    if (instance.hasModifier(kModifierIgnoreConstraint))
        return;
    instance.modifierMask |= 1u << kModifierIgnoreConstraint;
}

// NOTE: a factor with inverse mass 0 for both bodies would leave the solver nothing to move;
// the console then puts both back to 1.
// @func 0x009794C8 hkpResponseModifier::setInvMassScalingForContact
void ResponseModifier::setInvMassScalingForContact(DynamicsContactMgr& manager, const void* body,
                                                   ConstraintOwner* /*owner*/, const Vector4& factor)
{
    ConstraintInstance* instance = manager.getConstraintInstance();
    if (!instance)
        return;
    const bool alreadyChanged = instance->hasModifier(kModifierMassChanger);
    if (!alreadyChanged) {
        instance->modifierMask |= 1u << kModifierMassChanger;
        instance->massChanger = {};
    }
    ConstraintInstance::MassChanger& changer = instance->massChanger;
    (instance->entityA == body ? changer.factorA : changer.factorB) = factor;
    if (alreadyChanged && changer.factorA.w == 0.0f && changer.factorB.w == 0.0f)
        changer.factorA.w = changer.factorB.w = 1.0f;
}

// NOTE: the console finds the constraint owner through the first body's island and, for a
// manifold event, protects the island's solver totals while the modifier is added; the port
// needs neither.
// @func 0x00907A18 hkpResponseModifier::setInvMassScalingForContact (contact point event)
void ResponseModifier::setInvMassScalingForContact(const ContactPointEvent& event, const sly::physics::Body* body,
                                                   const Vector4& factor)
{
    setInvMassScalingForContact(*event.m_contactMgr, body, nullptr, factor);
}

} // namespace hk

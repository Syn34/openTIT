// hkpResponseModifier (see hkResponseModifier.h).
#include "middleware/havok/hkResponseModifier.h"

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

} // namespace hk

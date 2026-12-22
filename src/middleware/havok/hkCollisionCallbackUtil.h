// hkpCollisionCallbackUtil: a constraint listener that turns contact constraints being
// added to / removed from the world into collision-added / collision-removed events for
// the world's contact listeners and both bodies' listeners.
// NOTE: this is the constraint listener part; hkWorldExtension.h has the world extension.
#pragma once

#include "middleware/havok/hkConstraintInstance.h"
#include "middleware/havok/hkReferencedObject.h"

namespace hk {

class CollisionEventReporter : public ReferencedObject, public ConstraintListener {
public:
    // NOTE: on the console the listener base sits at +0x14; the two thunks that adjust
    // `this` (0x0097B540 / 0x0097B698) are the compiler's and carry the tags below too.
    void constraintAddedCallback(ConstraintInstanceImpl* constraint) override;
    void constraintRemovedCallback(ConstraintInstanceImpl* constraint) override;
};

} // namespace hk

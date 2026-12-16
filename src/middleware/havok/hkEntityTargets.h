// The mapping between Havok entities, as the callback utilities see them
// (EntityCallbackTarget: the listener lists of an hkpEntity), and the port's
// sly::physics::Body.
//
// On the console every hkpRigidBody is an hkpEntity and carries its listener lists and
// the contact-callback delay itself. The port's bodies keep their own listener types, so
// a body that Havok-side code attaches listeners to (or reports events for) gets a
// target on first use; it goes away with the body.
#pragma once

namespace sly::physics {
class Body;
} // namespace sly::physics

namespace hk {

class EntityCallbackTarget;
class ConstrainedEntity;

// The target standing for `body` (created on first use). Null for a null body.
EntityCallbackTarget* callbackTargetOf(sly::physics::Body* body);
// The target of `body` if it has one already (no creation).
EntityCallbackTarget* findCallbackTarget(const sly::physics::Body* body);
// The body a target stands for (null for a target that is not one of the port's).
sly::physics::Body* bodyOf(const EntityCallbackTarget* target);
// The constraint-side entity standing for `body` (created on first use, with its
// `body` field bound and the motion type taken from the body). Null for a null body.
// Constraints built for port bodies take their entities from here.
ConstrainedEntity* constrainedEntityOf(sly::physics::Body* body);
// Drops the target (and constraint entity) of a body that is going away.
void forgetCallbackTarget(const sly::physics::Body* body);

} // namespace hk

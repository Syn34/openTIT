// The mapping between the port's bodies and hkpMotion, for the Havok routines that work on
// motions. On the console a rigid body carries its motion; sly::physics::Body keeps the state
// itself, so a motion is made from it and the result written back.
#pragma once
#include "middleware/havok/hkMath.h"
#include "middleware/havok/hkMotion.h"

namespace sly::physics {
class Body;
} // namespace sly::physics

namespace hk {

// The motion of `body` at the end of its last step. Dynamic bodies turn like the solid sphere
// their impulses take them for (see Body::ApplyPointImpulse).
Motion motionOf(const sly::physics::Body& body);
// Puts the body where the motion's last step took it. A body that did not turn keeps its axes
// exactly as they were.
void copyPoseTo(const Motion& motion, sly::physics::Body& body);
// Hands the motion's velocities back to the body, without waking it.
void copyVelocitiesTo(const Motion& motion, sly::physics::Body& body);

// Where the motion's last step had the body at `time`.
Transform poseAt(const Motion& motion, float time);
// Ends the motion's last step at `time`: the way up to there stays the same.
void backStep(Motion& motion, float time);

} // namespace hk

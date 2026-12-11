// hkpWorld entry points that map directly onto the port's sly::physics::World.
#pragma once
#include "middleware/havok/hkMath.h"

namespace sly::physics {
class World;
} // namespace sly::physics

namespace hk {

// hkpWorld::setGravity. The port world pulls along its up axis (y) only.
void setWorldGravity(sly::physics::World* world, const Vector4& gravity);

} // namespace hk

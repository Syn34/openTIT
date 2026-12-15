// hkpWorld entry points that map directly onto the port's sly::physics::World.
#pragma once
#include "middleware/havok/hkMath.h"

namespace sly::physics {
class World;
} // namespace sly::physics

namespace hk {

// hkpWorld::setGravity. The port world pulls along its up axis (y) only.
void setWorldGravity(sly::physics::World* world, const Vector4& gravity);

// hkpWorld multithreading access checks (markForRead/unmarkForRead/markForWrite/
// unmarkForWrite). They only record access in debug builds; the release library and
// the single-threaded port world do nothing.
void markWorldForRead(const sly::physics::World* world);
void unmarkWorldForRead(const sly::physics::World* world);
void markWorldForWrite(sly::physics::World* world);
void unmarkWorldForWrite(sly::physics::World* world);

} // namespace hk

// hkpWorld adapters (see hkWorld.h).
#include "middleware/havok/hkWorld.h"

#include "sly/physics/PhysicsWorld.h"

namespace hk {

// NOTE: the x and z components are dropped; the levels only use vertical gravity.
// @func 0x0092D2A8 hkpWorld::setGravity
void setWorldGravity(sly::physics::World* world, const Vector4& gravity)
{
    world->SetGravity(gravity.y);
}

// NOTE: the four empty hkpWorld functions are assigned from their callers: the
// simulation/agent code pairs 0x0092D330 and 0x0092D334 around reads and writes, and
// the vehicle manager brackets its batched ray casts with 0x0092D338/0x0092D33C.
// The exact original names are not recoverable from the release binary.
// @func 0x0092D330 hkpWorld::markForRead
void markWorldForRead(const sly::physics::World*) {}

// @func 0x0092D334 hkpWorld::unmarkForRead
void unmarkWorldForRead(const sly::physics::World*) {}

// @func 0x0092D338 hkpWorld::markForWrite
void markWorldForWrite(sly::physics::World*) {}

// @func 0x0092D33C hkpWorld::unmarkForWrite
void unmarkWorldForWrite(sly::physics::World*) {}

} // namespace hk

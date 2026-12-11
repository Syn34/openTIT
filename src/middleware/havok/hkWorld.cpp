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

} // namespace hk

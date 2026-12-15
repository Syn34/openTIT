// hkpWorldObject adapters (see hkWorldObject.h).
#include "middleware/havok/hkWorldObject.h"

#include "sly/physics/PhysicsWorld.h"

namespace hk {

// @func 0x0093FE00 hkpWorldObject::addProperty
void addProperty(sly::physics::WorldObject& object, std::uint32_t key, std::uint64_t value)
{
    if (object.HasProperty(key))
        return;
    object.SetProperty(key, value);
}

} // namespace hk

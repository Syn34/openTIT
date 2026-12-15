// hkpWorldObject entry points that have no direct counterpart on the port's
// sly::physics::WorldObject.
#pragma once
#include <cstdint>

namespace sly::physics {
class WorldObject;
} // namespace sly::physics

namespace hk {

// hkpWorldObject::addProperty: adds `value` under `key` unless the object already has
// that key (the first value stays; the debug library asserts).
void addProperty(sly::physics::WorldObject& object, std::uint32_t key, std::uint64_t value);

} // namespace hk

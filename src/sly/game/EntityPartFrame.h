// openTIT - World frames of points on an entity (a locator, bone or child
// object named by the data, plus an offset), used by the script commands
// that spawn things from an entity (0x0049FFE0, 0x004A06E8).
#pragma once

#include "ape/math/ApeMath.h"
#include "ape/math/ApeMatrixOps.h"

#include <cstdint>

namespace ape::world { class ApeObj; struct ApeLocator; }

namespace sly {
namespace entity { class Entity; }

// The frame of `entity`'s attach point turned by `rotation` and moved by
// `offset` in that frame. The attach point is `locator` (relative to its
// bone), else bone `bone` (when not -1), else child object `object`, else
// the entity itself. A non-zero `cameraOffset` moves the result further in
// a frame facing the camera (x: sideways, y: up, z: towards the camera).
// Identity when the entity is missing or dead (0x0049FFE0).
ape::Matrix34 EntityAttachFrame(const entity::Entity* entity, const ape::world::ApeLocator* locator, int bone,
                                const ape::world::ApeObj* object, const ape::Vec3& offset,
                                const ape::Vec3& cameraOffset, const ape::Quat& rotation);

// The same with the attach point named `part`: a locator of the entity's
// object, a bone, or a child object (0 = the entity) (0x004A06E8).
ape::Matrix34 EntityPartFrame(const entity::Entity* entity, uint32_t part, const ape::Vec3& offset,
                              const ape::Vec3& cameraOffset, const ape::Quat& rotation);

} // namespace sly

// openTIT - Attaching an object to the nearest limb of a character's skeleton.
#pragma once

#include "ape/math/ApeMath.h"

#include <cstdint>

namespace sly {
namespace entity {

class Entity;

// Where an object of `radius` placed at `frame` (world space) would rest on
// the nearest limb of `entity`'s skeleton (0x00129F50). The limbs are the bone
// segments whose parent is one of the spine / arm / leg bones; each counts as
// a capsule of Entity.Character.AttachBoneRadScalar times its length. The
// object is pushed out of the nearest capsule along the line from the bone to
// the object, its y axis pointing away from the bone and its z axis kept as
// close to the frame's as that allows. On success the result is given in the
// space of the limb's parent bone: `bone`, `localPoint` and `localRotation`.
// False when the entity has no skeleton or no such limb.
bool AttachToNearestLimb(Entity& entity, const ape::Matrix34& frame, float radius, int16_t& bone,
                         ape::Vec3& localPoint, ape::Vec4& localRotation);

// A frame at `position` whose y axis is `up` (unit) and whose z axis is
// `forward` with its component along `up` removed: x = normalize(up x
// forward), z = x x up.
ape::Matrix34 FrameFromUpAndForward(const ape::Vec3& up, const ape::Vec3& forward, const ape::Vec3& position);

} // namespace entity
} // namespace sly

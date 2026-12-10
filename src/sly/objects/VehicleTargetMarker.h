// openTIT - The gun target marker of the drivable vehicles.
//
// WheeledVehicle and SimpleWheeledVehicle carry a HUD element over what their
// gun aims at. Each original class has its own copy of the update and of the
// line-of-sight test (identical code); here both share these functions.
#pragma once

#include "ape/math/ApeMath.h"

namespace sly {
namespace entity { class Entity; class EntityComponent; }
namespace hud { class HudObject; }
namespace objects {

// True when nothing but `self` and `target` (or see-through layers: 5, 6 and
// 16 and up) lies on the segment from `from` to `to`; level geometry and any
// other entity block the view.
bool TargetInSight(const ape::Vec3& from, const ape::Vec3& to, const entity::Entity* self,
                   const entity::Entity* target);

// The lock state the marker update keeps in its vehicle.
struct TargetMarkerLock {
    entity::Entity*& locked;        // the target the marker sits over, null without a lock
    ape::Matrix34& lockedFrame;     // its transform at the lock, translation = its aim point
};

// One frame of the marker: the gun's target is locked when it is a living,
// damageable target (type bit 1, flag bits 22-23, not type bit 13, not
// excluded by the current goal) and in sight from the gun's muzzle (the
// vehicle's position without a gun). Gaining the lock shows the element in
// script state 0xF7BC9E12, losing it plays 0xD66F128B and the outro. While
// locked or still shown, the element's object is placed where the aim point
// appears from the HUD camera, at depth `depth` of the HUD view.
void UpdateTargetMarker(hud::HudObject* element, entity::Entity* self, entity::Entity* target,
                        entity::EntityComponent* gun, float depth, TargetMarkerLock lock);

} // namespace objects
} // namespace sly

// openTIT - The gun target marker of the drivable vehicles.
#include "sly/objects/VehicleTargetMarker.h"
#include "ape/core/ApeString.h"

#include "agl/AglRenderTarget.h"
#include "ape/anim/ApeAnimScript.h"
#include "ape/math/ApeMatrixOps.h"
#include "ape/world/ApeObj.h"
#include "sly/components/ComponentHooks.h"
#include "sly/entity/Entity.h"
#include "sly/entity/ScriptedEntity.h"
#include "sly/game/SlyGame.h"
#include "sly/game/goals/JobManager.h"
#include "sly/game/hud/HudManager.h"
#include "sly/physics/PhysicsQuery.h"

namespace sly {
namespace objects {

namespace {

constexpr uint32_t kMarkerState_Locked = ape::NameHash("onTargetStart");
constexpr uint32_t kMarkerState_Lost = ape::NameHash("onTargetEnd");

// Collision layers a target can be seen through.
bool IsSeeThroughLayer(uint32_t layer)
{
    return layer >= 16 || layer == 5 || layer == 6;
}

// The gun's target can carry the marker.
bool IsLockableTarget(entity::Entity* target)
{
    if (!target || !target->HasTypeBit(1))
        return false;
    // Targets of type bit 3 that have a listener are excluded while the
    // tracked goal says so.
    if (target->HasTypeBit(3) && target->listener) {
        const game::JobManager* jobs = game::GetJobManager();
        if (jobs && jobs->TrackedGoalHasFlag40())
            return false;
    }
    if (((target->flags >> 22) & 3) == 0 || target->HasTypeBit(13))
        return false;
    // NOTE: entities of type bit 1 are scripted entities (slot 82).
    return static_cast<entity::ScriptedEntity*>(target)->CanBeDamaged();
}

// Where the gun looks from: the muzzle of its active weapon.
ape::Vec3 GunOrigin(entity::Entity* self, entity::EntityComponent* gun)
{
    if (!gun)
        return self->transform.translation;
    ape::Matrix34 muzzle;
    ape::Matrix34FromTranslation(muzzle, ape::Vec3{});
    // NOTE: the listing hands the vehicle's target pointer to MuzzleFrame as
    // the frame point; the active weapon's point is used here.
    components::SkinWeaponMuzzle(gun, muzzle, components::SkinActiveWeaponSlot(gun));
    return muzzle.translation;
}

} // namespace

// @func 0x00235130 TargetInSight (WheeledVehicle copy)
// @func 0x002496C0 TargetInSight (SimpleWheeledVehicle copy)
bool TargetInSight(const ape::Vec3& from, const ape::Vec3& to, const entity::Entity* self,
                   const entity::Entity* target)
{
    physics::RayHit hits[4];
    const int count = physics::CastRayAll(from, to, hits, 4);
    for (int i = 0; i < count; ++i) {
        const physics::RayHit& hit = hits[i];
        if (IsSeeThroughLayer(hit.collisionLayer))
            continue;
        if (!hit.entity)
            return false;   // level geometry
        if (hit.entity == self || hit.entity == target)
            continue;
        return false;
    }
    return true;
}

// @func 0x00235688 WheeledVehicle::UpdateTargetMarker
// @func 0x00249C18 SimpleWheeledVehicle::UpdateTargetMarker
void UpdateTargetMarker(hud::HudObject* element, entity::Entity* self, entity::Entity* target,
                        entity::EntityComponent* gun, float depth, TargetMarkerLock lock)
{
    if (!element || !element->object)
        return;
    ape::world::ApeObj* marker = element->object;

    entity::Entity* const wasLocked = lock.locked;
    lock.locked = nullptr;
    if (IsLockableTarget(target)) {
        const ape::Vec3 from = GunOrigin(self, gun);
        const ape::Vec3 aimPoint = target->GetAimPoint();
        if (TargetInSight(from, aimPoint, self, target)) {
            lock.locked = target;
            if (target->object)
                lock.lockedFrame = target->object->GetLocal();
            lock.lockedFrame.translation = target->GetAimPoint();
        }
    }

    auto* script = static_cast<ape::ApeAnimScriptInstance*>(element->animScript);
    if (lock.locked && !wasLocked) {
        static const uint8_t kNoTint[4] = {0, 0, 0, 0};   // engine colour 0x01164CA4
        element->ShowText(-1.0f, nullptr, true, false, nullptr, kNoTint);
        if (script)
            script->SetStateAndUpdate(kMarkerState_Locked);
    } else if (!lock.locked && wasLocked) {
        if (script)
            script->SetStateAndUpdate(kMarkerState_Lost);
        element->Show(false, true, false);
    }

    // Placed while locked and while the outro still shows it.
    if (!lock.locked && (element->animState >> 1) == 0)
        return;
    if (!g_game || !g_game->mainView || !g_game->hud3dView)
        return;
    // The aim point in the game camera's space, read as a point of the HUD
    // camera's world; the marker goes where the ray from the HUD camera
    // through it crosses the plane at `depth`.
    ape::Vec3 inView;
    ape::Matrix34TransformPoint(inView, lock.lockedFrame.translation, g_game->mainView->view);
    ape::Vec3 onHud;
    ape::Matrix34TransformPoint(onHud, inView, g_game->hud3dView->camera);
    const ape::Vec3& eye = g_game->hud3dView->camera.translation;
    const float t = (depth - eye.z) / (onHud.z - eye.z);
    marker->SetPosition({eye.x + t * (onHud.x - eye.x), eye.y + t * (onHud.y - eye.y),
                         eye.z + t * (onHud.z - eye.z), 0.0f});
}

} // namespace objects
} // namespace sly

// openTIT - The calls out of the actor classes (see ActorHooks.h).
#include "sly/entity/ActorHooks.h"
#include "sly/entity/ActorEntities.h"
#include "sly/components/WeaponComponent.h"
#include "sly/components/BallRoll.h"
#include "sly/components/PhysicsComponent.h"
#include "sly/components/ProjectorComponent.h"

#include "sly/entity/Character.h"
#include "sly/entity/CharacterHooks.h"
#include "sly/objects/ObjectsHooks.h"
#include "sly/physics/PhysicsWorld.h"
#include "sly/game/AppRuntime.h"
#include "sly/game/SlyGame.h"
#include "ape/anim/ApeAnimScript.h"
#include "ape/anim/ApeAnimScriptVars.h"
#include "ape/world/ApeObj.h"

#include <algorithm>

namespace sly {
namespace entity {

void InteractionStop(EntityComponent* interaction)
{
    static_cast<InteractionComponent*>(interaction)->Stop();
}

void SkinSetOwnerGroup(EntityComponent* skin, uint32_t group)
{
    if (skin)
        static_cast<components::WeaponComponent*>(skin)->ownerGroup = group;
}
void SkinSetShotCallback(EntityComponent* skin, void (*callback)(Entity* owner))
{
    if (skin)
        static_cast<components::WeaponComponent*>(skin)->shotCallback = callback;
}
void SkinSetTarget(EntityComponent* skin, Entity* target)
{
    if (skin)
        static_cast<components::WeaponComponent*>(skin)->SetTarget(target, false);
}

// The light cone is the projector component (sly/components/ProjectorComponent.h).
void LightSetHalfAngle(EntityComponent* light, float degrees)
{
    static_cast<components::ProjectorComponent*>(light)->SetConeAngle(degrees);
}
void LightSetLength(EntityComponent* light, float length)
{
    static_cast<components::ProjectorComponent*>(light)->SetLength(length);
}
void LightSetAlert(EntityComponent* light, bool alert)
{
    static_cast<components::ProjectorComponent*>(light)->SetAlert(alert);
}
bool LightContains(EntityComponent* light, Entity* entity)
{
    return static_cast<components::ProjectorComponent*>(light)->ContainsEntity(entity);
}

bool SkinLaunchDirection(EntityComponent* skin, ape::Vec3& direction)
{
    return static_cast<components::WeaponComponent*>(skin)->LaunchDirection(direction, nullptr);
}

namespace {
// @func 0x001E9C64 SafeViewCallback
// The safe's game world callback: (unused, safe) -> Safe::UpdateViewAndTilt.
void SafeViewCallback(void* unused, void* safe)
{
    (void)unused;
    if (safe)
        static_cast<Safe*>(safe)->UpdateViewAndTilt();
}
} // namespace

// List 3 runs once after the entity updates.
void GameWorldQueueSafeCallback(Entity* safe)
{
    if (g_game)
        g_game->AddCallback(3, reinterpret_cast<void*>(&SafeViewCallback), safe, safe);
}

// Phantoms of the PC physics world (hkpAabbPhantom / hkpSimpleShapePhantom
// with an hkpBoxShape on the console).
objects::TriggerVolume* CreateAabbTriggerVolume(const ape::Aabb& box)
{
    return objects::VolumeHandle(new physics::Phantom(box));
}
objects::TriggerVolume* CreateBoxTriggerVolume(const ape::Vec3& halfExtents, const ape::Matrix34& transform)
{
    return objects::VolumeHandle(new physics::Phantom(physics::Shape::MakeBox(halfExtents), transform));
}

// The script variable holds a spline instance (an object variable whose scene
// object is of the spline instance type).
void* ScriptVarSplineInstance(ape::ApeAnimScriptInstance* script, uint32_t name)
{
    if (!script)
        return nullptr;
    ape::ApeAnimScriptVar* var = script->FindVar(name);
    if (!var || var->GetType() != ape::AnimScriptVarType::Object)
        return nullptr;
    ape::world::ApeObj* object = static_cast<ape::ApeAnimScriptObjectVar*>(var)->GetSceneObject();
    return object && object->GetType() == ape::world::kObjType_SplineInstance ? object : nullptr;
}

// The ball roll component (type 0x2D) remembers the body its ball last
// touched.
void* CharacterRiddenBody(Entity* character)
{
    constexpr uint32_t kComp_BallRoll = 0x2D;
    auto* ball = static_cast<components::BallRollComponent*>(character->GetComponent(kComp_BallRoll, nullptr));
    return ball ? static_cast<void*>(ball->contactBody) : nullptr;
}

// The body the character is standing on, as recorded by the physics
// component's last support check (PhysicsComponent::CheckSupport). Inlined
// in 0x001C37C8 / 0x001C12F8 in the original.
void* CharacterSupportBody(Entity* character)
{
    if (!character)
        return nullptr;
    auto* physics = static_cast<components::PhysicsComponent*>(character->GetComponent00());
    if (!physics || !physics->hasGround)
        return nullptr;
    return physics->groundBody;
}

bool AppPlayerMotionSamples(AppPlayer& player, float window, ape::Vec3* out, int maxSamples, int& count)
{
    static ape::Vec3 samples[PadMotionHistory::kSamples * 2];
    uint32_t found = 0;
    const bool complete = player.motion.Collect(window, samples, &found);
    count = std::min(int(found), maxSamples);
    std::copy_n(samples, count, out);
    return complete;
}

} // namespace entity
} // namespace sly

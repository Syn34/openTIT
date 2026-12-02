// openTIT - Stubs for the calls out of the actor classes (see ActorHooks.h).
#include "sly/entity/ActorHooks.h"
#include "sly/components/WeaponComponent.h"
#include "sly/components/BallRoll.h"

#include "sly/entity/Character.h"
#include "sly/entity/CharacterHooks.h"
#include "sly/objects/ObjectsHooks.h"
#include "sly/physics/PhysicsWorld.h"
#include "ape/anim/ApeAnimScript.h"
#include "ape/anim/ApeAnimScriptVars.h"
#include "ape/world/ApeObj.h"

namespace sly {
namespace entity {

void InteractionStop(EntityComponent* interaction)
{
    static_cast<InteractionComponent*>(interaction)->Stop();
}

// TODO(skin component +0x4D8 / +0x500, components module)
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
// TODO(0x00296758 skin component target)
void SkinSetTarget(EntityComponent* skin, Entity* target)
{
    if (skin)
        static_cast<components::WeaponComponent*>(skin)->SetTarget(target, false);
}

// TODO(0x0028BC28 / 0x0028A590 / 0x00289DC4 / 0x0028A300 light component)
void LightSetHalfAngle(EntityComponent* light, float degrees) { (void)light; (void)degrees; }
void LightSetLength(EntityComponent* light, float length) { (void)light; (void)length; }
void LightSetAlert(EntityComponent* light, bool alert) { (void)light; (void)alert; }
bool LightContains(EntityComponent* light, Entity* entity)
{
    (void)light; (void)entity;
    return false;
}

// TODO(0x00296910 WeaponComponent launch direction)
bool SkinLaunchDirection(EntityComponent* skin, ape::Vec3& direction)
{
    (void)skin; (void)direction;
    return false;
}

// TODO(0x0046B5F8 SlyGame::QueueCallback list 3, callback 0x001E9C64)
void GameWorldQueueSafeCallback(Entity* safe) { (void)safe; }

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

// TODO(character proxy support record, inlined in 0x001C37C8)
void* CharacterSupportBody(Entity* character)
{
    (void)character;
    return nullptr;
}

// TODO(0x0046426C motion sensor history query)
bool AppPlayerMotionSamples(AppPlayer& player, float window, ape::Vec3* out, int maxSamples, int& count)
{
    (void)player; (void)window; (void)out; (void)maxSamples;
    count = 0;
    return false;
}

} // namespace entity
} // namespace sly

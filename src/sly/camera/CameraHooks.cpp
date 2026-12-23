// openTIT - What the camera code asks of other systems (see CameraHooks.h).
#include "sly/camera/CameraHooks.h"
#include "ape/core/ApeString.h"
#include "sly/game/AppRuntime.h"
#include "sly/game/SlyGame.h"
#include "ape/world/ApeInstances.h"
#include "sly/entity/Character.h"

#include "sly/entity/CharacterHooks.h"
#include "sly/entity/Entity.h"

#include "sly/camera/CameraSettings.h"
#include "sly/entity/ActorEntities.h"

#include "sly/game/GameMath.h"
#include "sly/physics/PhysicsWorld.h"
#include "sly/physics/PhysicsConstraints.h"
#include "sly/camera/CameraModes.h"
#include "sly/objects/Vehicle.h"
#include "sly/objects/WheeledVehicle.h"
#include "sly/objects/VehicleKit.h"
#include "sly/objects/VehiclePhysics.h"
#include "agl/AglDisplay.h"
#include "agl/AglPostProc.h"
#include "ape/level/ApeLevelDef.h"
#include "sly/anim/AnimController.h"
#include "sly/anim/AnimLayer.h"
#include "sly/entity/PhysicsHooks.h"
#include "sly/game/goals/Goal.h"
#include "sly/game/goals/JobManager.h"

namespace sly {
namespace camera {

const char* EntityName(entity::Entity* entity) { return entity->GetDebugName(); }
ape::Vec3 EntityFocusPoint(entity::Entity* entity) { return entity->GetLocatorPosition(nullptr); }
void EntitySetWorldTransform(entity::Entity* entity, const ape::Matrix34& transform) { entity->SetTransform(transform); }
ape::Vec3 SpotlightCameraOffset(entity::Entity* spotlight)
{
    return static_cast<entity::SearchlightActor*>(spotlight)->CameraOffset();
}
ape::Vec4 SpotlightCameraRotation(entity::Entity* spotlight)
{
    return static_cast<entity::SearchlightActor*>(spotlight)->Field150();
}
bool IsCharacterEntity(const entity::Entity* entity) { return (entity->typeBits[0] & (1u << 3)) != 0; }
// The entity's copy of the definition's registry word (+0xC8) carries the
// vehicle bit.
bool IsVehicleEntity(const entity::Entity* entity)
{
    return (entity->typeBits[2] & objects::VehicleDef::kTypeBit) != 0;
}

static const objects::VehicleDef* VehicleDefOf(entity::Entity* vehicle)
{
    return static_cast<const objects::VehicleDef*>(vehicle->def);
}
bool Component03Flag31(entity::Entity* entity)
{
    entity::EntityComponent* combat = entity::EntityComponent03(entity);
    return combat && entity::Component03Busy(combat);
}
const CameraSettings* CharacterCameraSettings(entity::Entity* character)
{
    return &static_cast<const entity::CharacterDef*>(character->def)->cameraBlock.settings;
}
const CameraSettings* VehicleCameraSettings(entity::Entity* vehicle)
{
    return &VehicleDefOf(vehicle)->camera.follow;
}
const OrthoCameraDesc* VehicleOrthoCamera(entity::Entity* vehicle)
{
    return &VehicleDefOf(vehicle)->camera.ortho;
}

float CameraInstanceFov(ape::world::ApeObj* camera) { return static_cast<ape::world::ApeCameraInstance*>(camera)->m_fov; }

void QueueEntityTransformCallback(entity::Entity* entity)
{
    entity::GameWorldQueueCallback(0, &entity::QueuedUpdateTransform, entity, entity);
}

void DeleteAnimController(void* controller) { delete static_cast<anim::AnimController*>(controller); }
void AnimControllerUpdate(void* controller, float dt) { static_cast<anim::AnimController*>(controller)->UpdateLayers(dt); }
void AnimControllerStopAll(void* controller) { static_cast<anim::AnimController*>(controller)->RemoveClipControls(nullptr); }
void AnimPrepareClip(void* controller, uint32_t clip) { static_cast<anim::AnimController*>(controller)->SetSkeleton(clip, true, true); }
void AnimStartClip(float blend, void* controller, void* clip, bool loop)
{
    static_cast<anim::AnimController*>(controller)->Play(static_cast<anim::HkaAnimationBinding*>(clip), 1.0f, blend, 0.0f, loop, 0, 0, 0);
}
void AnimCrossfadeClip(float blend, void* playing, void* clip, bool loop)
{
    static_cast<anim::AnimLayer*>(playing)->Play(static_cast<anim::HkaAnimationBinding*>(clip), 1.0f, blend, 0.0f, loop, 0, 0);
}
bool AnimReachedEnd(void* playing) { return static_cast<anim::AnimLayer*>(playing)->IsDone(false); }

void ResetObjectPivot(ape::world::ApeObj* object)
{
    if (object->m_pivot == &ape::world::kWorldIdentity)
        return;
    // The pivot belongs to the object's animation controller.
    *const_cast<ape::Matrix34*>(object->m_pivot) = ape::world::kWorldIdentity;
    object->MarkDirty();
}

// The chase camera block of the definition. Its layout matches the struct
// the camera reads (objects::VehicleChaseCameraDesc mirrors it field by field).
static_assert(sizeof(objects::VehicleChaseCameraDesc) == sizeof(VehicleCameraDesc),
              "vehicle chase camera layouts differ");
const VehicleCameraDesc* VehicleCameraData(entity::Entity* vehicle)
{
    return reinterpret_cast<const VehicleCameraDesc*>(&VehicleDefOf(vehicle)->camera.chase);
}

// Havok entities and phantoms are objects of the PC physics world.
static physics::WorldObject* AsObject(void* object) { return static_cast<physics::WorldObject*>(object); }
static void RemoveFromWorld(physics::WorldObject* object)
{
    if (object && object->GetWorld())
        object->GetWorld()->Remove(object);
}

void* CreateSpherePhantom(float radius, uint32_t filterInfo)
{
    auto* phantom = new physics::Phantom(physics::Shape::MakeSphere(radius), physics::IdentityFrame());
    phantom->SetFilterInfo(filterInfo);
    physics::EnsureWorld().Add(phantom);
    return phantom;
}
void DestroyPhantom(void* phantom)
{
    if (physics::WorldObject* object = AsObject(phantom)) {
        RemoveFromWorld(object);
        object->RemoveReference();
    }
}
void DestroyHavokEntity(void* entity)
{
    if (physics::WorldObject* object = AsObject(entity)) {
        RemoveFromWorld(object);
        object->RemoveReference();
    }
}
void AddHavokEntityToWorld(void* entity)
{
    physics::WorldObject* object = AsObject(entity);
    if (!object || object->InWorld())
        return;
    physics::EnsureWorld().Add(object);
    if (physics::Body* body = object->AsBody())
        body->Activate();
}
void StopHavokEntity(void* entity)
{
    if (physics::WorldObject* object = AsObject(entity))
        if (physics::Body* body = object->AsBody())
            body->SetLinearVelocity({0.0f, 0.0f, 0.0f, 0.0f});
}
void* CreateCameraCollisionBody(float radius, uint32_t filterInfo, const ape::Vec3& position)
{
    physics::BodyInfo info;
    info.shape = physics::Shape::MakeSphere(radius);
    info.transform.translation = position;
    info.motionType = physics::MotionType::Dynamic;
    info.mass = 1.0f;
    info.friction = 1e-05f;
    info.restitution = 0.0f;
    info.filterInfo = filterInfo;
    auto* body = new physics::Body(info);
    physics::EnsureWorld().Add(body);
    body->SetLinearVelocity({0.0f, 0.0f, 0.0f, 0.0f});
    return body;
}
ape::Vec3 HavokEntityPosition(void* entity)
{
    physics::Body* body = entity ? AsObject(entity)->AsBody() : nullptr;
    return body ? body->Position() : ape::Vec3{0.0f, 0.0f, 0.0f, 0.0f};
}
void SetHavokEntityPosition(void* entity, const ape::Vec3& position)
{
    physics::Body* body = entity ? AsObject(entity)->AsBody() : nullptr;
    if (!body)
        return;
    ape::Matrix34 transform = body->Transform();
    transform.translation = {position.x, position.y, position.z, 0.0f};
    body->SetTransform(transform);
    body->Activate();
}
void SetHavokEntityVelocity(void* entity, const ape::Vec3& velocity)
{
    if (physics::Body* body = entity ? AsObject(entity)->AsBody() : nullptr)
        body->SetLinearVelocity(velocity);
}
uint32_t VehicleCameraCollisionGroup(entity::Entity* vehicle)
{
    if (!vehicle || !(vehicle->typeBits[2] & objects::WheeledVehicleDef::kTypeBit))
        return 0;
    const auto* wheeled = static_cast<const objects::WheeledVehicle*>(vehicle);
    if (!wheeled->vehicle)
        return 0;
    if (wheeled->vehicle->chassis)
        return objects::BodyCollisionGroup(wheeled->vehicle->chassis);
    return physics::EnsureWorld().NewCollisionGroup();
}
void RemoveHavokEntityFromWorld(void* entity) { RemoveFromWorld(AsObject(entity)); }
void HavokRemoveReference(void* object)
{
    if (object)
        AsObject(object)->RemoveReference();
}
bool EntityCollisionFilter(entity::Entity* entity, uint32_t& filter)
{
    constexpr uint32_t kType_VehicleBodies = (1u << 11) | (1u << 13);   // NOTE: the two vehicle kinds with a body
    if (!IsCharacterEntity(entity) && !(entity->typeBits[2] & kType_VehicleBodies))
        return false;
    void* body = entity->GetRigidBody();
    if (!body)
        return false;
    filter = entity::RigidBodyFilterInfo(body);
    return true;
}
void SetEntityCollisionFilter(void* entity, uint32_t filter)
{
    if (entity)
        AsObject(entity)->SetFilterInfo(filter);
}
void SetPhantomCollisionFilter(void* phantom, uint32_t filter)
{
    if (phantom)
        AsObject(phantom)->SetFilterInfo(filter);
}
uint32_t CharacterCollisionGroup(entity::Entity* entity)
{
    void* body = entity->GetRigidBody();
    return body ? entity::RigidBodyFilterInfo(body) >> 16 : 0;
}
void* CreateProbeLink(void* bodyA, void* bodyB, const ape::Vec3& from, const ape::Vec3& to)
{
    physics::Body* a = bodyA ? AsObject(bodyA)->AsBody() : nullptr;
    physics::Body* b = bodyB ? AsObject(bodyB)->AsBody() : nullptr;
    return physics::CreateSegmentLink(a, b, from, to);
}
void SetProbeLinkSegment(void* link, const ape::Vec3& from, const ape::Vec3& to)
{
    if (link)
        physics::SetLinkSegment(*static_cast<physics::DataConstraint*>(link), from, to);
}
void ReleaseProbeLink(void* link)
{
    if (!link)
        return;
    auto* constraint = static_cast<physics::DataConstraint*>(link);
    if (physics::World* world = constraint->GetWorld())
        world->RemoveConstraint(constraint);
    constraint->RemoveReference();
}

void SetDofEffectParams(agl::AglPostProcEffect* effect, float focus, float range, float blend, uint8_t iterations)
{
    auto* dof = static_cast<agl::AglDofBase*>(effect);
    dof->focusDistance = focus;
    dof->focusRange = range;
    dof->intensity = blend;
    dof->quality = iterations;
}
void SetFilterEffectParams(agl::AglPostProcEffect* effect, float blend, const uint8_t color[4])
{
    auto* filter = static_cast<agl::AglDesaturationBase*>(effect);
    filter->amount = blend;
    for (int i = 0; i < 3; ++i)
        filter->color[i] = float(color[i]);
}
bool LevelForcesDof() { return g_game && g_game->levelDef && g_game->levelDef->dofEnable; }
bool WorldForcesDof() { return g_game && g_game->dof.active; }
float ScreenWidth() { return float(agl::GetDisplaySettings().width); }
float ScreenHeight() { return float(agl::GetDisplaySettings().height); }
// Nothing on the console sets a safe area either.
float SafeAreaWidth() { return -1.0f; }
float SafeAreaHeight() { return -1.0f; }
bool IsDisplay4x3() { return IsSdHudLayout(); }

agl::AglRenderTarget* MainRenderTarget() { return g_game ? g_game->mainView : nullptr; }
void* PlayerPad(entity::Entity* entity)
{
    if (!entity || !g_game)
        return nullptr;
    const int8_t slot = int8_t(entity->flags >> 24);
    if (slot < 0 || slot >= int8_t(SlyGame::kMaxPlayers))
        return nullptr;
    return &g_game->Player(slot).Pad();
}
bool CameraStickControlsTarget(entity::Entity* entity)
{
    if (!entity || !(entity->classBits & 1u))
        return false;
    // A character while its controls are on (a cutscene or a menu turns them
    // off); any other target needs its own type bit (vehicles and the like).
    if (entity->typeBits[0] & 0x8u) {
        const auto* controller = static_cast<const entity::Character*>(entity)->controller;
        if (controller && controller->enabled)
            return true;
    }
    return (entity->typeBits[2] & 0x400u) != 0;
}
float PadAxis(void* pad, int axis)
{
    return pad ? static_cast<const AppPlayer*>(pad)->GetAnalog(uint32_t(axis)) : 0.0f;
}
bool PadButtonPressed(void* pad, uint32_t mask)
{
    if (!pad)
        return false;
    const auto* player = static_cast<const AppPlayer*>(pad);
    return (player->inputFlags & player->inputMask & mask) != 0;
}

bool IsGameTimeFrozen() { return entity::IsGameTimeFrozen(); }
bool IsShooterSplineForcedToEnd()
{
    constexpr uint32_t kGoal_ShooterOver = ape::NameHash("WinAlterEgo");
    const game::JobManager* jobs = game::GetJobManager();
    return jobs && jobs->trackedGoal && jobs->trackedGoal->nameHash == kGoal_ShooterOver;
}

// NOTE: the console call also passes a segment count (8) and a second
// colour; the engine's spline debug drawing is compiled out.
void DebugDrawSpline(ape::world::ApeObj* spline, const uint8_t color[4])
{
    if (spline)
        static_cast<ape::world::ApeSplineInstance*>(spline)->DebugDraw(nullptr, color);
}

// The game's damped approach (sly/game/GameMath.h, 0x004A8778).
float DampedApproach(float value, float target, float dt, const float damping[3], float* velocity)
{
    const ApproachProfile profile{damping[0], damping[1], damping[2]};
    return ApproachWithProfile(value, target, dt, profile, velocity);
}
ape::world::ApeSplineInstance* CharacterAttachedSpline(entity::Entity* character, float* t)
{
    // NOTE: the console calls Character::AttachedSpline on any entity it is given.
    if (!character || !character->HasTypeBit(3))
        return nullptr;
    return static_cast<entity::Character*>(character)->AttachedSpline(t, nullptr, nullptr);
}

} // namespace camera
} // namespace sly

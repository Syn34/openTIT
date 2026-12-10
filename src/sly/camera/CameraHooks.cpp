// openTIT - Stubs for the calls the camera code makes into unported systems.
#include "sly/camera/CameraHooks.h"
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

namespace sly {
namespace camera {

// Entity virtual slot 19; forward once Entity declares it.
const char* EntityName(entity::Entity* entity) { (void)entity; return "<none>"; }
// Entity virtual slot 39; forward once Entity declares it.
ape::Vec3 EntityFocusPoint(entity::Entity* entity) { (void)entity; return {}; }
void EntitySetWorldTransform(entity::Entity* entity, const ape::Matrix34& transform) { (void)entity; (void)transform; }
ape::Vec3 SpotlightCameraOffset(entity::Entity* spotlight)
{
    return static_cast<entity::SearchlightActor*>(spotlight)->CameraOffset();
}
ape::Vec4 SpotlightCameraRotation(entity::Entity* spotlight)
{
    return static_cast<entity::SearchlightActor*>(spotlight)->Field150();
}
bool IsCharacterEntity(const entity::Entity* entity) { (void)entity; return false; }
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
bool Component03Flag31(entity::Entity* entity) { (void)entity; return false; }
const CameraSettings* CharacterCameraSettings(entity::Entity* character) { (void)character; return nullptr; }
const CameraSettings* VehicleCameraSettings(entity::Entity* vehicle)
{
    return &VehicleDefOf(vehicle)->camera.follow;
}
const OrthoCameraDesc* VehicleOrthoCamera(entity::Entity* vehicle)
{
    return &VehicleDefOf(vehicle)->camera.ortho;
}

float CameraInstanceFov(ape::world::ApeObj* camera) { (void)camera; return 0.0f; }

void QueueEntityTransformCallback(entity::Entity* entity)
{
    entity::GameWorldQueueCallback(0, &entity::QueuedUpdateTransform, entity, entity);
}

void DeleteAnimController(void* controller) { (void)controller; }
void AnimControllerUpdate(void* controller, float dt) { (void)controller; (void)dt; }
void AnimControllerStopAll(void* controller) { (void)controller; }
void AnimPrepareClip(void* controller, uint32_t clip) { (void)controller; (void)clip; }
void AnimStartClip(float blend, void* controller, void* clip, bool loop) { (void)blend; (void)controller; (void)clip; (void)loop; }
void AnimCrossfadeClip(float blend, void* playing, void* clip, bool loop) { (void)blend; (void)playing; (void)clip; (void)loop; }
bool AnimReachedEnd(void* playing) { (void)playing; return false; }

void ResetObjectPivot(ape::world::ApeObj* object) { (void)object; }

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
bool EntityCollisionFilter(entity::Entity* entity, uint32_t& filter) { (void)entity; (void)filter; return false; }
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
uint32_t CharacterCollisionGroup(entity::Entity* entity) { (void)entity; return 0; }
void* CreateProbeLink(void* bodyA, const ape::Vec3& pivotA, void* bodyB, const ape::Vec3& pivotB)
{
    physics::Body* a = bodyA ? AsObject(bodyA)->AsBody() : nullptr;
    physics::Body* b = bodyB ? AsObject(bodyB)->AsBody() : nullptr;
    return physics::CreateBallSocketLink(a, pivotA, b, pivotB);
}
void SetProbeLinkPivots(void* link, const ape::Vec3& pivotA, const ape::Vec3& pivotB)
{
    if (link)
        static_cast<physics::BallSocketConstraint*>(link)->SetPivots(pivotA, pivotB);
}
void ReleaseProbeLink(void* link)
{
    if (!link)
        return;
    auto* constraint = static_cast<physics::BallSocketConstraint*>(link);
    if (physics::World* world = constraint->GetWorld())
        world->RemoveConstraint(constraint);
    constraint->RemoveReference();
}

void SetDofEffectParams(agl::AglPostProcEffect* effect, float focus, float range, float blend, uint8_t iterations)
{
    (void)effect; (void)focus; (void)range; (void)blend; (void)iterations;
}
void SetFilterEffectParams(agl::AglPostProcEffect* effect, float blend, const uint8_t color[4])
{
    (void)effect; (void)blend; (void)color;
}
bool BinocucomForcesDof() { return false; }
bool WorldForcesDof() { return false; }
float ScreenWidth() { return 1280.0f; }
float ScreenHeight() { return 720.0f; }
float SafeAreaWidth() { return -1.0f; }
float SafeAreaHeight() { return -1.0f; }
bool IsDisplay4x3() { return false; }

agl::AglRenderTarget* MainRenderTarget() { return nullptr; }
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

bool IsGameTimeFrozen() { return false; }
bool IsShooterSplineForcedToEnd() { return false; }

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

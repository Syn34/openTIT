// openTIT - Level AI hooks: TODO stubs returning "nothing there".
#include "sly/levels/ai/AIHooks.h"
#include "middleware/navpower/NavLocked.h"
#include "middleware/navpower/NavRound23.h"
#include "sly/game/AppRuntime.h"
#include "sly/entity/Character.h"
#include "sly/levels/ai/AIProxyPoints.h"
#include "sly/levels/ai/AITuning.h"
#include "sly/game/WorldInterface.h"

#include "sly/game/hud/HudManager.h"

#include "sly/entity/Entity.h"
#include "sly/entity/ScriptedEntity.h"
#include "ape/world/ApeInstances.h"
#include "sly/game/GameMessages.h"
#include "sly/game/goals/JobManager.h"
#include "sly/knowledge/Knowledge.h"
#include "sly/levels/ai/AIController.h"
#include "ape/anim/ApeAnimClip.h"
#include "sly/physics/PhysicsWorld.h"
#include "sly/entity/PhysicsHooks.h"
#include "sly/entity/PropEntities.h"
#include "sly/objects/Vehicle.h"
#include "sly/components/AnimComponent.h"
#include "sly/components/Components.h"
#include "sly/components/PhysicsComponent.h"
#include "sly/anim/AnimController.h"
#include "sly/camera/CameraMode.h"
#include "sly/entity/GameCamera.h"
#include "sly/game/SlyGame.h"
#include "sly/game/GameEvent.h"
#include "sly/game/SpawnManager.h"

namespace sly {
namespace levels {
namespace ai {

const char* PropString(const PropertyBlock*, AIProp) { return nullptr; }
uint32_t PropHash(const PropertyBlock*, AIProp) { return 0; }
bool PropBool(const PropertyBlock*, AIProp) { return false; }
float PropFloat(const PropertyBlock*, AIProp) { return 0.0f; }
ape::Vec3 PropVec3(const PropertyBlock*, AIProp) { return {0.0f, 0.0f, 0.0f, 0.0f}; }

const PropertyBlock* FindSettingObject(uint32_t) { return nullptr; }
ape::world::ApeSplineInstance* FindLevelSplineInstance(uint32_t nameHash)
{
    return static_cast<ape::world::ApeSplineInstance*>(
        ape::world::FindObject(nameHash, ape::world::kObjType_SplineInstance));
}
void EntitySetMoveHeading(Entity*, float, float) {}
bool CharacterSpawnerSettings(const Entity*, uint32_t[3], const PropertyBlock*[3]) { return false; }

bool SpawnerAltObjectBounds(const Entity*, ape::Vec3&, ape::Vec3&) { return false; }
bool SpawnerIsSpawnField(const Entity*) { return false; }
bool HasSpawner(const Entity* entity) { return entity && entity->field_DC; }
SpawnerRef* EntitySpawner(const Entity*) { return nullptr; }
int SpawnerLiveCount(const SpawnerRef*) { return 0; }
Entity* SpawnerLive(const SpawnerRef*, int) { return nullptr; }
void SpawnerSwapLive(SpawnerRef*, int, int) {}
RaceTracker* SpawnerRaceTracker(const SpawnerRef*) { return nullptr; }
void SpawnerSetRaceTracker(SpawnerRef*, RaceTracker*) {}
bool SpawnerArea(const SpawnerRef*, ape::Vec3&, float&) { return false; }
ape::world::ApeSplineInstance* NextLevelSplineInstance(ape::world::ApeSplineInstance*) { return nullptr; }
// @func 0x003DD238 RacerCollisionGroup
// Made on first use from the physics world's collision group counter.
uint32_t RacerCollisionGroup()
{
    static uint32_t s_group = 0;
    if (!s_group)
        s_group = entity::PhysicsWorldNewCollisionGroup();
    return s_group;
}
void AddToListenerGroup(Entity* entity, uint32_t group, bool isEntity)
{
    RegisterListener(entity, group, isEntity);
}

Entity* MessageSender(const entity::EntityMessage& msg) { return msg.sender; }

void EntityTick(Entity*, float) {}
void EntitySetTransform(Entity* entity, const ape::Matrix34& transform)
{
    if (entity)
        entity->transform = transform;
}
void EntitySetEngaged(Entity* entity, bool engaged) { entity->SetBusyFlag(engaged); }
void EntityResetAnimMode(Entity*) {}
ape::Matrix34 EntityBoneTransform(Entity* entity, uint32_t boneHash)
{
    return entity ? entity->BoneTransformByName(boneHash, true, true) : ape::Matrix34{};
}
void EntityRootMotion(Entity* entity, float dt, ape::Matrix34& delta) { entity->RootMotionDelta(delta, false, 0, dt); }
void* EntityRigidBody(Entity*) { return nullptr; }
void* FindSpawnerByName(uint32_t nameHash)
{
    return g_spawnManager ? g_spawnManager->FindSpawner(nameHash) : nullptr;
}
bool CrittersMayNotCharge() { return false; }
ape::world::ApeObj* SpawnerAltObject(const Entity*) { return nullptr; }
ape::Vec3 SpawnerSpawnPosition(const Entity*) { return {0.0f, 0.0f, 0.0f, 0.0f}; }
ape::Vec3 SpawnerSpawnForward(const Entity*) { return {0.0f, 0.0f, 1.0f, 0.0f}; }
void PostEntityKilledEvent(Entity*, Entity*, uint32_t) {}
ape::Vec3 EntityObjectScale(const Entity*) { return {1.0f, 1.0f, 1.0f, 0.0f}; }
// The console collects up to eight hits (hkpWorld::castRay 0x0092E510,
// sorted by 0x00887E28) and takes the nearest static one.
bool PhysicsRayCastStatic(const ape::Vec3& from, const ape::Vec3& to, float& fraction)
{
    fraction = 1.0f;
    physics::World* world = physics::CurrentWorld();
    if (!world)
        return false;
    physics::RayResult hits[8];
    const int count = world->CastRayAll(from, to, 0, hits, 8);
    for (int i = 0; i < count; ++i) {
        physics::Body* body = hits[i].object->AsBody();
        if (body && !body->IsDynamic()) {
            fraction = hits[i].fraction;
            return true;
        }
    }
    return false;
}
// NOTE: the console only ever engages; letting go just clears the flag.
void AnimControllerSetEngaged(Entity* entity, bool engaged)
{
    auto* controller = static_cast<anim::AnimController*>(entity->animController);
    if (!controller)
        return;
    if (engaged) {
        controller->flags |= anim::AnimController::kFlag_AlwaysAnimate;
        controller->flags &= ~anim::AnimController::kFlag_DistanceLod;
    } else {
        controller->flags &= ~anim::AnimController::kFlag_AlwaysAnimate;
    }
}
// TODO(the global record table 0x011950A0 is not ported)
void EnemyMarkComponent14Record(Entity*, EntityComponent*) {}
void CharacterClearAIHold(Entity* character)
{
    if (character)
        character->classBits &= ~uint64_t(0x4000);
}

bool BodyIsEnabled(EntityComponent* body)
{
    return body && static_cast<components::PhysicsComponent*>(body)->IsBodyEnabled();
}
void BodySetEnabled(EntityComponent* body, bool enabled)
{
    if (body)
        static_cast<components::PhysicsComponent*>(body)->SetBodyEnabled(enabled);
}
void BodySync(EntityComponent*) {}
ape::Vec3 BodyPosition(EntityComponent*) { return {}; }
ape::Matrix34 BodyRotation(EntityComponent*) { return {}; }
int BodyMotionType(EntityComponent*) { return 0; }
void BodyRequestVelocity(EntityComponent*, const ape::Vec3&) {}
void BodyRequestStop(EntityComponent*) {}
void BodyRequestHold(EntityComponent*) {}
ape::Vec3 BodyGroundNormal(EntityComponent*) { return {0.0f, 1.0f, 0.0f, 0.0f}; }
float BodyHeightAboveGround(EntityComponent* body)
{
    return body ? static_cast<components::PhysicsComponent*>(body)->HeightAboveGround() : 0.0f;
}
void SendGameEvent(Entity* sender, Entity* receiver, uint32_t event, uint32_t data, bool immediate)
{
    PostGameMessage(sender, receiver, event, data, immediate);
}
void BroadcastInRange(Entity* sender, float range, uint32_t group, uint32_t event, uint32_t argument)
{
    PostToListenersInRange(range, sender, group, event, argument);
}

void EntitySetScriptState(Entity*, uint32_t) {}
bool EntityHoldsAttention(const Entity*) { return false; }
bool RacerHasVehicle(const Entity* racer)
{
    return racer && racer->HasTypeBit(9) && static_cast<const entity::TargetableB*>(racer)->turretModel != 0;
}
void CharacterSetEventListener(EntityComponent*, AIController*) {}
bool AttackerComponentFlag(Entity*, bool* hasComponent)
{
    if (hasComponent)
        *hasComponent = false;
    return false;
}
void EntityDamage(Entity*, float, Entity*, int) {}
// Event kind 1 from the entity with the definition name as its group and
// the argument as its object (0x00464ED4), recorded for every player
// (0x00482D14).
void PostTowerDownEvent(Entity* entity, uint32_t defName, uint32_t argument)
{
    if (!g_game)
        return;
    GameEvent event{};
    InitEvent01(event, AsWorldObject(entity), defName, argument, 0, 0, 0);
    g_game->RecordEvent(0xFFFFFFFFu, event);
}
uint32_t EntityMoveName(Entity*) { return 0; }
void Component24Reset(EntityComponent*) {}
void BodyClearRequestBit31(EntityComponent*) {}
void BodySetRequestFlags(EntityComponent*, uint32_t) {}
void Component12Release(EntityComponent* component, bool fromDeathState)
{
    static_cast<components::InventoryComponent*>(component)->DropRemaining(fromDeathState);
}
bool PatrolInteractionsBlocked() { return false; }
ape::Vec3 BodyGravity(EntityComponent*) { return {0.0f, -9.81f, 0.0f, 0.0f}; }
ape::Vec3 BodyVelocity(EntityComponent*) { return {0.0f, 0.0f, 0.0f, 0.0f}; }
void BodySetVelocity(EntityComponent*, const ape::Vec3&, float) {}
void CharacterMarkAIJump(Entity*) {}

void VehicleSetEnabled(Entity* vehicle, bool enabled)
{
    if (vehicle && vehicle->HasTypeBit(74))
        static_cast<objects::VehicleEntity*>(vehicle)->SetEnabled(enabled);
}

// The "character component" of the AI is the entity's <Anim> component
// (type 2, entity slot 15).
namespace {
components::AnimComponent* AnimOf(EntityComponent* character)
{
    return static_cast<components::AnimComponent*>(character);
}
} // namespace

bool CharacterPlayClip(EntityComponent* character, uint32_t clipHash)
{
    return character && AnimOf(character)->PlayAnim(1.0f, 0.25f, 0.0f, 0.0f, clipHash, 0, false, -1);
}
bool CharacterPlayClipNoBlend(EntityComponent* character, uint32_t clipHash)
{
    return character && AnimOf(character)->PlayAnim(1.0f, 0.0f, 0.0f, 0.0f, clipHash, 0, false, -1);
}
void CharacterStopClip(EntityComponent* character)
{
    if (character)
        AnimOf(character)->StopLayer(0);
}
void CharacterResetClipLoops(EntityComponent* character)
{
    if (character)
        AnimOf(character)->ResetLoops(0);
}
bool CharacterClipFinished(EntityComponent* character)
{
    return character && AnimOf(character)->IsDone(0, true);
}
float CharacterClipProgress(EntityComponent* character)
{
    return character ? AnimOf(character)->Progress(0) : 0.0f;
}
float CharacterLayerSpeed(EntityComponent* character, uint32_t layer)
{
    return character ? AnimOf(character)->LayerSpeed(layer) : 1.0f;
}
void CharacterSetLayerSpeed(EntityComponent* character, uint32_t layer, float speed)
{
    if (character)
        AnimOf(character)->SetLayerSpeed(speed, layer);
}
bool CharacterHasClip(EntityComponent* character, uint32_t clipHash)
{
    return character && AnimOf(character)->HasClip(clipHash);
}
float CharacterHealth(const Entity* character)
{
    // Characters are scripted entities (type bit 1): health at +0x15C.
    if (character && character->HasTypeBit(1))
        return static_cast<const entity::ScriptedEntity*>(character)->health;
    return 0.0f;
}
bool CharacterIsDead(Entity* character)
{
    return character && character->HasTypeBit(1) && static_cast<entity::ScriptedEntity*>(character)->IsDead();
}
void Component12Reset(EntityComponent*, bool) {}
void EntityClearAnimLookTarget(Entity*) {}

void NavLinkEdges(void* navLink, ape::Vec3 startEdge[2], ape::Vec3 endEdge[2])
{
    // The jump link stores its NavPower link handle (reference block); 0x0062DB80 reads it.
    navpower::refs::RefPtr handle{static_cast<navpower::refs::RefBlock*>(navLink)};
    navpower::small::Vec3 entry[2]{}, exit[2]{};
    navpower::api::GetLinkEdges(handle, entry, exit);
    for (int i = 0; i < 2; ++i) {
        startEdge[i] = ape::Vec3{};
        startEdge[i].x = entry[i].x; startEdge[i].y = entry[i].y; startEdge[i].z = entry[i].z;
        endEdge[i] = ape::Vec3{};
        endEdge[i].x = exit[i].x; endEdge[i].y = exit[i].y; endEdge[i].z = exit[i].z;
    }
}
bool NavPointIsValid(void* point) { return point != nullptr; }
void NavPointRelease(void*) {}
void* NavCreatePoint(const ape::Vec3&, const NavQuery&) { return nullptr; }
bool NavPathToPlayerExists(void*, const NavQuery&) { return true; }
bool NavPointGroundPosition(void*, ape::Vec3&) { return false; }
bool NavPointMoveToward(void*, const ape::Vec3&, const NavQuery&, ape::Vec3&) { return false; }
void NavAgentDestroy(NavAgent*) {}
NavAgent* NavAgentCreate(const NavAgentDesc&, ape::Vec3&) { return nullptr; }
void NavAgentRequestGoal(NavAgent*, const ape::Vec3&) {}
ape::Vec3 NavAgentGoal(NavAgent*) { return {}; }
void NavAgentSetPosition(NavAgent*, const ape::Vec3&) {}
void* NavAgentCurrentPoint(NavAgent*) { return nullptr; }
void NavAgentPathStep(NavAgent*, float, NavPathStep&) {}
ape::Vec3 NavAgentNextPoint(NavAgent*) { return {}; }
// NOTE: the agent handle is treated as the NavPower navigator (0x006C19C4).
float NavAgentPathLength(NavAgent* agent)
{
    if (!agent) return 0.0f;
    return navpower::r23::NavigatorCalculatePathDistanceToGoal(
        reinterpret_cast<navpower::r23::NavigatorGoal*>(agent));
}
// @func 0x00734CB8 ProxyPointTransform
ape::Matrix34 ProxyPointTransform(const AIProxyPoint* point)
{
    return point ? InstanceTransform(point->object) : ape::Matrix34{};
}

void KnowledgeLevelStart() { knowledge::KnowledgeLevelStart(); }
void KnowledgeLevelEnd() { knowledge::KnowledgeLevelEnd(); }
void KnowledgeReset() { knowledge::KnowledgeReset(); }
void AIObjectPoolLevelStart()
{
    if (ape::anim::AnimClipManager* clips = AIAnimClips())
        clips->ReleaseAllSlots();
}
void AIObjectPoolLevelEnd()
{
    if (ape::anim::AnimClipManager* clips = AIAnimClips())
        clips->OnLevelReset();
}
void AIObjectPoolReset()
{
    if (ape::anim::AnimClipManager* clips = AIAnimClips())
        clips->Clear();
}
void ReleaseCameraMode(AICameraMode* mode)
{
    if (!mode)
        return;
    if (g_game && g_game->camera)
        g_game->camera->RemoveMode(1.0f, mode);
    delete mode;
}
// TODO(Character +0x2C6): the ability states are opaque here.
// Byte +0x2C6 is the state of ability 0x36; bit 6 blocks it.
void CharacterClearFlag2C6Bit6(Entity* character)
{
    if (character)
        static_cast<entity::Character*>(character)->abilities.state[0x36] &= uint8_t(~entity::kAbility_Blocked);
}
void GameWorldSetBossFlag(bool) {}
void HudSetContext(Entity* entity, const char* name) { hud::SetContextByString(entity, name); }
void HudSetContext(Entity* entity, uint32_t nameHash) { hud::SetContext(entity, nameHash); }
bool HudObjectPausesAI(const hud::HudObject* element)
{
    return element && element->object && hud::ObjectVisible(element->object);
}

ape::ApeRefCounted* EntityScriptObject(const Entity*) { return nullptr; }
void ReleaseAnimScript(ape::ApeAnimScriptInstance*) {}

// Buttons the first local player pressed this frame.
uint32_t Pad0ButtonsDown() { return FirstAppPlayer().ButtonsPressed(); }
bool RenderZoomActive() { return false; }
float RenderZoom() { return 1.0f; }
// The value of the "Cheat.Undetectable" tuning switch (its object is at
// 0x00F9BBE0).
bool AITargetingSuppressed() { return g_cheatUndetectable.Get(); }
void GameStateNotify()
{
    if (game::JobManager* manager = game::GetJobManager())
        manager->FlushPendingRequest();
}
void PostScriptMessage(Entity*, uint32_t, uint32_t, uint32_t) {}
uint32_t ProxyPointMessageKey() { return 0; }
uint32_t WorldObjectKeyOf(const WorldObject*) { return 0; }
WorldObject* WorldObjectFirstChild(const WorldObject*) { return nullptr; }
WorldObject* WorldObjectNextSibling(const WorldObject*) { return nullptr; }
AIProxyPoint* ProxyPointOf(const WorldObject*) { return nullptr; }
int ProxyPointIndexFromSpawner(const Entity*) { return -1; }
void EntityApplyRenderZoom(Entity* entity, float zoom)
{
    ape::world::ApeObj* object = entity->object;
    if (!object || object->GetType() != ape::world::kObjType_GeomInstance)
        return;
    const float distance = static_cast<ape::world::ApeRenderObj*>(object)->m_drawDistSq / (zoom * zoom);
    if (entity->field_D0 != 0.0f && distance > entity->field_D0)
        entity->field_D0 = distance;
}
float LevelFloorDepth() { return 0.0f; }

} // namespace ai
} // namespace levels
} // namespace sly

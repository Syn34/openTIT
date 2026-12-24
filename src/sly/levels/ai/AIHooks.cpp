// openTIT - The systems the level AI works with (see AIHooks.h).
#include "sly/levels/ai/AIHooks.h"
#include "ape/core/ApeString.h"
#include "sly/game/AppRuntime.h"
#include "sly/entity/Character.h"
#include "sly/levels/ai/AIProxyPoints.h"
#include "sly/levels/ai/AITuning.h"
#include "sly/levels/ai/AIAnimEventKnowledge.h"
#include "sly/levels/ai/AIBehaviours.h"
#include "sly/levels/ai/AICharacterSpawner.h"
#include "sly/levels/ai/AISettingParams.h"
#include "sly/entity/WorldObjectView.h"
#include "sly/game/SAISettings.h"
#include "sly/tuning/PhysicsDebugTuning.h"
#include "sly/components/CombatComponent.h"
#include "sly/components/ProjectorComponent.h"
#include "sly/components/WheelchairComponent.h"
#include "agl/AglRenderTarget.h"
#include "ape/anim/ApeAnimScript.h"
#include "ape/world/ApeDef.h"
#include "ape/world/ApeProjectors.h"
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

#include <algorithm>

namespace sly {
namespace levels {
namespace ai {

namespace {
// Column of a setting: the AI classes' own parameters, or those of the proxy
// point and jump link settings.
const ape::DTDValue* PropValue(const PropertyBlock* block, AIProp prop)
{
    namespace params = sai_params;
    if (!block)
        return nullptr;
    const ape::setting::SettingParam* param = AIPropParam(prop);
    if (!param) {
        switch (prop) {
        case AIProp::ProxyPt_Anim: param = &params::ProxyAnim; break;
        case AIProp::ProxyPt_Script: param = &params::ProxyScript; break;
        case AIProp::ProxyPt_PathType: param = &params::PathType; break;
        case AIProp::ProxyPt_Filter: param = &params::Filter; break;
        case AIProp::ProxyPt_Reversible: param = &params::Reversible; break;
        case AIProp::JumpLink_LinkType: param = &params::LinkType; break;
        case AIProp::JumpLink_Object1: param = &params::Object1; break;
        case AIProp::JumpLink_Object2: param = &params::Object2; break;
        case AIProp::JumpLink_Object3: param = &params::Object3; break;
        case AIProp::JumpLink_Object4: param = &params::Object4; break;
        case AIProp::JumpLink_Object5: param = &params::Object5; break;
        case AIProp::JumpLink_Object6: param = &params::Object6; break;
        default: return nullptr;
        }
    }
    // PC: a setting of another class may have fewer columns (the console
    // reads past them).
    const auto* setting = reinterpret_cast<const ape::setting::Setting*>(block);
    if (param->Column() >= setting->def->dtd->GetColumnCount())
        return nullptr;
    return &setting->Value(*param);
}
} // namespace

const char* PropString(const PropertyBlock* block, AIProp prop)
{
    const ape::DTDValue* value = PropValue(block, prop);
    return value ? value->str : nullptr;
}
uint32_t PropHash(const PropertyBlock* block, AIProp prop)
{
    const ape::DTDValue* value = PropValue(block, prop);
    return value ? value->u : 0;
}
bool PropBool(const PropertyBlock* block, AIProp prop)
{
    const ape::DTDValue* value = PropValue(block, prop);
    // The byte is tested, not read as a bool: it can be part of a value of
    // another type when the setting is of another class.
    return value && *reinterpret_cast<const uint8_t*>(&value->b) != 0;
}
float PropFloat(const PropertyBlock* block, AIProp prop)
{
    const ape::DTDValue* value = PropValue(block, prop);
    return value ? value->f : 0.0f;
}
// Three columns, x first.
ape::Vec3 PropVec3(const PropertyBlock* block, AIProp prop)
{
    const ape::DTDValue* value = PropValue(block, prop);
    return value ? ape::Vec3{value[0].f, value[1].f, value[2].f, 0.0f} : ape::Vec3{0.0f, 0.0f, 0.0f, 0.0f};
}

const PropertyBlock* FindSettingObject(uint32_t nameHash)
{
    return g_saiSettingManager ? reinterpret_cast<const PropertyBlock*>(g_saiSettingManager->FindSetting(nameHash))
                               : nullptr;
}
ape::world::ApeSplineInstance* FindLevelSplineInstance(uint32_t nameHash)
{
    return static_cast<ape::world::ApeSplineInstance*>(
        ape::world::FindObject(nameHash, ape::world::kObjType_SplineInstance));
}
void EntitySetMoveHeading(Entity* entity, float heading, float weight)
{
    if (!entity || !entity->HasTypeBit(9))
        return;
    auto* vehicle = static_cast<entity::SystemCrackerDrone*>(entity);
    vehicle->wantedHeading = heading;
    vehicle->throttle = weight;
}

namespace {
// The spawner that made an entity (entity +0xDC).
Spawner* SpawnerOf(const Entity* entity)
{
    return entity ? static_cast<Spawner*>(entity->field_DC) : nullptr;
}
CharacterSpawner* CharacterSpawnerOf(const Entity* entity)
{
    Spawner* spawner = SpawnerOf(entity);
    return spawner && spawner->IsCharacterSpawner() ? static_cast<CharacterSpawner*>(spawner) : nullptr;
}
const Spawner* ToSpawner(const SpawnerRef* spawner) { return reinterpret_cast<const Spawner*>(spawner); }
Spawner* ToSpawner(SpawnerRef* spawner) { return reinterpret_cast<Spawner*>(spawner); }
} // namespace
bool CharacterSpawnerSettings(const Entity* entity, uint32_t defNames[3], const PropertyBlock* settings[3])
{
    const CharacterSpawner* spawner = CharacterSpawnerOf(entity);
    if (!spawner)
        return false;
    for (int i = 0; i < CharacterSpawner::kSettingCount; ++i) {
        defNames[i] = spawner->defNames[i];
        settings[i] = spawner->aiSettingObjects[i];
    }
    return true;
}

bool SpawnerAltObjectBounds(const Entity* entity, ape::Vec3& boxMin, ape::Vec3& boxMax)
{
    const ape::world::ApeObj* field = SpawnerAltObject(entity);
    if (!field || !field->GetDef())
        return false;
    const ape::Aabb& box = field->GetDef()->GetBounds();
    boxMin = box.min;
    boxMax = box.max;
    return true;
}
bool SpawnerIsSpawnField(const Entity* entity)
{
    const Spawner* spawner = SpawnerOf(entity);
    return spawner && spawner->settings && spawner->settings->useAltSpawnPoint;
}
bool HasSpawner(const Entity* entity) { return entity && entity->field_DC; }
SpawnerRef* EntitySpawner(const Entity* entity) { return reinterpret_cast<SpawnerRef*>(SpawnerOf(entity)); }
int SpawnerLiveCount(const SpawnerRef* spawner)
{
    return spawner ? static_cast<int>(ToSpawner(spawner)->spawned.size()) : 0;
}
Entity* SpawnerLive(const SpawnerRef* spawner, int index)
{
    return AsEntity(ToSpawner(spawner)->spawned[static_cast<size_t>(index)]);
}
void SpawnerSwapLive(SpawnerRef* spawner, int a, int b)
{
    std::vector<WorldObject*>& live = ToSpawner(spawner)->spawned;
    std::swap(live[static_cast<size_t>(a)], live[static_cast<size_t>(b)]);
}
RaceTracker* SpawnerRaceTracker(const SpawnerRef* spawner)
{
    return spawner ? static_cast<RaceTracker*>(ToSpawner(spawner)->path) : nullptr;
}
void SpawnerSetRaceTracker(SpawnerRef* spawner, RaceTracker* tracker) { ToSpawner(spawner)->path = tracker; }
bool SpawnerArea(const SpawnerRef* spawner, ape::Vec3& centre, float& radius)
{
    const ape::world::ApeObj* point = spawner ? AsSceneObject(ToSpawner(spawner)->spawnPoint) : nullptr;
    if (!point)
        return false;
    centre = point->GetLocal().translation;
    radius = point->GetWorldBounds().w;
    return true;
}
// The splines in the order of the instance map. NOTE: the console walks its
// allocation list; only the first match is ever used.
ape::world::ApeSplineInstance* NextLevelSplineInstance(ape::world::ApeSplineInstance* after)
{
    auto& splines = ape::world::GetInstanceMap(ape::world::kObjType_SplineInstance);
    splines.Sort();
    bool take = after == nullptr;
    for (int i = 0; i < static_cast<int>(splines.Count()); ++i) {
        ape::world::ApeObj* spline = splines.Data()[i].value;
        if (take && spline)
            return static_cast<ape::world::ApeSplineInstance*>(spline);
        if (spline == after)
            take = true;
    }
    return nullptr;
}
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

void EntityTick(Entity* entity, float dt) { entity->ApplyRootMotion(dt); }
void EntitySetTransform(Entity* entity, const ape::Matrix34& transform)
{
    if (entity)
        entity->SetTransform(transform);
}
void EntitySetEngaged(Entity* entity, bool engaged) { entity->SetBusyFlag(engaged); }
void EntityResetAnimMode(Entity* entity) { entity->SetTimeScale(0x1D6F9964u, false); }
ape::Matrix34 EntityBoneTransform(Entity* entity, uint32_t boneHash)
{
    return entity ? entity->BoneTransformByName(boneHash, true, true) : ape::Matrix34{};
}
void EntityRootMotion(Entity* entity, float dt, ape::Matrix34& delta) { entity->RootMotionDelta(delta, false, 0, dt); }
void* EntityRigidBody(Entity* entity) { return entity->GetRigidBody(); }
void* FindSpawnerByName(uint32_t nameHash)
{
    return g_spawnManager ? g_spawnManager->FindSpawner(nameHash) : nullptr;
}
bool CrittersMayNotCharge() { return g_game && g_game->cutsceneQueue.Count() != 0; }
ape::world::ApeObj* SpawnerAltObject(const Entity* entity)
{
    const Spawner* spawner = SpawnerOf(entity);
    return spawner && spawner->settings ? AsSceneObject(spawner->AltSpawnObject()) : nullptr;
}
ape::Vec3 SpawnerSpawnPosition(const Entity* entity)
{
    const Spawner* spawner = SpawnerOf(entity);
    const ape::world::ApeObj* point = spawner ? AsSceneObject(spawner->spawnPoint) : nullptr;
    return point ? point->GetWorld().translation : ape::Vec3{0.0f, 0.0f, 0.0f, 0.0f};
}
ape::Vec3 SpawnerSpawnForward(const Entity* entity)
{
    const Spawner* spawner = SpawnerOf(entity);
    const ape::world::ApeObj* point = spawner ? AsSceneObject(spawner->spawnPoint) : nullptr;
    return point ? point->GetWorld().zAxis : ape::Vec3{0.0f, 0.0f, 1.0f, 0.0f};
}
void PostEntityKilledEvent(Entity* entity, Entity* attacker, uint32_t argument)
{
    if (!g_game)
        return;
    GameEvent event{};
    InitEvent01(event, AsWorldObject(entity), 0, 0, 0, reinterpret_cast<uintptr_t>(attacker), argument);
    g_game->RecordEvent(0xFFFFFFFFu, event);
}
ape::Vec3 EntityObjectScale(const Entity* entity)
{
    return entity->object ? entity->object->GetScale() : ape::Vec3{1.0f, 1.0f, 1.0f, 0.0f};
}
// The critters' ray (0x0001D1E0): up to eight hits (hkpWorld::castRay 0x0092E510, sorted by
// 0x00887E28), filter 16; the nearest of layer 1 to 4, or of layer 7 to 12 with a body that does not move.
bool PhysicsRayCastStatic(const ape::Vec3& from, const ape::Vec3& to, float& fraction)
{
    constexpr uint32_t kRayFilter = 0x10;
    fraction = 1.0f;
    physics::World* world = physics::CurrentWorld();
    if (!world)
        return false;
    physics::RayResult hits[8];
    const int count = world->CastRayAll(from, to, kRayFilter, hits, 8);
    for (int i = 0; i < count; ++i) {
        const uint32_t layer = hits[i].object->FilterInfo() & 0x1F;
        if (layer > 12 || layer == 5 || layer == 6)
            continue;
        const physics::Body* body = hits[i].object->AsBody();
        if ((layer >= 1 && layer <= 4) || (body && !body->IsDynamic())) {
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
// An enemy whose spawner asks for the flat projector has its projector drawn as a
// decal.
void EnemyMarkComponent14Record(Entity* entity, EntityComponent* component14)
{
    constexpr uint32_t kProjectorType_Decal = ape::NameHash("HighQuality");  // NOTE: value name unknown
    const CharacterSpawner* spawner = CharacterSpawnerOf(entity);
    if (!spawner || spawner->projectorType != kProjectorType_Decal)
        return;
    const auto* component = static_cast<const components::ProjectorComponent*>(component14);
    if (ape::world::ApeProjector* projector = ape::world::GetProjector(component->recordHandle))
        projector->flags |= ape::world::ApeProjector::kFlag_Option;
}
void CharacterClearAIHold(Entity* character)
{
    if (!character)
        return;
    character->classBits &= ~uint64_t(0x4000);
    static_cast<entity::Character*>(character)->ReleaseCullHandle();
}

// The "character component" of the AI is the entity's <Anim> component
// (type 2, entity slot 15).
namespace {
components::AnimComponent* AnimOf(EntityComponent* character)
{
    return static_cast<components::AnimComponent*>(character);
}
} // namespace

namespace {
components::PhysicsComponent* PhysicsOf(EntityComponent* body)
{
    return static_cast<components::PhysicsComponent*>(body);
}
// Request bits (request word +0xA8).
constexpr uint32_t kRequest_Velocity = 0x02000000u;   // the velocity is pending
constexpr uint32_t kRequest_Hold = 0x04000000u;       // stay put
constexpr uint32_t kRequest_Follow = 0x80000000u;     // follow the entity's transform
// No velocity, identity orientation.
void ClearMotionRequest(components::PhysicsComponent& body)
{
    body.velocity = {0.0f, 0.0f, 0.0f, body.velocity.pad};
    body.field_50 = {0.0f, 0.0f, 0.0f, 1.0f};
}
} // namespace

bool BodyIsEnabled(EntityComponent* body)
{
    return body && static_cast<components::PhysicsComponent*>(body)->IsBodyEnabled();
}
void BodySetEnabled(EntityComponent* body, bool enabled)
{
    if (body)
        static_cast<components::PhysicsComponent*>(body)->SetBodyEnabled(enabled);
}
void BodySync(EntityComponent* body) { PhysicsOf(body)->StopMotion(); }
ape::Vec3 BodyPosition(EntityComponent* body) { return PhysicsOf(body)->position; }
ape::Matrix34 BodyRotation(EntityComponent* body)
{
    const components::PhysicsComponent* physics = PhysicsOf(body);
    return {physics->frameXAxis, physics->supportOffset, physics->frameZAxis, {0.0f, 0.0f, 0.0f, 1.0f}};
}
int BodyMotionType(EntityComponent* body) { return static_cast<int>(PhysicsOf(body)->MovementMode()); }
// The body moves by the velocity alone: gravity and static friction are off.
void BodyRequestVelocity(EntityComponent* body, const ape::Vec3& velocity)
{
    components::PhysicsComponent* physics = PhysicsOf(body);
    physics->velocity = {velocity.x, velocity.y, velocity.z, physics->velocity.pad};
    physics->gravityFactor = 0.0f;
    physics->input.field_D8 = 0.0f;
    physics->input.flags |= kRequest_Velocity;
}
void BodyRequestStop(EntityComponent* body)
{
    ClearMotionRequest(*PhysicsOf(body));
    PhysicsOf(body)->input.flags |= kRequest_Velocity;
}
void BodyRequestHold(EntityComponent* body)
{
    components::PhysicsComponent* physics = PhysicsOf(body);
    ClearMotionRequest(*physics);
    physics->gravityFactor = 1.0f;
    physics->input.flags = (physics->input.flags & ~kRequest_Velocity) | kRequest_Hold;
}
ape::Vec3 BodyGroundNormal(EntityComponent* body) { return PhysicsOf(body)->GroundNormal(); }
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

void EntitySetScriptState(Entity* entity, uint32_t stateHash) { entity->SetScriptState(stateHash); }
bool EntityHoldsAttention(const Entity* entity) { return entity && (entity->typeBits[2] & 0x400u) != 0; }
bool RacerHasVehicle(const Entity* racer)
{
    return racer && racer->HasTypeBit(9) && static_cast<const entity::SystemCrackerDrone*>(racer)->turretModel != 0;
}
// The pose hook of the character's animation controller aims the enemy.
void CharacterSetEventListener(EntityComponent* character, AIController* listener)
{
    if (!character || !AnimOf(character)->controller)
        return;
    AnimOf(character)->controller->SetPoseHook(listener ? &EnemyPoseCallback : nullptr, listener);
}
bool AttackerComponentFlag(Entity* attacker, bool* hasComponent)
{
    const auto* combat = attacker ? static_cast<const components::CombatComponent*>(entity::EntityComponent03(attacker))
                                  : nullptr;
    if (hasComponent)
        *hasComponent = combat != nullptr;
    if (!combat)
        return false;
    // Anything but the plain first kind of attack.
    const auto* attack = static_cast<const components::CombatAttack*>(combat->field_88[0]);
    return !attack || attack->type != 0;
}
void EntityDamage(Entity* entity, float amount, Entity* source, int type)
{
    static_cast<entity::ScriptedEntity*>(entity)->Damage(amount, source, static_cast<uint32_t>(type));
}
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
uint32_t EntityMoveName(Entity* entity)
{
    const auto* combat = entity ? static_cast<const components::CombatComponent*>(entity::EntityComponent03(entity))
                                : nullptr;
    const auto* attack = combat ? static_cast<const components::CombatAttack*>(combat->field_88[0]) : nullptr;
    return attack ? attack->nameHash : 0;
}
// The wheelchair lets go of the remote vehicle it drives.
void Component24Reset(EntityComponent* component)
{
    static_cast<components::WheelchairComponent*>(component)->SetRemoteType(0);
}
void BodyClearRequestBit31(EntityComponent* body) { PhysicsOf(body)->input.flags &= ~kRequest_Follow; }
void BodySetRequestFlags(EntityComponent* body, uint32_t bits) { PhysicsOf(body)->input.flags |= bits; }
void Component12Release(EntityComponent* component, bool fromDeathState)
{
    static_cast<components::InventoryComponent*>(component)->DropRemaining(fromDeathState);
}
bool PatrolInteractionsBlocked() { return g_game && g_game->cutsceneQueue.Count() != 0; }
ape::Vec3 BodyGravity(EntityComponent* body) { return PhysicsOf(body)->ScaledGravity(); }
ape::Vec3 BodyVelocity(EntityComponent* body) { return PhysicsOf(body)->LastVelocity(); }
void BodySetVelocity(EntityComponent* body, const ape::Vec3& velocity, float dt)
{
    PhysicsOf(body)->SetVelocity(velocity, dt);
}
// In the air state the flag takes the stick's air control away.
void CharacterMarkAIJump(Entity* character)
{
    if (uint8_t* data = character->StateData(0))
        *reinterpret_cast<uint32_t*>(data + 0x30) |= 0x40000000u;
}

void VehicleSetEnabled(Entity* vehicle, bool enabled)
{
    if (vehicle && vehicle->HasTypeBit(74))
        static_cast<objects::VehicleEntity*>(vehicle)->SetEnabled(enabled);
}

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
void Component12Reset(EntityComponent* component, bool on)
{
    if (component)
        static_cast<components::InventoryComponent*>(component)->SetItemsOption(on);
}
void EntityClearAnimLookTarget(Entity* entity)
{
    const auto* controller = static_cast<const anim::AnimController*>(entity->animController);
    if (controller && controller->lookAt)
        controller->lookAt->blendTarget = 0.0f;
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
// Byte +0x2C6 is the state of ability 0x36; bit 6 blocks it.
void CharacterClearFlag2C6Bit6(Entity* character)
{
    if (character)
        static_cast<entity::Character*>(character)->abilities.state[0x36] &= uint8_t(~entity::kAbility_Blocked);
}
void GameWorldSetBossFlag(bool on)
{
    if (g_game)
        g_game->cutsceneHudLocked = on;
}
void HudSetContext(Entity* entity, const char* name) { hud::SetContextByString(entity, name); }
void HudSetContext(Entity* entity, uint32_t nameHash) { hud::SetContext(entity, nameHash); }
bool HudObjectPausesAI(const hud::HudObject* element)
{
    return element && element->object && hud::ObjectVisible(element->object);
}

ape::ApeRefCounted* EntityScriptObject(const Entity* entity) { return entity->object; }
void ReleaseAnimScript(ape::ApeAnimScriptInstance* instance)
{
    ape::ApeAnimScriptInstance::DestroyInstance(instance);
}

// Buttons the first local player pressed this frame.
uint32_t Pad0ButtonsDown() { return FirstAppPlayer().ButtonsPressed(); }
bool RenderZoomActive() { return g_game && g_game->mainView; }
float RenderZoom() { return g_game->mainView->GetZoom(); }
// The value of the "Cheat.Undetectable" tuning switch (its object is at
// 0x00F9BBE0).
bool AITargetingSuppressed() { return g_cheatUndetectable.Get(); }
void GameStateNotify()
{
    if (game::JobManager* manager = game::GetJobManager())
        manager->FlushPendingRequest();
}
void PostScriptMessage(Entity* sender, uint32_t key, uint32_t message, uint32_t argument)
{
    PostToListeners(sender, key, message, argument);
}
uint32_t ProxyPointMessageKey() { return ape::NameHash("proxyPointReached"); }
uint32_t WorldObjectKeyOf(const WorldObject* object) { return object ? AsSceneObject(object)->GetNameHash() : 0; }
WorldObject* WorldObjectFirstChild(const WorldObject* object)
{
    return ToWorldObject(AsSceneObject(object)->GetFirstChild());
}
WorldObject* WorldObjectNextSibling(const WorldObject* object)
{
    return ToWorldObject(AsSceneObject(object)->GetNextSibling());
}
AIProxyPoint* ProxyPointOf(const WorldObject* object)
{
    return object ? static_cast<AIProxyPoint*>(AsSceneObject(object)->GetUserData(kUserTag_AIProxyPoint)) : nullptr;
}
int ProxyPointIndexFromSpawner(const Entity* entity)
{
    const CharacterSpawner* spawner = CharacterSpawnerOf(entity);
    return spawner ? spawner->patrolPoint : -1;
}
void EntityApplyRenderZoom(Entity* entity, float zoom)
{
    ape::world::ApeObj* object = entity->object;
    if (!object || object->GetType() != ape::world::kObjType_GeomInstance)
        return;
    const float distance = static_cast<ape::world::ApeRenderObj*>(object)->m_drawDistSq / (zoom * zoom);
    if (entity->field_D0 != 0.0f && distance > entity->field_D0)
        entity->field_D0 = distance;
}
float LevelFloorDepth() { return g_havokDefaultWorldSize.Get(); }

} // namespace ai
} // namespace levels
} // namespace sly

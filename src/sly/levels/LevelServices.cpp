// openTIT - Stubs of the services used by the third batch of level script code.
#include "sly/entity/EntityDef.h"
#include "sly/components/AnimComponent.h"
#include "sly/entity/Entity.h"
#include "sly/entity/Character.h"
#include "sly/gameplay/Lasers.h"
#include "sly/levels/LevelServices.h"
#include "sly/components/Binocucom.h"
#include "sly/components/RadarComponent.h"
#include "sly/game/SunAnimation.h"

#include "sly/game/SlyGame.h"
#include "sly/game/SpawnManager.h"
#include "sly/levels/ai/AIController.h"
#include "ape/world/ApeObj.h"
#include "ape/world/ApeDef.h"

#include "agl/AglResources.h"
#include "sly/physics/PhysicsWorld.h"

namespace sly {
namespace levels {

// Lasers: sly/gameplay/Lasers.*.
LaserGroup* FindLaserGroup(uint32_t nameHash)
{
    LaserManager* lasers = GetLaserManager();
    return lasers ? lasers->FindGroup(nameHash) : nullptr;
}
Laser* FindLaser(uint32_t nameHash)
{
    LaserManager* lasers = GetLaserManager();
    return lasers ? lasers->FindLaser(nameHash) : nullptr;
}
LaserField* FindLaserField(uint32_t nameHash)
{
    LaserManager* lasers = GetLaserManager();
    return lasers ? lasers->FindField(nameHash) : nullptr;
}
void LaserGroupReset(LaserGroup* group) { group->ResetLasers(); }
void LaserGroupSetEnabled(LaserGroup* group, bool enable) { group->SetEnabled(enable, false, false); }
void LaserReset(Laser* laser) { laser->Reset(); }
void LaserSetEnabled(Laser* laser, bool enable) { laser->SetEnabled(enable, false, false); }
void LaserFieldSetEnabled(LaserField* field, bool enable, bool immediate) { field->SetEnabled(enable, true, immediate); }

// TODO(0x000D951C EntityInteraction) interaction components live in the entity module.
void* EntityInteractionComponent(WorldObject* entity)
{
    auto* e = reinterpret_cast<entity::Entity*>(entity);
    return e ? e->GetComponent(entity::kComp_Interaction) : nullptr;
}
uint32_t InteractionComponentId(const void* interaction)
{
    return static_cast<const entity::InteractionComponent*>(interaction)->id;
}
void InteractionActivate(void* interaction, WorldObject* player)
{
    static_cast<entity::InteractionComponent*>(interaction)->Offer(reinterpret_cast<entity::Entity*>(player));
}
void InteractionDeactivate(void* interaction) { static_cast<entity::InteractionComponent*>(interaction)->Withdraw(); }
void InteractionSetCancelAllowed(void* interaction, bool allowed)
{
    auto* comp = static_cast<entity::InteractionComponent*>(interaction);
    comp->interactFlags = allowed ? (comp->interactFlags | (1u << 28)) : (comp->interactFlags & ~(1u << 28));
}
WorldObject* InteractionOwner(const void* interaction)
{
    return reinterpret_cast<WorldObject*>(static_cast<const entity::InteractionComponent*>(interaction)->owner);
}
void CharacterBeginInteraction(WorldObject* character, WorldObject* partner)
{
    reinterpret_cast<entity::Character*>(character)->BeginInteraction(reinterpret_cast<entity::Entity*>(partner));
}

ape::ApeRefCounted* ObjectFindDescendant(ape::ApeRefCounted* object, uint32_t nameHash) { (void)object; (void)nameHash; return nullptr; }
bool ObjectIsGeometryInstance(const ape::ApeRefCounted* object) { (void)object; return false; }
ape::Vec3 ObjectWorldPosition(const ape::ApeRefCounted* object) { (void)object; return ape::Vec3{}; }
ape::Matrix34 ObjectLocalTransform(const ape::ApeRefCounted* object) { (void)object; return IdentityTransform(); }
void* ObjectVarAnimController(const ape::ApeAnimScriptObjectVar* var) { (void)var; return nullptr; }
void BinocucomSetObjectMaterial(void* binocucom, ape::ApeRefCounted* geometry, uint32_t material)
{
    if (binocucom && geometry)
        static_cast<components::BinocucomComponent*>(static_cast<entity::EntityComponent*>(binocucom))->AddScanObject(geometry, material);
}

void* AnimControllerFindLayer(void* controller, int32_t layer) { (void)controller; (void)layer; return nullptr; }
float AnimLength(const void* anim) { (void)anim; return 0.0f; }
void AnimSetTime(void* anim, float time) { (void)anim; (void)time; }
void CharacterBeginAnimEdit(void* character)
{
    static_cast<components::AnimComponent*>(character)->RefreshLayerSlots();
}
void CharacterSetAnimTime(void* character, float time, bool normalized, int32_t layer)
{
    static_cast<components::AnimComponent*>(character)->SetLayerTime(time, normalized, uint32_t(layer));
}
void CharacterEndAnimEdit(void* character)
{
    static_cast<components::AnimComponent*>(character)->RunTimedEvents();
}
void EntitySetAnimElapsed(WorldObject* entity, float time, bool normalized, int32_t anim) { (void)entity; (void)time; (void)normalized; (void)anim; }

void CameraAddShake(const SequenceShakeParams& params) { (void)params; }

void* CharacterSpecialComponent(WorldObject* character) { (void)character; return nullptr; }
void SpecialSetDirection(void* special, const ape::Vec3& direction) { (void)special; (void)direction; }
void SpecialSetAngle(void* special, float angle) { (void)special; (void)angle; }
void SpecialSetEnabled(void* special, bool enabled) { (void)special; (void)enabled; }
void CharacterSetSkipAnim(WorldObject* character, bool skip) { (void)character; (void)skip; }

bool EntityIsSentryLight(const WorldObject* entity) { (void)entity; return false; }
void SentryLightSetEnabled(WorldObject* light, bool enable) { (void)light; (void)enable; }
void SentryLightSetLocked(WorldObject* light, bool locked) { (void)light; (void)locked; }
void FxKillEntityEffects(WorldObject* entity) { (void)entity; }

// Bodies of the PC physics world (sly/physics/PhysicsWorld.h).
void* PhysicsFindRigidBody(const char* name)
{
    physics::World* world = physics::CurrentWorld();
    return world ? world->FindNamedBody(name) : nullptr;
}
bool RigidBodyIsInWorld(const void* body)
{
    return body && static_cast<const physics::WorldObject*>(body)->InWorld();
}
void PhysicsAddRigidBody(void* body)
{
    if (body)
        physics::EnsureWorld().Add(static_cast<physics::WorldObject*>(body));
}
void PhysicsRemoveRigidBody(void* body)
{
    auto* object = static_cast<physics::WorldObject*>(body);
    if (object && object->GetWorld())
        object->GetWorld()->Remove(object);
}
void EntitySetCollisionDisabled(WorldObject* entity, bool disabled, int32_t index) { (void)entity; (void)disabled; (void)index; }
void* EntityFindComponentById(WorldObject* entity, uint32_t id) { (void)entity; (void)id; return nullptr; }
bool ComponentIsEnabled(const void* component) { (void)component; return false; }
void ComponentSetEnabled(void* component, bool enabled) { (void)component; (void)enabled; }
const char* EntityDebugName(WorldObject* entity) { (void)entity; return ""; }

CharacterCollectInfo CharacterDefCollectInfo(const WorldObject* character) { (void)character; return {}; }
void EntitySetEnabledState(WorldObject* entity, bool enabled) { (void)entity; (void)enabled; }
void EntitySetVisibilityDeferred(WorldObject* entity, bool visible, bool deferred) { (void)entity; (void)visible; (void)deferred; }
int EntityChildCount(const WorldObject* entity) { (void)entity; return 0; }
WorldObject* EntityChildAt(const WorldObject* entity, int index) { (void)entity; (void)index; return nullptr; }
uint32_t EntityScriptState(WorldObject* entity) { (void)entity; return 0; }
void EntitySetScriptState(WorldObject* entity, uint32_t state, bool flag) { (void)entity; (void)state; (void)flag; }
bool EntityIsGadgetObject(const WorldObject* entity) { (void)entity; return false; }
void GadgetObjectSetState(WorldObject* entity, uint32_t state) { (void)entity; (void)state; }
void EntitySetNoTarget(WorldObject* entity, bool noTarget) { (void)entity; (void)noTarget; }
void EntitySetVisible(WorldObject* entity, bool visible, bool immediate, bool children, bool components) { (void)entity; (void)visible; (void)immediate; (void)children; (void)components; }

int GameWorldAllocScreenFilter()
{
    // TODO: the game world's filter table; one shared record until it exists.
    return 0;
}
ScreenFilterFade& GameWorldScreenFilter(int index)
{
    static ScreenFilterFade s_fallback;
    (void)index;
    return s_fallback;
}
void EntitySetAlpha(WorldObject* entity, uint8_t alpha, bool flag) { (void)entity; (void)alpha; (void)flag; }
bool ObjectIsLight(const ape::ApeRefCounted* object) { (void)object; return false; }
void LightSetIntensity(ape::ApeRefCounted* light, float intensity) { (void)light; (void)intensity; }
void LightSetColor(ape::ApeRefCounted* light, const ape::xml::Color8& color) { (void)light; (void)color; }
void GeometrySetAlpha(ape::ApeRefCounted* geometry, uint8_t alpha, bool flag) { (void)geometry; (void)alpha; (void)flag; }
void* GeometryFindMaterial(ape::ApeRefCounted* geometry, uint32_t materialName) { (void)geometry; (void)materialName; return nullptr; }
void GeometrySetTint(ape::ApeRefCounted* geometry, const ape::xml::Color8& color) { (void)geometry; (void)color; }
void* FindLiveMaterial(uint32_t nameHash) { return agl::FindLiveMaterial(nameHash); }
void MaterialSetColor(void* material, const ape::xml::Color8& color) { (void)material; (void)color; }
void GuiNodeSetColor(void* node, const ape::xml::Color8& color) { (void)node; (void)color; }
void CharacterSetOverrideColor(WorldObject* character, bool active, const ape::xml::Color8& color) { (void)character; (void)active; (void)color; }

void GadgetObjectSetFlag(WorldObject* entity, bool value) { (void)entity; (void)value; }
bool EntityIsGadgetTurret(const WorldObject* entity) { (void)entity; return false; }
void TurretAddTarget(WorldObject* turret, WorldObject* target) { (void)turret; (void)target; }
void TurretRemoveTarget(WorldObject* turret, WorldObject* target) { (void)turret; (void)target; }
bool BinocucomIsVisible(void* binocucom)
{
    return binocucom && static_cast<components::BinocucomComponent*>(static_cast<entity::EntityComponent*>(binocucom))->IsVisible();
}
void* CharacterAnimController(void* character) { (void)character; return nullptr; }
void* ScriptObjectAnimController(ape::ApeAnimScriptInstance* instance, uint32_t varName) { (void)instance; (void)varName; return nullptr; }
float AnimSpeed(const void* anim) { (void)anim; return 0.0f; }

uint64_t EntityClassBits(const WorldObject* entity) { (void)entity; return 0; }
bool EntityHasEffectOfType(const WorldObject* entity, int type) { (void)entity; (void)type; return false; }
bool HasCurrentJob() { return false; }
uint32_t CurrentJobName() { return 0; }
void* GameStateFindJob(uint32_t jobName) { (void)jobName; return nullptr; }
int JobState(void* job) { (void)job; return 0; }

CharacterRespawnInfo CharacterRespawn(const WorldObject* character) { (void)character; return {}; }
void* GameStateCurrentSafe() { return nullptr; }
int SafeState(void* safe) { (void)safe; return -1; }

void HudSetPlayerHealthMeter(int player, const char* text) { (void)player; (void)text; }
void HudShowHealthMeter(WorldObject* entity, uint32_t meter) { (void)entity; (void)meter; }
void HudHideHealthMeter(WorldObject* entity) { (void)entity; }
void HudSetText(void* hud, const char* text, int32_t index) { (void)hud; (void)text; (void)index; }
void* CurrentJob() { return nullptr; }

bool EntityIsInputMover(const WorldObject* entity) { (void)entity; return false; }
void InputMoverSetPoints(WorldObject* mover, float points, bool flag) { (void)mover; (void)points; (void)flag; }
void InputMoverReset(WorldObject* mover) { (void)mover; }
bool EntityHasListener(const WorldObject* entity) { (void)entity; return false; }
void DecibelMeterTrigger(WorldObject* meter) { (void)meter; }
float EntityHealth(const WorldObject* entity) { (void)entity; return 0.0f; }
void EntityApplyDamage(WorldObject* entity, float amount) { (void)entity; (void)amount; }
void EntityRelease(WorldObject* entity, bool kill) { (void)entity; (void)kill; }

void EntityApplyOverrideColor(WorldObject* entity, bool enabled, const ape::xml::Color8& color) { (void)entity; (void)enabled; (void)color; }

void BinocucomScanObject(void* binocucom, ape::ApeRefCounted* geometry)
{
    if (binocucom && geometry)
        static_cast<components::BinocucomComponent*>(static_cast<entity::EntityComponent*>(binocucom))->RemoveScanObject(geometry);
}
void AnimSetSpeed(void* anim, float speed) { (void)anim; (void)speed; }
bool AnimIsLooping(const void* anim) { (void)anim; return false; }
void AnimJumpToEnd(void* anim) { (void)anim; }
uint8_t EntityPlayerByte(const WorldObject* entity) { (void)entity; return 0; }
void GameWorldPostEvent(uint8_t player, const GameEvent& event)
{
    if (g_game)
        g_game->RecordEvent(player, event);
}

void EntityListenerSetState(WorldObject* entity, uint32_t state, uint32_t clip, uint32_t target, float value) { (void)entity; (void)state; (void)clip; (void)target; (void)value; }
void* EntityFindComponentOfType(WorldObject* entity, uint32_t type) { (void)entity; (void)type; return nullptr; }
ChainComponentParams& ChainParams(void* chainComponent)
{
    // TODO: chain components are not ported; hand out a scratch record.
    static ChainComponentParams s_scratch;
    (void)chainComponent;
    return s_scratch;
}
ape::Matrix34 PointInstanceTransform(const WorldObject* point) { (void)point; return IdentityTransform(); }
void GameWorldSetPlayerSpawn(int player, const ape::Matrix34& transform) { (void)player; (void)transform; }

ape::Matrix34 EntityWorldTransform(const WorldObject* entity)
{
    return reinterpret_cast<const entity::Entity*>(entity)->transform;
}

bool EntityPartWorldTransform(const WorldObject* entity, uint32_t part, ape::Matrix34& out)
{
    const auto* e = reinterpret_cast<const entity::Entity*>(entity);
    const int bone = e->FindBone(part);
    if (bone != -1) {
        out = e->BoneTransform(bone, true, true);
        return true;
    }
    if (const ape::world::ApeObj* object = entity::EntityFindObject(e, part)) {
        out = object->GetWorld();
        return true;
    }
    return false;
}

void EntityPlace(WorldObject* entity, const ape::Matrix34& transform, const ape::Vec3* scale)
{
    auto* e = reinterpret_cast<entity::Entity*>(entity);
    if (scale)
        e->SetScale(*scale, true);
    e->SetLocalTransform(transform);
    if (e->object)
        e->object->UpdateWorld(false, false);
    e->SetTransform(transform);
    if (auto* controller = dynamic_cast<ai::AIController*>(e->listener)) {
        controller->SetTransform(transform);
        controller->lastPosition = controller->transform.translation;
    }
    // TODO(SetPos character facing): a character (type bit 3) whose state
    // layer 0 is 0 also gets the new forward axis in its state data (+0x14);
    // the port's characters do not keep that state block.
}

void* FindSpawner(uint32_t nameHash)
{
    return g_spawnManager ? g_spawnManager->FindSpawner(nameHash) : nullptr;
}

ape::Matrix34 SpawnerTransform(const void* spawner)
{
    const auto* point = static_cast<const WorldObject*>(static_cast<const Spawner*>(spawner)->SpawnTransform());
    return PointInstanceTransform(point);
}

// TODO(0x00451E80 Spawner::RandomFieldPoint): a random point in the box of
// the spawner's spawn object (y cleared for flat fields); not decodable yet.
bool SpawnerRandomFieldPoint(const void* spawner, ape::Vec3& point)
{
    (void)spawner;
    (void)point;
    return false;
}

void GameRefreshCamera()
{
    if (sly::g_game)
        sly::g_game->RefreshCamera();
}

void CharacterPauseAnimLayer(void* character, uint32_t layer)
{
    static_cast<components::AnimComponent*>(character)->StopLayer(layer);
}
void EntitySetAnimPaused(WorldObject* entity, uint32_t layer, bool paused) { (void)entity; (void)layer; (void)paused; }
void* ObjectDef(const ape::ApeRefCounted* object) { (void)object; return nullptr; }
void* FindLevelDef(uint32_t nameHash) { (void)nameHash; return nullptr; }
int DefKind(const void* def) { (void)def; return -1; }
void ObjectSetDef(ape::ApeRefCounted* object, void* def) { (void)object; (void)def; }
void EntityRefreshRenderComponents(WorldObject* entity) { (void)entity; }
void EntitySwapWeapon(WorldObject* entity, uint32_t component, float speed, float interval1, float interval2,
                      float angle, bool forceReset)
{
    reinterpret_cast<entity::Entity*>(entity)->SwapWeapon(component, speed, interval1, interval2, angle, forceReset);
}
void TurretResetAim(WorldObject* turret) { (void)turret; }

void* FindEntityDefByName(uint32_t nameHash) { return nameHash ? entity::FindEntityDef(nameHash) : nullptr; }
uint32_t EntityDefNameOf(const void* def) { return def ? static_cast<const entity::EntityDef*>(def)->nameHash : 0; }
bool EntityHasClass2Flag(const WorldObject* entity, uint32_t mask) { (void)entity; (void)mask; return false; }
void CharacterSwapDef(WorldObject* character, void* def, bool deferred) { (void)character; (void)def; (void)deferred; }
void VehicleSwapDef800(WorldObject* vehicle, void* def, bool deferred) { (void)vehicle; (void)def; (void)deferred; }
void VehicleSwapDef2000(WorldObject* vehicle, void* def, bool deferred) { (void)vehicle; (void)def; (void)deferred; }
void CharacterResetAfterSwap(WorldObject* character) { (void)character; }

WorldObject* FindCameraInstance(uint32_t nameHash)
{
    ape::world::ApeDef** def = ape::world::GetDefMap(ape::world::kObjType_CameraDef).Find(nameHash);
    return def ? reinterpret_cast<WorldObject*>(*def) : nullptr;
}

void EntityAttach(WorldObject* parent, const EntityAttachDesc& desc)
{
    entity::EntityChildLink link;
    link.child = reinterpret_cast<entity::Entity*>(desc.child);
    link.offset = desc.offset;
    link.rotation = desc.rotation;
    link.partName = desc.parentPart;
    link.childPartName = desc.childPart;
    link.flags = (desc.forwardAnim ? entity::kChild_ForwardAnim : 0u) |
                 (desc.restoreState ? entity::kChild_RestoreState : 0u) |
                 (desc.flag29 ? entity::kChild_KeepRotation : 0u) | (desc.flag28 ? entity::kChild_KeepScale : 0u) |
                 (desc.flag27 ? (1u << 27) : 0u);
    link.restoreBlend = desc.gravity;   // +0xE0 of the record
    reinterpret_cast<entity::Entity*>(parent)->AttachChild(link);
}
bool EntityForwardsAnimation(const WorldObject* entity)
{
    constexpr uint32_t kEnt_ForwardAnimation = 0x200;
    return (reinterpret_cast<const entity::Entity*>(entity)->flags & kEnt_ForwardAnimation) != 0;
}
void EntityUpdateTransform(WorldObject* entity) { reinterpret_cast<entity::Entity*>(entity)->UpdateTransform(); }
void* EntityCarryComponent(WorldObject* entity) { (void)entity; return nullptr; }
bool CarryCanTake(void* carry, WorldObject* entity) { (void)carry; (void)entity; return false; }
void CarryTake(void* carry, WorldObject* entity) { (void)carry; (void)entity; }

void* FindSplineDefByName(uint32_t nameHash)
{
    return ape::world::FindObject(nameHash, ape::world::kObjType_SplineInstance);
}
void SentryLightSetSpline(WorldObject* light, void* spline) { (void)light; (void)spline; }
void SentryLightReverse(WorldObject* light) { (void)light; }
void LevelAIAddSmoke(WorldObject* owner, float radius, float duration, int32_t mode, const ape::Vec3& position)
{
    (void)owner;   // passed on by the console but not used
    if (ai::AIManager* manager = ai::GetAIManager())
        manager->AddSmoke(radius, duration, mode != 0, position);
}

SunLightSettings* GetSunLightSettings()
{
    return dynamic_cast<SunLightSettings*>(agl::GetRenderHook());
}
void SunLightSetRange(SunLightSettings& light, float range) { light.SetRange(range); }
float SunLightRange(const SunLightSettings& light) { return light.Range(); }
void SunLightRestoreDefaults() { RestoreSunLight(); }

bool TargetingAddMarker(void* targeting, const TargetingMarker& desc)
{
    goals::GoalMarker* marker =
        targeting ? static_cast<components::RadarComponent*>(targeting)->AddMarker() : nullptr;
    if (!marker)
        return false;
    marker->color[0] = desc.color.r;
    marker->color[1] = desc.color.g;
    marker->color[2] = desc.color.b;
    marker->color[3] = desc.color.a;
    marker->entity = desc.target;
    marker->position[0] = desc.offset.x;
    marker->position[1] = desc.offset.y;
    marker->position[2] = desc.offset.z;
    marker->kind = static_cast<uint32_t>(desc.field_24);
    marker->field_28 = desc.markerDef;
    const struct { bool on; uint32_t bit; } options[] = {
        {desc.flag28, components::kMarkerOpt28}, {desc.flag27, components::kMarkerOpt27},
        {desc.flag26, components::kMarkerOpt26}, {desc.flag25, components::kMarkerOpt25},
        {desc.flag24, components::kMarkerOpt24}, {desc.flag23, components::kMarkerOpt23},
    };
    for (const auto& option : options)
        marker->flags78 = option.on ? (marker->flags78 | option.bit) : (marker->flags78 & ~option.bit);
    return true;
}

} // namespace levels
} // namespace sly

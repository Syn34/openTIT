// openTIT - Game systems used by the later level script commands
// (LevelServices.h).
#include "sly/levels/LevelServices.h"
#include "sly/levels/ScriptServices.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <iterator>
#include <type_traits>

#include "agl/AglResources.h"
#include "ape/anim/ApeAnimScriptVars.h"
#include "ape/level/ApeGui.h"
#include "ape/world/ApeDef.h"
#include "ape/world/ApeInstances.h"
#include "ape/world/ApeObj.h"
#include "ape/world/ApeVisTable.h"
#include "sly/anim/AnimController.h"
#include "sly/anim/AnimLayer.h"
#include "sly/components/AnimComponent.h"
#include "sly/components/Binocucom.h"
#include "sly/components/FxComponent.h"
#include "sly/components/PhysicsComponent.h"
#include "sly/components/ProcAnim.h"
#include "sly/components/ProcEyes.h"
#include "sly/components/RadarComponent.h"
#include "sly/components/ReceptacleComponent.h"
#include "sly/components/ShootingComponent.h"
#include "sly/entity/ActorEntities.h"
#include "sly/entity/ActorVariants.h"
#include "sly/entity/Character.h"
#include "sly/entity/Entity.h"
#include "sly/entity/EntityDef.h"
#include "sly/entity/PropEntities.h"
#include "sly/entity/WorldObjectView.h"
#include "sly/game/FxManager.h"
#include "sly/game/ObjectHelpers.h"
#include "sly/game/SlyGame.h"
#include "sly/game/SpawnManager.h"
#include "sly/game/SunAnimation.h"
#include "sly/game/goals/JobManager.h"
#include "sly/game/hud/HudManager.h"
#include "sly/game/hud/HudMeter.h"
#include "sly/gameplay/Lasers.h"
#include "sly/levels/ai/AIBehaviours.h"
#include "sly/levels/ai/AIController.h"
#include "sly/objects/SimpleWheeledVehicle.h"
#include "sly/objects/Trigger.h"
#include "sly/objects/WheeledVehicle.h"
#include "sly/physics/PhysicsWorld.h"

namespace sly {
namespace levels {

namespace {

components::ShootingComponent* AsShooting(void* component)
{
    return static_cast<components::ShootingComponent*>(static_cast<entity::EntityComponent*>(component));
}
components::ReceptacleComponent* AsReceptacle(void* component)
{
    return static_cast<components::ReceptacleComponent*>(static_cast<entity::EntityComponent*>(component));
}
entity::SentryLightActor* AsSentryLight(WorldObject* light)
{
    return static_cast<entity::SentryLightActor*>(AsEntity(light));
}
entity::TurretActor* AsTurret(WorldObject* turret)
{
    return static_cast<entity::TurretActor*>(AsEntity(turret));
}

void SetFlag(uint8_t& flags, uint8_t bit, bool on) { flags = uint8_t(on ? (flags | bit) : (flags & ~bit)); }

void StoreColor(uint8_t out[4], const ape::xml::Color8& color)
{
    out[0] = color.r;
    out[1] = color.g;
    out[2] = color.b;
    out[3] = color.a;
}

} // namespace

// The effect manager's record: the time already elapsed first, the falloff
// mode as a name hash in the fifth word, the reach in the last one.
gameplay::CameraShakeParams ToCameraShake(const SequenceShakeParams& params)
{
    gameplay::CameraShakeParams shake;
    const float values[] = {0.0f, params.duration, params.magnitude, params.startMagnitude, 0.0f,
                            params.falloffStartTime, params.pitch, params.yaw, params.roll,
                            params.pitchFrequency, params.yawFrequency, params.rollFrequency, params.radius};
    std::copy(std::begin(values), std::end(values), shake.values);
    std::memcpy(&shake.values[4], &params.falloffMode, sizeof params.falloffMode);
    shake.position = params.vector40;
    shake.radius = params.value50;
    return shake;
}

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

void* EntityInteractionComponent(WorldObject* entity)
{
    return entity ? entity::EntityInteraction(AsEntity(entity)) : nullptr;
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

ape::ApeRefCounted* ObjectFindDescendant(ape::ApeRefCounted* object, uint32_t nameHash)
{
    return FindInHierarchy(AsSceneObject(object), nameHash);
}
bool ObjectIsGeometryInstance(const ape::ApeRefCounted* object)
{
    const ape::world::ApeObj* sceneObject = AsSceneObject(object);
    return sceneObject && sceneObject->GetType() == ape::world::kObjType_GeomInstance;
}
ape::Vec3 ObjectWorldPosition(const ape::ApeRefCounted* object)
{
    const ape::world::ApeObj* sceneObject = AsSceneObject(object);
    return sceneObject ? sceneObject->LocalPosition() : ape::Vec3{};
}
ape::Matrix34 ObjectLocalTransform(const ape::ApeRefCounted* object)
{
    const ape::world::ApeObj* sceneObject = AsSceneObject(object);
    return sceneObject ? sceneObject->GetLocal() : IdentityTransform();
}
void* ObjectVarAnimController(const ape::ApeAnimScriptObjectVar* var) { return var->GetAnimController(); }
void BinocucomSetObjectMaterial(void* binocucom, ape::ApeRefCounted* geometry, uint32_t material)
{
    if (binocucom && geometry)
        static_cast<components::BinocucomComponent*>(static_cast<entity::EntityComponent*>(binocucom))->AddScanObject(geometry, material);
}

void* AnimControllerFindLayer(void* controller, int32_t layer)
{
    return static_cast<anim::AnimController*>(controller)->FindLayer(uint32_t(layer));
}
float AnimLength(const void* anim) { return static_cast<const anim::AnimLayer*>(anim)->Duration(); }
void AnimSetTime(void* anim, float time) { static_cast<anim::AnimLayer*>(anim)->SetLocalTime(time); }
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
void EntitySetAnimElapsed(WorldObject* entity, float time, bool normalized, int32_t anim)
{
    AsEntity(entity)->SetAnimElapsed(time, normalized, uint32_t(anim));
}

void CameraAddShake(const SequenceShakeParams& params)
{
    if (game::FxManager* fx = game::GetFxManager())
        fx->AddCameraShake(ToCameraShake(params));
}

void* CharacterSpecialComponent(WorldObject* character)
{
    return character ? entity::EntityComponent25(AsEntity(character)) : nullptr;
}
void SpecialSetDirection(void* special, const ape::Vec3& direction)
{
    ape::Vec3& reference = AsShooting(special)->headingReference;
    reference = {direction.x, direction.y, direction.z, reference.pad};
}
void SpecialSetAngle(void* special, float angle) { AsShooting(special)->maxHeading = angle; }
void SpecialSetEnabled(void* special, bool enabled) { AsShooting(special)->lockOnAlways = enabled; }
void CharacterSetSkipAnim(WorldObject* character, bool skip)
{
    constexpr int kAbility_BallRoll = 0x44;
    constexpr uint64_t kClass_8000 = 0x8000;
    constexpr uint32_t kComp_BallRoll = 0x2D;
    constexpr int kState_BallRoll = 6;
    auto* c = static_cast<entity::Character*>(AsEntity(character));
    if (!c->AbilityUsable(kAbility_BallRoll) || (c->classBits & kClass_8000) || !c->GetComponent(kComp_BallRoll))
        return;
    c->SetState(0, kState_BallRoll);
    if (auto* flags = reinterpret_cast<uint32_t*>(c->StateData(0)))
        *flags = skip ? (*flags | 0x80000000u) : (*flags & 0x7FFFFFFFu);
}

bool EntityIsSentryLight(const WorldObject* entity)
{
    return entity && (AsEntity(entity)->typeBits[1] & 0x08000000u) != 0;
}
void SentryLightSetEnabled(WorldObject* light, bool enable) { AsSentryLight(light)->SetOn(enable); }
void SentryLightSetLocked(WorldObject* light, bool locked)
{
    constexpr uint32_t kLight_Locked = 1u << 26;
    uint32_t& flags = AsSentryLight(light)->lightFlags;
    flags = locked ? (flags | kLight_Locked) : (flags & ~kLight_Locked);
}
void FxKillEntityEffects(WorldObject* entity)
{
    if (game::FxManager* fx = game::GetFxManager())
        fx->KillEntityEffects(AsEntity(entity));
}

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
void EntitySetCollisionDisabled(WorldObject* entity, bool disabled, int32_t index)
{
    AsEntity(entity)->SetFlag80(disabled, index);
}
void* EntityFindComponentById(WorldObject* entity, uint32_t id)
{
    return entity ? AsEntity(entity)->FindComponentById(id) : nullptr;
}
bool ComponentIsEnabled(const void* component) { return static_cast<const entity::EntityComponent*>(component)->enabled; }
void ComponentSetEnabled(void* component, bool enabled)
{
    static_cast<entity::EntityComponent*>(component)->SetOption(enabled);
}
const char* EntityDebugName(WorldObject* entity) { return entity ? AsEntity(entity)->GetDebugName() : ""; }

CharacterCollectInfo CharacterDefCollectInfo(const WorldObject* character)
{
    CharacterCollectInfo info;
    if (const auto* def = static_cast<const entity::CharacterDef*>(AsEntity(character)->def)) {
        info.values[0] = int32_t(def->collectFreezeScreen);
        info.values[1] = int32_t(def->collectCamAnim);
        info.values[2] = int32_t(def->itemAttachPart);
        info.vectors[0] = def->itemAttachOffset;
        info.vectors[1] = def->itemAttachRotation;
    }
    return info;
}
void EntitySetEnabledState(WorldObject* entity, bool enabled)
{
    static_cast<objects::TriggerBase*>(AsEntity(entity))->SetEnabled(enabled);
}
void EntitySetVisibilityDeferred(WorldObject* entity, bool visible, bool deferred)
{
    AsEntity(entity)->SetVisibilityDeferred(visible, deferred);
}
int EntityChildCount(const WorldObject* entity)
{
    const auto* children = entity ? AsEntity(entity)->children : nullptr;
    return children ? int(children->Count()) : 0;
}
WorldObject* EntityChildAt(const WorldObject* entity, int index)
{
    return ToWorldObject((*AsEntity(entity)->children)[uint32_t(index)].child);
}
uint32_t EntityScriptState(WorldObject* entity) { return AsEntity(entity)->GetScriptStateHash(); }
void EntitySetScriptState(WorldObject* entity, uint32_t state, bool flag)
{
    AsEntity(entity)->SetTimeScale(state, flag);
}
bool EntityIsGadgetObject(const WorldObject* entity)
{
    return entity && (AsEntity(entity)->typeBits[1] & 0x00080000u) != 0;
}
void GadgetObjectSetState(WorldObject* entity, uint32_t state)
{
    static_cast<entity::GadgetActor*>(AsEntity(entity))->PlaySlotByName(state);
}
void EntitySetNoTarget(WorldObject* entity, bool noTarget)
{
    entity::Entity* e = AsEntity(entity);
    const auto assign = [noTarget](auto& word, uint32_t bit) {
        using Word = std::remove_reference_t<decltype(word)>;
        word = Word(noTarget ? (uint32_t(word) | bit) : (uint32_t(word) & ~bit));
    };
    if (e->typeBits[0] & 0x04u)
        assign(static_cast<entity::ActorEntity*>(e)->actorFlags, 1u << 30);
    if (e->typeBits[0] & 0x20u)
        assign(static_cast<entity::ItemBase*>(e)->targetFlags, 1u << 7);
    if (e->typeBits[1] & 0x20000u)
        assign(static_cast<entity::PushBlock*>(e)->blockFlags, 1u << 15);
}
void EntitySetVisible(WorldObject* entity, bool visible, bool immediate, bool children, bool components)
{
    AsEntity(entity)->SetVisible(visible, immediate, children, components);
}

int GameWorldAllocScreenFilter()
{
    // NOTE: the console does not check the queue's size (four fades).
    if (!g_game || g_game->desaturation.count >= DesaturationQueue::kMaxFades)
        return DesaturationQueue::kMaxFades - 1;
    return int(g_game->desaturation.count++);
}
DesaturationFade& GameWorldScreenFilter(int index)
{
    static DesaturationFade s_noGame;
    return g_game ? g_game->desaturation.fades[index] : s_noGame;
}
void EntitySetAlpha(WorldObject* entity, uint8_t alpha, bool flag)
{
    AsEntity(entity)->SetAlpha(alpha, flag, true, false);
}
bool ObjectIsLight(const ape::ApeRefCounted* object)
{
    const ape::world::ApeObj* sceneObject = AsSceneObject(object);
    return sceneObject && sceneObject->GetType() == ape::world::kObjType_LightInstance;
}
void LightSetIntensity(ape::ApeRefCounted* light, float intensity) 
{
    // Stored as its square root; the renderer squares it.
    constexpr int32_t kLightType_Local = 2;
    auto* instance = static_cast<ape::world::ApeLightInstance*>(AsSceneObject(light));
    const float value = std::sqrt(intensity);
    if (instance->m_intensity == value)
        return;
    instance->m_intensity = value;
    if (instance->m_lightType != kLightType_Local)
        ape::world::MarkAllLightsChanged();
    instance->OnBoundsChanged();
}
void LightSetColor(ape::ApeRefCounted* light, const ape::xml::Color8& color) 
{
    constexpr float kByte = 1.0f / 255.0f;
    auto* instance = static_cast<ape::world::ApeLightInstance*>(AsSceneObject(light));
    instance->m_color.x = color.r * kByte;
    instance->m_color.y = color.g * kByte;
    instance->m_color.z = color.b * kByte;
    instance->OnBoundsChanged();
}
void GeometrySetAlpha(ape::ApeRefCounted* geometry, uint8_t alpha, bool flag)
{
    AsSceneObject(geometry)->SetOpacity(alpha, flag);
}
void* GeometryFindMaterial(ape::ApeRefCounted* geometry, uint32_t materialName)
{
    return FindGeomMaterial(AsSceneObject(geometry), materialName);
}
void GeometrySetTint(ape::ApeRefCounted* geometry, const ape::xml::Color8& color)
{
    auto* object = static_cast<ape::world::ApeRenderObj*>(AsSceneObject(geometry));
    object->m_color[0] = color.r;
    object->m_color[1] = color.g;
    object->m_color[2] = color.b;
    object->m_color[3] = color.a;
}
void* FindLiveMaterial(uint32_t nameHash) { return agl::FindLiveMaterial(nameHash); }
void MaterialSetColor(void* material, const ape::xml::Color8& color) 
{
    constexpr float kByte = 1.0f / 255.0f;
    float* out = static_cast<agl::AglMaterial*>(material)->color0;
    out[0] = color.r * kByte;
    out[1] = color.g * kByte;
    out[2] = color.b * kByte;
    out[3] = color.a * kByte;
}
void GuiNodeSetColor(void* node, const ape::xml::Color8& color)
{
    static_cast<ape::ApeGuiObject*>(node)->SetColor(color);
}
void CharacterSetOverrideColor(WorldObject* character, bool active, const ape::xml::Color8& color)
{
    auto* c = static_cast<entity::Character*>(AsEntity(character));
    SetFlag(c->flags3C8, entity::Character::kFlag3C8_FadeB, active);
    StoreColor(c->fadeColor, color);
}

void GadgetObjectSetFlag(WorldObject* entity, bool value)
{
    uint32_t& flags = static_cast<entity::GadgetActor*>(AsEntity(entity))->sequenceFlags;
    flags = value ? (flags | (1u << 29)) : (flags & ~(1u << 29));
}
bool EntityIsGadgetTurret(const WorldObject* entity)
{
    return entity && (AsEntity(entity)->typeBits[1] & 0x02000000u) != 0;
}
void TurretAddTarget(WorldObject* turret, WorldObject* target) { AsTurret(turret)->AddTarget(AsEntity(target)); }
void TurretRemoveTarget(WorldObject* turret, WorldObject* target)
{
    AsTurret(turret)->SetOnlyTarget(AsEntity(target));
}
bool BinocucomIsVisible(void* binocucom)
{
    return binocucom && static_cast<components::BinocucomComponent*>(static_cast<entity::EntityComponent*>(binocucom))->IsVisible();
}
void* CharacterAnimController(void* character)
{
    return static_cast<components::AnimComponent*>(static_cast<entity::EntityComponent*>(character))->controller;
}
void* ScriptObjectAnimController(ape::ApeAnimScriptInstance* instance, uint32_t varName)
{
    return instance->GetObjectVarAnimController(varName);
}
float AnimSpeed(const void* anim) { return static_cast<const anim::AnimLayer*>(anim)->PlaybackSpeed(); }

uint64_t EntityClassBits(const WorldObject* entity) { return entity ? AsEntity(entity)->classBits : 0; }
bool EntityHasEffectOfType(const WorldObject* entity, int type)
{
    const entity::Entity* e = AsEntity(entity);
    for (entity::EntityComponent* c = e->GetComponent(entity::kComp_17); c; c = e->GetComponent(entity::kComp_17, c))
        if (static_cast<components::FxComponent*>(c)->CurrentMode() == uint32_t(type))
            return true;
    return false;
}
bool HasCurrentJob() { return CurrentJob() != nullptr; }
uint32_t CurrentJobName()
{
    const auto* job = static_cast<const game::Episode*>(CurrentJob());
    return job ? job->nameHash : 0;
}
void* GameStateFindJob(uint32_t jobName)
{
    const game::JobManager* manager = game::GetJobManager();
    return manager ? manager->FindEpisode(jobName) : nullptr;
}
int JobState(void* job) { return job ? static_cast<game::Episode*>(job)->State() : 0; }

CharacterRespawnInfo CharacterRespawn(const WorldObject* character)
{
    const auto* c = static_cast<const entity::Character*>(AsEntity(character));
    CharacterRespawnInfo info;
    info.point = c->restoreTransform;
    info.states[0] = c->restoreStates[0];
    info.states[1] = c->restoreStates[1];
    info.states[2] = c->field_282[0];
    info.states[3] = c->field_282[1];
    return info;
}
void* GameStateCurrentSafe()
{
    const game::JobManager* manager = game::GetJobManager();
    return manager ? manager->CurrentEpisode() : nullptr;
}
int SafeState(void* safe) { return safe ? static_cast<game::Job*>(safe)->SafeState() : -1; }

void HudSetPlayerHealthMeter(int /*player*/, const char* text)
{
    // NOTE: the HUD keeps one health meter; the player index is not used.
    hud::RequestScreen(false, text);
}
void HudShowHealthMeter(WorldObject* entity, uint32_t meter) { hud::AddMeterFor(AsEntity(entity), meter); }
void HudHideHealthMeter(WorldObject* entity) { hud::RemoveMeterOf(AsEntity(entity)); }
void HudSetText(void* hud, const char* text, int32_t index)
{
    hud::SetFieldText(static_cast<hud::HudObject*>(hud), text, uint32_t(index));
}
void* CurrentJob()
{
    const game::JobManager* manager = game::GetJobManager();
    return manager ? manager->instance : nullptr;
}

bool EntityIsInputMover(const WorldObject* entity) { return entity && (AsEntity(entity)->typeBits[2] & 1u) != 0; }
void InputMoverSetPoints(WorldObject* mover, float points, bool flag)
{
    static_cast<entity::InputMoverActor*>(AsEntity(mover))->SetPoints(points, flag);
}
void InputMoverReset(WorldObject* mover) { AsEntity(mover)->ResetState(); }
bool EntityHasListener(const WorldObject* entity) { return entity && AsEntity(entity)->listener; }
void DecibelMeterTrigger(WorldObject* meter)
{
    if (auto* boss = dynamic_cast<ai::MsDecibelAI*>(AsEntity(meter)->listener))
        boss->Start();
}
float EntityHealth(const WorldObject* entity)
{
    return static_cast<const entity::ScriptedEntity*>(AsEntity(entity))->maxHealth;
}
void EntityApplyDamage(WorldObject* entity, float amount)
{
    static_cast<entity::ScriptedEntity*>(AsEntity(entity))->Damage(amount, nullptr, 0);
}
void EntityRelease(WorldObject* entity, bool kill) { AsEntity(entity)->Release(kill); }

void EntityApplyOverrideColor(WorldObject* entity, bool enabled, const ape::xml::Color8& color)
{
    entity::Entity* e = AsEntity(entity);
    const uint32_t types = e->typeBits[0];
    if (types & 0x08u) {
        auto* character = static_cast<entity::Character*>(e);
        SetFlag(character->flags3C8, entity::Character::kFlag3C8_FadeA, enabled);
        StoreColor(character->fadeColor, color);
    }
    // The blinking props: on only while they live, off restarts the timer.
    const auto flash = [&](auto* target) {
        target->flashing = enabled && target->health > 0.0f;
        StoreColor(target->flashFade, color);
    };
    const auto flashTimed = [&](auto* target) {
        flash(target);
        if (!enabled)
            target->flashTime = 0.0f;
    };
    if (types & 0x800u)
        flash(static_cast<entity::AlterEgoEntity*>(e));
    if (types & 0x200u)
        flashTimed(static_cast<entity::SystemCrackerDrone*>(e));
    if (types & 0x400u)
        flashTimed(static_cast<entity::CompoundEntity*>(e));
    if (types & 0x100u)
        flashTimed(static_cast<entity::SystemCrackerShip*>(e));
    if (e->typeBits[2] & 0x2000u) {
        auto* vehicle = static_cast<objects::SimpleWheeledVehicle*>(e);
        vehicle->fadeActive = enabled;
        StoreColor(vehicle->fadeColor, color);
    }
}

void BinocucomScanObject(void* binocucom, ape::ApeRefCounted* geometry)
{
    if (binocucom && geometry)
        static_cast<components::BinocucomComponent*>(static_cast<entity::EntityComponent*>(binocucom))->RemoveScanObject(geometry);
}
void AnimSetSpeed(void* anim, float speed) { static_cast<anim::AnimLayer*>(anim)->SetPlaybackSpeed(speed); }
bool AnimIsLooping(const void* anim)
{
    return (static_cast<const anim::AnimLayer*>(anim)->flags & anim::AnimLayer::kFlag_Looping) != 0;
}
void AnimJumpToEnd(void* anim)
{
    // The module's hold listener keeps a clip playing backwards on its frame.
    static_cast<anim::AnimLayer*>(anim)->AddControlListener(anim::HoldListener());
}
uint8_t EntityPlayerByte(const WorldObject* entity) { return uint8_t(AsEntity(entity)->flags >> 24); }
void GameWorldPostEvent(uint8_t player, const GameEvent& event)
{
    if (g_game)
        g_game->RecordEvent(player, event);
}

void EntityListenerSetState(WorldObject* entity, uint32_t state, uint32_t clip, uint32_t target, float value)
{
    if (auto* controller = dynamic_cast<ai::AIController*>(AsEntity(entity)->listener))
        controller->OnScriptCommand(state, clip, target, value);
}
void* EntityFindComponentOfType(WorldObject* entity, uint32_t type)
{
    return entity ? AsEntity(entity)->GetComponent(type) : nullptr;
}
components::ProcAnimComponent& ChainParams(void* chainComponent)
{
    return *static_cast<components::ProcAnimComponent*>(static_cast<entity::EntityComponent*>(chainComponent));
}
ape::Matrix34 PointInstanceTransform(const WorldObject* point) { return point ? AsSceneObject(point)->GetWorld() : IdentityTransform(); }
void GameWorldSetPlayerSpawn(int player, const ape::Matrix34& transform)
{
    if (g_game)
        g_game->PlacePlayer(uint32_t(player), transform);
}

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
    // NOTE: a character (type bit 3) whose state
    // layer 0 is 0 also gets the new forward axis in its state data (+0x14);
    // the port's characters read their facing from the transform.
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

bool SpawnerRandomFieldPoint(const void* spawner, ape::Vec3& point)
{
    return static_cast<const Spawner*>(spawner)->RandomSpawnPoint(point);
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
void EntitySetAnimPaused(WorldObject* entity, uint32_t layer, bool paused)
{
    AsEntity(entity)->SetAnimPaused(layer, paused);
}
void* ObjectDef(const ape::ApeRefCounted* object)
{
    const ape::world::ApeObj* sceneObject = AsSceneObject(object);
    return sceneObject ? sceneObject->GetDef() : nullptr;
}
void* FindLevelDef(uint32_t nameHash) { return ape::world::FindDef(nameHash, 0); }
int DefKind(const void* def) { return def ? int(static_cast<const ape::world::ApeDef*>(def)->GetType()) : -1; }
void ObjectSetDef(ape::ApeRefCounted* object, void* def) { AsSceneObject(object)->SetDef(static_cast<ape::world::ApeDef*>(def)); }
void EntityRefreshRenderComponents(WorldObject* entity)
{
    // Moving eyes: their materials belong to the new geometry.
    constexpr uint32_t kComp_ProcEyes = 0x10;
    entity::Entity* e = AsEntity(entity);
    for (entity::EntityComponent* c = e->GetComponent(kComp_ProcEyes); c; c = e->GetComponent(kComp_ProcEyes, c))
        static_cast<components::ProcEyesComponent*>(c)->SwapMaterials(0);
}
void EntitySwapWeapon(WorldObject* entity, uint32_t component, float speed, float interval1, float interval2,
                      float angle, bool forceReset)
{
    reinterpret_cast<entity::Entity*>(entity)->SwapWeapon(component, speed, interval1, interval2, angle, forceReset);
}
void TurretResetAim(WorldObject* turret) { AsTurret(turret)->ResetAim(); }

void* FindEntityDefByName(uint32_t nameHash) { return nameHash ? entity::FindEntityDef(nameHash) : nullptr; }
uint32_t EntityDefNameOf(const void* def) { return def ? static_cast<const entity::EntityDef*>(def)->nameHash : 0; }
bool EntityHasClass2Flag(const WorldObject* entity, uint32_t mask)
{
    return entity && (AsEntity(entity)->typeBits[2] & mask) != 0;
}
void CharacterSwapDef(WorldObject* character, void* def, bool deferred)
{
    static_cast<entity::Character*>(AsEntity(character))->SwapCharacter(static_cast<entity::EntityDef*>(def), deferred);
}
void VehicleSwapDef800(WorldObject* vehicle, void* def, bool /*deferred*/)
{
    static_cast<objects::WheeledVehicle*>(AsEntity(vehicle))
        ->ChangeDefinition(static_cast<objects::WheeledVehicleDef*>(static_cast<entity::EntityDef*>(def)));
}
void VehicleSwapDef2000(WorldObject* vehicle, void* def, bool /*deferred*/)
{
    static_cast<objects::SimpleWheeledVehicle*>(AsEntity(vehicle))
        ->ChangeDefinition(static_cast<objects::SimpleWheeledVehicleDef*>(static_cast<entity::EntityDef*>(def)));
}
void CharacterResetAfterSwap(WorldObject* character)
{
    entity::Entity* e = AsEntity(character);
    e->SetState(0, 0);
    if (entity::EntityComponent* physics = e->GetComponent00())
        static_cast<components::PhysicsComponent*>(physics)->SetMovementMode(1);
}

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
void* EntityCarryComponent(WorldObject* entity) { return entity ? entity::EntityCarry(AsEntity(entity)) : nullptr; }
bool CarryCanTake(void* carry, WorldObject* entity) { return AsReceptacle(carry)->CanAccept(AsEntity(entity)); }
void CarryTake(void* carry, WorldObject* entity) { AsReceptacle(carry)->Insert(AsEntity(entity), ape::Vec3{}, 0.0f, true); }

void* FindSplineDefByName(uint32_t nameHash)
{
    return ape::world::FindObject(nameHash, ape::world::kObjType_SplineInstance);
}
void SentryLightSetSpline(WorldObject* light, void* spline)
{
    AsSentryLight(light)->SetSpline(static_cast<ape::world::ApeSplineInstance*>(static_cast<ape::world::ApeObj*>(spline)));
}
void SentryLightReverse(WorldObject* light) { AsSentryLight(light)->ReversePatrol(); }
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
        {desc.flag28, components::kMarkerAlwaysShown}, {desc.flag27, components::kMarkerHidden},
        {desc.flag26, components::kMarkerNoFooter}, {desc.flag25, components::kMarkerNoArrow},
        {desc.flag24, components::kMarkerNoRadarBlip}, {desc.flag23, components::kMarkerArrowAlwaysShown},
    };
    for (const auto& option : options)
        marker->flags78 = option.on ? (marker->flags78 | option.bit) : (marker->flags78 & ~option.bit);
    return true;
}

} // namespace levels
} // namespace sly

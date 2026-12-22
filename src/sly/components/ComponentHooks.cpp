// openTIT - Calls of the component code into other systems (see ComponentHooks.h).
#include "sly/components/ComponentHooks.h"
#include "agl/AglResources.h"
#include "agl/AglTexture.h"
#include "ape/world/ApeDefTypes.h"
#include "ape/world/ApeRenderNode.h"
#include "sly/components/ShootingComponent.h"
#include "sly/entity/ActorEntities.h"
#include "sly/entity/ActorVariants.h"
#include "sly/entity/Character.h"
#include "sly/entity/PhysicalEntity.h"
#include "sly/entity/PhysicsHooks.h"
#include "sly/entity/PropEntities.h"
#include "sly/game/AppRuntime.h"
#include "sly/game/goals/Goal.h"
#include "sly/game/goals/JobManager.h"
#include "sly/objects/HoverVehicle.h"
#include "sly/objects/SimpleWheeledVehicle.h"
#include "sly/objects/TypewriterLabel.h"
#include "sly/objects/WheeledVehicle.h"
#include "ape/world/ApeProcAnim.h"
#include "sly/components/Binocucom.h"
#include "sly/components/WeaponComponent.h"
#include "sly/components/RadarComponent.h"
#include "sly/tuning/GameTuning.h"
#include "sly/tuning/GoalTuning.h"
#include "sly/game/GameMessages.h"
#include "sly/game/ObjectHelpers.h"
#include "sly/game/SlyGame.h"
#include "sly/game/hud/HudManager.h"
#include "sly/game/goals/JobManager.h"
#include "sly/entity/GameCamera.h"
#include "sly/camera/CameraModes.h"

#include "ape/anim/ApeAnimClip.h"
#include "sly/anim/AnimController.h"

#include "sly/entity/Entity.h"
#include "sly/entity/PhysicsHooks.h"
#include "sly/entity/PropEntities.h"
#include "sly/entity/MiscEntities.h"
#include "sly/entity/PhysicalEntity.h"

#include "sly/levels/ai/AIBossGrizz.h"
#include "sly/levels/ai/AIBehaviours.h"
#include "sly/levels/ai/AIController.h"
#include "sly/components/Components.h"
#include "sly/components/PhysicsComponent.h"
#include "sly/physics/PhysicsWorld.h"
#include "sly/entity/Character.h"
#include "sly/entity/TunableBlocks.h"
#include "ape/world/ApeDrawObject.h"
#include "ape/world/ApeInstances.h"
#include "agl/AglResources.h"
#include "agl/AglTexture.h"
#include "agl/AglResources.h"
#include "agl/AglTexture.h"
#include "ape/world/ApeDefTypes.h"
#include "ape/world/ApeWorldHooks.h"
#include "ape/sys/ApeCallBuffer.h"
#include "sly/frame/FrameServices.h"

namespace sly {
namespace components {

void* LevelPhysicsWorld() { return physics::CurrentWorld(); }


// The ControlAI component of a buddy is fed by its PlayerAI (0x000250A0).
void AIBrainFillInput(void* brain, void* input)
{
    auto* listener = static_cast<entity::EntityListener*>(brain);
    if (auto* buddy = dynamic_cast<levels::ai::PlayerAI*>(listener))
        buddy->FillControlInput(*static_cast<ControlComponent::Input*>(input));
}
void* FindAnimTree(uint32_t nameHash) { return anim::FindAnimTree(nameHash); }
ape::anim::AnimClipManager* GameAnimClipManager() { return ape::anim::g_animClipManager; }
void AnimControllerBuildLayers(anim::AnimController* controller, void* tree)
{
    controller->BuildLayers(static_cast<const anim::AnimTree*>(tree));
}
void* FindAnimBlendMap(uint32_t nameHash) { return anim::FindAnimBlendMap(nameHash); }
agl::AglMaterial* GeomFindMaterial(ape::world::ApeObj* geom, uint32_t name) { return FindGeomMaterial(geom, name); }
void QueueWorldCallback(int list, void* callback, void* context, entity::Entity* owner)
{
    if (g_game)
        g_game->AddCallback(list, callback, context, owner);
}
void DequeueWorldCallback(int list, void*, void* context, entity::Entity* owner)
{
    if (g_game)
        g_game->RemoveCallback(list, context, owner);
}

// HUD elements of the markers (0x00367900, 0x00362BEC, 0x0036325C, slot SetActive).
void* HudCloneObject(uint32_t source, uint32_t name) { return hud::CloneElementByName(source, name); }
uint32_t HudObjectAnimState(void* object) { return static_cast<hud::HudObject*>(object)->animState >> 1; }
void HudObjectHideNow(void* object) { static_cast<hud::HudObject*>(object)->HideNow(); }
void HudObjectShow(void* object, bool a, bool intro, bool b) { static_cast<hud::HudObject*>(object)->Show(a, intro, b); }
void HudObjectSetActive(void* object, bool active) { static_cast<hud::HudObject*>(object)->SetActive(active); }
void GameWorldForgetColorOverride(MarkerColorOverride& record)
{
    if (g_game)
        g_game->RemoveCallback(6, &record, nullptr);
}
// The geometry of `object` is redrawn with `material` on every part when the
// first part of its top LOD has a flagged material (kFlag_20); geometry
// children are handled the same way.
// @func 0x002BB768 QueueMaterialOverrideDraw
void QueueMaterialOverrideDraw(ape::world::ApeObj* object, agl::AglMaterial* material)
{
    const auto& hooks = ape::world::g_worldRenderHooks;
    auto* def = static_cast<ape::world::ApeGeomDef*>(object->GetDef());
    ape::world::AglMesh* mesh = def->m_lods[0].mesh;
    const bool flagged = (hooks.getMeshPartMaterialFlags(mesh, 0) & agl::AglMaterial::kFlag_20) != 0;
    FrameBufferPair* buffers = g_game ? g_game->openPassBuffers : nullptr;
    if (flagged && buffers && buffers->current) {
        ape::ApeCallBuffer* calls = buffers->current;
        auto* renderObj = static_cast<ape::world::ApeRenderObj*>(object);
        const uint16_t partCount = hooks.getMeshPartCount(mesh);

        ape::world::ApeDrawRequest request;
        request.obj = renderObj;
        request.bucket = renderObj->m_lodField;
        auto** materials = static_cast<agl::AglMaterial**>(calls->AllocData(partCount * sizeof(agl::AglMaterial*)));
        for (uint16_t i = 0; i < partCount; ++i)
            materials[i] = material;
        request.materials = materials;
        request.flags = 0xFFFFFFFFu;
        // The draw carries the material colour as RGBA bytes.
        for (int i = 0; i < 4; ++i)
            request.extraData[i] = uint8_t(int(material->color0[i] * 255.0f));
        request.extraSize = 4;
        request.lod = 0;
        request.alpha = 0xFF;
        // NOTE: the console stores the part count in the mode byte (every
        // entry is the same material, so any count above one draws per part).
        request.materialMode = uint8_t(partCount);
        calls->PushWithData(&ape::world::DrawRequestCallback, &request, sizeof(request));
    }
    for (ape::world::ApeObj* child = object->GetFirstChild(); child; ) {
        ape::world::ApeObj* next = child->GetNextSibling();
        if (child->GetType() == ape::world::kObjType_GeomInstance)
            QueueMaterialOverrideDraw(child, material);
        child = next;
    }
}
void MaterialRelease(void* material) { static_cast<agl::AglMaterial*>(material)->Release(); }

ape::ApeAnimScriptInstance* EntityStartScript(entity::Entity* entity, ape::ApeAnimScript* script)
{
    return entity ? entity->StartScript(script, 0, true) : nullptr;
}
void EntitySetBusy(entity::Entity* entity, bool busy) { entity->SetBusyFlag(busy); }
ape::ApeRefCounted* EntityScriptObject(entity::Entity* entity) { return entity ? entity->object : nullptr; }
bool PickupDelayCollection(entity::Entity* pickup, float seconds)
{
    auto* item = static_cast<entity::TargetableCLinked*>(pickup);
    item->field_24C = seconds;
    item->targetFlags = seconds > 0.0f ? uint16_t(item->targetFlags | 0x40u) : uint16_t(item->targetFlags & ~0x40u);
    item->linkedFlags |= entity::TargetableCLinked::kLinked_Dropped;
    return item->LinkedDef()->field_1B4 != 0;
}
uint32_t GadgetMode(entity::EntityComponent* gadget)
{
    return gadget ? static_cast<BinocucomComponent*>(gadget)->Mode() : 0;
}

void ListenerJoinGroup(GameEventListener* listener, uint32_t group)
{
    RegisterListener(listener, group, false);
}
void ListenerLeaveGroups(GameEventListener* listener)
{
    UnregisterListener(listener, false);
}
// The layer of the entity's rigid body.
void EntitySetRenderLayer(entity::Entity* entity, uint32_t layer)
{
    if (void* body = entity->GetRigidBody())
        entity::RigidBodySetCollisionLayer(body, layer);
}

ape::world::ApeObj* MarkerGeometry(uint32_t geomName)
{
    if (ape::world::ApeObj* placed = ape::world::FindGeomInstance(geomName)) {
        placed->SetVisible(true, true);
        return placed->Clone(7);
    }
    ape::world::ApeDef* def = ape::world::FindDef(geomName, ape::world::kObjType_GeomDef);
    return def ? ape::world::CreateGeomInstance(def, false) : nullptr;
}
void* EntityFindLocator(entity::Entity* entity, uint32_t name)
{
    ape::world::ApeDef* def = entity->object ? entity->object->GetDef() : nullptr;
    return def && def->m_locators ? def->m_locators->Find(name) : nullptr;
}

// The parser lives with the AI component (sly/levels/ai/AIBossGrizz.cpp).
entity::ComponentDesc* ParseBossGrizzComponentDescHook(ape::xml::XmlElement* root, ape::xml::XmlElement* elem,
                                                       uint8_t scope)
{
    return levels::ai::ParseBossGrizzComponentDesc(root, elem, scope);
}

void SkinWeaponMuzzle(entity::EntityComponent* skin, ape::Matrix34& muzzle, uint32_t slot)
{
    if (!skin)
        return;
    WeaponComponent::Shot shot;
    shot.frame = muzzle;
    ape::Matrix34 aim = muzzle;
    shot.aim = &aim;
    static_cast<WeaponComponent*>(skin)->MuzzleFrame(shot, slot, nullptr);
    muzzle = shot.frame;
}
// The attach point is a body of the entity's physics world; its frame is the
// rigid body's transform (identity when the entity handed out nothing).
ape::Matrix34 AttachPointTransform(const void* attachPoint)
{
    const auto* object = static_cast<const physics::WorldObject*>(attachPoint);
    if (const physics::Body* body = object ? const_cast<physics::WorldObject*>(object)->AsBody() : nullptr)
        return body->Transform();
    return ape::Matrix34{{1.0f, 0.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 1.0f, 0.0f},
                         {0.0f, 0.0f, 0.0f, 1.0f}};
}
uint32_t SkinActiveWeaponSlot(entity::EntityComponent* skin) { return skin ? static_cast<WeaponComponent*>(skin)->nextWeapon : 0; }
// No collision group and no target entity; the projectile aims at the
// frame `target` and does not keep its speed.
entity::Entity* SpawnWeaponProjectile(float speed, entity::EntityDef* def, entity::Entity* owner,
                                      const ape::Matrix34& transform, const ape::Vec3& velocity,
                                      const ape::Matrix34& target)
{
    return entity::SpawnProjectile(speed, def, owner, transform, velocity, 0, nullptr, &target, false);
}
void* FindPointInstance(uint32_t name)
{
    return ape::world::FindObject(name, ape::world::kObjType_PointInstance);
}
const ape::Matrix34& PointInstanceTransform(void* point)
{
    return static_cast<ape::world::ApeObj*>(point)->GetWorld();
}
void TurretAimAt(entity::Entity* turret, const ape::Vec3& point)
{
    static_cast<entity::SoundActorB17270*>(turret)->AimAt(point);
}
bool TurretIsAimed(entity::Entity* turret) { return static_cast<const entity::SoundActorB17270*>(turret)->IsAimed(); }

namespace {
constexpr uint32_t kProp_OwnerType = 0xA734004Du;     // "OwnerType"
constexpr uint32_t kProp_OwnerPtr = 0x91C7CF5Bu;      // "OwnerPtr"
constexpr uint32_t kOwnerType_Entity = 0x7A30D7E3u;   // "Entity"
constexpr uint32_t kInteractionLayer = 0x19;
} // namespace

void* CreateInteractionBody(const char* name, const ape::Vec3& position, entity::Entity* owner)
{
    physics::BodyInfo info;
    info.shape = physics::Shape::MakeSphere(0.5f);
    info.motionType = physics::MotionType::Fixed;
    info.transform.translation = position;
    info.filterInfo = physics::MakeFilterInfo(kInteractionLayer, 0);
    auto* body = new physics::Body(info);
    body->SetName(name);
    body->SetProperty(kProp_OwnerType, kOwnerType_Entity);
    body->SetProperty(kProp_OwnerPtr, reinterpret_cast<uintptr_t>(owner));
    physics::EnsureWorld().Add(body);
    return static_cast<physics::WorldObject*>(body);
}

void ReleaseInteractionBody(void* object)
{
    auto* body = static_cast<physics::WorldObject*>(object);
    if (!body)
        return;
    if (physics::World* world = body->GetWorld())
        world->Remove(body);
    body->RemoveProperty(kProp_OwnerType);
    body->RemoveProperty(kProp_OwnerPtr);
    body->RemoveReference();
}

void* ContactRemovedEventBody(const void* event, int index) { return entity::ContactEventBody(event, index); }
void RigidBodySetPositionAndRotation(void* object, const ape::Vec3& position, const ape::Vec4& rotation)
{
    auto* body = object ? static_cast<physics::WorldObject*>(object)->AsBody() : nullptr;
    if (body)
        body->SetPositionAndRotation(position, rotation);
}
// The engine's procedural animation (ape/world/ApeProcAnim.h, 0x0057C408).
void RenderNodeAnimate(float dt, void* renderNode, ape::Matrix34& out)
{
    ape::world::AnimateProcAnim(*static_cast<ape::world::ApeRenderNode*>(renderNode), dt, out);
}
// The body's maximum angular velocity.
void RigidBodySetHalf19B(void* object, float value)
{
    if (auto* body = object ? static_cast<physics::WorldObject*>(object)->AsBody() : nullptr)
        body->SetMaxAngularVelocity(value);
}
float RigidEntityMass(entity::Entity* entity)
{
    return static_cast<entity::TargetableCBase*>(entity)->Mass();
}
void RigidEntitySetMass(entity::Entity* entity, float mass)
{
    static_cast<entity::TargetableCBase*>(entity)->SetMass(mass);
}
ape::Vec3 PhysicsWorldGravity()
{
    const physics::World* world = physics::CurrentWorld();
    return {0.0f, world ? world->Gravity() : -9.81f, 0.0f, 0.0f};
}
// NOTE: a halfword inside Havok's motion state the PC body does not have.
void RigidBodyClearHalf1FE(void*) {}
void RenderNodeBoundsSetFlag20(ape::world::ApeObj* object)
{
    if (ape::world::ApeRenderNode* node = object->GetRenderNode())
        ape::world::GetRenderNodeBounds(node)->flags1C |= 0x20;
}

// The actor's keyframed bodies are left alone from then on.
void EntityTypeBit2MarkFloating(entity::Entity* entity)
{
    static_cast<entity::ActorEntity*>(entity)->field_18C |= int32_t(0x80000000u);
}

// The physics component (type 0, entity slot 16; sly/components/PhysicsComponent).
namespace {
const PhysicsComponent* AsPhysics(const entity::EntityComponent* component)
{
    return static_cast<const PhysicsComponent*>(component);
}
} // namespace
// The rigid body of the character body (+0x20); the port's component holds
// the body itself.
// @func 0x00252940 PhysicsComponent::GetRigidBody
void* PhysicsComponentBody(entity::EntityComponent* physics)
{
    return physics ? AsPhysics(physics)->body : nullptr;
}
uint32_t PhysicsComponentFilterInfo(entity::EntityComponent* physics)
{
    return physics ? AsPhysics(physics)->filterInfo : 0;
}
ape::Vec3 PhysicsComponentPosition(entity::EntityComponent* physics)
{
    return physics ? AsPhysics(physics)->position : ape::Vec3{0.0f, 0.0f, 0.0f, 0.0f};
}
bool PhysicsComponentHasSupport(entity::EntityComponent* physics)
{
    return physics && AsPhysics(physics)->body != nullptr;
}
ape::Vec3 PhysicsComponentSupportOffset(entity::EntityComponent* physics)
{
    return physics ? AsPhysics(physics)->supportOffset : ape::Vec3{0.0f, 0.0f, 0.0f, 0.0f};
}
// 0x0026A42C is PhysicsComponent::CollisionSize (its y is the collision height).
ape::Vec3 PhysicsComponentUp(entity::EntityComponent* physics)
{
    return physics ? AsPhysics(physics)->CollisionSize() : ape::Vec3{0.0f, 1.0f, 0.0f, 0.0f};
}

void RadarRequestRefresh(entity::EntityComponent* radar)
{
    if (radar)
        static_cast<RadarComponent*>(radar)->pathsVisible = true;
}
// The path guide is entity::ScriptedObjectB193C8 (sly/entity/RadarGuide.cpp).
void RadarGuideHide(entity::Entity* guide)
{
    constexpr uint32_t kHiddenTimeScale = 0x8B3BD7A1u;   // NOTE: value handed to slot 32 as on the console
    if (!guide)
        return;
    static_cast<entity::ScriptedObjectB193C8*>(guide)->SetGuideAlpha(0, false);
    guide->SetTimeScale(kHiddenTimeScale, true);
}
bool HudCoinCounterLocked() { return hud::TextOverride().active; }
bool ListenerHitLocked(const entity::EntityListener* listener)
{
    const auto* controller = dynamic_cast<const levels::ai::AIController*>(listener);
    return controller && (controller->flags1 & levels::ai::AIController::kF1_HitLocked);
}
// The input of whoever controls the owner: the radar action (24) of a
// character, action 0 of a hovering vehicle, 24 of a wheeled one and 10 of a
// simple wheeled one.
bool RadarButtonHeld(entity::Entity* owner, bool* held)
{
    entity::EntityComponent* source = nullptr;
    uint32_t action = 24;
    if (owner->typeBits[0] & 0x8u)
        source = static_cast<entity::Character*>(owner)->field_17C;
    else if (owner->typeBits[2] & 0x800u)
        source = static_cast<objects::WheeledVehicle*>(owner)->controller;
    else if (owner->typeBits[2] & 0x2000u) {
        source = static_cast<objects::SimpleWheeledVehicle*>(owner)->controller;
        action = 10;
    } else if (owner->typeBits[2] & 0x1000u) {
        source = static_cast<objects::HoverVehicle*>(owner)->controller;
        action = 0;
    }
    const auto* input = source ? static_cast<const ControlComponent::Input*>(source->DataBlockB()) : nullptr;
    if (!input)
        return false;
    *held = input->WentDown(action);
    return true;
}
int16_t* ProfileRadarActivations(uint8_t profile)
{
    return &game::ProfileProgress(profile).radarActivations;
}
float HudTreasureTextTime() { return g_goalTickerDisplayTime; }
void* SafeSourceEntity(const void* source)
{
    return source ? static_cast<const entity::InteractionComponent*>(source)->owner : nullptr;
}
void GeomMarkMaterialsTinted(ape::world::ApeObj* geometry)
{
    MarkGeomMaterials(geometry, agl::AglMaterial::kFlag_08);
}
void NamedHudColor(uint32_t name, const uint8_t fallback[4], uint8_t out[4])
{
    const ape::xml::Color8 color =
        CharacterHudColor(name, ape::xml::Color8{fallback[0], fallback[1], fallback[2], fallback[3]});
    out[0] = color.r;
    out[1] = color.g;
    out[2] = color.b;
    out[3] = color.a;
}
uint32_t RadarSafeMarkerDef() { return g_entityMarkerSafeDef.Get(); }
void SubtitleTextHold(ape::ApeGuiObject* text, bool hold)
{
    auto* label = static_cast<objects::TypewriterLabel*>(text);
    if (hold)
        ++label->paused;
    else if (label->paused > 0)
        --label->paused;
}
ape::ApeRefCounted* WorldObjectScriptRef(ape::world::ApeObj* object) { return object; }
bool ProjectileFinished(const entity::Entity* projectile)
{
    return static_cast<const entity::PhysicalEntity*>(projectile)->physState != entity::PhysicalEntity::kPhys_InWorld;
}
int PlayerComponent25State(entity::Entity* player)
{
    auto* shooting = static_cast<ShootingComponent*>(player->GetComponent(0x25));
    return shooting ? int(shooting->aim.GetState(0)) : -1;
}
void OwnerSetStepCount(entity::Entity* owner, int32_t count) { static_cast<entity::ActorGroup*>(owner)->field_1D4 = count; }
// The tracked goal's markers name what the binocucom looks for.
bool BinocucomHasInFullView(const entity::Entity* entity)
{
    game::JobManager* jobs = game::GetJobManager();
    if (!jobs || !jobs->trackedGoal)
        return false;
    goals::GoalMarkerList list;
    jobs->trackedGoal->CollectMarkers(&list);
    for (uint32_t i = 0; i < list.markers.Count(); ++i)
        if (list.markers[i].entity == entity && (list.markers[i].flags74 >> 24) != 0)
            return true;
    return false;
}
camera::BinocucomCameraMode* CreateBinocucomCameraMode(entity::Entity* camera, entity::Entity* player,
                                                       ape::world::ApeObj* viewPoint)
{
    if (!camera || !player)
        return nullptr;
    return new camera::BinocucomCameraMode(static_cast<entity::GameCamera*>(camera), player, viewPoint);
}
entity::Entity* GameCameraEntity()
{
    return g_game ? static_cast<entity::Entity*>(g_game->camera) : nullptr;
}
// Draw function 0x005A1524 (ape::world::DrawObjectCallback). NOTE: the console records the draw on the world's render call buffer; the
// PC renderer draws at once. The objects queued here are render objects
// (geometry instances).
void QueueObjectDraw(ape::world::ApeObj* object)
{
    if (object)
        ape::world::DrawObjectCallback(static_cast<ape::world::ApeRenderObj*>(object));
}
void RequestFrameCapture(agl::AglTexture* target) { AppRequestFrameCapture(1, &target->image); }

} // namespace components
} // namespace sly

namespace sly {
namespace components {
float NavAgentPathLength(void* agent)
{
    return levels::ai::NavAgentPathLength(static_cast<levels::ai::NavAgent*>(agent));
}
// The radar's guides are the path guide entities (ScriptedObjectB193C8).
void RadarGuideSetAnchor(entity::Entity* guide, const ape::Matrix34& frame)
{
    static_cast<entity::ScriptedObjectB193C8*>(guide)->SetAnchor(frame);
}
void RadarGuideSetAlpha(entity::Entity* guide, uint8_t alpha)
{
    static_cast<entity::ScriptedObjectB193C8*>(guide)->SetGuideAlpha(alpha, false);
}
} // namespace components
} // namespace sly

namespace sly {
namespace components {
ape::Matrix34 WeaponAimFrame(entity::EntityComponent* weapon, uint32_t point)
{
    ape::Matrix34 frame{};
    if (weapon)
        static_cast<WeaponComponent*>(weapon)->AimFrame(frame, point, nullptr);
    return frame;
}
// Launch type 1 (aimed, 0x000EEE80): the weapon's projectile flies the arc
// at the point's launch angle (or the weapon's field_4D4 when positive) onto
// the target. Type 2 (direct, 0x000EE710): it is shot at the muzzle speed.
entity::Entity* SpawnLaunchedProjectile(int launchType, entity::EntityComponent* weapon, uint32_t point,
                                        entity::Entity* target, const ape::Matrix34& muzzle, float muzzleSpeed)
{
    if (!weapon || (launchType != 1 && launchType != 2))
        return nullptr;
    const WeaponComponent* gun = static_cast<const WeaponComponent*>(weapon);
    const WeaponFirePoint& setup = gun->points[point];
    entity::ProjectileLaunch launch;
    launch.def = gun->weapons[point].projectile;
    launch.owner = gun->owner;
    launch.muzzle = muzzle;
    launch.target = target;
    launch.targetOffset = {0.0f, 0.0f, 0.0f, 0.0f};
    launch.group = gun->ownerGroup;
    if (launchType == 2) {
        launch.angleOrSpeed = muzzleSpeed;
        launch.leadTarget = setup.direct.predictPos;
        launch.highArc = setup.direct.flag1;
        return entity::LaunchDirectProjectile(launch);
    }
    launch.angleOrSpeed = gun->field_4D4 > 0.0f ? gun->field_4D4 : setup.aimed.launchAngle;
    launch.maxRange = setup.aimed.maxRange;
    launch.leadTarget = setup.aimed.predictPos;
    return entity::LaunchAimedProjectile(launch);
}
// Weapon shots keep their speed.
entity::Entity* SpawnHomingProjectile(float speed, entity::EntityDef* def, entity::Entity* owner,
                                      const ape::Matrix34& transform, const ape::Vec3& velocity, uint32_t group,
                                      entity::Entity* target, const ape::Matrix34* aim)
{
    return entity::SpawnProjectile(speed, def, owner, transform, velocity, group, target, aim, true);
}
// The type bit the projectile passes through (PhysicalEntity +0x25C).
void ProjectileSetTag(entity::Entity* projectile, uint32_t tag)
{
    static_cast<entity::PhysicalEntity*>(projectile)->ignoredTypeBit = tag;
}

// The shoulder settings block of the character's definition (CharacterDef +0x510).
const camera::ShoulderSettings* CharacterShoulderSettings(const entity::Entity* character)
{
    if (!character || !character->def)
        return nullptr;
    return &static_cast<const entity::CharacterDef*>(character->def)->shoulder.settings;
}
uint32_t ShooterCollisionGroup(entity::Entity* shooter)
{
    void* body = shooter ? shooter->GetRigidBody() : nullptr;
    return body ? entity::RigidBodyFilterInfo(body) >> 16 : 0;
}
bool CountsAsCrackShotKill(entity::Entity* target)
{
    auto* controller = target ? dynamic_cast<levels::ai::AIController*>(target->listener) : nullptr;
    return controller && controller->IsListedActive();
}
bool EntityShootingIgnored(const entity::Entity* entity)
{
    return (static_cast<const entity::TargetableCBase*>(entity)->targetFlags & 0x80u) != 0;
}

// QueueLightVolumeCall lives with the light volume renderer
// (ProjectorLightVolumes.cpp).
} // namespace components
} // namespace sly

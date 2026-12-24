// openTIT - The entity layer's calls into other systems (see EntityHooks.h).
#include "sly/components/AnimComponent.h"
#include "sly/components/ProjectorComponent.h"
#include "sly/components/SimplePhysics.h"
#include "sly/components/WeaponComponent.h"
#include "sly/entity/EntityHooks.h"
#include "agl/AglOutline.h"
#include "ape/anim/ApeAnimScriptVars.h"
#include "sly/components/BuoyancyComponent.h"
#include "sly/components/PhysicsComponent.h"
#include "sly/entity/EntityTuning.h"
#include "sly/entity/WorldObjectView.h"
#include "sly/game/AudioVoices.h"
#include "sly/game/FxManager.h"
#include "sly/game/GameEvent.h"
#include "sly/game/SpawnManager.h"
#include "sly/game/SplineKinds.h"
#include "sly/game/Upgrades.h"
#include "sly/game/hud/HudManager.h"
#include "sly/levels/ai/AIController.h"
#include "sly/objects/EntityPlacements.h"

#include <cstring>
#include "sly/components/Components.h"
#include "sly/entity/Entity.h"
#include "sly/game/GameMessages.h"
#include "sly/game/SlyGame.h"
#include "sly/anim/AnimController.h"
#include "sly/anim/AnimLayer.h"

#include "ape/anim/ApeAnimScript.h"

#include "ape/world/ApeObj.h"
#include "sly/game/hud/HudHooks.h"
#include "sly/frame/FrameServices.h"
#include "agl/AglDisplay.h"
#include "agl/AglResources.h"
#include "agl/AglRenderTarget.h"
#include "ape/core/ApeSystem.h"
#include "ape/sys/ApeCallBuffer.h"
#include "ape/world/ApeWorldHooks.h"
#include "ape/world/ApeDrawObject.h"
#include "ape/world/ApeDefTypes.h"
#include "ape/world/ApeRenderNode.h"
#include "ape/world/ApeInstances.h"
#include "ape/world/ApeDef.h"
#include "ape/core/ApeString.h"
#include "sly/entity/EntityDef.h"
#include "ape/world/ApeBase.h"
#include "ape/world/ApeTags.h"
#include "sly/physics/PhysicsWorld.h"
#include "sly/physics/SplineSurface.h"
#include "sly/entity/Character.h"
#include "sly/objects/Trigger.h"
#include "sly/gameplay/MinigameClasses.h"
#include "sly/game/ObjectHelpers.h"

#include <vector>

namespace sly {
namespace entity {

namespace {

constexpr uint32_t kObjectTag_Entity = ape::NameHash("pEntity");
// Entity flag bit 9: the entity made its animation controller itself.
constexpr uint32_t kEntityFlag_OwnsAnimController = 0x00000200u;

// Definition flags read while the world object is set up.
// NOTE: named after what this function does with them.
constexpr uint32_t kDefFlag_SharePlacedObject = EntityDef::kDefFlag_Desc2;      // use the placed object itself
constexpr uint32_t kDefFlag_OwnGeometryDef    = EntityDef::kDefFlag_Desc3;      // copies get their own definition
constexpr uint32_t kDefFlag_StaticProcAnim    = EntityDef::kDefFlag_SleepsAway; // see the clone below
constexpr uint32_t kDefFlag_NoRenderRefs      = EntityDef::kDefFlag_Desc7;

// Animation events of the entity's controller go to its OnAnimEvent.
void ForwardAnimEvent(const char* event, bool fromAnnotation, void* entity)
{
    EntityAnimEventListener(event, fromAnnotation, entity);
}

} // namespace

// @func 0x000D2F04 EntitySetUpObject
// Gives a new entity its world object. In order of preference: the placed
// object of the description, the definition's template object, the level
// object named by the description's geometry name; a placed object is used
// as is when the description keeps it in place (kDesc_Bit14) or the
// definition shares it, otherwise it is hidden and the entity gets a copy.
// Without any object a new instance of the definition's geometry (or the
// geometry named by the description) is made. The object is tagged with
// its entity, shown or hidden as placed, scaled, and either moved to the
// entity or (kept in place) gives the entity its transform. kDesc_Bit16
// gives geometry an animation controller bound to the definition's skeleton.
void EntitySetUpObject(Entity* entity, const EntityInstanceDesc& desc)
{
    EntityDef* def = entity->def;
    const auto defHas = [def](uint32_t flag) { return def && def->HasFlag(flag); };
    const char* geomName = static_cast<const char*>(desc.field_28);
    const bool hasGeomName = geomName && geomName[0] != '\0';

    ape::world::ApeObj* source = desc.sourceObject;
    ape::world::ApeDef* geomDef = nullptr;
    uint32_t objectHash = 0;
    uint32_t geomHash = 0;
    if (!source && def) {
        source = def->templateObject;
        geomDef = def->geomDef;
        objectHash = def->templateNameHash;
        geomHash = def->geomNameHash;
    }
    if (!source && objectHash == 0 && hasGeomName)
        objectHash = ape::HashNameNoCase(geomName);
    if (!geomDef && geomHash == 0 && hasGeomName)
        geomHash = ape::HashNameNoCase(geomName);
    if (!source && objectHash != 0)
        source = ape::world::FindGeomInstance(objectHash);

    bool copied = false;
    if (source) {
        if ((desc.flags & EntityInstanceDesc::kDesc_Bit14) || defHas(kDefFlag_SharePlacedObject)) {
            entity->object = source;
            source->AddRef();
            entity->flags |= kEnt_RestoreObject;
        } else {
            // The placed object only serves as the template of the copy.
            source->SetVisible(false, true);
            copied = true;
            uint32_t cloneFlags = ape::world::kClone_Children | ape::world::kClone_04 | ape::world::kClone_NoProcAnim;
            if (defHas(kDefFlag_StaticProcAnim)) {
                cloneFlags |= ape::world::kClone_Def;
                if (ape::world::ApeRenderNode* node = source->GetRenderNode())
                    ape::world::GetRenderNodeBounds(node)->flags1C |= ape::world::kRenderNodeBounds_ProcAnimOff;
            }
            entity->object = source->Clone(cloneFlags);
            if (entity->object)
                entity->object->SetName(desc.name, true);
        }
    } else {
        if (!geomDef && geomHash != 0)
            geomDef = ape::world::FindDef(geomHash, ape::world::kObjType_GeomDef);
        if (geomDef) {
            const bool ownDef = defHas(kDefFlag_OwnGeometryDef);
            entity->object = ape::world::CreateGeomInstance(geomDef, ownDef);
            if (ownDef)
                entity->object->GetDef()->SetName("", true);
            entity->object->SetName(desc.name, true);
        }
    }

    ape::world::ApeObj* object = entity->object;
    if (!object) {
        // The console prints the missing name here.
        const char* wanted = hasGeomName ? geomName : "";
        if (objectHash != 0 || geomHash != 0 || hasGeomName)
            LogMissing("model", wanted, objectHash ? objectHash : geomHash, desc.name);
        return;
    }
    object->field_118 = entity;
    object->field_114 = reinterpret_cast<void*>(uintptr_t(kObjectTag_Entity));
    object->SetVisible((desc.flags & EntityInstanceDesc::kDesc_PlacementBit31) != 0, true);
    entity->SetAlpha(0xFF, true, true, false);
    object->SetScale(desc.scale, false);
    if (desc.flags & EntityInstanceDesc::kDesc_Bit14) {
        // Kept in place: the object's placement becomes the entity's.
        entity->transform = object->m_local;
        entity->objectRestoreTransform = object->m_local;
    } else {
        object->m_local = entity->transform;
        object->MarkDirty();
    }
    entity->lastPosition = entity->transform.translation;
    if (defHas(kDefFlag_NoRenderRefs))
        ClearRenderRefs(object, true);
    if (copied)
        ape::world::RegisterProcAnims(object);

    if (!(desc.flags & EntityInstanceDesc::kDesc_Bit16) || object->GetType() != ape::world::kObjType_GeomInstance)
        return;
    auto* controller = new anim::AnimController(object);
    entity->animController = controller;
    controller->eventCallback = ForwardAnimEvent;
    controller->eventUserData = entity;
    if (desc.flags & EntityInstanceDesc::kDesc_Bit15)
        controller->flags |= anim::AnimController::kFlag_AlwaysAnimate;
    else
        controller->flags &= ~anim::AnimController::kFlag_AlwaysAnimate;
    controller->cullDistance = def->field_84;
    entity->flags |= kEntityFlag_OwnsAnimController;
    controller->flags |= anim::AnimController::kFlag_DistanceLod;
    controller->lodDistance = desc.field_88;
    controller->boneMap = def->boneMap;
    if (def->havokSkeleton != 0) {
        if (void* skeleton = anim::FindAnimSkeleton(def->havokSkeleton))
            controller->BindSkeleton(static_cast<const anim::HkaSkeleton*>(skeleton), false);
        else
            LogMissing("animation skeleton", nullptr, def->havokSkeleton, desc.name);
    }
}
// EntityApplyAttachments (0x000D1B10) lives in Entity.cpp.

// CreateComponent (0x002635E8) lives in sly/components/ComponentFactory.cpp.
// The projector component lives in sly/components/ProjectorComponent.h.
ape::Vec3 ProjectorOffset(const EntityComponent* projector)
{
    return static_cast<const components::ProjectorComponent*>(projector)->BaseOffset();
}
ape::Vec3 ProjectorAngles(const EntityComponent* projector)
{
    return static_cast<const components::ProjectorComponent*>(projector)->BaseAngles();
}
void ProjectorSetPose(EntityComponent* projector, const ape::Vec3& position, const ape::Vec4& rotation)
{
    static_cast<components::ProjectorComponent*>(projector)->SetPose(position, rotation);
}
// The opacity is the projection scale (+0xA8).
void ProjectorSetAlpha(EntityComponent* projector, float alpha)
{
    static_cast<components::ProjectorComponent*>(projector)->SetScale(alpha);
}
void ProjectorSetAlphaByte(EntityComponent* projector, uint8_t alpha)
{
    static_cast<components::ProjectorComponent*>(projector)->SetColorAlpha(alpha);
}
ape::Vec3 CenterComponentOffset(EntityComponent* component)
{
    return static_cast<components::SimplePhysicsComponent*>(component)->CenterOffset();
}
bool WeaponShotDirection(EntityComponent* weapon, ape::Vec3& direction, Entity* at, uint32_t point)
{
    return static_cast<components::WeaponComponent*>(weapon)->ShotDirection(direction, at, point);
}

ape::Matrix34 EntityBoneWorldTransform(Entity* entity, uint32_t boneHash)
{
    return entity->BoneTransformByName(boneHash, true, true);
}
void AnimControllerSetRunning(void* controller, bool running)
{
    auto* ctl = static_cast<anim::AnimController*>(controller);
    if (running)
        ctl->flags |= anim::AnimController::kFlag_Running;
    else
        ctl->flags &= ~anim::AnimController::kFlag_Running;
}
void EntitySendGameEvent(Entity* sender, Entity* receiver, uint32_t event, uint32_t data, bool immediate)
{
    PostGameMessage(sender, receiver, event, data, immediate);
}
void EntityPostScriptMessage(Entity* sender, uint32_t key, uint32_t message, uint32_t argument)
{
    PostToListeners(sender, key, message, argument);
}
void GameWorldPostEntityEvent(uint8_t player, uint32_t kind, Entity* source)
{
    if (!g_game)
        return;
    GameEvent event{};
    WorldObject* object = ToWorldObject(source);
    switch (kind) {
    case 0x01: InitEvent01(event, object, 0, 0, 0, 0, 0); break;
    case 0x03: InitEvent03(event, object, 0, 0, 0); break;
    case 0x0B: InitEvent0B(event, object, 0, 0); break;
    case 0x0C: InitEvent0C(event, object, 0, 0); break;
    case 0x0F: InitEvent0F(event, object, 0, 0, 0); break;
    case 0x10: InitEvent10(event, object, 0, 0, 0); break;
    case 0x16: InitEvent16(event, object, 0, 0, 0); break;
    case 0x19: InitEvent19(event, object, 0, 0, 0); break;
    case 0x1B: InitEvent1B(event, object, 0, 0, 0); break;
    case 0x1E: InitEvent1E(event, object); break;
    default: return;
    }
    g_game->RecordEvent(player == 0xFF ? 0xFFFFFFFFu : player, event);
}
// Slot 9 of the spawner.
void SpawnerEntityKilled(void* spawner, Entity* entity)
{
    static_cast<Spawner*>(spawner)->NotifyOwner(ToWorldObject(entity));
}
void ApplyPlacementToScript(ape::ApeAnimScriptInstance* script, ape::world::ApeObj* object)
{
    const EntityPlacement* placement = FindEntityPlacement(object->GetNameHash());
    if (!placement || !(placement->flags & EntityPlacement::kPlace_Scripted))
        return;
    const auto& values = static_cast<const objects::ScriptedEntityPlacement*>(placement)->overridesA;
    ApplyScriptBindings(script, values.Data(), values.Count(), nullptr, false, false);
}
bool ListenerIsAlly(EntityListener* listener)
{
    auto* controller = dynamic_cast<levels::ai::AIController*>(listener);
    return controller && controller->IsAlly();
}
// The script's damage type variable.
void DamageRecordSetType(void* record, uint32_t type) { static_cast<ape::ApeAnimScriptHashVar*>(record)->SetHash(type); }
Entity* MessageSenderEntity(const EntityMessage& msg) { return msg.sender; }
bool PhysicsStepInProgress()
{
    physics::World* world = physics::CurrentWorld();
    return world && world->Stepping();
}
void GameWorldForgetEntity(Entity* entity)
{
    if (g_game)
        g_game->ForgetEntity(entity);
}
// The watchers are the trigger volumes the entity is in (they add
// themselves on entry); a released entity leaves them without the leave
// notifications (trigger slot 74).
void WatcherEntityReleased(void* watcher, Entity* entity)
{
    static_cast<objects::TriggerBase*>(watcher)->RemoveOccupant(entity);
}
void SpawnerEntityReleased(void* spawner, Entity* entity)
{
    static_cast<Spawner*>(spawner)->OnSpawnedRemoved(ToWorldObject(entity));
}
void ClearEntityFromTargetTables(Entity* entity) { ForgetQueuedEntity(entity); }

void CullManagerUpdate(ape::world::ApeObj* object, float distance)
{
    if (game::FxManager* effects = game::GetFxManager())
        effects->SetTimeScaleOn(object, distance);
}

// The game camera: the main view's camera-to-world transform (game world
// +0x128168, matrix +0x330, position +0x360); the identity without a view.
ape::Matrix34 GameCameraTransform()
{
    const agl::AglRenderTarget* view = g_game ? g_game->mainView : nullptr;
    return view ? view->camera : ape::world::kWorldIdentity;
}
ape::Vec3 GameCameraPosition() { return GameCameraTransform().translation; }

// The game's local player count (byte +0x1D).
bool IsSinglePlayerMode() { return !g_game || g_game->localPlayerCount == 1; }
int PlayerCount() { return g_game ? g_game->localPlayerCount : 1; }
// The character of local player block `index` (SlyGame::players[index].character,
// +0x1070 + index * 0x20C80, character at +8). The original has no function for this:
// every caller (e.g. PlayerCharacter 0x00734470) inlines the g_game player block read.
Entity* PlayerEntity(int index)
{
    if (!g_game || index < 0 || index >= SlyGame::kMaxPlayers)
        return nullptr;
    return g_game->PlayerCharacter(index);
}

// The "playing animation" handles are animation layers (sly/anim/AnimLayer.h).
// NOTE: the hook names predate the layer port: AnimSetWeight sets the
// playback speed (0x003541E0), AnimSetPaused is AnimLayer::Stop
// (0x00353CC0) and AnimIsDone is AnimLayer::IsDone (0x00353EB0).
void* AnimFindPlaying(void* controller, uint32_t anim)
{
    return static_cast<anim::AnimController*>(controller)->FindLayer(anim);
}
float AnimDuration(void* playing) { return static_cast<anim::AnimLayer*>(playing)->Duration(); }
float AnimElapsed(void* playing) { return static_cast<anim::AnimLayer*>(playing)->LocalTime(); }
void AnimSetElapsed(void* playing, float time) { static_cast<anim::AnimLayer*>(playing)->SetLocalTime(time); }
void AnimSetWeight(void* playing, float value) { static_cast<anim::AnimLayer*>(playing)->SetPlaybackSpeed(value); }
void AnimSetPaused(void* playing, bool flag) { static_cast<anim::AnimLayer*>(playing)->Stop(flag); }
bool AnimIsLooping(void* playing)
{
    return (static_cast<anim::AnimLayer*>(playing)->flags & anim::AnimLayer::kFlag_Looping) != 0;
}
bool AnimIsDone(void* playing, bool countLoops)
{
    return static_cast<anim::AnimLayer*>(playing)->IsDone(countLoops);
}

void WorldObjectSetVisible(ape::world::ApeObj* object, bool visible, bool recurse)
{
    object->SetVisible(visible, recurse);
}
bool GeomGetHighlight(ape::world::ApeObj* geom)
{
    return (static_cast<const ape::world::ApeRenderObj*>(geom)->m_flags142 & 0x80u) != 0;
}
void GeomSetHighlight(ape::world::ApeObj* geom, bool on)
{
    uint8_t& flags = static_cast<ape::world::ApeRenderObj*>(geom)->m_flags142;
    flags = on ? uint8_t(flags | 0x80u) : uint8_t(flags & ~0x80u);
    geom->OnBoundsChanged();
}
uint8_t GeomByteA8(ape::world::ApeObj* geom) { return geom->m_opacity; }

void RenderNodeSetHidden(ape::world::ApeObj* object, bool hidden)
{
    ape::world::ApeRenderNode* node = object->GetRenderNode();
    if (!node)
        return;
    uint8_t& flags = ape::world::GetRenderNodeBounds(node)->flags1C;
    flags = hidden ? uint8_t(flags | 0x20u) : uint8_t(flags & ~0x20u);
}
bool ForwardVisibilityToComponents() { return g_aiSetUpdateEnabledTest.Get(); }
bool ComponentHidesRender(EntityComponent* component) { return static_cast<components::BuoyancyComponent*>(component)->field_140; }

void AnimControllerDestroy(void* controller) { delete static_cast<anim::AnimController*>(controller); }
void EntityJoinListenerGroup(Entity* entity, uint32_t group, bool add) { RegisterListener(entity, group, add); }

void EntityLeaveListenerGroup(Entity* entity)
{
    UnregisterListener(entity, true);
}
void WorldObjectSetUserData(ape::world::ApeObj* object, uint32_t tag, uint32_t value)
{
    object->field_114 = reinterpret_cast<void*>(static_cast<uintptr_t>(tag));
    object->field_118 = reinterpret_cast<void*>(static_cast<uintptr_t>(value));
}

void* AnimClipRegistryFind(uint32_t nameHash) { return anim::FindAnimClip(nameHash); }

void Component1DOnMessage(EntityComponent* component)
{
    static_cast<components::MoverComponent*>(component)->Advance();
}
void EntityObjectDCStart(void* object) { static_cast<Spawner*>(object)->Activate(); }
void EntityObjectDCStop(void* object) { static_cast<Spawner*>(object)->Deactivate(false); }
void ScriptInstanceSetState(void* instance, uint32_t stateName)
{
    static_cast<ape::ApeAnimScriptInstance*>(instance)->SetStateAndUpdate(stateName);
}

void LoadHudDefs(ape::xml::XmlElement*, ape::xml::XmlElement* elem) { hud::LoadHudDefinitions(elem); }
// LoadAnimationDefs (0x00288728) lives in sly/anim/AnimDefs.cpp.
// The loaders of elements 0xE452FC60 and 0x1F7B9E20 read nothing (each
// returns the scope it is given).
// @func 0x002AD4F4 LoadDefsE452FC60
void LoadDefsE452FC60(ape::xml::XmlElement*, ape::xml::XmlElement*, uint8_t) {}
// Their level start counterparts have nothing to free either.
// @func 0x002AD4FC ClearDefsE452FC60
void ClearDefsE452FC60() {}
// LoadCombatDefs (0x00274CDC) lives in sly/components/CombatDefs.cpp.
// @func 0x002AF5F0 LoadDefs1F7B9E20
void LoadDefs1F7B9E20(ape::xml::XmlElement*, ape::xml::XmlElement*, uint8_t) {}
// @func 0x002AF5F8 ClearDefs1F7B9E20
void ClearDefs1F7B9E20() {}
// LoadShootingDefs (0x002C9D0C) lives in sly/components/CombatDefs.cpp.
// LoadSpawnDefs (0x000D5C00) lives in SpawnDefs.cpp.


bool VoiceUpdate3D(uint32_t voice, const ape::Vec3& position, const ape::Vec3& velocity)
{
    audio::SoundParams params;
    params.position[0] = position.x;
    params.position[1] = position.y;
    params.position[2] = position.z;
    params.velocity[0] = velocity.x;
    params.velocity[1] = velocity.y;
    params.velocity[2] = velocity.z;
    params.flags = audio::kPlay_Positional | audio::kPlay_Doppler;
    return audio::UpdateVoiceParams(voice, &params);
}
void CharacterCompBeginAnim(EntityComponent* character)
{
    static_cast<components::AnimComponent*>(character)->RefreshLayerSlots();
}
void CharacterCompEndAnim(EntityComponent* character)
{
    static_cast<components::AnimComponent*>(character)->RunTimedEvents();
}
// Entity slot 52 (Entity::RootMotionDelta, 0x000DC730).
ape::Matrix34 EntityRootMotionDelta(Entity* entity, float dt)
{
    ape::Matrix34 delta = { { 1.0f, 0.0f, 0.0f, 0.0f }, { 0.0f, 1.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 1.0f, 0.0f },
                            { 0.0f, 0.0f, 0.0f, 1.0f } };
    entity->RootMotionDelta(delta, false, 0, dt);
    return delta;
}
// AnimLayer::RootMotionDelta (0x00352F70).
void AnimLayerRootMotion(void* layer, float dt, ape::Matrix34& out)
{
    static_cast<anim::AnimLayer*>(layer)->RootMotionDelta(dt, out);
}

// The mesh's ink outline takes the colour; the amount is the line's width.
void MeshSetTint(ape::world::AglMesh* mesh, const uint8_t color[4], float amount)
{
    agl::AglOutline* outline = reinterpret_cast<agl::AglTopology*>(mesh)->outline;
    if (!outline)
        return;
    std::memcpy(outline->color, color, sizeof outline->color);
    outline->width = amount;
}

// @func 0x000D8C18 QueueObjectFlash
// Every geometry instance of the hierarchy is drawn once more this frame in
// `color`: each part with the renderer's built-in overlay material of the
// same culling (single or double sided), in draw mode 3, or with `additive`
// mode 10 after the instance is queued for the overlay pass as well.
void QueueObjectFlash(ape::world::ApeObj* object, const uint8_t color[4], bool additive)
{
    if (object->GetType() == ape::world::kObjType_GeomInstance) {
        FrameBufferPair* buffers = g_game ? g_game->openPassBuffers : nullptr;
        auto* def = static_cast<ape::world::ApeGeomDef*>(object->GetDef());
        if (def && def->m_lods[0].mesh && buffers && buffers->current) {
            ape::ApeCallBuffer* calls = buffers->current;
            // In stereo the second LOD of a skinned object gives the part
            // layout. NOTE: the draw itself still asks for LOD 0.
            int lodIndex = 0;
            if (ape::g_engineConfig.field_022 && object->GetSkeleton() && def->m_lodCount > 1)
                lodIndex = 1;
            ape::world::AglMesh* mesh = def->m_lods[lodIndex].mesh;
            const uint8_t partCount = uint8_t(ape::world::g_worldRenderHooks.getMeshPartCount(mesh));
            agl::AglMaterial* singleSided = agl::GetBuiltinMaterial(0);
            agl::AglMaterial* doubleSided = agl::GetBuiltinMaterial(1);

            ape::world::ApeDrawRequest request;
            request.obj = static_cast<ape::world::ApeRenderObj*>(object);
            request.flags = 0xFFFFFFFFu;
            request.lod = 0;
            request.alpha = 0xFF;
            request.materialMode = partCount;
            auto** parts = static_cast<agl::AglMaterial**>(calls->AllocData(partCount * sizeof(agl::AglMaterial*)));
            request.materials = parts;
            const auto* topology = reinterpret_cast<const agl::AglTopology*>(mesh);
            for (uint8_t i = 0; i < partCount; ++i) {
                const agl::AglMaterial* own = topology->meshes[i].material;
                agl::AglMaterial* replacement = nullptr;
                if (singleSided && own->cullFrontFace == singleSided->cullFrontFace)
                    replacement = singleSided;
                if (doubleSided && own->cullFrontFace == doubleSided->cullFrontFace)
                    replacement = doubleSided;
                parts[i] = replacement;
            }
            request.bucket = 3;
            if (additive) {
                hud::HudQueueObjectDraw2(object, true);
                request.bucket = 10;
            }
            for (int i = 0; i < 4; ++i)
                request.extraData[i] = color[i];
            request.extraSize = 4;
            calls->PushWithData(&ape::world::DrawRequestCallback, &request, sizeof(request));
        }
    }
    for (ape::world::ApeObj* child = object->GetFirstChild(); child; child = child->GetNextSibling())
        QueueObjectFlash(child, color, additive);
}

// The tag table builder is ape::world::CreateTagData (0x00557CFC); the
// arguments keep their console order (TagParam::field_08 is the value type,
// 0 = a four-byte value).
ape::world::ApeTagData* CreateTagData(uint32_t id, uint32_t type, uint32_t count, const TagParam* params)
{
    std::vector<ape::world::ApeTagParam> converted(count);
    for (uint32_t i = 0; i < count; ++i) {
        converted[i].key = params[i].key;
        converted[i].value = params[i].value;
        converted[i].type = params[i].field_08;
    }
    return ape::world::CreateTagData(id, type, count, converted.data());
}

ape::world::ApeObj* CreateSplineInstance(ape::world::ApeSplineDef* def, ape::world::ApeTagData* tags)
{
    return CreateTaggedSplineInstance(def, tags);
}

uint8_t PhysicsCompSurface(const EntityComponent* physics)
{
    return uint8_t(static_cast<const components::PhysicsComponent*>(physics)->groundMaterial);
}
// Part of 0x000DB348 Entity::PlaySound: the rail's spline surface record;
// its second byte is the sound surface (0 when the spline has no surface
// tags, as the console copies the defaulted record either way).
void CharacterGroundSurface(Entity* entity, uint8_t* surface)
{
    ape::world::ApeSplineInstance* spline =
        static_cast<Character*>(entity)->AttachedSpline(nullptr, nullptr, nullptr);
    if (!spline)
        return;
    physics::SplineSurface props;
    physics::ReadSplineSurface(spline, &props);
    *surface = props.surface;
}
bool SplineBlocksRespawn(ape::world::ApeSplineInstance* spline)
{
    physics::SplineSurface props;
    physics::ReadSplineSurface(spline, &props);
    return (props.flags & physics::SplineSurface::kFlag_NoRespawn) != 0;
}
bool ListenerSlot46(EntityListener* listener)
{
    auto* controller = dynamic_cast<levels::ai::AIController*>(listener);
    return controller && controller->Slot46() != 0;
}
bool ListenerSlot32(EntityListener* listener)
{
    auto* controller = dynamic_cast<levels::ai::AIController*>(listener);
    return controller && controller->WritesEntityTransform();
}

void AnimControllerAddBonePose(void* controller, int32_t bone, const ape::Vec3& translation, const ape::Vec4& rotation)
{
    anim::AnimBoneOverride entry;
    entry.bone = bone;
    entry.translation = translation;
    entry.rotation = rotation;
    static_cast<anim::AnimController*>(controller)->AddBoneOverride(entry);
}

} // namespace entity
} // namespace sly

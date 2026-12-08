// openTIT - Entity layer calls into systems that are not ported yet (see EntityHooks.h).
#include "sly/components/AnimComponent.h"
#include "sly/components/ProjectorComponent.h"
#include "sly/components/SimplePhysics.h"
#include "sly/entity/EntityHooks.h"
#include "sly/components/Components.h"
#include "sly/entity/Entity.h"
#include "sly/game/GameMessages.h"
#include "sly/game/SlyGame.h"
#include "sly/anim/AnimController.h"
#include "sly/anim/AnimLayer.h"

#include "ape/anim/ApeAnimScript.h"

#include "ape/world/ApeObj.h"
#include "ape/world/ApeBase.h"
#include "ape/world/ApeTags.h"
#include "sly/physics/PhysicsWorld.h"

#include <vector>

namespace sly {
namespace entity {

// TODO(0x000D2F04 EntitySetUpObject)
void EntitySetUpObject(Entity*, const EntityInstanceDesc&) {}
// TODO(0x000D1B10 EntityApplyAttachments)
void EntityApplyAttachments(Entity*, const EntityInstanceDesc&) {}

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
// TODO(0x00296D48 WeaponComponent::ShotDirection): not ported; the direction
// is left as it is.
bool WeaponShotDirection(EntityComponent*, ape::Vec3&, Entity*, uint32_t) { return false; }

// TODO(world object as script reference)
ape::ApeRefCounted* EntityWorldObjectRef(Entity*) { return nullptr; }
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
// TODO(0x00482D14): game events live in sly/game.
void GameWorldPostEntityEvent(uint8_t, uint32_t, Entity*) {}
// TODO(spawner slot 9 0x00456258)
void SpawnerEntityKilled(void*, Entity*) {}
// TODO(0x01013B1C placement map / 0x0049FCC0)
void ApplyPlacementToScript(ape::ApeAnimScriptInstance*, ape::world::ApeObj*) {}
// TODO(listener slot 31)
bool ListenerIsAlly(EntityListener*) { return false; }
// TODO(scripted entity +0x16C record)
void DamageRecordSetType(void*, uint32_t) {}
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
// TODO(watcher slot 74): the watcher classes are not ported.
void WatcherEntityReleased(void*, Entity*) {}
// TODO(spawner slot 8 0x00455F54): sly::Spawner is reached as an opaque pointer here.
void SpawnerEntityReleased(void*, Entity*) {}
// TODO(0x01019BE0 / 0x0101DBF0 target tables)
void ClearEntityFromTargetTables(Entity*) {}

// TODO(0x004A2560 NewRenderId)
uint32_t NewRenderId()
{
    static uint32_t s_next = 1;
    return s_next++;
}
// TODO(0x002EF7B8 CullManager::Update)
void CullManagerUpdate(ape::world::ApeObj*) {}

// TODO: game world +0x128168 camera, position at +0x360.
ape::Vec3 GameCameraPosition() { return { 0.0f, 0.0f, 0.0f, 0.0f }; }
ape::Matrix34 GameCameraTransform() { return ape::world::kWorldIdentity; }

// The game's local player count (byte +0x1D).
bool IsSinglePlayerMode() { return !g_game || g_game->localPlayerCount == 1; }
int PlayerCount() { return g_game ? g_game->localPlayerCount : 1; }
// TODO: game world player blocks (+0x1078, stride 0x20C80).
Entity* PlayerEntity(int) { return nullptr; }

// The "playing animation" handles are animation layers (sly/anim/AnimLayer.h).
// NOTE: the hook names predate the layer port: AnimSetWeight sets the
// playback speed (0x003541E0), AnimSetPaused is AnimLayer::Stop
// (0x00353CC0) and AnimStop is AnimLayer::IsDone (0x00353EB0).
void* AnimFindPlaying(void* controller, uint32_t anim)
{
    return static_cast<anim::AnimController*>(controller)->FindLayer(anim);
}
float AnimDuration(void* playing) { return static_cast<anim::AnimLayer*>(playing)->Duration(); }
float AnimElapsed(void* playing) { return static_cast<anim::AnimLayer*>(playing)->LocalTime(); }
void AnimSetElapsed(void* playing, float time) { static_cast<anim::AnimLayer*>(playing)->SetLocalTime(time); }
void AnimSetWeight(void* playing, float value) { static_cast<anim::AnimLayer*>(playing)->SetPlaybackSpeed(value); }
void AnimSetPaused(void* playing, bool flag) { static_cast<anim::AnimLayer*>(playing)->Stop(flag); }
bool AnimIsFinished(void* playing)
{
    return (static_cast<anim::AnimLayer*>(playing)->flags & anim::AnimLayer::kFlag_Looping) != 0;
}
bool AnimStop(void* playing, bool flag) { return static_cast<anim::AnimLayer*>(playing)->IsDone(flag); }

void WorldObjectSetVisible(ape::world::ApeObj* object, bool visible, bool recurse)
{
    object->SetVisible(visible, recurse);
}
// TODO: geometry instance byte +0x142 bit 7 (not modelled by ApeGeomInstance yet).
bool GeomGetHighlight(ape::world::ApeObj*) { return false; }
void GeomSetHighlight(ape::world::ApeObj*, bool) {}
// TODO: geometry instance byte +0xA8.
uint8_t GeomByteA8(ape::world::ApeObj* geom) { return geom->m_byteA8; }

// TODO: render node bounds entry byte +0x1C bit 5 (renderer owned data).
void RenderNodeSetHidden(ape::world::ApeObj*, bool) {}
// TODO: global byte 0x01022014.
bool ForwardVisibilityToComponents() { return false; }
// TODO: component 0x20 byte +0x140 bit 7 (component class not modelled).
bool ComponentHidesRender(EntityComponent*) { return false; }

void AnimControllerDestroy(void* controller) { delete static_cast<anim::AnimController*>(controller); }
void EntityJoinListenerGroup(Entity* entity, uint32_t group, bool add)
{
    (void)entity; (void)group; (void)add;
}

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
void EntityObjectDCStart(void* object) { (void)object; }
void EntityObjectDCStop(void* object) { (void)object; }
void ScriptInstanceSetState(void* instance, uint32_t stateName)
{
    static_cast<ape::ApeAnimScriptInstance*>(instance)->SetStateAndUpdate(stateName);
}

// TODO(0x0036196C LoadHudDefs)
void LoadHudDefs(ape::xml::XmlElement*, ape::xml::XmlElement*) {}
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


// TODO(0x00443CE0)
bool VoiceUpdate3D(uint32_t voice, const ape::Vec3& position, const ape::Vec3& velocity)
{
    (void)position; (void)velocity;
    return voice != 0;
}
// TODO(0x00298EE4 / 0x00299674)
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
// TODO(0x00352F70 AnimLayer root motion): the anim layer port has no root
// track extraction yet.
void AnimLayerRootMotion(void* layer, float dt, ape::Matrix34& out)
{
    (void)layer; (void)dt;
    out = { { 1.0f, 0.0f, 0.0f, 0.0f }, { 0.0f, 1.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 1.0f, 0.0f },
            { 0.0f, 0.0f, 0.0f, 1.0f } };
}

void MeshSetTint(ape::world::AglMesh* mesh, const uint8_t color[4], float amount)
{
    (void)mesh; (void)color; (void)amount;
}

// TODO(0x000D8C18 QueueObjectFlash)
void QueueObjectFlash(ape::world::ApeObj* object, const uint8_t color[4], bool additive)
{
    (void)object; (void)color; (void)additive;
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

// TODO(0x004A22D8 CreateSplineInstance)
ape::world::ApeObj* CreateSplineInstance(ape::world::ApeSplineDef* def, ape::world::ApeTagData* tags)
{
    (void)def; (void)tags;
    return nullptr;
}

// TODO(physics component +0x198): the physics component is not modelled here.
uint8_t PhysicsCompSurface(const EntityComponent*) { return 0; }
// TODO(0x004A1440 surface material properties)
void CharacterGroundSurface(Entity*, uint8_t*) {}
// TODO(listener slot 46)
bool ListenerSlot46(EntityListener*) { return false; }
bool ListenerSlot32(EntityListener*) { return false; }

// TODO(anim controller +0x70 pose overrides): the controller is not modelled here.
void AnimControllerAddBonePose(void*, int32_t, const ape::Vec3&, const ape::Vec4&) {}

} // namespace entity
} // namespace sly

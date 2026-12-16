// openTIT - Stubs for CharacterHooks.h.
#include "sly/gameplay/MinigameClasses.h"
#include "sly/game/SlyGame.h"
#include "sly/anim/AnimController.h"
#include "sly/components/AnimComponent.h"
#include "sly/components/Components.h"
#include "sly/components/PhysicsComponent.h"
#include "sly/components/ComponentTuning.h"
#include "sly/components/WeaponComponent.h"
#include "sly/entity/Awards.h"
#include "sly/entity/EntityHits.h"
#include "sly/game/Upgrades.h"

#include <algorithm>
#include <vector>
#include "sly/entity/CharacterHooks.h"
#include "sly/entity/Character.h"
#include "sly/entity/PropEntities.h"

#include "sly/components/ReceptacleComponent.h"

#include "sly/entity/EntityHits.h"
#include "sly/physics/PhysicsWorld.h"
#include "sly/entity/PhysicsHooks.h"
#include "sly/levels/ai/AIController.h"
#include "sly/game/GameMath.h"
#include "ape/world/ApeInstances.h"

namespace sly {
namespace entity {

uint32_t CharacterCompModel(EntityComponent* component)
{
    return static_cast<components::AnimComponent*>(component)->CurrentSetName();
}
uint32_t CharacterCompDefaultModel(EntityComponent* component)
{
    return static_cast<components::AnimComponent*>(component)->animSetName;
}
void CharacterCompSetModel(EntityComponent* component, uint32_t model)
{
    static_cast<components::AnimComponent*>(component)->SetAnimSet(model);
}
void CharacterCompResetPose(EntityComponent* component)
{
    static_cast<components::AnimComponent*>(component)->StopLayer(0);
}
void CharacterCompSetAnimController(EntityComponent* component, void* controller) { (void)component; (void)controller; }
namespace {
components::PhysicsComponent* PhysicsOf(EntityComponent* component)
{
    return static_cast<components::PhysicsComponent*>(component);
}
const components::PhysicsComponent* PhysicsOf(const EntityComponent* component)
{
    return static_cast<const components::PhysicsComponent*>(component);
}
} // namespace
uint32_t PhysicsCompCollisionGroup(EntityComponent* component) { return PhysicsOf(component)->filterInfo >> 16; }
void* PhysicsCompRigidBody(EntityComponent* component)
{
    physics::Body* body = PhysicsOf(component)->body;
    return body ? static_cast<physics::WorldObject*>(body) : nullptr;
}
void RigidBodySetCollisionGroup(void* body, uint32_t group) { RigidBodySetFilterGroup(body, group); }
ape::Vec3 CharacterCompVelocity(EntityComponent* component) { (void)component; return { 0.0f, 0.0f, 0.0f, 0.0f }; }
float CharacterCompTurnRate(EntityComponent* component) { (void)component; return 0.0f; }
float RigidBodyGravityFactor(void* body)
{
    physics::Body* b = body ? static_cast<physics::WorldObject*>(body)->AsBody() : nullptr;
    return b ? b->GravityFactor() : 0.0f;
}
// @func 0x0077CDA4 RigidBodySetGravityFactor
void RigidBodySetGravityFactor(void* body, float factor)
{
    if (physics::Body* b = body ? static_cast<physics::WorldObject*>(body)->AsBody() : nullptr)
        b->SetGravityFactor(factor);
}

void PhysicsCompReset(EntityComponent* component) { (void)component; }
void PhysicsCompResetAfterSwap(EntityComponent* component) { (void)component; }
void PhysicsCompSetDisabled(EntityComponent* component, bool disabled) { PhysicsOf(component)->SetBodyEnabled(!disabled); }
void CharacterCompSendAnimEvent(EntityComponent* component, uint32_t event) { (void)component; (void)event; }
void Component10SetHidden(EntityComponent* component, bool hidden) { (void)component; (void)hidden; }
void Component24Reset(EntityComponent* component) { (void)component; }
void Component15Reset(EntityComponent* component) { (void)component; }
void EntityAttachChild(Entity* parent, const EntityChildLink& link) { parent->AttachChild(link); }
int PhysicsCompMovementMode(const EntityComponent* component) { return int(PhysicsOf(component)->MovementMode()); }
bool ListenerIsHeavy(EntityListener* listener) { (void)listener; return false; }
void ListenerOnDropped(EntityListener* listener, const ape::Vec3& dropVelocity) { (void)listener; (void)dropVelocity; }
void ObjectApplyAlphaBuffer(ape::world::ApeObj* object, agl::AglMaterial* const* materials, uint8_t alpha)
{
    sly::QueueObjectFadeDraw(object, materials, alpha);
}
int32_t RenderObjectLodField(const ape::world::ApeObj* object)
{
    return object ? static_cast<const ape::world::ApeRenderObj*>(object)->m_lodField : 0;
}
void ListenerOnContact(EntityListener* listener, const void* event)
{
    if (auto* controller = dynamic_cast<levels::ai::AIController*>(listener))
        controller->OnContact(*static_cast<physics::ContactPointEvent*>(const_cast<void*>(event)));
}
void ListenerSetTransform(EntityListener* listener, const ape::Matrix34& transform)
{
    if (auto* controller = dynamic_cast<levels::ai::AIController*>(listener))
        controller->SetTransform(transform);
}
// PhysicsComponent::PlaceAt (0x00261304).
void PhysicsCompSetTransform(EntityComponent* component, const ape::Matrix34& transform)
{
    static_cast<components::PhysicsComponent*>(component)->PlaceAt(transform);
}
void RenderObjectSetLodField(ape::world::ApeObj* object, int32_t value)
{
    if (object)
        static_cast<ape::world::ApeRenderObj*>(object)->SetLodField(uint32_t(value));
}
void GameWorldQueueCallback(int list, WorldCallback fn, void* owner, Entity* entity) { (void)list; (void)fn; (void)owner; (void)entity; }
void GameWorldDequeueCallbacks(int list, void* owner) { (void)list; (void)owner; }
// The level's game mode is the hacking shooter here (the console calls
// MinigameB20748::RewindToCheckpoint on it without checking).
void MinigameTrackRewound()
{
    if (!g_game)
        return;
    if (auto* shooter = dynamic_cast<gameplay::MinigameB20748*>(g_game->minigame))
        shooter->RewindToCheckpoint();
}

void MinigameClearCheckpoint()
{
    if (!g_game)
        return;
    if (auto* shooter = dynamic_cast<gameplay::MinigameB20748*>(g_game->minigame))
        shooter->checkpoint = nullptr;
}
Entity* HitSourceOwner(Entity* source, HitOwnerKind kind) { (void)source; (void)kind; return nullptr; }
bool ThrownBySelf(Entity* thrown, Entity* entity) { (void)thrown; (void)entity; return false; }
// The port's physics impact records carry the other rigid body itself.
void* HitOtherBody(const EntityHitRecord& hit) { return const_cast<void*>(hit.data.collision.otherCollidable); }
bool RigidBodyIsKeyframed(void* body) { return RigidBodyMotionType(body) == kMotionType_Keyframed; }
uint32_t HitOtherCollisionLayer(const EntityHitRecord& hit)
{
    void* body = HitOtherBody(hit);
    return body ? (RigidBodyFilterInfo(body) & 0x1Fu) : 0u;
}
// @func 0x00757BF8 RigidBodyMass
float RigidBodyMass(void* body)
{
    // hkpRigidBody::getMass (0x00922918): fixed and keyframed bodies have no
    // inverse mass and report 0.
    physics::Body* b = body ? static_cast<physics::WorldObject*>(body)->AsBody() : nullptr;
    return b && b->IsDynamic() ? b->Mass() : 0.0f;
}
// @func 0x000B2AE0 RecordMeleeHit
// Hits a player lands on an entity with a listener (an AI) count towards a
// trophy: either of the two damage bits awards it. NOTE: the trophy's name
// (hash 0x67DEAB5E) is not recovered.
void RecordMeleeHit(Entity* victim, const EntityHitRecord& hit)
{
    constexpr uint32_t kTrophy_MeleeHit = 0x67DEAB5Eu;
    if (!victim->listener || !hit.source || !(hit.source->classBits & 1))
        return;
    if (hit.damageBits & 0x0400)
        AwardTrophyByName(kTrophy_MeleeHit);
    if (hit.damageBits & 0x0800)
        AwardTrophyByName(kTrophy_MeleeHit);
}
bool ListenerIgnoresDamage(EntityListener* listener) { (void)listener; return false; }
bool ListenerAllowsUpdate(EntityListener* listener) { (void)listener; return true; }
void GameWorldPlayerDamaged(uint32_t player) { (void)player; }
void GameWorldNpcDamaged(Entity* entity) { (void)entity; }
ape::Vec3 PhysicsCompUpVector(EntityComponent* component) { return PhysicsOf(component)->CollisionSize(); }
ape::Vec3 PhysicsCompSideVector(EntityComponent* component) { return PhysicsOf(component)->CollisionOffset(); }
ape::Vec3 PhysicsCompBodyPosition(EntityComponent* component) { return PhysicsOf(component)->BodyCenter(); }
void* AnimMapFindClip(EntityComponent* animMap, uint32_t name)
{
    return static_cast<components::AnimMapComponent*>(animMap)->FindClip(name);
}
void EntityRootMotionDelta(Entity* entity, ape::Matrix34& out, bool consume)
{
    (void)entity; (void)consume;
    out = { { 1, 0, 0, 0 }, { 0, 1, 0, 0 }, { 0, 0, 1, 0 }, { 0, 0, 0, 0 } };
}
void EntitySetWorldTransform(Entity* entity, const ape::Matrix34& transform) { (void)entity; (void)transform; }
ape::ApeAnimScriptInstance* EntityStartScript(Entity* entity, ape::ApeAnimScript* script, bool flag, bool attach)
{
    (void)entity; (void)script; (void)flag; (void)attach;
    return nullptr;
}
void AttachAnimScript(ape::ApeAnimScriptInstance* instance) { (void)instance; }
void PlayerBlockDisguiseEnded(uint32_t player) { (void)player; }
Entity* AttackTargetOf(Entity* attacker) { (void)attacker; return nullptr; }
float ScoringValue(EntityComponent* scoring) { (void)scoring; return 0.0f; }
void ScoringAward(EntityComponent* scoring, int points, int multiplier) { (void)scoring; (void)points; (void)multiplier; }
bool ScoringPaid(EntityComponent* scoring) { (void)scoring; return false; }
void ScoringSetPaid(EntityComponent* scoring) { (void)scoring; }
void AddPlayerScore(uint32_t player, int points) { (void)player; (void)points; }
void MinigameFigureRemoved(uint32_t model, float health)
{
    // NOTE: the console calls the System Cracker's method on whatever game
    // mode runs; here other modes are skipped.
    if (auto* cracker = dynamic_cast<gameplay::MinigameB20630*>(g_game ? g_game->minigame : nullptr))
        cracker->RememberFigure(model, health);
}
void InteractionSetOffer(EntityComponent* interaction, uint32_t kinds)
{
    static_cast<InteractionComponent*>(interaction)->SetState(static_cast<int32_t>(kinds));
}
Entity* InteractionUser(EntityComponent* interaction) { (void)interaction; return nullptr; }
int32_t InteractionUsers(EntityComponent* interaction) { (void)interaction; return 0; }
Entity* CharacterCarried(Entity* character) { (void)character; return nullptr; }
uint32_t PlayerBlockValue10D8(uint32_t player) { (void)player; return 0; }
int CarryCompFreeSlot(EntityComponent* carry)
{
    return static_cast<components::ReceptacleComponent*>(carry)->FreeSlot();
}
void GroupVarSetValue(void* var, float value) { (void)var; (void)value; }
void PlayerBlockSetValue10D8(uint32_t player, uint32_t value) { (void)player; (void)value; }
void InteractionWithdraw(EntityComponent* interaction) { static_cast<InteractionComponent*>(interaction)->Withdraw(); }
bool CharacterWantsToLeave(Entity*) { return false; }
bool CharacterCompHasController(EntityComponent* component) { (void)component; return false; }
// Installs (or with a null hook clears) the pose hook of the character
// component's animation controller; nothing without a controller.
void CharacterCompSetPoseHook(EntityComponent* component, void (*hook)(void*), void* arg)
{
    anim::AnimController* controller = static_cast<components::AnimComponent*>(component)->controller;
    if (controller)
        controller->SetPoseHook(hook, arg);
}
float PlayerBlockBusyTime(uint32_t player) { (void)player; return 0.0f; }
void GameWorldDequeueSafeCallback(Entity* safe) { (void)safe; }
void GameWorldSetHudHidden(bool hidden) { (void)hidden; }
void GameWorldSetPlayerControl(bool enabled) { (void)enabled; }
void InteractionClearFlag20(EntityComponent* interaction)
{
    static_cast<InteractionComponent*>(interaction)->interactFlags &= ~InteractionComponent::kFlag_ReleaseOnEnd;
}
void PlayCharacterFx(EntityComponent* component, uint32_t fx, float length, float fade) { (void)component; (void)fx; (void)length; (void)fade; }
float SkinRate(EntityComponent* skin) { return skin ? static_cast<components::WeaponComponent*>(skin)->interval : 0.0f; }
void SkinSetRate(EntityComponent* skin, float rate)
{
    if (skin)
        static_cast<components::WeaponComponent*>(skin)->interval = rate;
}
void SkinSetScale(EntityComponent* skin, float scale)
{
    if (skin) {
        static_cast<components::WeaponComponent*>(skin)->intervalMinOverride = scale;
        static_cast<components::WeaponComponent*>(skin)->intervalMaxOverride = scale;
    }
}
float SkinShotInterval(EntityComponent* skin) { return skin ? static_cast<components::WeaponComponent*>(skin)->interval : 0.0f; }
float SkinComputeRate(EntityComponent* skin) { return skin ? static_cast<components::WeaponComponent*>(skin)->ComputeInterval() : 0.0f; }
void SkinSetLevel(EntityComponent* skin, uint32_t level)
{
    if (skin)
        static_cast<components::WeaponComponent*>(skin)->SetLevel(level);
}
int32_t SkinVariant(EntityComponent* skin) { return skin ? static_cast<components::WeaponComponent*>(skin)->Variant() : 0; }
void SkinSetVariant(EntityComponent* skin, int32_t variant)
{
    if (skin)
        static_cast<components::WeaponComponent*>(skin)->SetVariant(variant);
}
void SetAnimScriptKeepAlive(void* script, bool keep) { (void)script; (void)keep; }
bool IgnoresKillOrder(Entity* entity) { (void)entity; return false; }
void* EntityPlayDirectorScriptInstance(Entity* entity, uint32_t script) { (void)entity; (void)script; return nullptr; }
void CullManagerRelease(uint32_t handle) { (void)handle; }
void PhysicsCompSetTarget(EntityComponent* component, const ape::Vec3& point)
{
    auto* pc = PhysicsOf(component);
    pc->field_2A0 = {point.x, point.y, point.z, pc->field_2A0.pad};
    pc->flags |= 0x00800000u;
    PhysicsCompSetMovementMode(component, components::kPhysMode_Air);
}

// The movement mode switch is PhysicsComponent::SetMovementMode.
void PhysicsCompSetMovementMode(EntityComponent* component, uint32_t mode)
{
    PhysicsOf(component)->SetMovementMode(mode);
}
void* GadgetAbilityList() { return nullptr; }
int GadgetAbilityCount(void* list) { (void)list; return 0; }
uint32_t GadgetAbility(void* list, int index) { (void)list; (void)index; return 0; }
void* FindHudElement(uint32_t name) { (void)name; return nullptr; }
void HudElementHide(void* element) { (void)element; }
void HudElementShow(void* element, float time, const char* text) { (void)element; (void)time; (void)text; }
bool IsGameTimeFrozen() { return false; }
void Component11Refresh(EntityComponent* component) { (void)component; }
void Component10SetAlternate(EntityComponent* component, bool alternate) { (void)component; (void)alternate; }
uint32_t Component15ObjectCount(EntityComponent* component) { (void)component; return 0; }
ape::world::ApeObj* Component15Object(EntityComponent* component, uint32_t index) { (void)component; (void)index; return nullptr; }
bool Component03Busy(EntityComponent* component) { (void)component; return false; }
// TODO(shooting component, type 0x25): not ported, never busy.
bool ShootingCompBusy(EntityComponent* component) { (void)component; return false; }

ape::world::ApeObj* CreateGeomInstance(void* geomDef, bool flag) { (void)geomDef; (void)flag; return nullptr; }
void SetGeomMaterialColor(ape::world::ApeObj* object, const uint8_t color[4]) { (void)object; (void)color; }
void CharacterHudColor(const EntityDef* def, uint8_t out[4])
{
    (void)def;
    out[0] = out[1] = out[2] = out[3] = 0xFF;
}
float EaseTint(float t) { return t; }
void AnimControllerSetFlag(void* controller, uint16_t bit, bool on) { (void)controller; (void)bit; (void)on; }
void AnimControllerSetEventSink(void* controller, Entity* owner) { (void)controller; (void)owner; }

uint8_t PlayerProfileIndex(uint32_t player) { (void)player; return 0; }
// TODO(profile record +0xA4 ability prompt counts): the record field is not
// part of game::PlayerProgress yet; one shared array until it is.
uint8_t* ProfileAbilityPromptCounts(uint8_t profile)
{
    static uint8_t counts[8][kAbilityCount] = {};
    return counts[profile & 7];
}
// TODO(0x00F64D1C ability prompt HUD names): who fills the globals is not known.
uint32_t AbilityPromptHudName(int slot) { (void)slot; return 0; }
bool ProfileAlternateCostume(uint8_t profile, uint32_t costume) { (void)profile; (void)costume; return false; }
uint32_t ProfileSelection(uint8_t profile, uint32_t offset) { (void)profile; (void)offset; return 0; }
bool LevelPlayerHasAbility(uint32_t player, int ability) { (void)player; (void)ability; return false; }
uint32_t PurchasedAbilities(uint32_t character, uint32_t* out, uint32_t max)
{
    std::vector<uint32_t> items;
    CollectBoughtItems(character, items);
    const uint32_t count = std::min<uint32_t>(uint32_t(items.size()), max);
    std::copy_n(items.begin(), count, out);
    return count;
}
bool WorldFlag(uint32_t name) { (void)name; return false; }
bool PhysicsWorldPresent() { return physics::CurrentWorld() != nullptr; }

void EntityPlayDirectorScript(Entity* entity, uint32_t script) { (void)entity; (void)script; }
void EntityAttachSpawned(Entity* parent, EntityPlacement& placement, Entity* child) { (void)parent; (void)placement; (void)child; }

// Forwards to Character::SettleAfterMove (0x0012C968); `a` is not used.
void CharacterSettleAfterMove(Entity* character, float time, int32_t a, int32_t b)
{
    (void)a;
    static_cast<Character*>(character)->SettleAfterMove(time, uint32_t(b));
}
void CharacterStoreRestorePoint(Entity* character) { static_cast<Character*>(character)->StoreRestorePoint(); }

// TODO(0x002775A8 / 0x002983C0 / 0x01052E28)
void CharacterPlayTurretHitClip(EntityComponent* component) { (void)component; }
// TODO(holder component +0x28)
bool HolderComponentGuards(EntityComponent* holder) { (void)holder; return false; }

// TODO(skin component +0x4F4)
void SkinSetFlag30(EntityComponent* skin, bool on)
{
    if (!skin)
        return;
    auto* weapon = static_cast<components::WeaponComponent*>(skin);
    weapon->flags = on ? (weapon->flags | components::WeaponComponent::kFlag_FireOnce)
                       : (weapon->flags & ~uint32_t(components::WeaponComponent::kFlag_FireOnce));
}
// The System Cracker's crowd centre (player 0's figure) height: the
// minigame object is read as a MinigameB20630 whatever its class, as on the console.
float MinigameField174()
{
    const gameplay::Minigame* minigame = g_game ? g_game->minigame : nullptr;
    if (!minigame)
        return 0.0f;
    return static_cast<const gameplay::MinigameB20630*>(minigame)->crowd.centre.y;
}

} // namespace entity

namespace components {

// Entity side of the character physics component's contact reports (see
// PhysicsComponent.h). The component belongs to a Character on the console;
// the calls go to the owner's virtual slots 95/96 and the listener's slot 52.
void NotifyOwnerTouchedStaticBody(entity::Entity* owner, physics::Body* body)
{
    if (auto* character = dynamic_cast<entity::Character*>(owner))
        character->OnTouchedStaticBody(body);
}

void NotifyOwnerContactWithStaticBody(entity::Entity* owner, physics::Body* body, const ape::Vec3& normal)
{
    if (auto* character = dynamic_cast<entity::Character*>(owner))
        character->OnContactWithStaticBody(body, normal);
}

void NotifyListenerOfContact(entity::EntityListener* listener, physics::ContactPointEvent& event)
{
    if (auto* controller = dynamic_cast<levels::ai::AIController*>(listener))
        controller->OnContact(event);
}

// Only TargetableC entities carry type bit 5; their target flags bits 8-9
// keep collision hits off.
bool EntityShieldedFromCollisions(const entity::Entity* target)
{
    const auto* targetable = dynamic_cast<const entity::TargetableCBase*>(target);
    return targetable && (targetable->targetFlags & 0x0300u) != 0;
}

} // namespace components
} // namespace sly

// openTIT - Character helpers over the other modules (CharacterHooks.h).
#include "sly/gameplay/MinigameClasses.h"
#include "ape/core/ApeString.h"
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
#include <cstring>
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
#include "sly/components/Components.h"
#include "sly/components/CombatComponent.h"
#include "sly/components/ShootingComponent.h"
#include "sly/components/CustomModel.h"
#include "sly/components/ProcEyes.h"
#include "sly/components/WheelchairComponent.h"
#include "sly/entity/ActorEntities.h"
#include "sly/game/FxManager.h"
#include "sly/game/LevelParams.h"
#include "ape/anim/ApeAnimScript.h"
#include "ape/anim/ApeAnimScriptVars.h"
#include "sly/entity/MiscEntities.h"
#include "sly/game/ObjectHelpers.h"
#include "sly/game/goals/JobManager.h"
#include "sly/game/hud/HudManager.h"
#include "sly/game/hud/HudCostumeWheel.h"
#include "sly/tuning/TargetRangeTuning.h"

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
void CharacterCompSetAnimController(EntityComponent* component, void* controller)
{
    static_cast<components::AnimComponent*>(component)->SetController(static_cast<anim::AnimController*>(controller));
}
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
ape::Vec3 CharacterCompVelocity(EntityComponent* component) { return static_cast<components::PhysicsComponent*>(component)->LastVelocity(); }
float CharacterCompSpeed(EntityComponent* component)
{
    return static_cast<components::PhysicsComponent*>(component)->speed;
}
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

void PhysicsCompReset(EntityComponent* component) { component->ResetState(); }
void PhysicsCompResetAfterSwap(EntityComponent* component)
{
    static_cast<components::PhysicsComponent*>(component)->SetMovementMode(components::kPhysMode_Ground);
}
void PhysicsCompSetBodyEnabled(EntityComponent* component, bool enabled) { PhysicsOf(component)->SetBodyEnabled(enabled); }
// Foot IK set `event` is switched off.
void CharacterCompSendAnimEvent(EntityComponent* component, uint32_t event)
{
    if (auto* controller = static_cast<components::AnimComponent*>(component)->controller)
        controller->SetFootIkEnabled(event, false);
}
void Component10SetHidden(EntityComponent* component, bool hidden)
{
    static_cast<components::ProcEyesComponent*>(component)->flag80 = hidden;
}
void Component24Reset(EntityComponent* component) { static_cast<components::WheelchairComponent*>(component)->ResetArms(false); }
void Component15Reset(EntityComponent* component) { static_cast<components::CustomModelComponent*>(component)->RefreshPose(); }
void EntityAttachChild(Entity* parent, const EntityChildLink& link) { parent->AttachChild(link); }
int PhysicsCompMovementMode(const EntityComponent* component) { return int(PhysicsOf(component)->MovementMode()); }
bool ListenerIsHeavy(EntityListener* listener)
{
    auto* controller = dynamic_cast<levels::ai::AIController*>(listener);
    return controller && controller->IsHeavy();
}
void ListenerOnDropped(EntityListener* listener, const ape::Vec3& dropVelocity)
{
    auto* controller = dynamic_cast<levels::ai::AIController*>(listener);
    if (controller)
        controller->ApplyPush(dropVelocity);
}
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
void GameWorldQueueCallback(int list, WorldCallback fn, void* owner, Entity* entity)
{
    if (g_game)
        g_game->AddCallback(list, reinterpret_cast<void*>(fn), owner, entity);
}
void GameWorldQueueCallback(int list, TimedWorldCallback fn, void* owner, Entity* entity)
{
    if (g_game)
        g_game->AddCallback(list, reinterpret_cast<void*>(fn), owner, entity);
}
void GameWorldDequeueCallbacks(int list, void* owner)
{
    if (g_game)
        g_game->RemoveCallback(list, owner, static_cast<Entity*>(owner));
}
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
Entity* HitSourceOwner(Entity* source, HitOwnerKind kind)
{
    switch (kind) {
    case kHitOwner_Thrower: return static_cast<TargetableCBase*>(source)->thrower;
    case kHitOwner_Owner: return static_cast<RigidEntityB19198*>(source)->linkedA;
    case kHitOwner_Spawner: return static_cast<ActorEntity*>(source)->field_190;
    }
    return nullptr;
}
bool ThrownBySelf(Entity* thrown, Entity* entity)
{
    const auto* target = static_cast<const TargetableCBase*>(thrown);
    return ((target->targetFlags >> 8) & 3u) == 3u && target->thrower == entity;
}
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
    constexpr uint32_t kTrophy_MeleeHit = ape::NameHash("SpecialWeaponHit");
    if (!victim->listener || !hit.source || !(hit.source->classBits & 1))
        return;
    if (hit.damageBits & 0x0400)
        AwardTrophyByName(kTrophy_MeleeHit);
    if (hit.damageBits & 0x0800)
        AwardTrophyByName(kTrophy_MeleeHit);
}
bool ListenerIgnoresDamage(EntityListener* listener)
{
    auto* controller = dynamic_cast<levels::ai::AIController*>(listener);
    return controller && (controller->flags1 & levels::ai::AIController::kF1_HitLocked);
}
bool ListenerAllowsUpdate(EntityListener* listener)
{
    auto* controller = dynamic_cast<levels::ai::AIController*>(listener);
    return !controller || controller->Slot36();
}
void GameWorldPlayerDamaged(uint32_t player)
{
    if (g_game)
        g_game->OnPlayerDown(player);
}
void GameWorldNpcDamaged(Entity* entity)
{
    if (g_game)
        g_game->SnapMeterOf(entity);
}
ape::Vec3 PhysicsCompUpVector(EntityComponent* component) { return PhysicsOf(component)->CollisionSize(); }
ape::Vec3 PhysicsCompSideVector(EntityComponent* component) { return PhysicsOf(component)->CollisionOffset(); }
ape::Vec3 PhysicsCompBodyPosition(EntityComponent* component) { return PhysicsOf(component)->BodyCenter(); }
void* AnimMapFindClip(EntityComponent* animMap, uint32_t name)
{
    return static_cast<components::AnimMapComponent*>(animMap)->FindClip(name);
}
void EntityRootMotionDelta(Entity* entity, ape::Matrix34& out, bool consume) { entity->RootMotionDelta(out, consume, 0, 0.0f); }
void EntitySetWorldTransform(Entity* entity, const ape::Matrix34& transform) { entity->SetTransform(transform); }
ape::ApeAnimScriptInstance* EntityStartScript(Entity* entity, ape::ApeAnimScript* script, bool flag, bool attach)
{
    return entity->StartScript(script, flag ? 1u : 0u, attach);
}
void AttachAnimScript(ape::ApeAnimScriptInstance* instance) { instance->SetRemoveWhenFinished(false); }
// The power the disguise ran on is used up.
void PlayerBlockDisguiseEnded(uint32_t player)
{
    if (g_game)
        g_game->Player(int(player)).HoldMeter(0.0f);
}
Entity* AttackTargetOf(Entity* attacker) { return static_cast<ScriptedEntity*>(attacker)->killer; }
float ScoringValue(EntityComponent* scoring) { return static_cast<components::ScoringComponent*>(scoring)->score; }
void ScoringAward(EntityComponent* scoring, int points, int multiplier)
{
    static_cast<components::ScoringComponent*>(scoring)->ShowScore(points, uint32_t(multiplier));
}
bool ScoringPaid(EntityComponent* scoring) { return static_cast<components::ScoringComponent*>(scoring)->triggered; }
void ScoringSetPaid(EntityComponent* scoring) { static_cast<components::ScoringComponent*>(scoring)->triggered = true; }
// The Spark Runner ball keeps the points.
void AddPlayerScore(uint32_t player, int points)
{
    if (Entity* ball = g_game ? g_game->PlayerCharacter(int(player)) : nullptr)
        static_cast<RigidProp*>(ball)->score += uint32_t(points);
}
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
Entity* InteractionUser(EntityComponent* interaction) { return static_cast<InteractionComponent*>(interaction)->user; }
// 2 is "being used" (InteractionComponent::kState_Active).
int32_t InteractionUsers(EntityComponent* interaction) { return static_cast<InteractionComponent*>(interaction)->state; }
Entity* CharacterCarried(Entity* character) { return static_cast<Character*>(character)->carried; }
// The power recharge rate, kept as bits.
uint32_t PlayerBlockValue10D8(uint32_t player)
{
    uint32_t bits = 0;
    if (g_game)
        std::memcpy(&bits, &g_game->Player(int(player)).meterRate, sizeof bits);
    return bits;
}
int CarryCompFreeSlot(EntityComponent* carry)
{
    return static_cast<components::ReceptacleComponent*>(carry)->FreeSlot();
}
void GroupVarSetValue(void* var, float value) { static_cast<ape::ApeAnimScriptFloatVar*>(var)->SetFloat(value); }
void PlayerBlockSetValue10D8(uint32_t player, uint32_t value)
{
    if (g_game)
        std::memcpy(&g_game->Player(int(player)).meterRate, &value, sizeof value);
}
void InteractionWithdraw(EntityComponent* interaction) { static_cast<InteractionComponent*>(interaction)->Withdraw(); }
bool CharacterWantsToLeave(Entity* character)
{
    auto* control = static_cast<Character*>(character)->field_17C;
    const auto* input = control ? static_cast<const components::ControlComponent::Input*>(control->DataBlockB()) : nullptr;
    return input && (input->actions[0] & (1u << 19)) != 0;   // action 9 went down
}
bool CharacterCompHasController(EntityComponent* component)
{
    return static_cast<components::AnimComponent*>(component)->controller != nullptr;
}
// Installs (or with a null hook clears) the pose hook of the character
// component's animation controller; nothing without a controller.
void CharacterCompSetPoseHook(EntityComponent* component, void (*hook)(void*), void* arg)
{
    anim::AnimController* controller = static_cast<components::AnimComponent*>(component)->controller;
    if (controller)
        controller->SetPoseHook(hook, arg);
}
float PlayerBlockBusyTime(uint32_t player) { return g_game ? g_game->Player(int(player)).meter : 0.0f; }
void GameWorldDequeueSafeCallback(Entity* safe) { GameWorldDequeueCallbacks(3, safe); }
void InteractionClearFlag20(EntityComponent* interaction)
{
    static_cast<InteractionComponent*>(interaction)->interactFlags &= ~InteractionComponent::kFlag_ReleaseOnEnd;
}
void PlayCharacterFx(EntityComponent* component, uint32_t fx, float length, float fade)
{
    static_cast<components::AnimComponent*>(component)->PlayAnim(length, fade, 0.0f, 0.0f, fx, 0, false, -1);
}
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
void SetAnimScriptKeepAlive(void* script, bool keep) { static_cast<ape::ApeAnimScriptInstance*>(script)->SetKeepAlive(keep); }
// The dead have nothing left to obey for.
bool IgnoresKillOrder(Entity* entity) { return static_cast<ScriptedEntity*>(entity)->IsDead(); }
void* EntityPlayDirectorScriptInstance(Entity* entity, uint32_t script) { return entity->StartScript(script, 0, true); }
void CullManagerRelease(uint32_t handle)
{
    if (game::FxManager* effects = game::GetFxManager())
        effects->StopEffect(handle);
}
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
// The abilities on Sly's item wheel.
void* GadgetAbilityList() { return hud::FindType400(ape::NameHash("WheelMenu_Bentley")); }  // NOTE: element name unknown
int GadgetAbilityCount(void* list) { return static_cast<hud::HudCostumeWheel*>(list)->PageCount(); }
uint32_t GadgetAbility(void* list, int index) { return static_cast<hud::HudCostumeWheel*>(list)->PageItem(index); }
void* FindHudElement(uint32_t name) { return hud::Find(name); }
void HudElementHide(void* element) { static_cast<hud::HudObject*>(element)->Show(false, true, false); }
void HudElementShow(void* element, float time, const char* text)
{
    static const uint8_t kNoTint[4] = {0, 0, 0, 0};
    static_cast<hud::HudObject*>(element)->ShowText(time, text, true, false, nullptr, kNoTint);
}
bool IsGameTimeFrozen() { return g_game && g_game->cutsceneQueue.Count() != 0; }
void Component11Refresh(EntityComponent* component) { static_cast<components::IKComponent*>(component)->RefreshSolvers(); }
void Component10SetAlternate(EntityComponent* component, bool alternate)
{
    static_cast<components::ProcEyesComponent*>(component)->SwapMaterials(alternate ? 1 : 0);
}
uint32_t Component15ObjectCount(EntityComponent* component) { return static_cast<components::CustomModelComponent*>(component)->groupCount; }
ape::world::ApeObj* Component15Object(EntityComponent* component, uint32_t index)
{
    return static_cast<components::CustomModelComponent*>(component)->models[index];
}
// An attack is running.
bool Component03Busy(EntityComponent* component)
{
    return (static_cast<components::CombatComponent*>(component)->field_28 & 0x80000000u) != 0;
}
bool ShootingCompBusy(EntityComponent* component) { return static_cast<components::ShootingComponent*>(component)->aiming; }

ape::world::ApeObj* CreateGeomInstance(void* geomDef, bool flag)
{
    return ape::world::CreateGeomInstance(static_cast<ape::world::ApeDef*>(geomDef), flag);
}
void SetGeomMaterialColor(ape::world::ApeObj* object, const uint8_t color[4]) { SetGeomColor(object, color); }
void CharacterHudColor(const EntityDef* def, uint8_t out[4])
{
    const ape::xml::Color8 color = sly::CharacterHudColor(def ? static_cast<const CharacterDef*>(def)->characterName : 0,
                                                          ape::xml::Color8{255, 255, 255, 255});
    out[0] = color.r;
    out[1] = color.g;
    out[2] = color.b;
    out[3] = color.a;
}
void AnimControllerSetFlag(void* controller, uint16_t bit, bool on)
{
    if (auto* anim = static_cast<anim::AnimController*>(controller))
        anim->flags = on ? uint16_t(anim->flags | bit) : uint16_t(anim->flags & ~bit);
}
static void ForwardCharacterAnimEvent(const char* event, bool fromAnnotation, void* entity)
{
    EntityAnimEventListener(event, fromAnnotation, entity);
}
void AnimControllerSetEventSink(void* controller, Entity* owner)
{
    auto* anim = static_cast<anim::AnimController*>(controller);
    anim->eventCallback = ForwardCharacterAnimEvent;
    anim->eventUserData = owner;
}

uint8_t PlayerProfileIndex(uint32_t player) { return g_game ? g_game->Player(int(player)).index : 0; }
uint8_t* ProfileAbilityPromptCounts(uint8_t profile) { return game::ProfileProgress(profile).abilityPromptCounts; }
uint32_t AbilityPromptHudName(int slot)
{
    static constexpr uint32_t kNames[3] = {ape::NameHash("RightButtonInfoPrimary"), ape::NameHash("RightButtonInfoSecondary"), 0x9A436A2Eu};  // NOTE: names unknown
    return kNames[slot];
}
bool ProfileAlternateCostume(uint8_t profile, uint32_t costume)
{
    return (game::ProfileProgress(profile).extraStates[costume] & 0x02u) != 0;
}
uint32_t ProfileSelection(uint8_t profile, uint32_t offset)
{
    // `offset` is the console's place in the record: the cane's damage type
    // or one of the wheel choices after it.
    const game::PlayerProgress& progress = game::ProfileProgress(profile);
    return offset == 0x124 ? progress.caneDamageType : progress.wheelChoice[(offset - 0x128) / 4];
}
bool LevelPlayerHasAbility(uint32_t player, int ability)
{
    const LevelParams* level = g_game ? g_game->levelParams : nullptr;
    if (!level || player >= level->PlayerCount())
        return false;
    return (level->Player(player).abilities[ability >> 5] >> (ability & 31)) & 1u;
}
uint32_t PurchasedAbilities(uint32_t character, uint32_t* out, uint32_t max)
{
    std::vector<uint32_t> items;
    CollectBoughtItems(character, items);
    const uint32_t count = std::min<uint32_t>(uint32_t(items.size()), max);
    std::copy_n(items.begin(), count, out);
    return count;
}
bool WorldFlag(uint32_t name) { return HasListeners(name); }
bool PhysicsWorldPresent() { return physics::CurrentWorld() != nullptr; }

void EntityPlayDirectorScript(Entity* entity, uint32_t script) { entity->StartScript(script, 0, true); }
// The spawned weapon goes to the hand slot.
void EntityAttachSpawned(Entity* parent, EntityPlacement& placement, Entity* child)
{
    (void)placement;
    constexpr uint32_t kSlot_Weapon = ape::NameHash("Crook");
    EntityChildLink link(child);
    link.partName = kSlot_Weapon;
    link.flags = kChild_KeepOnDetach;
    parent->AttachChild(link);
}

// Forwards to Character::SettleAfterMove (0x0012C968); `a` is not used.
void CharacterSettleAfterMove(Entity* character, float time, int32_t a, int32_t b)
{
    (void)a;
    static_cast<Character*>(character)->SettleAfterMove(time, uint32_t(b));
}
void CharacterStoreRestorePoint(Entity* character) { static_cast<Character*>(character)->StoreRestorePoint(); }

void CharacterPlayTurretHitClip(EntityComponent* component)
{
    constexpr uint32_t kClip_TurretHit = ape::NameHash("Interact_CannonA_HitReact");
    auto* anim = static_cast<components::AnimComponent*>(component);
    if (g_playerTurretAdditiveHitReact)
        anim->PlayAdditiveAnim(kClip_TurretHit, 0, false);
    else
        anim->PlayAnim(1.0f, 0.25f, 0.0f, 0.0f, kClip_TurretHit, 0, false, -1);
}
bool HolderComponentGuards(EntityComponent* holder)
{
    return (static_cast<components::CombatComponent*>(holder)->field_28 & 0x1000u) != 0;
}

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

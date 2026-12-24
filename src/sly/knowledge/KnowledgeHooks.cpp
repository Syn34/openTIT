// openTIT - What the knowledge callbacks ask of other systems (see
// KnowledgeHooks.h).
#include "sly/knowledge/KnowledgeHooks.h"
#include "sly/components/WeaponComponent.h"
#include "sly/entity/Character.h"
#include "sly/entity/PhysicalEntity.h"
#include "sly/game/GameMessages.h"
#include "sly/levels/ai/AIController.h"
#include "sly/levels/ai/AICharacter.h"
#include "sly/levels/ai/AIComponent.h"
#include "sly/anim/AnimController.h"
#include "sly/components/AnimComponent.h"
#include "sly/components/PhysicsComponent.h"
#include "sly/game/AppRuntime.h"
#include "sly/game/AudioSystem.h"
#include "sly/game/AudioVoices.h"
#include "sly/game/SlyGame.h"
#include "ape/anim/ApeAnimScript.h"
#include "ape/anim/ApeAnimScriptVars.h"
#include "ape/sys/ApeFrameClock.h"
#include "ape/world/ApeDef.h"
#include "ape/world/ApeObj.h"

namespace sly {
namespace knowledge {

float FrameTime() { return ape::FrameDeltaTime(); }
ape::ApeLevelDef* CurrentLevelDef() { return g_game ? g_game->levelDef : nullptr; }
void SendGameEvent(Entity* sender, Entity* receiver, uint32_t event, uint32_t data, bool immediate)
{
    PostGameMessage(sender, receiver, event, data, immediate);
}
void BroadcastGameEvent(Entity* sender, uint32_t group, uint32_t event, uint32_t data)
{
    PostToListeners(sender, group, event, data);
}
void EntitySetDirectorState(Entity* entity, uint32_t state) { entity->SetTimeScale(state, false); }
void CharacterPlayAnim(EntityComponent* character, const char* anim)
{
    static_cast<components::AnimComponent*>(character)->PlayAnimByName(1.0f, 0.25f, 0.0f, 0.0f, anim, 0, false, -1);
}
void EntityPlayAnim(Entity* entity, const char* anim) { entity->PlayClipByName(1.0f, 0.25f, 0.0f, anim, 0, false); }
void PlayRuleSound(Entity* entity, audio::SoundName* sound, const RuleSound& play)
{
    audio::SoundParams params;
    params.exclusiveGroup = play.exclusiveGroup;
    params.exclusivePriority = play.exclusivePriority;
    if (entity)
        entity->PlaySound(sound, &params, play.attachType, play.part, play.useSurface, true, play.layer);
    else
        audio::PlaySoundWithParams(sound, &params);
    audio::SetRequestBusA(params, nullptr);
    audio::SetRequestBusB(params, nullptr);
}
void* EntityPlayDirScript(Entity* entity, uint32_t script) { return entity->StartScript(script, 0, true); }
void EntityAttachDirScript(Entity* entity, uint32_t script) { static_cast<entity::Character*>(entity)->PlayScript19C(script); }
void EntityStopDirScript(Entity* entity) { static_cast<entity::Character*>(entity)->EndScript19C(); }
bool EntitySurfaceType(Entity* entity, uint32_t* surface)
{
    const auto* physics = static_cast<const components::PhysicsComponent*>(entity->GetComponent00());
    if (!physics || physics->MovementMode() != components::kPhysMode_Ground)
        return false;
    *surface = physics->groundMaterial;
    return true;
}
void ScriptSetVar(void* script, uint32_t var, uint32_t value)
{
    ape::ApeAnimScriptVar* variable = static_cast<ape::ApeAnimScriptInstance*>(script)->FindVar(var);
    if (variable && variable->GetType() == ape::AnimScriptVarType::Int)
        static_cast<ape::ApeAnimScriptIntVar*>(variable)->SetInt(int32_t(value));
    else if (variable && variable->GetType() == ape::AnimScriptVarType::Hash)
        static_cast<ape::ApeAnimScriptHashVar*>(variable)->SetHash(value);
}
void AIHighlight(Entity* entity, bool on) { levels::ai::SetAIHighlight(entity, on, false); }
void AISetAttackInvincible(Entity* entity, bool on)
{
    using levels::ai::AIController;
    if (auto* controller = dynamic_cast<AIController*>(entity->listener))
        controller->flags1 = on ? uint8_t(controller->flags1 | AIController::kF1_HitLocked)
                                : uint8_t(controller->flags1 & ~AIController::kF1_HitLocked);
}
void AISetMaxRotationRate(Entity* entity, float rate)
{
    auto* ai = static_cast<levels::ai::AIComponent*>(entity->GetComponent0D());
    if (ai && ai->controller)
        ai->controller->turnRate = rate;
}
void CharacterSetAdditiveAlpha(Entity* entity, float alpha)
{
    if (auto* anim = static_cast<components::AnimComponent*>(entity->GetCharacterComponent()))
        anim->field_17C = alpha;
}
void EntitySetMotionTuning(Entity* entity, float x, float y, float z, float rotation)
{
    entity->rootMotionScale = {x, y, z, 0.0f};
    entity->rootMotionWeight = rotation;
    entity->flags2 |= entity::kEnt2_RootMotionDamped;
}
void PadRumble(int controller, float strength, float duration)
{
    if (controller >= 0 && controller < kLocalPlayerCount)
        GetAppRuntime().players[controller].Rumble(strength, duration);
}
void CharacterPlayFootstep(Entity* entity, bool rightFoot, uint32_t attachType)
{
    // Characters only (entity type bit 3).
    if (entity && entity->HasTypeBit(3))
        static_cast<entity::Character*>(entity)->PlayFootstep(rightFoot, attachType);
}
void CharacterFootIK(Entity* entity, uint32_t foot, bool enabled)
{
    auto* anim = static_cast<components::AnimComponent*>(entity->GetCharacterComponent());
    if (anim && anim->controller)
        anim->controller->SetFootIkEnabled(foot, enabled);
}
void CharacterSetProjectileParams(Entity* entity, float scalar, bool reflect, bool reflectRandom)
{
    entity::DamageSettings& damage = static_cast<entity::Character*>(entity)->damage;
    damage.projectile = scalar;
    damage.projectileReflect = reflect;
    damage.projectileRandomReflect = reflectRandom;
}
float CharacterAnimDuration(EntityComponent* character) { return static_cast<components::AnimComponent*>(character)->LayerDuration(0); }
void CharacterSetAnimSpeed(EntityComponent* character, float speed) { static_cast<components::AnimComponent*>(character)->SetLayerSpeed(speed, 0); }
bool SoundAlertSuppressed(Entity* entity)
{
    constexpr int kAbility_Quiet = 12;   // NOTE: name from this use
    return static_cast<entity::Character*>(entity)->abilities.IsUsable(kAbility_Quiet) && entity->GetState(0) == 0 &&
           entity->GetState(1) == 0 && entity->GetState(2) == 3;
}
void SkinRequestFire(EntityComponent* skin)
{
    if (skin)
        static_cast<components::WeaponComponent*>(skin)->flags |= components::WeaponComponent::kFlag_FireOnce;
}
bool EntityHasAttachPoint(Entity* entity, uint32_t name)
{
    const ape::world::ApeDef* def = entity->object ? entity->object->GetDef() : nullptr;
    if (def && def->m_locators && def->m_locators->Find(name))
        return true;
    return entity->FindBone(name) >= 0;
}
Entity* LaunchDirectProjectile(const entity::ProjectileLaunch& launch, bool highArc)
{
    entity::ProjectileLaunch request = launch;
    request.highArc = highArc;
    return entity::LaunchDirectProjectile(request);
}
void AIAddMeleeAttack(Entity* attacker, Entity* target, uint32_t bone, const MeleeAttackParams& params)
{
    levels::ai::AIManager* manager = levels::ai::GetAIManager();
    if (!manager)
        return;
    levels::ai::AIAttackDesc desc;
    desc.damage = params.field_3C;
    desc.push = params.field_40;
    desc.radius = params.field_30;
    desc.offset = params.offset;
    desc.field_34 = params.field_34;
    desc.reaction = params.field_38;
    manager->AddAttack(attacker, target, bone, desc);
}

} // namespace knowledge
} // namespace sly

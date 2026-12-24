// openTIT - Calls of the knowledge callbacks into systems outside this
// module. Each names the console function,
// field or virtual slot it stands for.
#pragma once

#include "ape/math/ApeMath.h"

#include <cstdint>

namespace ape { class ApeLevelDef; }
namespace sly {
namespace audio { struct SoundName; }
namespace entity { class Entity; class EntityComponent; struct ProjectileLaunch; }

namespace knowledge {

using entity::Entity;
using entity::EntityComponent;

// Frame time of the game clock (0x011DE098, clock 0x011DE094).
float FrameTime();

// Level definition of the running level (game world +0x1281C0).
ape::ApeLevelDef* CurrentLevelDef();

// Game events: 0x004705F8 (to one entity) and 0x00470660 (to the listeners
// of a group).
void SendGameEvent(Entity* sender, Entity* receiver, uint32_t event, uint32_t data, bool immediate);
void BroadcastGameEvent(Entity* sender, uint32_t group, uint32_t event, uint32_t data);

// Entity virtual slot 32 (+0x80) with (state, 0). NOTE: Entity.h calls the
// slot SetTimeScale; the knowledge result names it the director state.
void EntitySetDirectorState(Entity* entity, uint32_t state);
// Plays an animation by name on a character component (0x0029817C, blend
// 1.0 / 0.25) or on a plain entity (virtual slot 51, +0xCC).
void CharacterPlayAnim(EntityComponent* character, const char* anim);
void EntityPlayAnim(Entity* entity, const char* anim);

// How a rule plays its sound.
struct RuleSound {
    uint32_t attachType = 0;        // see Entity::PlaySound
    uint32_t part = 0;              // bone or object name, 0: the entity itself
    bool useSurface = false;
    uint32_t layer = 0;             // animation layer a sound attached to the animation ends with
    uint32_t exclusiveGroup = 0;    // one sound of a group at a time
    int32_t exclusivePriority = 0;  // only a higher one replaces the group's sound
};
// Plays a sound for a rule: 2D (0x0044A374) without an entity, else on the
// entity (0x000DB348); the request's buses are reset afterwards (0x00440AC4 /
// 0x00440A40).
void PlayRuleSound(Entity* entity, audio::SoundName* sound, const RuleSound& play);

// Director scripts: 0x000DCD20 (play, returns the script instance), 0x00129CB8
// (attach to the character), 0x00129C18 (stop the character's script).
void* EntityPlayDirScript(Entity* entity, uint32_t script);
void EntityAttachDirScript(Entity* entity, uint32_t script);
void EntityStopDirScript(Entity* entity);
// Surface the character stands on: component of slot 16 (+0x40) whose
// +0x1A0 bits 28-30 are 1 gives +0x198.
bool EntitySurfaceType(Entity* entity, uint32_t* surface);
// Sets a script variable's value (ApeAnimScriptInstance::FindVar 0x004BB4B4,
// value at +0x14).
void ScriptSetVar(void* script, uint32_t var, uint32_t value);

// AI highlight of a character (0x0001CC30).
void AIHighlight(Entity* entity, bool on);
// Field +0x131 bit 4 of the entity's listener (the AI controller).
void AISetAttackInvincible(Entity* entity, bool on);
// +0x4C of the controller (+0x18) of the AI component (slot 17, +0x44).
void AISetMaxRotationRate(Entity* entity, float rate);
// +0x17C of the character component (slot 15).
void CharacterSetAdditiveAlpha(Entity* entity, float alpha);
// Entity +0xE0/+0xE4/+0xE8/+0xF0 and flag 0x800 of +0xB0.
void EntitySetMotionTuning(Entity* entity, float x, float y, float z, float rotation);
// Rumble on the controller record 0x010B1A90 + index * 0x2EC0 (0x00464488).
void PadRumble(int controller, float strength, float duration);
// Footstep effect (0x0012BD94).
void CharacterPlayFootstep(Entity* entity, bool rightFoot, uint32_t attachType);
// Foot IK object (+0x24 of the character component) (0x0035327C).
void CharacterFootIK(Entity* entity, uint32_t foot, bool enabled);
// Character +0x210 / +0x214 / +0x215.
void CharacterSetProjectileParams(Entity* entity, float scalar, bool reflect, bool reflectRandom);
// Character animation speed: 0x00276B40 (length of the current clip) and
// 0x00276E4C (set the speed).
float CharacterAnimDuration(EntityComponent* character);
void CharacterSetAnimSpeed(EntityComponent* character, float speed);
// The noise is ignored while the character hides (+0x29C bit 7 set, bit 6
// clear, slot 8 states 0, 0, 3).
bool SoundAlertSuppressed(Entity* entity);
// Skin component +0x4F4 bit 30: fire the weapon.
void SkinRequestFire(EntityComponent* skin);
// Locator (object def +0xD0 +0x6C, 0x005848CC) or bone (0x000D14DC) named
// `name` exists on the entity.
bool EntityHasAttachPoint(Entity* entity, uint32_t name);

// A melee attack an AI character starts against its target: the AI manager
// remembers it as an attack sighting (0x0001B8C0, record of 0x50 bytes).
// Field names follow the sighting offsets; their meaning is not decoded.
struct MeleeAttackParams {
    float field_30 = 0.0f;       // rule field 1 (NOTE: radius, after the Link error text)
    float field_3C = 0.0f;       // rule field 2
    float field_40 = 0.0f;       // rule field 3
    ape::Vec3 offset{};          // rule fields 4-6, from the attach bone
    uint32_t field_34 = 0;       // rule field 7
    uint32_t field_38 = 0;       // rule field 8
};
void AIAddMeleeAttack(Entity* attacker, Entity* target, uint32_t bone, const MeleeAttackParams& params);

// Direct projectile launch ("launch type 2", 0x000EE710): the shot flies
// straight at the launch's speed (angleOrSpeed) towards the aim point, on
// the high arc with `highArc`. Null when nothing was spawned.
Entity* LaunchDirectProjectile(const entity::ProjectileLaunch& launch, bool highArc);

} // namespace knowledge
} // namespace sly

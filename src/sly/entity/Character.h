// openTIT - Characters (console vtable 0x00B14168, 0x550 bytes) and their
// definition (vtable 0x00B14138).
//
// Every playable and AI character is a Character: a scripted entity with up
// to three controllers (the AI controller "ControlAI", a temporary external
// controller "TmpExtControl" and the one currently driving it), damage
// settings, per-character sounds, follow-camera settings and a large state
// machine of movement states (0x00122000-0x00166000). Only the members the
// ported code touches are modelled.
#pragma once

#include "ape/container/ApeTSortedMap.h"
#include "ape/memory/ApeTArray.h"
#include "sly/camera/CameraSettings.h"
#include "sly/entity/Abilities.h"
#include "sly/entity/ScriptedEntity.h"
#include "sly/game/AudioSystem.h"
#include "sly/gameplay/StateMachine.h"

namespace sly::camera { class DefaultCameraMode; }
namespace ape::world { class ApeSplineInstance; }

namespace sly {
namespace entity {

// Base of the small tunable blocks embedded in definitions and characters
// (console vtable 0x00B0DB3C: destructor plus two callbacks, code at
// 0x0073799C-0x007379F4).
class TunableBlock {
public:
    // @func 0x0073799C TunableBlock::~TunableBlock
    // @func 0x007379AC TunableBlock::~TunableBlock (deleting)
    virtual ~TunableBlock() = default;
    // Slot 2: takes the values from the tuning variables.
    // @func 0x007379F0 TunableBlock::LoadDefaults
    virtual void LoadDefaults() {}
    // Slot 3: refreshes the block after the tuning changed; the blocks that
    // read tuning variables reload them. True when handled.
    // @func 0x007379F4 TunableBlock::Reload
    virtual bool Reload() { return true; }
};

// Follow-camera settings of a character definition (vtable 0x00B14108;
// the settings sit at +0x10).
class CameraSettingsBlock : public TunableBlock {
public:
    // The Camera.Default.* values except the field-of-view rate, the
    // heading rate and the look-ahead mode, which keep their own (0x00119C00).
    void LoadDefaults() override;
    ~CameraSettingsBlock() override;
    bool Reload() override;

    camera::CameraSettings settings;   // +0x10
};

// Damage settings of a character (vtable 0x00B0DB6C, Entity.Character.Damage.*).
class DamageSettings : public TunableBlock {
public:
    ~DamageSettings() override;
    void LoadDefaults() override;
    bool Reload() override;

    float impactScalarDyn = 0.0f;      // +0x04 (character +0x1F0)
    float impactScalarKey = 0.0f;
    float melee = 0.0f;
    float blast = 0.0f;
    float environment = 0.0f;
    float environmentFire = 0.0f;
    float environmentElectric = 0.0f;
    float environmentPoisonDuration = 0.0f;
    float projectile = 0.0f;
    bool projectileReflect = false;
    bool projectileRandomReflect = false;
    float projectileAngle = 0.0f;
    float projectileVelScalar = 0.0f;
};

// Something that drives a character (AI, player input, scripted control):
// the control components of sly/components (ControlComponent).
using CharacterController = EntityComponent;

// Something that watches a character (Character +0x530); slot 75 (+0x12C)
// takes the character off its list.
class CharacterWatcher {
public:
    virtual ~CharacterWatcher() = default;
    virtual void ForgetCharacter(class Character* character) = 0;
};

class Character : public ScriptedEntity {
public:
    Character() = default;
    // Sets up the controllers (the pad for a player, "ControlAI" for an AI
    // ally, "TmpExtControl"), the animation component, tint, damage
    // settings, sounds, costume and follow-camera settings (0x00120A58).
    explicit Character(const objects::ScriptedInstanceDesc& desc);
    ~Character() override;
    // Takes `transform` (unless it is already the entity's, within 1e-5) and
    // hands it to the physics component and the AI controller (0x001280F8).
    // NOTE: name descriptive; the player AI calls it.
    void SetTransformAll(const ape::Matrix34& transform);
    void ApplyVisibility(bool visible) override;
    // Characters never ask anything of an interaction partner.
    // @func 0x00127ECC Character::InteractionNeeds
    uint32_t InteractionNeeds(int kind, Entity* other) override { (void)kind; (void)other; return 0; }
    // Render object of the character component.
    ape::world::ApeObj* GetRenderObject() override;

    // Bits of flags3C8.
    enum Flags3C8 : uint8_t {
        kFlag3C8_NoCostume  = 0x01,   // profile outfits are not applied
        kFlag3C8_Bit1       = 0x02,
        kFlag3C8_Visible    = 0x04,   // copy of the visibility while fading
        kFlag3C8_Opaque     = 0x08,   // forced opaque
        kFlag3C8_FadeBuffer = 0x10,   // the fade buffer must be pushed
        kFlag3C8_FadeB      = 0x20,
        kFlag3C8_FadeA      = 0x40,
        kFlag3C8_Bit7       = 0x80,   // set by the constructor. NOTE: meaning unknown
    };
    // Queues the world callback that puts a fading character back on the
    // fade list once it is gone from the update lists.
    void QueueFadeRequeue();

    // Bit 3 of +0x3C8; turning it on also restores full opacity.
    // NOTE: name from use (0x00124370).
    void SetForceOpaque(bool on);
    // Sets bit 1 of +0x3C8.
    // @func 0x0012D344 Character::SetFlag3C8Bit1
    void SetFlag3C8Bit1() { flags3C8 |= 0x02; }
    // Opacity of the character and its attachments (0x001241A0).
    void SetOpacity(uint8_t alpha);
    // Character variant check: class bit 5 and definition word +0x3D4 ==
    // 0x04318BE6 (0x0012999C). NOTE: meaning of the variant unknown.
    bool IsVariant04318BE6() const;
    // Leaves the interaction state: while layer 1 is in state 6 both state
    // layers go back to state 0 (0x0012D290). NOTE: the state's name is not
    // known; the users of interactive objects call it when a use ends.
    void LeaveInteractState();
    // A takedown the AI did not notice (no controller alerted) counts toward
    // the takedown trophy (0x0013D530).
    void CountStealthTakedown();
    // While both state layers are in state 0 (idle): the second word of the
    // idle state's data, when `requireFlag` is clear or the data's flag bit
    // 17 is set; 0 otherwise (0x001293C0). NOTE: the word's meaning is not
    // known (a component of 0x002794F0 asks for it).
    uint32_t IdleStateValue(bool requireFlag);
    // Stops the animation driver (component 0x17) when it is playing a
    // script (state 7) (0x00129BC0).
    void StopScriptedAnimation();
    // Component 0x0E: selects mode 0xCABDE7BA (word +0x1C) (0x0012BD5C).
    void SetComponent0EMode();
    // Takes the character's camera settings override off the default camera
    // mode that holds it (0x0013AE28).
    void ReleaseCameraOverride();

    // -- 0x0011F000-0x0012A000 (CharacterMethods.cpp) ---------------------------
    // Slot 3 of the definition aside, these are the character's own helpers
    // and its overrides of entity slots 25-38 and 83-88.

    // Model variants (skinMode): the definition carries an alternate model
    // per variant; the class bits pick one (0x0011F0E4).
    enum SkinMode : int32_t {
        kSkin_Default = 0, kSkin_Variant1 = 1, kSkin_Variant2 = 2,
        kSkin_Variant3 = 3, kSkin_Variant4 = 4, kSkin_Variant5 = 5,
    };
    // Picks the model for the class bits and switches the character
    // component to it, optionally resetting the pose first.
    void UpdateSkin(bool resetPose);
    // Entity attached to the weapon part, if any (0x0011F2C8).
    Entity* WeaponEntity() const;
    // Replaces the attached weapon with a new one spawned from `defName` (0x0011F32C).
    void AttachWeapon(uint32_t defName);
    // Applies the costume, weapon and outfit selections of the player's
    // profile (0x0011F7B8). `force` swaps the model even while busy.
    void ApplyProfileCostume(bool force);
    // Finds the aim UI objects named by the definition (0x0011FCC0).
    void FindAimUiObjects();
    // Moves the current tint toward the target tint by `t` (0..1) and pushes
    // it to the model and the attached props when it changed (0x0011FFF0).
    void UpdateTint(float t, bool force);
    // Slot 30: tint toward `color`/`amount` (immediately with `immediate`);
    // passed on to the attached children (0x00120338).
    void SetTint(float amount, const uint8_t color[4], bool immediate) override;
    // Hooks the animation controller up to the character component, picks
    // the model and refreshes component 0x11 (0x00120490).
    void InitAnimation();
    // Rebuilds the ability states from the definition, the level's unlocks,
    // the purchases and the costume (0x001205FC).
    void RefreshAbilities();
    // Character slots 10/11.
    bool Release(bool kill) override;                // 0x00122518
    // Slot 11: back to the idle state with the physics and props reset (0x00122830).
    void ResetState() override;
    // Takes `entity` into the hands (null drops the current one): attached at
    // `part` (definition default when null) with `offset`/`rotation` (the
    // definition's carry offset and Euler angles when null) (0x00121FA8).
    void SetCarried(Entity* entity, const uint32_t* part, const ape::Vec3* offset,
                    const ape::Vec4* rotation, bool parentRotation);
    // Drops the carried entity; its listener is told first, without one the
    // entity is released when `release` (0x001244A4).
    void DropCarried(bool release);
    // Pushes the fade buffer to the model and the fading children (0x00123F70).
    void ApplyFadeBuffer();
    // Slot 14: while fading or with a pending fade buffer, records the
    // visibility (kFlag3C8_Visible), applies the fade and hides the character.
    void UpdateFade() override;
    // Back to full opacity after a scripted fade (0x001243D0).
    void ResetFade();
    void SetActive(bool active) override;            // slot 44 (0x00124598)
    void SetRenderId(uint32_t id) override;          // slot 26 (0x00124A04)

    // Slot 13: follows the root animation's motion (0x0012852C).
    // NOTE: the entity base slot (0x000D8954) is not declared on Entity.
    virtual void ApplyRootMotion();
    void* FindAnimClip(uint32_t nameHash) override;          // slot 47
    void* FindAnimClipByName(const char* name) override;     // slot 48
    // Slots 72/73: axes of the surface the physics component moves on
    // (ground, water, wall). NOTE: names from the values returned.
    ape::Vec3 GetUpVector() override;
    ape::Vec3 GetSideVector() override;
    // Slot 21: the physics component follows, placed at the side vector's
    // offset from the new transform; the AI controller is told too.
    void SetTransform(const ape::Matrix34& m) override;
    // Slot 71: the entity held in layer 1 state 6 (a player) aims for the
    // character; else the definition's aim offset, or one from the physics
    // component, from the transform.
    ape::Vec3 GetAimPoint() override;
    // Slot 39: the camera point of the character (side vector, the up
    // vector's height and Entity.Character.CamPosOffset) in the locator's
    // frame, or the character's; layer 0 state 2 with layer 1 state 3 keeps
    // the height in its state data.
    ape::Vec3 GetLocatorPosition(const ape::Matrix34* locator) override;
    // Slot 43: in layer 1 state 4, message 0x130E3F81 takes the character
    // held in the state data (+0x60) as a child, unless it is heavy; its AI
    // is switched on and its body put back into the world.
    void HandleMessage(const EntityMessage& msg) override;
    uint32_t InteractionOffer(int kind, Entity* other) override;   // slot 74
    bool CanInteractWith(Entity* other, int kind, float* priority = nullptr) override;        // slot 76

    // Starts the director script `scriptName` of the default library as the
    // character's script (+0x198), ending the current one first when a new
    // one starts or `stopCurrent` (0x00128C74).
    ape::ApeAnimScriptInstance* PlayCharacterScript(uint32_t scriptName, bool stopCurrent);
    // Swaps the character to another definition (0x00124D58, not ported).
    void SwapCharacter(EntityDef* newDef, bool keepState);
    // 0x00125950 / 0x00125998.
    void BecomeSly();
    void EndDisguise();
    void SetVisible(bool visible, bool immediate, bool children, bool components) override;   // slot 22

    // The secondary script (+0x19C): ended ("End", one step, orphaned)
    // (0x00129C18), or replaced by a new director script (0x00129CB8).
    void EndScript19C();
    void PlayScript19C(uint32_t scriptName);
    // Gives the cull manager handle (+0x1E0, in use while +0x1E2 is set) back (0x00129B58).
    void ReleaseCullHandle();
    // Point the physics component steers to (component +0x2A0, flag bit 23) (0x0012BC20).
    void SetPhysicsTarget(const ape::Vec3& point);
    // Throws the character with a velocity (physics steering vector plus
    // the launch flag of the movement state).
    void Launch(const ape::Vec3& velocity);

    // The binocucom can be brought out: it is put away, the ability is
    // usable, nothing is carried, no attack or shot is running and the
    // character idles (both layers in state 0) or hangs from a point that
    // allows it (layer 0 state 3) (0x0012E664).
    bool CanUseBinocucom();
    // Whether the character may switch in or out of its disguise now: not
    // while time is frozen, during an attack or with the binocucom up; only
    // in the idle, rail, track (when the job's disguise allows it) and
    // costume states (0x0012B650).
    bool CanToggleDisguise();
    // Times the "Disguise" action: a tap (released before
    // Hud.Wheel.ButtonHoldTime) swaps to the job's disguise, or back to Sly
    // for a disguised character; with the ability blocked a "not available"
    // message shows instead (0x0012E930). Holding it is left to the item
    // wheel.
    void UpdateDisguiseButton(float dt);
    // Bentley loses the abilities the gadget list grants (0x0012E41C).
    void ClearGadgetAbilities();
    // Replaces the gadget component (type 0x1A) by one built from the named
    // component template; null removes it (0x0012E534).
    void SetGadget(uint32_t templateName);

    // State handlers: the character's state machine calls one member per
    // state through the table at 0x00F64780 (59 entries, most of them the
    // large movement states of 0x00131798-0x00165198). Each gets the state
    // machine's message and returns true when handled.
    using StateMessage = gameplay::StateMachine::Message;
    // Entry 16: class bit 7 is set while the state updates, cleared on exit.
    bool HandleState16(const StateMessage& msg);
    // Entries 39 and 46: states without behaviour of their own.
    // @func 0x00157940 Character::HandleState39
    bool HandleState39(const StateMessage& msg) { (void)msg; return true; }
    // @func 0x0015E2B8 Character::HandleState46
    bool HandleState46(const StateMessage& msg) { (void)msg; return true; }

    // Shows (or hides) the definition's HUD prompts of a player character
    // (0x001231B8).
    void ShowHudPrompts(bool show);
    // @func 0x0012D354 Character::HideHudPrompts
    void HideHudPrompts() { ShowHudPrompts(false); }
    // Flags (flags3C8 bit 1) that some prompt stays up for good (0x0012E5E8).
    void CheckPermanentPrompts();

    // -- CharacterStates.cpp ------------------------------------------------------
    // The spline the character moves along, or null: the rail (layer 0 state
    // 3) or the track (layer 0 state 1, layer 1 state 2) it is on, with its
    // parameter, the frame the character keeps on it (identity translation
    // on a track) and the spline's kind (0x0012919C).
    ape::world::ApeSplineInstance* AttachedSpline(float* t, ape::Matrix34* frame, uint32_t* kind);
    // The character is disguised for the running job: class bit 24, the
    // costume state (layer 0 state 1, layer 1 state 7), or class bit 5 on a
    // player whose definition names the current episode's id (0x00129894).
    bool IsDisguised() const;
    // Records the transform, the two state layers and (on a rail) the spline
    // and parameter as the restore point (+0x240..) (0x00129D94).
    void StoreRestorePoint();
    // Starts a timed fade from `fromAlpha` to `toAlpha` (0x00129488); `alphas`
    // (count bytes, copied) is the per-part alpha buffer. `tint` also fades
    // the opacity tint; `stopAtEnd` ends the fade at the target opacity.
    // Nothing happens while the character is forced opaque.
    void BeginFade(float duration, uint8_t fromAlpha, uint8_t toAlpha, bool tint, bool stopAtEnd,
                   const uint32_t* alphas, uint32_t count);
    // Advances the timed fade (0x001295E8).
    void UpdateTimedFade(float dt);
    // Restarts or re-shows the HUD prompts of a disguised character (0x001299D8).
    void RefreshHudPrompts();
    // Ends the queued character scripts (+0x314 records) (0x001304E0).
    void EndQueuedScripts();
    // On a rail whose spline moves, keeps the character on it (0x0013B4D0).
    void FollowMovingRail();
    // Which way the controller's world-space move input points relative to
    // the character: 0 ahead, 1 right (+x), 2 left, 3 behind (0x00165C60).
    // NOTE: needs field_17C to be set.
    int MoveInputQuadrant() const;
    // World callback form of FollowMovingRail for a character in the rail
    // state (0x0013B6FC).
    static void FollowMovingRailCallback(void* owner, Entity* entity);

    // Watchers told when the character leaves (+0x530) (0x0012E824 / 0x0012E8B0).
    void AddCharacterWatcher(CharacterWatcher* watcher);
    void RemoveCharacterWatcher(CharacterWatcher* watcher);

    // Hit reactions (slots 83-87) and damage (slot 88).
    void OnHitCategory0(EntityHitRecord& hit) override;   // physics impact
    void OnHitCategory1(EntityHitRecord& hit) override;   // melee
    void OnHitCategory2(EntityHitRecord& hit) override;   // blast
    void OnHitCategory3(EntityHitRecord& hit) override;   // environment
    void OnHitCategory4(EntityHitRecord& hit) override;   // projectile
    bool Damage(float amount, Entity* source, uint32_t type) override;
    // Friendly-fire test of the hit reactions.
    bool IsFriendlyHit(const Entity* attacker) const;
    // Applies a hit's damage, knockback and reaction (0x00125A80, not ported).
    void ApplyDamage(float amount, Entity* attacker, EntityHitRecord& hit, uint32_t type);

    // Counted references at +0x1A4 / +0x1AC (0x00121E8C / 0x00121F10).
    // NOTE: roles unknown; +0x1AC is set by the level AI.
    void SetReference1A4(Entity* entity);
    void SetReference1AC(Entity* entity);

    uint32_t GetRenderId() override;                 // slot 25 (0x00124954)
    // Slot 27: gravity factor of the physics body; while attached, the one
    // the parent's link restores on detach. NOTE: Entity calls slot 28
    // "Detached(blend)"; the value is the gravity factor it hands down.
    float GetGravityFactor() override;
    void Detached(float gravityFactor) override;     // slot 28 (0x00124C94)
    // Slot 35: velocity of the character component (0x0012905C).
    ape::Vec3 GetVelocity() override;
    // Slot 38: turn rate of the character component (0x001290F0).
    float GetTurnRate() override;
    // Slots 89-93: the character's Entity.Character.Damage.* settings.
    // @func 0x007382E0 Character::ProjectileDamageScale
    float ProjectileDamageScale() const override { return damage.projectile; }
    // @func 0x007382E8 Character::ReflectsProjectiles
    bool ReflectsProjectiles() override { return damage.projectileReflect; }
    // @func 0x007382F0 Character::ReflectsProjectilesRandomly
    bool ReflectsProjectilesRandomly() override { return damage.projectileRandomReflect; }
    // @func 0x007382F8 Character::ProjectileReflectAngle
    float ProjectileReflectAngle() override { return damage.projectileAngle; }
    // @func 0x00738300 Character::ProjectileReflectVelScalar
    float ProjectileReflectVelScalar() override { return damage.projectileVelScalar; }
    // Slots 15/16 and 94: the components the character keeps at hand
    // (+0x190 the character component, +0x18C component type 0x00, +0x194
    // NOTE: kind unknown).
    // NOTE: the character constructor (not ported) fills the cache; until it
    // does, the entity's component lookup stands in for an empty entry.
    // @func 0x0073834C Character::GetCharacterComponent
    EntityComponent* GetCharacterComponent() override
    {
        return cachedComponents[1] ? cachedComponents[1] : ScriptedEntity::GetCharacterComponent();
    }
    // @func 0x00738344 Character::GetComponent00
    EntityComponent* GetComponent00() override
    {
        return cachedComponents[0] ? cachedComponents[0] : ScriptedEntity::GetComponent00();
    }
    // @func 0x00738354 Character::GetComponent194
    virtual EntityComponent* GetComponent194() { return cachedComponents[2]; }
    // Slot 20: the position moved by the character's centre offset (+0x1D0).
    ape::Vec3 GetCenter() override;
    // Slots 95/96. NOTE: empty in every character class; meaning unknown.
    // @func 0x0073835C Character::Slot95
    virtual void Slot95() {}
    // @func 0x00738360 Character::Slot96
    virtual void Slot96() {}

    // NOTE: takes the value of `controller` when a player character is
    // activated; role otherwise unknown.
    CharacterController* field_17C = nullptr;       // 0x17C
    // Class bits a footstep leaves for the sound code when it was not
    // played pitched (left / right foot).
    static constexpr uint64_t kClass_FootstepLeft = 0x10000000u;
    static constexpr uint64_t kClass_FootstepRight = 0x20000000u;
    // A footstep (animation event): characters with the pitched footstep
    // sound play it with a randomly wandering pitch; otherwise the plain
    // footstep plays in layer state 0 and the foot's class bit is set
    // (0x0012BD94).
    void PlayFootstep(bool rightFoot, uint32_t attachKind);

    CharacterController* controller = nullptr;      // 0x180 the one in charge (may alias the others)
    CharacterController* aiController = nullptr;    // 0x184 "ControlAI"
    // Hands the character to its "ControlAI" component (created on first use).
    void UseAIController();
    CharacterController* extController = nullptr;   // 0x188 "TmpExtControl"
    EntityComponent* cachedComponents[3] = {};      // 0x18C cleared on release (see slots 15/16/94)
    void* animScript198 = nullptr;                  // 0x198 orphaned on release
    void* animScript19C = nullptr;                  // 0x19C
    Entity* reference1A4 = nullptr;                 // 0x1A4 counted
    Entity* carried = nullptr;                      // 0x1A8 entity held in the hands (counted)
    Entity* reference1AC = nullptr;                 // 0x1AC counted
    int32_t skinMode = kSkin_Default;               // 0x1B0 SkinMode
    uint32_t field_1B4 = 0;                         // 0x1B4 cleared by ResetState
    uint32_t field_1B8 = 0;                         // 0x1B8 cleared by ResetState / ResetFade
    // 0x1C0 pitch step of the footstep sound (-12..12, a random walk; the
    // pitch is 127 per step).
    int32_t footstepStep = 0;
    ape::Vec3 centerOffset{};                       // 0x1D0 added to the position by GetCenter
    uint32_t cullHandle = 0;                        // 0x1E0
    int16_t cullHandleUsed = 0;                     // 0x1E2
    ape::world::ApeObj* aimArcObject = nullptr;     // 0x1E4 aim UI arc
    ape::world::ApeObj* aimEndObject = nullptr;     // 0x1E8 aim UI end point
    DamageSettings damage;                          // 0x1EC
    uint8_t tintColor[4] = {};                      // 0x220 current
    uint8_t tintTargetColor[4] = {};                // 0x224
    float tintAmount = 0.0f;                        // 0x228 current
    float tintTargetAmount = 0.0f;                  // 0x22C
    uint8_t opacityColor[4] = {};                   // 0x230 tint applied with the opacity (alpha in [3])
    // 0x240 restore point (StoreRestorePoint).
    ape::Matrix34 restoreTransform{};
    uint8_t restoreStates[2] = {};                  // 0x280 layers 0 and 1
    ape::world::ApeSplineInstance* restoreSpline = nullptr;   // 0x284 rail, when on one
    float restoreSplineT = 0.0f;                    // 0x288
    AbilitySet abilities;                           // 0x290
    // The ability is learned and not blocked by script.
    // @func 0x0074BB98 Character::AbilityUsable
    bool AbilityUsable(int index) const { return abilities.IsUsable(index); }
    // The ability is blocked by script.
    // @func 0x00787E50 Character::AbilityBlocked
    bool AbilityBlocked(int index) const { return (abilities.state[index] & kAbility_Blocked) != 0; }
    // @func 0x0074D004 Character::SetAbilityBlocked
    void SetAbilityBlocked(int index, bool blocked)
    {
        uint8_t& state = abilities.state[index];
        state = uint8_t((state & ~kAbility_Blocked) | (blocked ? kAbility_Blocked : 0));
    }
    // Bits 3-5 of the ability's state byte. NOTE: meaning unknown (a small
    // per-ability counter or level).
    // @func 0x0074BFE0 Character::SetAbilityBits3
    void SetAbilityBits3(int index, uint8_t value)
    {
        uint8_t& state = abilities.state[index];
        state = uint8_t((state & 0xC7) | ((value & 7) << 3));
    }
    int16_t field_300 = -1;                         // 0x300 NOTE: reset with the abilities
    int16_t field_308 = -1;                         // 0x308
    int16_t field_310 = -1;                         // 0x310
    // 0x314 records of 0x10 bytes: in use (+0x00) and the script (+0x08);
    // the used records come first.
    bool animScriptUsed[8] = {};
    void* animScripts[8] = {};                      // 0x31C (stride 0x10 on the console)
    // 0x394 NOTE: built with capacity 2 and its own comparator (0x00F32D90).
    ape::ApeTSortedMap<uint32_t> field_394{2};
    // 0x3AC: [0] the footstep sound of the idle layer state, [1] the
    // pitched footstep of characters (kClass_Character).
    audio::SoundName* sounds[7] = {};
    uint8_t flags3C8 = 0;                           // 0x3C8 Flags3C8
    uint8_t fadeColor[4] = {0, 0, 0, 0xFF};         // 0x3C9 flash colour of the fade (opaque black)
    void* fadeBuffer = nullptr;                     // 0x3D0 owned per-part alpha buffer
    float fadeDuration = 0.0f;                      // 0x3D4 timed fade (BeginFade)
    float fadeElapsed = 0.0f;                       // 0x3D8
    uint8_t fadeFrom = 0xFF;                        // 0x3DC
    uint8_t fadeTo = 0xFF;                          // 0x3DD
    int32_t lodField = 0;                           // 0x3E0 handed to the render object
    uint8_t opacity = 0xFF;                         // 0x3E4
    // 0x3E5 bit 7: the timed fade also fades the opacity tint; bit 6: it
    // ends at the target opacity.
    uint8_t fadeFlags = 0x40;
    uint32_t field_3E8 = 0;                         // 0x3E8 NOTE: role unknown
    // 0x3EC / 0x410: eight directions around the character, 45 degrees
    // apart in the ground plane starting at +Z, each with a word cleared at
    // construction. NOTE: readers not identified (spots around the character
    // other entities can claim, by the look of it).
    uint32_t aroundWords[8] = {};
    ape::Vec3 aroundDirections[8] = {};
    float promptTime = -1.0f;                       // 0x490 overrides the prompts' time when not negative
    bool promptsForced = false;                     // 0x494 shows the prompts not shown from the start
    bool promptsHidden = false;                     // 0x495
    float disguiseHoldTime = 0.0f;                  // 0x498 how long "Disguise" has been held
    // 0x49C the character's previous job value (character pack) when the
    // item wheel switches characters. NOTE: reader not identified.
    uint32_t field_49C = 0;
    camera::DefaultCameraMode* cameraMode = nullptr; // 0x4A0 holds cameraSettings as an override
    camera::CameraSettings cameraSettings;          // 0x4B0
    // 0x530 objects watching the character; each removes itself when told
    // the character left (their slot 75).
    ape::ApeTArray<class CharacterWatcher*> watchers530;
};

// Search for splines a character can take (rails, tracks, ...) around a
// point: the spline module (0x005A90F8) collects the spline instances whose
// kind is in `kindMask` and that CharacterSplineFilter accepts.
struct CharacterSplineQuery {
    ape::Vec3 point;                              // +0x00
    float radius = 0.0f;                          // +0x10
    class Character* character = nullptr;         // +0x14
    uint32_t kindMask = 0;                        // +0x18 bit per spline kind
    ape::world::ApeSplineInstance* exclude = nullptr;   // +0x1C the spline the character is on
};
// Accepts a spline of a wanted kind that is visible (and, under a visible
// parent spline, marked with property flag 6), is not the excluded one and
// whose bounding sphere comes within the radius of the point (0x001655D0).
bool CharacterSplineFilter(ape::world::ApeSplineInstance* spline, const CharacterSplineQuery* query);
// Search for a sidle spline (kind 12) near a point, optionally within 45
// degrees of a direction.
struct CharacterSidleQuery {
    ape::Vec3 point;                 // +0x00
    ape::Vec3 direction;             // +0x10 unit vector
    float radius = 0.0f;             // +0x20
    bool limitAngle = false;         // +0x24 the spline must lie within 45 degrees of `direction`
};
// Accepts a visible sidle spline (under a parent spline only with property
// flag 6, under any other parent only while it is visible) whose bounding
// sphere comes within the radius of the point (0x001976A8).
bool CharacterSidleSplineFilter(ape::world::ApeSplineInstance* spline, const CharacterSidleQuery* query);

// Character definition (0x5A0 bytes on the console). The tunable blocks are
// kept opaque; the camera block holds the CameraSettings the follow camera
// takes (+0x3F0).
class CharacterDef : public ScriptedEntityDef {
public:
    ~CharacterDef() override;
    // Slot 7: a Character with four state layers of 0x80 bytes (0x00121968).
    Entity* Spawn(EntityPlacement* placement) override;
    // Definition slot 2: the player name when set, else the definition name.
    const char* GetDisplayName() const override;
    // Linked definitions (up to four, null terminated) (0x00121B40 / 0x00121B68).
    EntityDef* LinkedDef(uint32_t index) const;
    int FindLinkedDef(const EntityDef* linked) const;

    // Character bounds from the physics component description, else the
    // entity default (slot 3, 0x0011F010; also AI characters' slot 3).
    //
    void GetBounds(ape::Aabb& out) const override;
    // Alternate model of a skin mode (variants 1-5), 0 for the default.
    uint32_t SkinModel(int mode) const;

    uint32_t characterName = 0;     // 0x0C0 "Sly", "Bentley", "Murray", ...
    char animPrefix[0x20] = {};     // 0x0C4 prefix of clip names without an animation map
    // 0x0F0 carry block: part (+0x174), offset (+0x180) and Euler angles in
    // degrees (+0x190) of a carried entity, and the drop settings (+0x1C0)
    // handed to the carried entity's listener.
    TunableBlock block_F0;          // 0x0F0
    uint32_t carryPart = 0;         // 0x174
    ape::Vec3 carryOffset{};        // 0x180
    ape::Vec3 carryAngles{};        // 0x190
    uint8_t dropSettings[0x10] = {};   // 0x1C0 NOTE: contents unknown
    DamageSettings damage;          // 0x2D0 copied into each character
    TunableBlock block_304;         // 0x304
    // HUD prompts shown for a player character (0x2C-byte records at
    // +0x318, count at +0x3C8).
    struct HudPrompt {
        uint32_t hudName;           // +0x00 HUD element
        float time;                 // +0x04 how long it shows (0: stays)
        bool fromStart;             // +0x08 shown even without the override flag
        char text[0x23];            // +0x09 optional text
    };
    HudPrompt hudPrompts[4] = {};   // 0x318
    uint32_t hudPromptCount = 0;    // 0x3C8
    // 0x3D4 non-zero: opens the character-restricted sound actors
    // (SoundActorB17728) whoever the character is. NOTE: name from use.
    uint32_t field_3D4 = 0;
    // 0x3D0 non-zero: a player may take this disguise off while moving on a
    // track (layer 0 state 1). NOTE: name from use.
    bool trackDisguiseToggle = false;
    CameraSettingsBlock cameraBlock;   // 0x3E0 (settings at +0x3F0)
    TunableBlock block_470;         // 0x470
    TunableBlock block_510;         // 0x510
    uint32_t abilityBits[4] = {};   // 0x550 abilities the character starts with
    uint32_t footstepSound = 0;     // 0x574 sound of Character::sounds[0]
    uint32_t pitchedFootstepSound = 0;   // 0x578 sound of Character::sounds[1]
    uint8_t tint[4] = {};           // 0x57C base tint of the model (opacity colour)
    // 0x560..0x570: models of skin variants 3, 2, 1, 4, 5 (in that order).
    uint32_t skinModels[5] = {};
    bool forwardRootMotion = false; // 0x580 bit 0 (animation controller flag 0x200). NOTE: name guessed
    bool allowPlayerInteraction = false;   // 0x59C interaction kind 3 allowed
    // 0x5A0 local aim point (x at the float maximum: none). NOTE: what fills
    // it is not identified.
    ape::Vec3 aimOffset{3.4028235e38f, 0.0f, 0.0f, 0.0f};
    uint32_t aimArcName = 0;        // 0x5B0 aim UI object names
    uint32_t aimEndName = 0;        // 0x5B4
    // 0x5F0..0x610: where the character holds a treasure it returns: part,
    // offset and Euler angles in radians. NOTE: their parser is not ported.
    uint32_t treasurePart = 0;      // 0x5F0
    ape::Vec3 treasureOffset{};     // 0x600
    ape::Vec3 treasureAngles{};     // 0x610
    // 0x620 power recharge rate given to the player block of a player
    // character (GamePlayer::meterRate).
    float powerRecharge = 0.0f;
    // 0x0E4: two bits that go into entity flag bits 22-23. NOTE: meaning
    // unknown (players have them cleared by the entity constructor).
    uint32_t flags_E4 = 0;
    char* playerName = nullptr;     // 0x588 owned ("playerName")
    EntityDef* linkedDefs[4] = {};  // 0x58C NOTE: what links them is not known
};

} // namespace entity
} // namespace sly

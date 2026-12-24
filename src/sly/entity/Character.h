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

#include <type_traits>
#include "ape/container/ApeTSortedMap.h"
#include "ape/memory/ApeTArray.h"
#include "sly/camera/CameraSettings.h"
#include "sly/entity/Abilities.h"
#include "sly/entity/ScriptedEntity.h"
#include "sly/entity/TunableBlocks.h"
#include "sly/game/AudioSystem.h"
#include "sly/gameplay/StateMachine.h"

namespace sly::camera { class DefaultCameraMode; class CrawlCameraMode; }
namespace sly::components { class BinocucomComponent; }
namespace ape::world { class ApeSplineInstance; }
namespace agl { class AglMaterial; }

namespace sly {
namespace physics { class Body; }
namespace entity {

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
    // Ground check beside the collision box (0x00146870): just beyond its
    // front (`ahead`) or back face, at the middle and both side corners
    // (0.2 beyond the half size), rays from 0.5 above to 0.5 below (filter
    // info 8) must all hit something.
    bool HasGroundAtEdge(bool ahead);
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
    // Slot 5: after the scripted reactions, takes the transform back from
    // the AI controller or the physics body, records a respawn point while
    // the character stands safely (or rides a rail), then updates the HUD
    // ability prompts and the costume of the player (0x001233C0).
    bool PostUpdate(float dt) override;
    // Characters never ask anything of an interaction partner.
    // @func 0x00127ECC Character::InteractionNeeds
    uint32_t InteractionNeeds(int kind, Entity* other) override { (void)kind; (void)other; return 0; }
    // Render object of the character component.
    void* GetRigidBody() override;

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
    // While both state layers are in state 0 (idle): the sneak target of the
    // ground state, when `requireFlag` is clear or it can be taken down;
    // null otherwise (0x001293C0).
    Entity* IdleStateValue(bool requireFlag);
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

    // Slot 13: moved by the root animation only while kEnt_RootMotion is set
    // (0x0012852C): the mover or the AI places a character otherwise.
    void ApplyRootMotion(float dt) override;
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
    // Swaps the character to another definition (0x00124D58).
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
    // Throws the character at a point (0x0012B908); the second form only
    // when it stands on the ground or climbs (0x0012BB9C).
    void ThrowTowards(const ape::Vec3& target);
    void DropTowards(const ape::Vec3& target);
    // Switches to the air movement state keeping the facing (0x0015F104).
    void EnterAirState();
    // After a teleport: crawl on a nearby crawl spline when the character
    // can, else fall (0x0012BF70).
    void SettleAfterTeleport();
    // A checkpoint's "attachToWallAtCheckPoint": the wall climb component
    // takes the character's frame and, when it finds a wall ahead, the
    // character starts climbing (layer 0 state 7).
    void AttachToWall();
    // After being placed: takes a crawl spline, or else a rail-like spline
    // of an allowed kind within `radius` (0x0012C968).
    void SettleAfterMove(float radius, uint32_t controlMask);
    // Starts using `partner`'s interaction (0x0012D0F0).
    void BeginInteraction(Entity* partner);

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
    // Entry 4: plays the clip of the layer 1 sub-state (0-4) once, on its
    // first frame (0x00139868). NOTE: what the state is (some idle/emote) is
    // not established.
    bool HandleState4(const StateMessage& msg);
    // Entry 45: riding a vehicle seat (layer 0 data +0x30: the seat object,
    // whose root carries the vehicle entity). Layer 2 step 0 plays
    // "Vehicle_<vehicle>_Land" (looking up the Land/Idle/Jump clips into the
    // layer 1 data), step 1 loops the idle and lets the rider aim and shoot.
    // The body always takes the seat's orientation (0x0015DF18).
    bool HandleState45(const StateMessage& msg);
    // Entry 25: falling. An air jump (ability 3, jump pressed early enough:
    // move.airJumpTimeMax) restarts layer 0; holding the glide button
    // (ability 8) glides (layer 1 state 5); otherwise the fall clip plays and
    // turns into the long fall (Entity.Character.Move.Air.FallLong*)
    // (0x00149B08).
    bool HandleState25(const StateMessage& msg);
    bool HandleState26(const StateMessage& msg);
    // Entry 24: the roar (meter special attack). Spends
    // Entity.Character.Roar.PowerUsage of the player's power once the attack
    // reaches phase 3 and widens the default camera while it plays
    // (0x00149668).
    bool HandleState24(const StateMessage& msg);
    // Wall climbing helpers of the climb states 49-53. `open` holds one flag
    // per quadrant (0: stick y < 0, 1: +x, 2: +y, 3: -x): the climb may move
    // that way.
    // Moves the physics target frame along its own x/y axes by the
    // animation's root motion over dt (only in open directions with no
    // contact) and makes it the wall climb frame (0x0015FCF8).
    void ApplyClimbRootMotion(const bool open[4], float dt);
    // Picks the next climb sub-state (layer 1) from the stick and the wall
    // contacts: an interactive climbable target, an attack, a jump off, a
    // ledge climb or drop, going round a corner, moving or idling. True when
    // the state was changed (0x00160000).
    bool UpdateClimbTransitions(const bool open[4]);
    // Entry 49: getting onto the wall (0x00160A80). Plays the grab clip (a
    // corner variant when a side is closed but a wall goes on round the
    // corner), follows its root motion and goes to the climb idle when it
    // ends; losing the wall drops into the air state.
    bool HandleState49(const StateMessage& msg);
    bool HandleState50(const StateMessage& msg);
    bool HandleState51(const StateMessage& msg);
    bool HandleState52(const StateMessage& msg);
    bool HandleState53(const StateMessage& msg);
    // Entry 7: wall climbing (0x0013AEA0). The climb's own steps are the
    // layer 1 sub-states, run through entries 48 + step (the 11 entries at
    // 0x00F64900, the tail of the state table). Entering pushes the
    // WallClimb camera override, the climb-jump action restarts the grab
    // timer, leaving runs "<def>_OnWallClimbEnd".
    bool HandleState7(const StateMessage& msg);
    // Entry 31: hovering (0x0014F520) while the jump button is held and the
    // power meter lasts (Entity.Character.Move.Air.Hover.* tunings).
    bool HandleState30(const StateMessage& msg);   // glide
    bool HandleState31(const StateMessage& msg);
    bool HandleState32(const StateMessage& msg);
    // Entry 9: the jump (0x0013B768): layer 2 steps 0 decide (plain jump,
    // super jump charge, or a poisoned failed jump), 1 launch, 2 charge,
    // 3 poisoned.
    bool HandleState9(const StateMessage& msg);
    // Entry 8: on foot (0x001978F0). Reads the player's (or AI's) input and
    // starts every ground action (attacks, jump, sidle, crawl, carry, use,
    // pick up, smoke bomb, roar, binocucom, pickpocket, takedown), tracks a
    // sneak target, and runs the locomotion steps of layer 2: 0 idle,
    // 1 walk, 2 run, 3 sprint (super sprint, sprint attack), 4 skid, 5-8
    // sneak / combat strafe, 9-16 aimed walk / run, 17-20 aim dodge.
    bool HandleState8(const StateMessage& msg);
    // Entry 6: curling into the ball of the <BallRoll> component (type
    // 0x2D) (0x0013A538): layer 1 steps 0 curl up, 1 roll, 2 leave.
    bool HandleState6(const StateMessage& msg);
    // Entry 5: swapping disguise (0x00139B90): layer 1 steps 0 start (the
    // body is turned upright), 1 turn and swap the definition at half of
    // Entity.Character.Disguise.SwapTime, 2 come out and fall back to the
    // air state.
    bool HandleState5(const StateMessage& msg);
    // Entry 17: attaching to a sidle spline (0x00140C18): the body eases
    // from where it stood to its place on the spline over at most
    // Entity.Character.Attach.SidleInterpTimeMax, then becomes the rail
    // state (layer 0 state 3, layer 1 state 10).
    bool HandleState17(const StateMessage& msg);
    bool HandleState18(const StateMessage& msg);   // crawl space (ground step 10)
    bool HandleState19(const StateMessage& msg);   // pick up (ground step 11)
    // Entry 15: using the binocucom (0x0013FE78): raise clip, open the view,
    // aim and shoot (layer 3: reload), put away.
    bool HandleState15(const StateMessage& msg);
    // Part of state 15: fires the next binocucom projectile through the
    // reticle; `reloadTime` gets its reload time.
    bool FireBinocucomShot(components::BinocucomComponent* bino, float& reloadTime);
    // Entry 10: landing (0x0013BF08): layer 2 step 0 the landing clip by
    // stick speed, step 1 the hard landing (with the camera's
    // Entity.Character.Move.Ground.LandHardFOV); moving, jumping or
    // attacking cut the landing short once LandTimeMin has passed.
    bool HandleState10(const StateMessage& msg);
    bool HandleState11(const StateMessage& msg);
    // Entry 12: the stealth takedown of the sneak target (0x0013D618):
    // layer 2 steps 0 line up, 1 knock out, 2 finish, 5 the character's
    // takedown script, 6 script over.
    bool HandleState12(const StateMessage& msg);
    bool HandleState13(const StateMessage& msg);
    // The chain the character hangs from broke below its hands: the body
    // falls (air movement, layer 0 air state, no air jump) (inlined in
    // ChainEntity::Update on the console).
    void FallFromChain();
    // Entry 14: ground step 6, using an interactive object (the target in
    // the layer 1 data) (0x0013F828).
    bool HandleState14(const StateMessage& msg);
    // Entry 22: ground step 14, the slam of the carried object or character
    // (0x00146230): layer 2 steps 0 wind up, 1 release.
    bool HandleState22(const StateMessage& msg);
    // Entry 2: hurt (0x00134BB8). Layer 1 picks how: 0 a hit reaction,
    // 1 death, 2 waiting for the clip to end, 3 fallen into water, 4 off a
    // cliff, 5 the rewind back to the restore point.
    bool HandleState2(const StateMessage& msg);
    // Parts of HandleState2, one per layer 1 sub-state; each returns the
    // handler's result. HurtFollowReaction is the per-frame part the hit
    // reaction steps share, HurtEndFrame the tail every sub-state ends with.
    bool HurtReaction(const StateMessage& msg);
    bool HurtDeath();
    bool HurtWater(const StateMessage& msg);
    bool HurtCliff();
    bool HurtRewind();
    bool HurtFollowReaction(const StateMessage& msg);
    bool HurtEndFrame(const ape::Quat& rotation);
    // Pushes the death camera: a fixed view from where the game camera is,
    // looking at the character (cliff falls).
    void PushHurtDeathCamera(uint32_t flags);
    // A death trigger hands the hurt state (water / cliff, already entered)
    // the surface height, its five flags and its damage (inlined in
    // DeathTrigger::OnEnter, 0x0021C8B8).
    void SetDeathTriggerParams(float surfaceHeight, const bool flags[5], float damage);
    // Entry 23: play dead with the pounce (0x00148130).
    bool HandleState23(const StateMessage& msg);
    void UpdatePounceArc(Entity* target);
    bool IsPounceArcClear(Entity* target);
    Entity* FindPounceTarget(EntityComponent* targeting);
    // Entry 48: climb step "attach", the jump from the ground onto the wall
    // ahead (0x0015F298): layer 2 steps 0 find the wall, 1 travel.
    bool HandleState48(const StateMessage& msg);
    bool HandleState43(const StateMessage& msg);
    bool HandleState44(const StateMessage& msg);   // ledge hang attach kind
    // Layer 0 state 3, attached to a spline: hands every message to the
    // attach kind handler (33 + layer 1 state) and runs what all kinds share.
    bool HandleState3(const StateMessage& msg);
    // Entry 1: in the air (0x00132AC0). The layer 1 step runs one of the
    // air handlers (entries 25+: fall, jump, attach approach, air attack,
    // carry throw, glide, hover); around it the state keeps the air
    // control (stick speed and acceleration limits, turning towards the
    // stick or the velocity, the up axis easing back upright), the stuck
    // check (Move.Air.Stuck*: a body that barely moves is hurt or kicked
    // loose), wall climb and edge grab catches, the queued grab of an
    // attach spline (Attach.QueueTimeMax / AutoTimeMin) and the attack and
    // shoot input; landing enters the land state.
    bool HandleState1(const StateMessage& msg);
    // Entry 0: standing on the ground (0x00131798), the parent of the
    // ground steps (entries 8 and up by layer 1). Turns and moves the body
    // for the step (GroundOrient / GroundDrive).
    bool HandleState0(const StateMessage& msg);
    ape::Vec3 GroundOrient(float dt);
    void GroundDrive(float dt, const ape::Vec3& facing);
    bool HandleState33(const StateMessage& msg);
    bool HandleState34(const StateMessage& msg);
    bool HandleState35(const StateMessage& msg);   // states 35 (pole) and 36 (chain)
    bool HandleState37(const StateMessage& msg);
    bool HandleState38(const StateMessage& msg);   // hook swing attach kind
    bool HandleState40(const StateMessage& msg);
    bool HandleState41(const StateMessage& msg);
    bool HandleState42(const StateMessage& msg);   // spring attach kind
    bool HandleState27(const StateMessage& msg);
    bool HandleState47(const StateMessage& msg);
    bool DispatchClimbStep(const StateMessage& msg);
    // Entry 56: on an interactive climbable object (the wall climb
    // component's target): layer 2 step 0 offers its interaction (the body
    // goes off when the interaction takes it), step 1 stays until the
    // interaction stops or the player presses a leave button (layer 1 state
    // 0); leaving layer 1 ends the interaction and puts the body back at the
    // character's frame (0x00164808).
    bool HandleState56(const StateMessage& msg);
    // Entry 21: a two-step item use on layer 2: step 0 plays the wind-up
    // (two variants by ability 53) until it ends or half a second passed,
    // step 1 uses the carried entity's item component and plays out; then
    // layer 2 goes to step 2 when the use succeeded, else layer 1 to state 0
    // (0x00145F00).
    // Entry 20: throwing the carried entity (or one handed over with the
    // external flag): layer 2 step 0 picks the target and plans the flight,
    // step 2 is the free aim (stick steers heading / elevation / speed, the
    // arc and its end marker are drawn, a fixed camera looks over the
    // shoulder), step 1 winds up and lets go (0x001440C0).
    bool HandleState20(const StateMessage& msg);
    bool HandleState21(const StateMessage& msg);
    // Entry 28: a ground attack in progress. Faces the attack target (the
    // counted references +0x1AC/+0x1A4) or keeps the facing, passes the
    // attack's velocity switches to the physics input and ends (layer 1
    // state 0) once the combat component stops attacking (0x0014CB70).
    bool HandleState28(const StateMessage& msg);
    bool HandleState29(const StateMessage& msg);   // air throw
    // Entry 54: attack from the wall: on the first frame it queues the
    // "<definition>_Attack_WallClimb" attack, afterwards it waits for the
    // attack to end and goes back to climbing (layer 1 state 1). Falls when
    // the climb frame is lost (0x00164210).
    bool HandleState54(const StateMessage& msg);
    // Entry 55: hit while on the wall: the attack is cancelled and the
    // reaction plays; a player flashes the damage outline (poison / ice
    // colours) for Entity.Character.Outline.DamageTime (0x001644C8).
    bool HandleState55(const StateMessage& msg);
    // Entry 57: pushing off the wall: entering layer 1 state 1 takes the
    // character's transform as the climb frame; the push-off clip then
    // drives the physics frame by its root motion (the camera's look-at
    // height follows quickly) until it ends and the character falls
    // (0x00164D80).
    bool HandleState57(const StateMessage& msg);
    // Entry 58: dropping off the wall: as entry 57 with its own clip, and
    // the game camera restarts its blend (WallClimb.Cam.DetachEase)
    // (0x00165198).
    bool HandleState58(const StateMessage& msg);
    // Shared body of entries 57 and 58.
    bool RunWallReleaseState(const StateMessage& msg, uint32_t clip, bool detachCamera);
    // The state table part of OnMessage: an enter message of layer 0 goes to
    // the handler of its new state, any other message to the handler of the
    // current layer 0 state; states without a ported handler count as handled.
    bool DispatchStateMessage(const StateMessage& msg);
    // Slot 9 of the state machine (0x001305C0): every state change and
    // update. A player flagged with class bit 38 asks the game for state 6
    // instead. Otherwise the timed fade runs, the listener may veto, the
    // controller updates and enter/exit/late messages go to the state
    // table. The update message also: hides the aim UI, picks the combat
    // target of a player (Entity.Character.Combat.*), runs the poison
    // damage, the model variant and the opacity tint, the throw preview,
    // the state handlers (repeated until one returns true), the ability
    // prompts, the cloak / slow time power buttons, the disguise button,
    // the tint and the HUD meter; NPCs end their queued scripts.
    bool OnMessage(const StateMessage& msg) override;
    // Combat target of a player: keeps the current one (+0x1A4) while it is
    // alive and in range, else looks for a new one among the targeting
    // component's targets (distance and stick-direction score) (part of
    // 0x001305C0).
    void UpdateCombatTarget();

    // Shows (or hides) the definition's HUD prompts of a player character
    // (0x001231B8).
    void ShowHudPrompts(bool show);
    // Per-frame HUD prompts of newly usable abilities (three slots, chosen
    // by prompt variant and priority) and the second bar of meter B.
    void UpdateAbilityPrompts(float dt);
    // @func 0x0012D354 Character::HideHudPrompts
    void HideHudPrompts() { ShowHudPrompts(false); }
    // PC: takes the ability lines this character has on the screen away (it
    // counts them down itself in UpdateAbilityPrompts, nobody else does).
    void DropAbilityPrompts();
    // Flags (flags3C8 bit 1) that some prompt stays up for good (0x0012E5E8).
    void CheckPermanentPrompts();

    // -- CharacterStates.cpp ------------------------------------------------------
    // The spline the character moves along, or null: the rail (layer 0 state
    // 3) or the track (layer 0 state 1, layer 1 state 2) it is on, with its
    // parameter, the frame the character keeps on it (identity translation
    // on a track) and the spline's kind (0x0012919C).
    ape::world::ApeSplineInstance* AttachedSpline(float* t, ape::Matrix34* frame, uint32_t* kind);
    // Moves the character's position along the spline it rides (state 3)
    // or approaches (air state, approach step) to `t`. With `abortApproach`
    // an approach is dropped instead: the character falls (air mode, fall
    // step, no air jump). Used when a chain changes its link count.
    void RetargetSplineT(float t, bool abortApproach);
    // The character is disguised for the running job: class bit 24, the
    // costume state (layer 0 state 1, layer 1 state 7), or class bit 5 on a
    // player whose definition names the current episode's id (0x00129894).
    bool IsDisguised() const;
    // Records the transform, the two state layers and (on a rail) the spline
    // and parameter as the restore point (+0x240..) (0x00129D94).
    void StoreRestorePoint();
    // Puts the character back at its restore point (0x0012C250): the
    // reaction component resets, the invulnerable time starts, the body is
    // re-added to the world; a disguised character restored onto a spline
    // whose ability it lacks becomes Sly again. The tracked goal's
    // checkpoint for this character (else the player's default slot) may
    // replace the point: an entity (raised by the checkpoint's height) or a
    // point instance. Then the transform and the two state layers are
    // restored, the character settles or re-attaches to its rail, and the
    // camera drops every mode but the default one (which reloads its
    // target settings).
    void RespawnAtRestorePoint();
    // Re-enters the spline attach (state 3) at the restore point's spline
    // and parameter, with its facing spline and jump kind.
    void ResumeRestoreSpline();
    // Starts a timed fade from `fromAlpha` to `toAlpha` (0x00129488).
    // `materials` (copied, `count` entries) holds one replacement material
    // per mesh part of the geometry, drawn while the fade runs (the
    // CrossfadeCommand); without it the plain opacity fade is used. `tint`
    // also fades the opacity tint; `stopAtEnd` ends the fade at the target
    // opacity. Nothing happens while the character is forced opaque.
    void BeginFade(float duration, uint8_t fromAlpha, uint8_t toAlpha, bool tint, bool stopAtEnd,
                   agl::AglMaterial* const* materials, uint32_t count);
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
    // Projects the jump ahead and picks the attach spline to grab
    // (0x0012A840): the body's feet and then its hands (each pass for the
    // spline kinds it may grab) follow the ballistic path from
    // Attach.ProjectTimeMin in ProjectNSteps steps; the closest spline
    // inside the step's ellipsoid (radius growing from ProjectRadiusMin to
    // ...Max) wins, later steps penalised by ProjectDistFactor and the
    // spline just let go of scaled by ProjectRegrabFactor. The candidates
    // are the climb highlights (Attach.Mode bit 0) or the splines near the
    // path; Mode bit 2 instead takes the candidate closest to the screen
    // centre. Writes the parameter and the time of flight; null if none.
    ape::world::ApeSplineInstance* ProjectAttachSpline(float* outT, float* outTime,
                                                       const ape::world::ApeSplineInstance* regrab);
    // Applies a hit's damage, knockback and reaction (0x00125A80).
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
    // Slot 38: speed of the character component (0x001290F0).
    float GetSpeed() override;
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
    // The constructor fills the cache; the entity's component lookup stands
    // in for an empty entry.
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
    // Slot 95 (+0x17C): a contact point of the character body with a
    // keyframed or fixed body (normal towards that body); slot 96 (+0x180):
    // the body touched such a body. Called by the character's physics
    // component. NOTE: empty in every character class.
    // @func 0x0073835C Character::OnContactWithStaticBody
    virtual void OnContactWithStaticBody(physics::Body* /*body*/, const ape::Vec3& /*normal*/) {}
    // @func 0x00738360 Character::OnTouchedStaticBody
    virtual void OnTouchedStaticBody(physics::Body* /*body*/) {}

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
    camera::CrawlCameraMode* crawlCamera = nullptr; // 0x1A0 pushed while crawling (HandleState18)
    Entity* reference1A4 = nullptr;                 // 0x1A4 counted
    Entity* carried = nullptr;                      // 0x1A8 entity held in the hands (counted)
    Entity* reference1AC = nullptr;                 // 0x1AC counted
    int32_t skinMode = kSkin_Default;               // 0x1B0 SkinMode
    float field_1B4 = 0.0f;                         // 0x1B4 hit stun lockout: new hits are ignored while positive (set from the reaction / aim dodge); counts down in OnMessage
    // 0x1B8 poison left (seconds): while it runs the character takes
    // poisonDamageRate per second (see OnMessage); cleared by ResetState / ResetFade.
    float poisonTime = 0.0f;
    float poisonDamageRate = 0.0f;                  // 0x1BC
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
    uint8_t field_282[2] = {};                      // 0x282 NOTE: cleared with the states on a ledge point
    union {
        ape::world::ApeSplineInstance* restoreSpline = nullptr;   // 0x284 rail, when on one
        physics::Body* restoreGround;               // 0x284 body stood on, for a ground point
    };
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
    // Bits 3-5 of the ability's state byte: the HUD prompt variant to show
    // (0 none, 1 AbilityInfo::prompt, 2 altPrompt; see UpdateAbilityPrompts).
    // @func 0x0074BFE0 Character::SetAbilityBits3
    void SetAbilityBits3(int index, uint8_t value)
    {
        uint8_t& state = abilities.state[index];
        state = uint8_t((state & 0xC7) | ((value & 7) << 3));
    }
    // 0x2FC three HUD ability prompt slots (stride 8): time left and the
    // ability shown (-1: free). See UpdateAbilityPrompts.
    struct AbilityPromptSlot {
        float timer = 0.0f;
        int16_t ability = -1;
    };
    AbilityPromptSlot abilityPrompts[3];
    // 0x314 records of 0x10 bytes: in use (+0x00) and the script (+0x08);
    // the used records come first.
    // These are the climb highlights shown on nearby attach splines
    // (UpdateClimbHighlights): spline (+0x00, "used" when set), parameter
    // (+0x04), highlight script (+0x08) and kClimbHighlight_* flags (+0x0C).
    bool animScriptUsed[8] = {};
    void* animScripts[8] = {};                      // 0x31C (stride 0x10 on the console)
    ape::world::ApeSplineInstance* highlightSplines[8] = {};   // 0x314
    float highlightT[8] = {};                       // 0x318
    uint32_t highlightFlags[8] = {};                // 0x320
    // 0x394 NOTE: built with capacity 2 and its own comparator (0x00F32D90).
    ape::ApeTSortedMap<uint32_t> field_394{2};
    // 0x3AC: [0] the footstep sound of the idle layer state, [1] the
    // pitched footstep of characters (kClass_Sneaking).
    audio::SoundName* sounds[7] = {};
    uint8_t flags3C8 = 0;                           // 0x3C8 Flags3C8
    uint8_t fadeColor[4] = {0, 0, 0, 0xFF};         // 0x3C9 flash colour of the fade (opaque black)
    agl::AglMaterial** fadeBuffer = nullptr;        // 0x3D0 owned replacement material per mesh part
    float fadeDuration = 0.0f;                      // 0x3D4 timed fade (BeginFade)
    float fadeElapsed = 0.0f;                       // 0x3D8
    uint8_t fadeFrom = 0xFF;                        // 0x3DC
    uint8_t fadeTo = 0xFF;                          // 0x3DD
    int32_t lodField = 0;                           // 0x3E0 handed to the render object
    uint8_t opacity = 0xFF;                         // 0x3E4
    // 0x3E5 bit 7: the timed fade also fades the opacity tint; bit 6: it
    // ends at the target opacity.
    uint8_t fadeFlags = 0x40;
    float field_3E8 = 0.0f;                         // 0x3E8 counts down to 0 in OnMessage. NOTE: role unknown
    // 0x3EC / 0x410: eight directions around the character, 45 degrees
    // apart in the ground plane starting at +Z, each with a ledge block
    // weight (1 when no ground was found one unit out that way, decaying by
    // 0.95 a frame; AimMoveAdjust).
    float edgeBlock[8] = {};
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
    // Progress of the climb round an outside corner (HandleState52) along
    // the Bezier in WallClimbComponent::field_110..field_140. NOTE: the
    // original keeps these in the wall climb component (+0x150 t, +0x154
    // rate, +0x158 landing clip started); held here until that class
    // declares them.
    float climbCornerT = 0.0f;
    float climbCornerRate = 0.0f;
    bool climbCornerLanding = false;
    // Wall frame the jump onto a wall ends in (HandleState48). NOTE: the
    // original keeps it in the wall climb component (+0xC0); the jump shares
    // climbCornerT / climbCornerRate / climbCornerLanding with the corner.
    ape::Matrix34 climbAttachFrame{};
    // Slide speed down the wall (HandleState53). NOTE: the original keeps it
    // in WallClimbComponent::field_100 (+0x100, a float).
    float climbSlideSpeed = 0.0f;
};

// Search for splines a character can take (rails, tracks, ...) around a
// point: the spline module (0x005A90F8) collects the spline instances whose
// kind is in `kindMask` and that CharacterSplineFilter accepts.
// A character's contact with a swinging object (rope, chain or actor part),
// built by the character's swing update (0x00137A28) and handed to the
// object's entity.
struct CharacterSwingContact {
    Entity* character = nullptr;          // +0x00
    float field_04 = 0.0f;                // +0x04
    ape::Vec3 impulse{};                  // +0x10
    ape::world::ApeObj* object = nullptr; // +0x20 object touched
    float along = 0.0f;                   // +0x24 position along the object (0..1)
    int32_t field_28 = 0;                 // +0x28
};

// 0x0012CEA8: the character pushes the object of `contact` (rope segment,
// chain link or actor part) and the entity's listeners hear "SplineAttach".
void SwingContactPush(const CharacterSwingContact& contact);
// 0x0012CFCC: the character touches it without pushing (chains play their
// touch sound, ropes update) and the listeners hear "SplineDetach".
void SwingContactTouch(const CharacterSwingContact& contact);
// The contact the last of these messages was posted for. The console passes
// its address as the message argument, which is 32 bits wide.
const CharacterSwingContact& LastSwingContact();

struct CharacterSplineQuery {
    CharacterSplineQuery() = default;
    // @func 0x0074D1B8 CharacterSplineQuery::CharacterSplineQuery
    CharacterSplineQuery(const ape::Vec3& at, float range, class Character* who, uint32_t kinds,
                         ape::world::ApeSplineInstance* skip)
        : point(at), radius(range), character(who), kindMask(kinds), exclude(skip) {}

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
// Whether the binocucom can be used while attached in this way (the attach
// kind, layer 1 of movement state 3): on rails, points, poles, ledges and in
// vehicles.
bool AttachKindAllowsBinocucom(uint32_t kind);
// Search for a sidle spline (kind 12) near a point, optionally within 45
// degrees of a direction.
struct CharacterSidleQuery {
    ape::Vec3 point;                 // +0x00
    ape::Vec3 direction;             // +0x10 unit vector
    float radius = 0.0f;             // +0x20
    bool limitAngle = false;         // +0x24 the spline must lie within 45 degrees of `direction`

    // @func 0x0074E8A0 CharacterSidleQuery::Make
    static CharacterSidleQuery Make(const ape::Vec3& point, float radius, bool limitAngle, const ape::Vec3& direction)
    {
        CharacterSidleQuery query;
        query.point = {point.x, point.y, point.z, query.point.pad};
        query.direction = {direction.x, direction.y, direction.z, query.direction.pad};
        query.radius = radius;
        query.limitAngle = limitAngle;
        return query;
    }
};
// Accepts a visible sidle spline (under a parent spline only with property
// flag 6, under any other parent only while it is visible) whose bounding
// sphere comes within the radius of the point (0x001976A8).
bool CharacterSidleSplineFilter(ape::world::ApeSplineInstance* spline, const CharacterSidleQuery* query);
// Accepts a visible crawl spline (kind 16) whose parent, if any, is visible
// and whose bounding sphere comes within the radius of the point (the
// direction is not used) (0x0019FB9C).
bool CharacterCrawlSplineFilter(ape::world::ApeSplineInstance* spline, const CharacterSidleQuery* query);

// Class bit of the character definitions (EntityDefDesc::classBits).
constexpr uint32_t kDefClass_Character = 0x00000008;

// Character teams ("Team" attribute: Friendly, Hostile, Neutral, Boss); the
// team goes into entity flag bits 22-23.
enum CharacterTeam : uint32_t {
    kTeam_Friendly = 0,
    kTeam_Hostile  = 1,
    kTeam_Neutral  = 2,
    kTeam_Boss     = 3,
};

// Description of a character definition (ScriptedEntityDefDesc + 0xFC
// bytes). The tunable blocks are owned by whoever builds the description
// (the factory keeps them on its stack); the description only points at them.
struct CharacterDefDesc : ScriptedEntityDefDesc {
    // The defaults (0x00119FF0 / 0x0011A42C): class bits Scripted|Character,
    // 100 health, the Hostile team, the outline colour 19,19,19,255, root
    // motion forwarded, the abilities Turn/Walk/Run/Jump, the item and
    // treasure attach points of the tuning and a power recharge rate of 25.
    explicit CharacterDefDesc(const EntityDefDesc& loader);
    // 0x0011A5CC
    ~CharacterDefDesc();
    CharacterDefDesc(const CharacterDefDesc&) = delete;
    CharacterDefDesc& operator=(const CharacterDefDesc&) = delete;

    // Reads the scripted attributes, then the character's: the parent
    // definition, when it is a character, supplies the defaults and its
    // blocks are copied into the given ones before the child elements
    // "Movement", "Damage", "DefaultCam", "FollowCam", "ShoulderCam" and
    // "Disguise" override them (0x0011BD90).
    void Parse(ape::xml::XmlElement* root, ape::xml::XmlElement* elem, const EntityDefDesc& loader,
               const EntityDef* parent, MoveSettingsBlock* moveBlock, DamageSettings* damageBlock,
               CameraSettingsBlock* cameraBlock, FollowCameraBlock* followBlock,
               ShoulderSettingsBlock* shoulderBlock, DisguiseSettingsBlock* disguiseBlock);

    uint32_t characterName = 0;         // 0x7C "type"
    const char* animPrefix = "";        // 0x80 "animPrefix" (default: the definition name)
    uint32_t team = kTeam_Hostile;      // 0x84 CharacterTeam
    MoveSettingsBlock* move = nullptr;          // 0x88
    DamageSettings* damage = nullptr;           // 0x8C
    DisguiseSettingsBlock* disguise = nullptr;  // 0x90
    CameraSettingsBlock* camera = nullptr;      // 0x94
    FollowCameraBlock* follow = nullptr;      // 0x98
    ShoulderSettingsBlock* shoulder = nullptr;  // 0x9C
    uint32_t abilityBits[4] = {0xF, 0, 0, 0};   // 0xA0 bit per ability
    uint32_t footstepSound = 0;         // 0xB0 "FootstepSound"
    uint32_t pitchedFootstepSound = 0;  // 0xB4 attribute 0xC1BC1681
    uint8_t outlineColor[4] = {0x19, 0x19, 0x19, 0xFF};   // 0xB8 "OutlineColor"
    bool forwardRootMotion = true;      // 0xBC attribute 0x69DAD22A
    uint32_t playerNameSize = 0;        // 0xC0 bytes of playerName with the terminator
    char* playerName = nullptr;         // 0xC4 owned ("playerName")
    uint32_t linkedNames[4] = {};       // 0xC8
    bool allowPlayerInteraction = false;   // 0xD8 attribute 0xF5BB8312
    ape::Vec3 targetingOffset{3.4028235e38f, 3.4028235e38f, 3.4028235e38f, 0.0f};   // 0xE0 "TargetingOffset"
    uint32_t aimArcName = 0;            // 0xF0 "AimArcObjName"
    uint32_t aimEndName = 0;            // 0xF4 "AimEndObjName"
    uint32_t collectFreezeScreen = 0;   // 0xF8 "CollectFreezeScreen"
    uint32_t collectCamAnim = 0;        // 0xFC "CollectCamAnim"
    uint32_t itemAttachPart = 0;        // 0x100 attribute 0xA29CDE95
    ape::Vec3 itemAttachOffset{};       // 0x110 attribute 0x6D6BBAB5
    ape::Vec3 itemAttachRotation{};     // 0x120 attribute 0x811DDED5 (degrees in the XML, radians here)
    uint32_t treasurePart = 0;          // 0x130 "TreasureApproachPart"
    ape::Vec3 treasureOffset{};         // 0x140 "TreasureApproachOffset"
    ape::Vec3 treasureRotation{};       // 0x150 "TreasureApproachRot" (radians)
    float powerRecharge = 25.0f;        // 0x160 "PowerRechargeRate"
    uint32_t animSetCarry = 0;          // 0x164 "AnimSetCarry"
    uint32_t animSetCombat = 0;         // 0x168 "AnimSetCombat"
    uint32_t animSetIdle = 0;           // 0x16C "AnimSetIdle"
    uint32_t animSetShoot = 0;          // 0x170 "AnimSetShoot"
    uint32_t animSetSneak = 0;          // 0x174 "AnimSetSneak"

    // Takes a copy of `name` as the player name (null: none).
    void SetPlayerName(const char* name);
};

// Character definition (vtable 0x00B14138, 0x630 bytes on the console).
class CharacterDef : public ScriptedEntityDef {
public:
    // Copies the description: the blocks are loaded from the tuning, then
    // replaced by the description's; animation sets left at 0 are named
    // after the prefix ("<prefix>_Sneak", ...) (0x0011A608, thunk 0x0011BBA4).
    explicit CharacterDef(const CharacterDefDesc& desc);
    ~CharacterDef() override;
    // Slot 7: a Character with four state layers of 0x80 bytes (0x00121968).
    Entity* Spawn(EntityPlacement* placement) override;
    // Definition slot 2: the player name when set, else the definition name.
    const char* GetDisplayName() const override;
    // Linked definition names (up to four, zero terminated) (0x00121B40 / 0x00121B68).
    uint32_t LinkedName(uint32_t index) const;
    int FindLinkedName(uint32_t name) const;
    // NOTE: kept for callers that still treat the linked names as pointers;
    // they wrap LinkedName / FindLinkedName.
    EntityDef* LinkedDef(uint32_t index) const
    {
        return reinterpret_cast<EntityDef*>(static_cast<uintptr_t>(LinkedName(index)));
    }
    int FindLinkedDef(const EntityDef* linked) const
    {
        return FindLinkedName(static_cast<uint32_t>(reinterpret_cast<uintptr_t>(linked)));
    }

    // Character bounds from the physics component description, else the
    // entity default (slot 3, 0x0011F010; also AI characters' slot 3).
    //
    void GetBounds(ape::Aabb& out) const override;
    // Animation set of a skin mode (variants 1-5), 0 for the default.
    uint32_t SkinModel(int mode) const;

    uint32_t characterName = 0;     // 0x0C0 "Sly", "Bentley", "Murray", ...
    char animPrefix[0x20] = {};     // 0x0C4 prefix of clip and script names
    // 0x0E4 the team (CharacterTeam), entity flag bits 22-23.
    uint32_t flags_E4 = kTeam_Hostile;
    MoveSettingsBlock move;         // 0x0F0 (carry attach point at +0x84..+0xA0)
    DamageSettings damage;          // 0x2D0 copied into each character
    DisguiseSettingsBlock disguise; // 0x304 (HUD prompts at +0x318)
    CameraSettingsBlock cameraBlock;   // 0x3E0 (settings at +0x3F0)
    FollowCameraBlock followBlock;   // 0x470
    ShoulderSettingsBlock shoulder;    // 0x510 (settings at +0x520)
    uint32_t abilityBits[4] = {};   // 0x550 abilities the character starts with
    // 0x560..0x570 animation sets of the skin modes 3, 2, 1, 4, 5: Sneak,
    // Combat, Idle, Carry and Shoot.
    uint32_t skinModels[5] = {};
    uint32_t footstepSound = 0;     // 0x574 sound of Character::sounds[0]
    uint32_t pitchedFootstepSound = 0;   // 0x578 sound of Character::sounds[1]
    uint8_t tint[4] = {};           // 0x57C "OutlineColor", the character's opacity colour
    bool forwardRootMotion = false; // 0x580 (animation controller flag 0x200). NOTE: name guessed
    uint32_t playerNameSize = 0;    // 0x584
    char* playerName = nullptr;     // 0x588 owned ("playerName")
    uint32_t linkedNames[4] = {};   // 0x58C NOTE: what links them is not known
    bool allowPlayerInteraction = false;   // 0x59C interaction kind 3 allowed
    // 0x5A0 local aim point ("TargetingOffset"; x at the float maximum: none).
    ape::Vec3 aimOffset{3.4028235e38f, 0.0f, 0.0f, 0.0f};
    uint32_t aimArcName = 0;        // 0x5B0 aim UI object names
    uint32_t aimEndName = 0;        // 0x5B4
    uint32_t collectFreezeScreen = 0;   // 0x5B8
    uint32_t collectCamAnim = 0;    // 0x5BC
    uint32_t itemAttachPart = 0;    // 0x5C0
    ape::Vec3 itemAttachOffset{};   // 0x5D0
    ape::Vec3 itemAttachRotation{}; // 0x5E0 radians
    // 0x5F0..0x610: where the character holds a treasure it returns: part,
    // offset and Euler angles in radians.
    uint32_t treasurePart = 0;      // 0x5F0
    ape::Vec3 treasureOffset{};     // 0x600
    ape::Vec3 treasureAngles{};     // 0x610
    // 0x620 power recharge rate given to the player block of a player
    // character (GamePlayer::meterRate).
    float powerRecharge = 0.0f;

protected:
    // For subclasses that set every field themselves.
    CharacterDef() = default;
};

// Factory of CharacterDef (element "Character" 0x0353CB09, 0x0011E2B8).
EntityDef* CreateCharacterDef(ape::xml::XmlElement* root, ape::xml::XmlElement* elem, const EntityDefDesc& loader,
                              const EntityDef* parent);

} // namespace entity
} // namespace sly

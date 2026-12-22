// openTIT - State data blocks of the character state machine that more than
// one state (or another class) reads.
//
// A state hands data to the next one, and other classes look into the
// character's blocks, so each block has one declaration here. The console
// offsets are in the comments; pointers are wider here, so nothing may
// address a block by console offset past its first pointer.
#pragma once

#include "ape/anim/ApeAnimScript.h"
#include "ape/anim/ApeAnimScriptVars.h"
#include "ape/math/ApeMath.h"
#include "ape/world/ApeInstances.h"
#include "sly/camera/CameraModes.h"
#include "sly/entity/Entity.h"
#include "sly/game/AudioSystem.h"

#include <cstdint>

namespace sly {
namespace entity {
namespace charstate {

// Layer 0 data of the air state (FallStateData and AirMoveData are views
// of the same block).
struct AirStateData {
    ape::Vec3 stickDir;                          // +0x00 stick direction in world space
    ape::Vec3 lastPos;                           // +0x10 position last frame (stuck check)
    float stickMagnitude;                        // +0x20
    float lean;                                  // +0x24 signed angle between the stick and the facing
    float speedMaxXZ;                            // +0x28 air control limits of this frame
    float accMaxXZ;                              // +0x2C
    uint32_t moveFlags;                          // +0x30
    float grabQueueTime;                         // +0x34 time since the queued grab press
    float regrabTime;                            // +0x38 time in state before a regrab is tried
    ape::world::ApeSplineInstance* regrabFrom;   // +0x3C spline just let go of (ProjectAttachSpline)
    ape::world::ApeSplineInstance* queuedSpline; // +0x40 spline to grab without projecting
    float queuedT;                               // +0x44
    float stuckTime;                             // +0x48
    float stuckTimeMax;                          // +0x4C
    float noAirControlTime;                      // +0x50 no air control until layer 1 has run this long (0: for good)
    uint32_t moveFlags2;                         // +0x54
};

// Layer 0 data of the attach state (state 3) as the grind uses it.
struct AttachSplineData {
    ape::Vec3 entryVelocity;                 // +0x00 movement when the attach started (x/z used)
    ape::Vec3 position;                      // +0x10 point on the spline last frame
    ape::Vec3 offset;                        // +0x20 body position minus that point
    ape::world::ApeSplineInstance* spline;   // +0x30 the spline ridden
    ape::world::ApeSplineInstance* facing;   // +0x34 pole: spline the body faces away from (may be null)
    float t;                                 // +0x38 position along it, 0..1
    uint8_t pad3C[4];
    float turnYaw;                           // +0x40 rail turnaround spin (radians)
    float pulledTime;                        // +0x44 time the body has been pulled off the attach point
    ape::ApeAnimScriptInstance* script;      // +0x48 attach FX script (track)
    float field_4C;                          // +0x4C lowest usable t: blocked towards the start (state 3 end rays)
    float field_50;                          // +0x50 highest usable t: blocked towards the end
    uint8_t jumpKind;                        // +0x54 jump kind (2 = rail), also handed to the swing contact (field_28)
    uint8_t surfaceVar;                      // +0x55 handed to the FX script's 0xBC55788D variable
    uint16_t flags;                          // +0x56 kSidle_Reversed / kSidle_ForwardOnly
};

// Layer 0 movement data of the ground states (see GroundMoveData).
struct GroundLocoData {
    ape::Vec3 moveDir;        // +0x00 wanted movement direction
    ape::Vec3 faceDir;        // +0x10 wanted facing
    ape::Vec3 up;             // +0x20 smoothed up axis of the body (ground normal when aligning)
    ape::Vec3 velocity;       // +0x30 velocity requested from the physics this frame
    float animPhase;          // +0x40 normalised phase of the locomotion cycle
    float speedMax;           // +0x44 speed the step asks for (reset to 0 before every step)
    float speed;              // +0x48 current speed along the movement direction
    float turnAngle;          // +0x4C signed angle (radians) from the facing to the wanted facing
    float lean;               // +0x50 smoothed sideways lean (radians)
    uint32_t moveFlags2;      // +0x54
};

// Layer 1 data of the ground state.
struct GroundStateData {
    uint32_t flags;           // +0x00 GroundFlags
    Entity* sneakTarget;      // +0x04 counted: the enemy the character sneaks up on
    Entity* lastTarget;       // +0x08 counted: the last sneak target
    uint32_t sprintTaps;      // +0x0C sprint presses counted for the double tap
    float sprintTapTimer;     // +0x10 time since the last sprint press
};
enum GroundFlags : uint32_t {
    kGround_KeepClip      = 0x80000000u,   // the step does not restart its clip on entry (one frame)
    kGround_TurnClip      = 0x40000000u,   // the idle turn-offset clip is playing
    kGround_SneakTarget   = 0x20000000u,   // the sneak target is in reach of an action
    kGround_NoBlend       = 0x10000000u,   // the next clip starts without blending (one frame)
    kGround_EdgePeer      = 0x08000000u,   // the edge peer clip is playing
    kGround_ArmUser       = 0x04000000u,   // registered with the wheelchair arm for the pickpocket
    kGround_SprintTap     = 0x02000000u,   // sprint was double tapped
    kGround_SuperSprint   = 0x01000000u,   // the super sprint runs
    kGround_SuperLevelShift = 22,          // bits 22-23: super sprint level (1-2)
    kGround_SuperLevelMask  = 0x00C00000u,
    kGround_SprintAttackShift = 20,        // bits 20-21: sprint attack level (1-2)
    kGround_SprintAttackMask  = 0x00300000u,
    kGround_SuperClip     = 0x00080000u,   // the super sprint clip is playing
    kGround_Pickpocket    = 0x00040000u,   // the sneak target can be pickpocketed
    kGround_Takedown      = 0x00020000u,   // the sneak target can be taken down
    kGround_ReplayIdle    = 0x00010000u,   // restart the idle clip (one frame)
};

// Layer 1 data of the approach (state 27): the character flies to the
// attach point on a ballistic arc, then snaps onto it.
struct ApproachData {
    ape::Vec3 start;                          // +0x00 body centre when the flight started
    ape::Quat rotation;                       // +0x10 orientation on arrival
    ape::Vec3 offset;                         // +0x20 feet to attach point, in the arrival frame
    ape::Vec3 velocity;                       // +0x30 launch velocity of the flight
    ape::Vec3 drift;                          // +0x40 how far the spline point has moved since
    ape::Vec3 splinePoint;                    // +0x50 attach point on the spline, last frame
    ape::world::ApeSplineInstance* spline;    // +0x60 the spline approached
    ape::world::ApeSplineInstance* facing;    // +0x64 optional spline faced (pole, sidle)
    float t;                                  // +0x68 attach position along the spline
    float duration;                           // +0x6C flight time
    float pushedTime;                         // +0x70 time the body has been held off its path
};

// Layer 1 data of the point attach (state 34).
struct PointData {
    ape::Vec3 facing;                        // +0x00 wanted facing (flat, unit; zero: keep)
    audio::VoiceId superVoice;               // +0x10 super spire aim loop sound
    camera::DefaultCameraMode* superCamera;  // +0x14 default camera whose settings the aim widened
    ape::world::ApeSplineInstance* superTarget;   // +0x18 highlighted spire the aim would reach
    float superTargetT;                      // +0x1C position on it
    float turnAngle;                         // +0x20 signed angle from the facing to `facing`
    float turnScrub;                         // +0x24 turn clip position (TurnMode 1/2), 0..1
    uint32_t flags;                          // +0x28 bits 30-31 turn clip playing, bit 29 keep script
};

// Layer 1 data of the spring attach (attach kind 9). The attach jump reads
// `lean` as the jump's charge and `target` / `targetT` as the super spring
// target (see SpringJumpView).
struct SpringData {
    ape::Vec3 ikOffsetL;                     // +0x00 left foot target in the spring frame (Climb.Spring.IKOffset)
    ape::Vec3 ikOffsetR;                     // +0x10 right foot target (IKOffset mirrored in x)
    uint32_t legTargetL;                     // +0x20 "<prefix>_Leg_L_Tgt" record
    uint32_t legTargetR;                     // +0x24 "<prefix>_Leg_R_Tgt" record
    float lean;                              // +0x28 how far the spring is pushed down, 0..1 (1 while charging)
    float leanAngle;                         // +0x2C roll of the spring towards the stick (radians)
    audio::VoiceId chargeVoice;              // +0x30 super spring charge sound
    ape::world::ApeSplineInstance* target;   // +0x34 highlighted target the super jump would reach
    float targetT;                           // +0x38 position on it
    ape::ApeAnimScriptInstance* script;      // +0x3C "<def>_SuperSpring_FX"
};

// Layer 1 data of the throw: the planned flight, shared by the steps.
struct ThrowData {
    ape::Vec3 aim;             // +0x00 point the flight is aimed at / ends
    ape::Vec3 targetVelocity;  // +0x10 the target's velocity (led by the launch)
    ape::Vec3 velocity;        // +0x20 launch velocity
    float flightTime;          // +0x30
    float lastSpeed;           // +0x34 speed of the last free aim (0: none yet), kept for the next one
    Entity* thrown;            // +0x38 entity being thrown
    Entity* target;            // +0x3C counted reference
    uint32_t flags;            // +0x40 kThrow_*
};

// Layer 1 data of the takedown (extends TakedownStartData).
struct TakedownData {
    ape::Quat startRot;                    // +0x00 the character at the start
    ape::Vec3 startPos;                    // +0x10
    ape::Quat targetStartRot;              // +0x20 the target at the start
    ape::Vec3 targetStartPos;              // +0x30
    ape::Quat endRot;                      // +0x40 facing the target, upright
    ape::Vec3 endPos;                      // +0x50 the character stays where it is
    Entity* target;                        // +0x60
    ape::ApeAnimScriptInstance* script;    // +0x64 step 5
    ape::ApeAnimScriptIntVar* inputVar;    // +0x68 the script's "Input" variable
    uint32_t flags;                        // +0x6C bit 31: the second takedown variant
};

// Layer 1 data of the crawl space (ground step 10).
struct CrawlData {
    ape::Vec3 entryPosition;                 // +0x00 spline origin at the character's height
    float turnRate;                          // +0x10 degrees per second (eased by Crawl.Accel x)
    float speed;                             // +0x14 forward speed (eased by Crawl.Accel y)
    ape::world::ApeSplineInstance* spline;   // +0x18 entry spline
    float t;                                 // +0x1C entry point on it
    float savedRadius;                       // +0x20 the body object's bounding radius before crawling
    uint8_t mode;                            // +0x24 kCrawlMode_*
    uint8_t flags;                           // +0x25 kCrawl_*
};
constexpr uint8_t kCrawlMode_Tangent = 0x10;   // the entry frame follows the spline's tangent
constexpr uint8_t kCrawl_EntryClip = 0x80;     // the entry clip plays before crawling

// Layer 1 data of the pick up (ground step 11).
struct PickUpData {
    ape::Quat startRotation;    // +0x00 the character's (turning) or the target's (lifting) rotation at the start
    ape::Vec3 startOffset;      // +0x10 lift: offset from the arc at the start (zero)
    ape::Quat endRotation;      // +0x20 rotation turned / lifted to
    ape::Vec3 endOffset;        // +0x30 lift: offset from the hand at the end (props: centred on the hand)
    ape::Vec3 startPosition;    // +0x40 lift: where the target was
    Entity* target;             // +0x50 counted: the entity picked up
    uint32_t savedRenderId;     // +0x54 the target's render id before it was taken
    uint32_t flags;             // +0x58 kPickUp_*
};

// Layer 1 data of the sidle attach.
struct SidleAttachData {
    ape::Matrix34 localFrame;                   // +0x00 target frame in the spline's space
    ape::Vec3 startPosition;                    // +0x40
    ape::Quat startRotation;                    // +0x50
    ape::world::ApeSplineInstance* spline;      // +0x60
    ape::world::ApeSplineInstance* facing;      // +0x64 optional spline the character faces
    float t;                                    // +0x68
    uint32_t kind;                              // +0x6C
};

// Layer 1 data of the air throw (air step 4).
struct AirThrowData {
    ape::Vec3 velocity;   // +0x00 launch velocity
    float flightTime;     // +0x10
    Entity* target;       // +0x14 counted reference
    uint32_t flags;       // +0x18 kAirThrow_*
};

// Layer 0 data of the disguise swap.
struct DisguiseSwapData {
    ape::Vec3 center;            // +0x00 body centre the character turns about
    ape::Quat startRotation;     // +0x10
    ape::Quat uprightRotation;   // +0x20
    EntityDef* newDef;           // +0x30 the disguise (or the character) to become
    uint32_t clipIn;             // +0x34
    uint32_t clipOut;            // +0x38
    float halfTime;              // +0x3C
    uint32_t flags;              // +0x40 kSwap_*, bits 22-29 the kind
};

// Layer 0 data of the hurt state. Character::ApplyDamage fills the hit
// part; the death triggers (fall into water / off a cliff) fill the
// surface height and the trigger flags.
struct HurtStateData {
    ape::Vec3 position;                 // +0x00 where the hit was taken
    ape::Quat rotation;                 // +0x10 the character's rotation then
    ape::Quat faceRotation;             // +0x20 facing the attacker
    ape::Vec3 velocity;                 // +0x30 the velocity on entering the state
    uint32_t flags;                     // +0x40 kHurt_*
    uint8_t pad44[4];
    float surfaceHeight;                // +0x48 the water surface (death trigger)
    camera::CameraMode* deathCamera;    // +0x4C fixed camera of a cliff fall
};

} // namespace charstate
} // namespace entity
} // namespace sly

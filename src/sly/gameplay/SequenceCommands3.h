// openTIT - Sequence commands whose construction and behaviour live in
// 0x00430A64-0x0043A000 and are not ported yet: only their destructors and
// trivial slots (0x0077F5F8-0x00781738) are. Each class names its console
// vtable and constructor; the level script services build them (see
// sly/levels/ScriptServices.h).
#pragma once

#include "sly/game/GameMessages.h"
#include "sly/game/Tween.h"
#include "sly/gameplay/Sequencer.h"
#include "ape/math/ApeMatrixOps.h"
#include "ape/memory/ApeTArray.h"

namespace ape::world { class ApePointInstance; }
namespace ape { class ApeAnimScriptInstance; }

namespace sly {
namespace entity { class EntityDef; class Entity; struct EntityMessage; }
namespace physics { class Phantom; }
namespace gameplay {

// Scripted camera that turns from a start point towards a target
// ("LookAt", vtable 0x00B20F68, 0x70 bytes). The camera starts at a point
// instance or sequence entity and keeps its position; every frame it turns
// towards the target (a point instance or sequence entity) at `turnRate`
// full turns per second (snapping at once when the rate is 0) and pushes
// the view to the camera manager. Blocks for `duration` seconds when the
// target is a sequence entity.
class SeqLookAtCommand : public SequenceCommand {
public:
    SeqLookAtCommand(float duration, float turnRate, float fov, uint32_t entityHash,
                     uint32_t targetHash, uint32_t entityPointHash, uint32_t targetPointHash);
    ~SeqLookAtCommand() override;
    void Execute() override;
    bool Update(float dt) override;

private:
    WorldObject* m_entity = nullptr;                    // +0x0C
    uint32_t m_entityHash = 0;                          // +0x10
    WorldObject* m_target = nullptr;                    // +0x14
    uint32_t m_targetHash = 0;                          // +0x18
    ape::world::ApePointInstance* m_entityPoint = nullptr;   // +0x1C
    uint32_t m_entityPointHash = 0;                     // +0x20
    ape::world::ApePointInstance* m_targetPoint = nullptr;   // +0x24
    uint32_t m_targetPointHash = 0;                     // +0x28
    float m_elapsed = 0.0f;                             // +0x2C
    float m_duration = 0.0f;                            // +0x30
    float m_turnRate = 0.0f;                            // +0x34
    ape::Quat m_rotation{0.0f, 0.0f, 0.0f, 1.0f};       // +0x40
    ape::Vec3 m_position{};                             // +0x50
    float m_fov = 0.0f;                                 // +0x60
    bool m_aligned = false;                             // +0x64 bit 31
};

// Scripted camera move ("MoveCamera", vtable 0x00B20F98, 0x80 bytes): from
// a start point (or where the camera is) the camera blends its field of
// view, moves to an end point after a delay and turns to face a look point,
// each over its own time.
class SeqMoveCameraCommand : public SequenceCommand {
public:
    SeqMoveCameraCommand(float fov, float fovTime, float moveDelay, float moveTime, float turnTime,
                         uint32_t startPoint, uint32_t endPoint, uint32_t lookPoint);
    ~SeqMoveCameraCommand() override;
    void Execute() override;
    bool Update(float dt) override;

private:
    ape::world::ApePointInstance* m_startPoint = nullptr;   // +0x0C
    ape::Vec3 m_startPosition{};                        // +0x10
    ape::world::ApePointInstance* m_endPoint = nullptr;     // +0x20
    float m_startFov = 0.0f;                            // +0x24 camera's when started
    float m_targetFov = 0.0f;                           // +0x28 (0: keep the camera's)
    float m_fovElapsed = 0.0f;                          // +0x2C
    float m_fovTime = 0.0f;                             // +0x30
    float m_delayElapsed = 0.0f;                        // +0x34
    float m_moveDelay = 0.0f;                           // +0x38
    float m_moveElapsed = 0.0f;                         // +0x3C
    float m_moveTime = 0.0f;                            // +0x40
    ape::Quat m_startRotation{0.0f, 0.0f, 0.0f, 1.0f};  // +0x50
    ape::Quat m_lookRotation{0.0f, 0.0f, 0.0f, 1.0f};   // +0x60
    ape::world::ApePointInstance* m_lookPoint = nullptr;    // +0x70
    float m_turnElapsed = 0.0f;                         // +0x74
    float m_turnTime = 0.0f;                            // +0x78
};

// Arc QTE (vtable 0x00B21148, constructor 0x00434E0C): the camera is set
// free and the player's controls are switched off until the player's
// character has faced the camera's direction (within `yawLimit` degrees
// and at most 90 - `pitchMargin` degrees from straight up) for `holdTime`
// seconds; then everything is handed back.
class SeqArcQteCommand : public SequenceCommand {
public:
    SeqArcQteCommand(float pitchMargin, float yawLimit, float holdTime, int32_t player);
    ~SeqArcQteCommand() override;
    void Execute() override;   // 0x00434EFC
    bool Update(float dt) override;   // 0x00435168

private:
    ape::Matrix34 m_savedPivot{};      // +0x10 the camera object's animated pivot
    int32_t m_player = 0;              // +0x50
    float m_pitchMargin = 0.0f;        // +0x54 degrees
    float m_yawLimit = 0.0f;           // +0x58 degrees
    float m_holdTime = 0.0f;           // +0x5C
    float m_heldTime = 0.0f;           // +0x60
};

// Actor QTE (vtable 0x00B21160, 100 bytes, constructor 0x0043554C): every
// press of the button moves a set of sequence actors along a clip; the
// progress drains back when the player stops. The actors' clip time follows
// the progress and their root motion moves them.
class SeqActorQteCommand : public SequenceCommand {
public:
    // One actor (0x10 bytes): the sequence entity, its name, the clip the
    // progress scrubs and an optional looping rest clip.
    struct Actor {
        WorldObject* entity = nullptr;   // +0x00 resolved by Execute
        uint32_t entityName = 0;         // +0x04
        uint32_t clip = 0;               // +0x08
        uint32_t restClip = 0;           // +0x0C
    };

    SeqActorQteCommand(float goal, float step, float drainScale, float timeLimit, int32_t player, uint32_t button,
                       const Actor* actors, size_t actorCount);
    ~SeqActorQteCommand() override;
    void Execute() override;   // 0x004358D0
    bool Update(float dt) override;   // 0x00435B30

private:
    // Rest pose: the rest clip loops, else the scrubbed clip holds (0x00435708).
    void PlayRestClips();
    // The scrubbed clips start, held still (0x00435978).
    void PlayScrubClips();

    int32_t m_player = 0;               // +0x0C
    uint32_t m_button = 0;              // +0x10 control action
    float m_goal = 1.0f;                // +0x14 progress that completes the QTE
    float m_step = 0.0f;                // +0x18 progress (and seconds) per press
    float m_drainScale = 0.0f;          // +0x1C speed of the drain relative to presses
    float m_timeLimit = -1.0f;          // +0x20 negative: none
    float m_progress = 0.0f;            // +0x24
    float m_elapsed = 0.0f;             // +0x28
    FloatTween timer;                   // +0x2C progress tween
    ape::ApeTArray<Actor> m_actors;     // +0x50
};

// The Paris chase steering QTE of the prologue ("ParisChaseQTE", vtable
// 0x00B21178 with a listener base at +0x0C, 0xA0 bytes): the player swerves
// the time machine van (and Sly and Murray riding it) sideways with the
// sticks while the listener group 0x08F26945 has switched steering on; the
// camera rolls with the swerve, and a sphere phantom swept along the van's
// path smashes what it touches (camera shake and rumble, or "Bump" clips).
// A face button pressed while steering plays one of the steering script's
// states. The command ends once steering was switched off, the van is
// back in its lane and the stick is let go.
class SeqParisChaseQteCommand : public SequenceCommand, public GameEventListener {
public:
    // One rider (0x28 bytes): its name ("TimeMachine", "Sly", "Murray", for
    // the clip names) and its two sequence entities: the one moved (and
    // animated) and the one whose frame it follows.
    struct Rider {
        char name[0x20] = {};                 // +0x00
        entity::Entity* moved = nullptr;      // +0x20
        entity::Entity* anchor = nullptr;     // +0x24
    };

    // 0x004360CC: listens to the group 0x08F26945 and puts the van phantom
    // (a sphere of Goal.ParisChase.VanColsize) into the physics world.
    SeqParisChaseQteCommand(uint32_t scriptName, bool turnClips, bool bumpClips);
    // 0x00436374: stops listening, takes the phantom out and drops the
    // riders and the script.
    ~SeqParisChaseQteCommand() override;
    // 0x004365E4: finds the three riders' entity pairs (both must exist).
    void Execute() override;
    // 0x00436E98: one frame of steering; true when the QTE is over.
    bool Update(float dt) override;
    // Console slot 4 (0x004378DC) and listener slot 2 (0x00437978): message
    // 0x2BB3C007 switches steering on, 0x4FE5ADE2 off (and lets the
    // command end).
    void OnGameMessage(const entity::EntityMessage& msg) override;
    void HandleSteeringMessage(const entity::EntityMessage& msg);

private:
    // 0x00436A90: sweeps the phantom from the van's last position to its
    // current one; every target (type bit 1) it touches that is not a rider
    // takes its full health as damage. True when something was hit.
    bool SweepVan();

    uint32_t m_scriptName = 0;                // +0x14 script of the button states
    ape::ApeAnimScriptInstance* m_script = nullptr;   // +0x18
    physics::Phantom* m_phantom = nullptr;    // +0x1C
    ape::ApeTArray<Rider> m_riders{8};        // +0x20
    FloatTween m_tween;                       // +0x34 NOTE: not used by the ported functions
    ape::Vec3 m_sweepFrom{};                  // +0x60 van position the frame before
    ape::Vec3 m_sweepTo{};                    // +0x70 van position this frame
    float m_deviation = 0.0f;                 // +0x80 sideways offset of the van
    float m_lastInput = 0.0f;                 // +0x84
    float m_shakeCooldown = 0.0f;             // +0x88
    float m_roll = 0.0f;                      // +0x8C camera roll (degrees)
    bool m_steering = false;                  // +0x90
    bool m_ending = false;                    // +0x91
    bool m_turnClips = false;                 // +0x92 Sly turns when the stick changes side
    bool m_bumpClips = false;                 // +0x93 hits play "Bump" clips instead of shaking
};

// Shows or hides the conversation screen of a character's binocucom with
// the given left/right portraits ("HudType", vtable 0x00B211F0, 0x20 bytes).
// A blocking command waits until the screen has finished moving.
class SeqHudTypeCommand : public SequenceCommand {
public:
    SeqHudTypeCommand(uint32_t type, bool visible, bool force, uint32_t leftPortrait,
                      uint32_t rightPortrait, bool blocking, bool flag12, bool flag0,
                      uint32_t entityHash);
    ~SeqHudTypeCommand() override;
    void Execute() override;
    bool Update(float dt) override;

private:
    // +0x0C flag word: bit 0 m_flag0, 1 m_flag12, 2 m_force, 3 m_visible,
    // bits 4-5 m_style.
    bool m_flag0 = false;
    bool m_flag12 = false;
    bool m_force = false;
    bool m_visible = false;
    uint32_t m_style = 0;
    uint32_t m_leftPortrait = 0;          // +0x10
    uint32_t m_rightPortrait = 0;         // +0x14
    uint32_t m_entityHash = 0;            // +0x18
    WorldObject* m_entity = nullptr;      // +0x1C
};

// Entity placement (vtable 0x00B21328), queued by the "SetPosition" script
// command: puts an entity at an offset (position and Euler rotation) from a
// point instance, or from another sequence entity (or one of its parts).
// Done as soon as it ran.
class SeqPlacementCommand : public SequenceCommand {
public:
    SeqPlacementCommand(uint32_t entityHash, WorldObject* point, uint32_t targetHash, uint32_t targetPart,
                        const ape::Vec3& position, const ape::Vec3& rotation, bool flag31, bool flag30,
                        bool flag29);
    ~SeqPlacementCommand() override;
    // 0x00439348: the entity goes to the offset from its reference; a
    // character (with bit 30) leaves its current state first and is settled
    // on the ground afterwards.
    void Execute() override;
    bool Update(float dt) override;

private:
    ape::Vec3 m_position{};             // +0x10 offset from the reference
    ape::Vec3 m_rotation{};             // +0x20 Euler angles (radians)
    WorldObject* m_entity = nullptr;    // +0x30 resolved at Execute
    uint32_t m_entityHash = 0;          // +0x34
    WorldObject* m_point = nullptr;     // +0x38 reference point instance
    WorldObject* m_target = nullptr;    // +0x3C resolved at Execute
    uint32_t m_targetHash = 0;          // +0x40 reference entity of the sequence
    uint32_t m_targetPart = 0;          // +0x44 part of the reference entity
    bool m_flag31 = false;              // +0x48 bit 31 NOTE: meaning unknown
    // +0x48 bit 30: a character leaves its current state first.
    bool m_resetCharacter = false;
    bool m_flag29 = false;              // +0x48 bit 29 NOTE: applied to the character after placing
};

// Entity spawn (vtable 0x00B21388), queued by the "SpawnEntity" script
// command: spawns an entity of a definition at a point instance (named for
// the sequence), registers it with the sequence and, given a parent entity,
// attaches it there at an offset. Done as soon as it ran.
class SeqSpawnEntityCommand : public SequenceCommand {
public:
    // 0x00439E4C. `flags`: [0] the child forwards the parent's animation,
    // [1] restores its state on detach, [2] destroy on release, [3] shown
    // while controlled, [4] keeps its shown state, [5] attach bit 29.
    SeqSpawnEntityCommand(entity::EntityDef* def, const char* entityName, WorldObject* point,
                          uint32_t parentHash, uint32_t parentPart, const ape::Vec3& offsetPos,
                          const ape::Vec3& offsetRot, const bool flags[6]);
    ~SeqSpawnEntityCommand() override;
    void Execute() override;   // 0x00439FD0
    bool Update(float dt) override;

private:
    WorldObject* m_parent = nullptr;    // +0x0C resolved at Execute
    uint32_t m_parentHash = 0;          // +0x10
    entity::EntityDef* m_def = nullptr; // +0x14
    char m_name[0x44] = {};             // +0x18 instance name
    WorldObject* m_point = nullptr;     // +0x5C
    uint32_t m_parentPart = 0;          // +0x60
    ape::Vec3 m_offsetPos{};            // +0x70
    ape::Vec3 m_offsetRot{};            // +0x80 Euler angles (radians)
    bool m_flags[6] = {};               // +0x90
};

} // namespace gameplay
} // namespace sly

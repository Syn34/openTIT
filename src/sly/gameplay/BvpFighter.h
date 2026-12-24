// openTIT - Bentley vs Penelope boss fight: the two fighters and the battle
// camera settings.
//
// Each fighter is a layered state machine (see StateMachine.h) driving an
// actor pair: the fighter's own actor (+0x60) and a second actor that plays
// matching clips (+0x64, e.g. the mech's pilot). Clip names are built from
// the actors' animation prefixes: "Clip_<prefixA>_<move>" and
// "<prefixB>_<move>".
//
// Vtables: BvpFighter 0x00B202F0, BvpBentley 0x00B20398, BvpPenelope
// 0x00B203E0. The per-state handlers are BvpBentley::OnMessage (0x003AD270)
// and BvpPenelope::OnMessage (0x003AECB0).
#pragma once

#include "sly/game/Tween.h"
#include "sly/gameplay/Minigame.h"
#include "sly/gameplay/StateMachine.h"

#include "ape/math/ApeMath.h"

#include <cstdint>
#include <vector>

namespace ape { namespace world { class ApeObj; } }

namespace sly {

class WorldObject;
namespace entity { class GameCamera; }
namespace camera { class FixedCameraMode; }

namespace gameplay {

class BvpFighter;

// The battle object both fighters belong to (fighter +0x5C, vtable
// 0x00B20338, 0x1E0 bytes): the Bentley vs Penelope minigame.
class BvpBattle : public Minigame {
public:
    // Penelope is beaten down: the hockey fight phase starts.
    void StartHockeyFight();
    // Number of camera parameters blended between the default and the
    // super attack camera.
    static constexpr int kCameraParamCount = 9;
    enum CameraMode : int32_t { kCamera_None = 0, kCamera_Default = 1, kCamera_Super = 2 };
    // Battle phases (state layer 0).
    enum Phase : int32_t { kPhase_Intro = 0, kPhase_Fight = 1, kPhase_HockeyFight = 2 };

    BvpBattle(SlyGame* game, uint32_t scriptLibrary, void* owner);
    ~BvpBattle() override;

    // Slot 9: routes messages to the handler of the current phase while the
    // owner is not finished (owner byte +0x12 == 6) and the battle is not
    // stopped.
    bool OnMessage(const Message& message) override;
    // Slot 15: the base behaviour (an override of its own on the console).
    void SetHudHidden(bool hidden) override;
    // Slot 20: back to the intro.
    void Reset() override;
    // Slot 21 (run by Stop): tears the fight down: back to the intro
    // phase, the HUD screen and Bentley's meter go, the arena watchers let
    // Bentley go and switch off, the battle camera leaves the camera stack,
    // both fighters are deleted and the player character gets its
    // targeting, body and reference back (0x003B07E0).
    void CleanUp() override;

    // Blends the camera to the default framing (snap: jump straight there).
    void SetDefaultCamera(bool snap);
    // Blends the camera to the super attack framing.
    void SetSuperCamera(bool snap);

    // An enemy of the battle and whether it was already sent to attack.
    struct EnemySlot {
        WorldObject* actor = nullptr;   // +0x00
        bool commanded = false;         // +0x04
    };

    ape::world::ApeObj* centrePoint = nullptr;      // +0x3C point instance 0x61E15ACC: the arena centre
    ape::world::ApeObj* bentleyHockeyPoint = nullptr;    // +0x40 point instance 0x8D140B9E
    ape::world::ApeObj* penelopeHockeyPoint = nullptr;   // +0x44 point instance 0xA2629236
    ape::Vec3 centre = {0.0f, 0.0f, 0.0f, 0.0f};    // +0x50 local position of the centre point
    entity::GameCamera* camera = nullptr;           // +0x60
    camera::FixedCameraMode* battleCamera = nullptr;     // +0x64 mode pushed on the camera
    BvpFighter* bentley = nullptr;                  // +0x68
    BvpFighter* penelope = nullptr;                 // +0x6C
    std::vector<EnemySlot> enemies;                 // +0x70 (count +0x78)
    // Camera distances above/from the player, focal distances and FOV, in
    // that order (+0x84, 0x24 bytes each).
    FloatTween cameraParams[kCameraParamCount];
    int32_t hockeyPresses = 0;                      // +0x1C8 presses of the hockey fight button
    int32_t cameraMode = kCamera_None;              // +0x1CC
    bool dodgeHintShown = false;                    // +0x1D0 Bentley has the power to dodge (line played)
    bool superHintShown = false;                    // +0x1D1 Bentley has the power for a super move
    bool stopped = false;                           // +0x1D2
    bool controlPenelope = false;                   // +0x1D3
    bool field_1D4 = false;                         // +0x1D4

private:
    void BlendCamera(const float targets[kCameraParamCount], float time, bool snap);
    // Per-phase handlers (0x003B0BA8, 0x003B2718, 0x003B1E88).
    void UpdateIntro();
    bool HandleFight(const Message& message);
    bool HandleHockeyFight(const Message& message);
};

class BvpFighter : public StateMachine {
public:
    // Takes a reference on each actor.
    BvpFighter(BvpBattle* battle, WorldObject* actor, WorldObject* partnerActor,
               WorldObject* victim);
    ~BvpFighter() override;

    bool OnMessage(const Message& message) override;
    // Slots 10-14 of the fighters (NOTE: the base has no implementations
    // of 10-12 and 14 of its own in the port; empty defaults):
    // 10 starts fighting, 11 a hit from the opponent (false: not taken),
    // 12 picks idle / moving after an action.
    virtual void Start() {}
    virtual bool TakeHit(float reactTime, bool heavy, int32_t hitReact)
    {
        (void)reactTime; (void)heavy; (void)hitReact;
        return false;
    }
    virtual void ChooseMove() {}
    // Slot 13: per-frame hook of the derived fighters (none in the base);
    // Bentley's attacks call the opponent's when an attack is telegraphed.
    virtual void UpdateExtra();
    // Slot 14: samples the controls.
    virtual void ReadInput() {}

    // Damages the current victim; a non-lethal fighter never takes it below
    // 5% of its maximum health.
    void DamageVictim(float amount);
    // Plays a clip pair; returns false if clip A is already playing and
    // 'force' is not set.
    bool PlayClips(float speed, uint32_t clipA, uint32_t clipB, bool loop, bool force);
    void PlayIdle();
    // Walk clip in the direction of the left stick, at the stick's speed.
    void PlayWalk();
    void PlayDodge();
    void PlayAttack(uint32_t index);
    void PlaySuperAttack();
    void PlayHitReact();
    void PlayHockeyFightShot();
    void PlayHockeyFightSuccess();
    void PlayHockeyFightFailure();
    // Latches m_clipDone once the actor's clip has finished.
    void UpdateClipDone();

    float DistanceToOpponent() const;
    // Progress (0..1) of the actor's current animation.
    float ClipProgress() const;
    // Health fraction of the current victim (1 without one).
    float VictimHealthFraction() const;
    // Kills every battle enemy within sqrt(radiusSq) of the actor.
    void DamageNearbyEnemies(float radiusSq);
    // True if 'point' lies within range (plus the opponent's reach) and the
    // opponent is within maxAngleDeg of the actor's facing.
    bool CanHit(float range, float maxAngleDeg, const ape::Vec3& point) const;
    bool CanHitOpponent(float range, float maxAngleDeg) const;
    // Turns the actor to face the opponent across the floor (0x003ABB98).
    void FaceOpponent();
    // Keeps the actor within `radius` of `centre` (pulled back onto the
    // circle in the floor plane) and at least the two reaches away from
    // the opponent (0x003AC298).
    void KeepInArena(float radius, const ape::Vec3& centre);
    // Turns the actor part of the way (`blend`, 0..1) towards facing
    // `direction` across the floor (0x003AC8C0).
    void TurnTowards(const ape::Vec3& direction, float blend);
    // Turns the actor part of the way (`blend`, 0..1) towards the opponent
    // across the floor; the actor is only moved when its facing changes
    // (0x003AC560). `dt` is not used.
    void TurnToOpponent(float dt, float blend);
    // Moves the actor by the root motion of its clip over `dt`, scaled
    // (0x003ACB90).
    void ApplyRootMotion(float dt, float scale);

protected:
    void PlayMove(const char* move, float speed, bool loop, bool force);

public:
    char actorPrefixA[0x20] = {};      // +0x1C
    char actorPrefixB[0x20] = {};      // +0x3C
    BvpBattle* battle = nullptr;       // +0x5C
    WorldObject* actor = nullptr;      // +0x60
    WorldObject* partnerActor = nullptr; // +0x64
    WorldObject* victim = nullptr;     // +0x68
    BvpFighter* opponent = nullptr;    // +0x6C
    uint32_t currentClip = 0;          // +0x70
    int32_t hitReact = 3;              // +0x74 index into the hit react clips
    float progress = 0.0f;             // +0x78 clip progress (0..1) of the current action
    float prevProgress = 0.0f;         // +0x7C the same one update earlier
    float reactTime = 0.0f;            // +0x80
    float reach = 0.0f;                // +0x84
    float stick[4] = {};               // +0x88 left X/Y, right X/Y
    bool field_98 = false;             // +0x98
    bool field_99 = false;             // +0x99
    bool dodgePressed = false;         // +0x9A
    bool field_9B = false;             // +0x9B
    bool superPressed = false;         // +0x9C
    bool field_9D = false;             // +0x9D
    bool field_9E = false;             // +0x9E
    bool heavyHit = false;             // +0x9F
    bool field_A0 = false;             // +0xA0 NOTE: cleared with heavyHit by the opponent's attacks; set before its super move
    bool field_A1 = true;              // +0xA1
    bool healthCapped = false;         // +0xA2
    bool nonLethal = false;            // +0xA3
    bool clipDone = false;             // +0xA4
    float power = 0.0f;                // +0xA8 Penelope: idle time before she attacks
    float stateTimer = 0.0f;           // +0xAC
    float voTimer = 0.0f;              // +0xB0 Penelope: time since her last taunt
    bool hockeyPending = false;        // +0xB4 Penelope: hit at capped health, the hockey fight follows her dodge
    bool dodged = false;               // +0xB5
};

class BvpBentley : public BvpFighter {
public:
    using BvpFighter::BvpFighter;
    ~BvpBentley() override;

    // Bentley's states (layer 0). NOTE: names from what the states do.
    enum State : int {
        kState_None = 0, kState_Idle = 1, kState_Walk = 2, kState_Dodge = 3,
        kState_Attack1 = 4, kState_Attack2 = 5, kState_Attack3 = 6, kState_SuperAttack = 7,
        kState_HitReact = 8, kState_HockeyShot = 9, kState_HockeySuccess = 10, kState_HockeyFailure = 11,
    };
    // Slot 9 (0x003AD270).
    bool OnMessage(const Message& message) override;
    // Slot 10.
    void Start() override;
    // Slot 11: returns false while invulnerable (in state 7, or late in a
    // dodge).
    bool TakeHit(float reactTime, bool heavy, int32_t hitReact) override;
    // Slot 12: idle without stick input, walking otherwise.
    void ChooseMove() override;
    // Slot 14: samples the pad.
    void ReadInput() override;

    bool HasSuperMovePower();
    bool HasDodgePower();

    // +0xAC NOTE: set to Mechanic.BvP.BentleyTurnSpeed by the battle's set-up
    // (BvpFighter::stateTimer has the same offset on the console).
    ApproachFloat turnRate;
};

class BvpPenelope : public BvpFighter {
public:
    using BvpFighter::BvpFighter;
    ~BvpPenelope() override;

    // Penelope's states (layer 0). NOTE: names from what the states do.
    enum State : int {
        kState_None = 0, kState_Idle = 1, kState_Chase = 2,
        kState_Attack1 = 3, kState_Attack2 = 4, kState_Attack3 = 5, kState_SuperAttack = 6,
        kState_HitReact = 7, kState_Dodge = 8, kState_HockeyShot = 9, kState_HockeySuccess = 10,
        kState_HockeyFailure = 11,
    };
    // Slot 9 (0x003AECB0).
    bool OnMessage(const Message& message) override;

    // Slot 10.
    void Start() override;
    // Slot 11.
    bool TakeHit(float reactTime, bool heavy, int32_t hitReact) override;
    // Slot 12: chases while far from Bentley.
    void ChooseMove() override;
    // Slot 13: dodges after a light hit, or after a health-dependent delay.
    void UpdateExtra() override;
    // Slot 14.
    void ReadInput() override;
};

} // namespace gameplay
} // namespace sly

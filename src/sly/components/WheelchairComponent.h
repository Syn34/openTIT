// openTIT - <Wheelchair> component (type 0x24, vtable 0x00B1CFD8, 0x190
// bytes): Bentley's wheelchair - its two robotic arms, the remote gadget it
// launches (one of six remote entity definitions) and the abilities it
// blocks while it is busy.
//
#pragma once

#include "sly/components/ComponentDescs.h"
#include "sly/entity/Entity.h"
#include "sly/components/Components.h"

#include "ape/memory/ApeTArray.h"

#include <cstdint>

namespace ape { class ApeAnimScriptInstance; namespace world { class ApeObj; } }

namespace sly {
namespace entity { class EntityDef; }
namespace objects { struct PhysicsBody; }
namespace components {

class AnimComponent;

class WheelchairComponent : public entity::EntityComponent {
public:
    static constexpr int kArmCount = 2;
    static constexpr int kRemoteTypeCount = 6;
    static constexpr uint32_t kNoRemote = 6;

    // One robotic arm (record at +0x60, stride 0x70).
    struct Arm {
        float target[3] = {};             // +0x00 point the arm tip reaches for, in targetSpace
        uint32_t field_0C = 0;
        ape::world::ApeObj* targetSpace = nullptr;   // +0x10 object the target is relative to (null: chair model space)
        int16_t targetBone = -1;          // +0x14 bone of targetSpace's skeleton (-1: the object itself)
        uint8_t boneCount = 0;            // +0x16 bones of the IK chain found
        uint8_t slaveCount = 0;           // +0x17 follower bone pairs in followers[]
        int16_t rootBone = -1;            // +0x18
        int8_t users = 0;                 // +0x1A how many uses hold the arm
        uint8_t state = 0;                // +0x1B NOTE: 2 is tested by IsArmInState2
        int16_t bones[16] = {};           // +0x1C IK chain (root to tip)
        // +0x3C bones that keep their pose relative to another bone while
        // the chain moves.
        struct Follower {
            int16_t bone = -1;
            int16_t leader = -1;
        } followers[8];
        float weight = 0.0f;              // +0x5C how far the tip is pulled to the target (0: off)
        float targetWeight = 0.0f;        // +0x60 weight the update eases towards
        uint8_t field_64[0x0C] = {};
    };

    // Finds the wheel hubs (and their rim segment bones), the chair bone,
    // each arm's IK chain, root and follower bones (missing bones are
    // reported), builds the keyframed shield sphere body (not in the world
    // yet), starts the shield effect script, picks remote type 0 and parents
    // one spinner geometry per wheel to the hub's parent bone (0x00254CA0).
    explicit WheelchairComponent(const WheelchairComponentDesc* desc);

    // Slot 4: drops the remote gadget and the launched entities, the arms
    // go idle and no remote type is chosen.
    void ResetState() override;

    // Lets go of the arms and the remote gadget (and, with `releaseLaunched`,
    // of every launched entity); blocked abilities are given back (0x002549F8).
    void ResetArms(bool releaseLaunched);
    // Chooses the remote gadget type (0-5; others: none) and looks up its
    // entity definition (0x00254040).
    void SetRemoteType(uint32_t type);
    // Mode (bits 15-22 of the flags): modes 1-3 occupy the second arm
    // (0x00254168).
    void SetMode(uint32_t mode);
    // One more / one less use of an arm.
    // @func 0x002540E0 WheelchairComponent::AddArmUser
    void AddArmUser(int arm) { ++arms[arm].users; }
    // @func 0x00254140 WheelchairComponent::RemoveArmUser
    void RemoveArmUser(int arm) { --arms[arm].users; }
    // Sets an arm's target weight, and its weight too with `both` (0x00254108).
    void SetArmValue(int arm, float value, bool both);
    // Arm state byte +0x1B is 2. NOTE: meaning of the state unknown.
    // @func 0x002BCA64 WheelchairComponent::IsArmInState2
    bool IsArmInState2(int arm) const { return arms[arm].state == 2; }
    // Sets an arm's target position and the space it is given in
    // (0x002BCA90).
    void SetArmTarget(int arm, const ape::Vec3& target, ape::world::ApeObj* space, int16_t bone);
    // A bomb pocketed with the remote: counts it in the owner's profile (up
    // to 255) and awards the trophy at
    // EntityComp.Wheelchair.Remote.BombPocket.AwardNumBombs (0x002BCADC).
    void CountPocketedBomb() const;

    // Slot 6: the arm animations (deploy, out, retract) and weights, the
    // remote type from the owner's abilities, the remote gadget's modes
    // (launch, aim or drive, throw, recall), the abilities blocked while
    // the chair is busy, the remotes' detonation, the shield (bought with
    // the power meter) and the debug text (0x002BCD90).
    void Update(float dt) override;

    // Remote modes (bits 15-22 of the flags).
    enum RemoteMode : uint32_t {
        kMode_Idle    = 0,   // nothing out: watches the buttons
        kMode_Spawn   = 1,   // spawn the remote at the arm once the arm is out
        kMode_Hold    = 2,   // the arm holds the remote (aiming, or the owner drives it)
        kMode_Throw   = 3,   // throw (or drop) the remote
        kMode_Cancel  = 4,   // drop the remote in the arm, arm back to idle
    };
    // Arm animation states (Arm::state).
    enum ArmState : uint8_t {
        kArm_Stowed     = 0,
        kArm_Deploying  = 1,
        kArm_Out        = 2,
        kArm_Retracting = 3,
    };

    uint32_t Mode() const { return (flags >> 15) & 0xFF; }
    // Step of the current mode (bits 7-14).
    uint32_t Phase() const { return (flags >> 7) & 0xFF; }
    void SetPhase(uint32_t phase) { flags = (flags & ~(0xFFu << 7)) | ((phase & 0xFF) << 7); }
    uint32_t RemoteType() const { return (flags >> 23) & 0xFF; }

    // Flags (+0x180).
    enum Flags : uint32_t {
        kFlag_AbilitiesBlocked = 0x1,   // the chair blocked some of the owner's abilities
        kFlag_ResetWheels      = 0x2,   // wheel hubs restart from identity turned by the camber
        kFlag_WheelsActive     = 0x4,   // UpdatePose rolls the wheels
        kFlag_TriggerHeld      = 0x08,  // the detonate button is held (triggerTime runs)
        kFlag_ThrowPressed     = 0x10,  // while driving: the throw button went down
        kFlag_Quick            = 0x20,  // the remote was picked up / recalled: no throw animation or velocity
        kFlag_Driven           = 0x40,  // launched without the throw button held: the owner drives the remote
        kFlag_UseMask          = 0x78,  // bits 3-6
        kFlag_AltWheels        = 0x80000000u,   // second entry of the Wheel.Radius/Camber tuning pairs
    };

    // A bone of the chair with an optional geometry and effect attached
    // (record at +0x18, stride 0x24, one per arm).
    struct Attachment {
        // NOTE: these records are the wheels (bone = hub, parts = rim
        // segments); the names of the first fields follow their use in UpdatePose.
        float rollAngle = 0.0f;                   // +0x00 radians about the hub's x axis
        float spinSpeed = 0.0f;                   // +0x04 radians per second (times the radius: ground speed)
        float height = 0.0f;                      // +0x08 hub offset along world up
        float spinnerAngle = 0.0f;                // +0x0C radians the spinner geometry has turned
        float spinnerSpeed = 0.0f;                // +0x10 spinner speed, easing towards spinSpeed
        ape::world::ApeObj* geometry = nullptr;   // +0x14 geometry instance parented to the bone
        int16_t bone = -1;                        // +0x18
        int16_t firstPart = -1;                   // +0x1A NOTE: range of skeleton parts under the bone
        int16_t lastPart = -1;                    // +0x1C
        uint32_t fxHandle = 0;                    // +0x20 ground trail effect of the wheel (FxManager handle)
    };

    // Slot 7: works out the wheel speeds (from the body's forward and turn
    // speeds plus the chair bone's animated motion), the body roll, whether
    // the wheels reset, turns the spinner geometries and keeps one ground
    // trail per wheel while the chair grinds on a trail surface; queues
    // the pose callback when the wheels or an arm need posing (0x002BED28).
    void PostUpdate(float dt) override;

    // Slot 1: lets go of everything the chair holds (0x002BC728).
    ~WheelchairComponent() override;

    // Pose callback the chair queues on the world (list 0); the frame time
    // arrives with the call and is handed on (0x002C0D94).
    static void PoseCallback(void* unused, WheelchairComponent* component, float dt);
    // Poses the chair's skeleton after animation: with flag 0x4 the wheels
    // roll (rim segments squashed near the ground at speed), then each arm
    // with a chain and a weight is pulled towards its target by a
    // spring-and-angle chain solver run at Arm.SolverFPS, follower bones
    // keep their pose relative to their leaders, and the skeleton and the
    // owner's children are updated (0x002BF770).
    void UpdatePose(float dt);

    Attachment attachments[kArmCount];            // +0x18
    Arm arms[kArmCount];                          // +0x60
    objects::PhysicsBody* body = nullptr;         // +0x140 the chair's rigid body
    ape::ApeAnimScriptInstance* script = nullptr; // +0x144 the chair's animation script
    ape::ApeTArray<entity::Entity*> launched{4};  // +0x148 entities the chair launched
    uint8_t field_15C[0x04] = {};
    ape::Vec3 throwVelocity{};                    // +0x160 velocity the remote is thrown with
    entity::EntityDef* remoteDef = nullptr;       // +0x170 definition of the chosen remote gadget
    entity::Entity* remote = nullptr;             // +0x174 the remote gadget out now
    float triggerTime = 0.0f;                     // +0x178 how long the detonate button has been held
    float chairBoneZ = 0.0f;                      // +0x17C chair bone's model z at the last post-update
    uint32_t flags = kNoRemote << 23;             // +0x180
    uint16_t field_184 = 0;                       // +0x184 bit 15: the shield is up (kShieldUp)
    static constexpr uint16_t kShieldUp = 0x8000;
    int16_t chairBone = -1;                       // +0x186

private:
    // Parts of Update (inline on the console). RunRemoteMode runs one step
    // of the remote mode and returns true when the (new) mode should run
    // again this frame; `busy` collects whether the chair blocks abilities.
    bool RunRemoteMode(const ControlComponent::Input& input, AnimComponent* anim, bool& busy);
    void SpawnRemote();
    bool HoldDriven(const ControlComponent::Input& input, AnimComponent* anim, bool& busy);
    bool HoldAimed(const ControlComponent::Input& input, AnimComponent* anim, bool& busy);
    void ReachForTarget();
    void ReleaseRemote();
    void UpdateShield(float dt);
    void UpdateDetonation(const ControlComponent::Input& input, float dt);
};

} // namespace components
} // namespace sly

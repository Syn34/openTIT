// openTIT - Spline follower controller (<AeSpline>, component type 0x22,
// vtable 0x00B1C4C8, 0x110 bytes): a control component that carries its
// owner along a level spline. Level scripts attach and detach the spline
// and set its speed and facing (SplineFollow* commands); the motion runs in
// Update and a world callback (list 0).
#pragma once

#include "sly/components/Components.h"

namespace ape::world { class ApeSplineInstance; class ApeObj; }
namespace sly::entity { class AlterEgoEntity; }

namespace sly {
namespace components {

// Settings a follower is configured from by its creator (the alter ego
// set-up, 0x003EBB20). NOTE: only the fields read by Configure are known;
// the owner of the block is not identified.
struct SplineFollowerSettings {
    uint8_t pad_00[0x14];
    uint32_t spline;             // +0x14 level spline name
    uint8_t flag31;              // +0x18 -> follower flag 31
    uint8_t pad_19;
    uint8_t flag27;              // +0x1A -> follower flag 27
    uint8_t screenAnchored;      // +0x1B bit 0 -> flags 30 and 28, remember the start on screen
    uint8_t flag23;              // +0x1C -> follower flag 23
    uint8_t pad_1D;
    uint8_t playScriptA4;        // +0x1E play `scriptA4` on an alter ego owner
    uint8_t playScriptA0;        // +0x1F play `scriptA0` on an alter ego owner
    uint8_t pad_20[8];
    float speedMin, speedMax;    // +0x28 random speed
    float spinRateMin, spinRateMax; // +0x30 random spin rate
    float value64Min, value64Max;   // +0x38 random value of word +0x64
    float chaseRange;            // +0x40
    float chaseSpeed;            // +0x44
    uint32_t splineOnAlignX;     // +0x48
    uint32_t splineOnAlignY;     // +0x4C
    uint32_t startInstance;      // +0x50 instance the owner starts at
    uint32_t scriptA4;           // +0x54
    uint32_t scriptA0;           // +0x58
};

// The control base the spline follower derives from (vtable 0x00B1C478):
// a controller with nothing to bind or update whose slot 17 answers false.
// NOTE: the console class name is unknown; only the spline follower is
// built on it.
class SplineControlBase : public ControlComponent {
public:
    explicit SplineControlBase(const entity::ComponentDesc* desc) : ControlComponent(desc) {}
    // @func 0x00763CCC SplineControlBase::~SplineControlBase
    // @func 0x00763DC8 SplineControlBase::~SplineControlBase (deleting)
    ~SplineControlBase() override = default;
    // @func 0x00763EE8 SplineControlBase::OnOwnerSpawned
    void OnOwnerSpawned(entity::Entity* owner) override { (void)owner; }
    // @func 0x00763EEC SplineControlBase::Update
    void Update(float dt) override { (void)dt; }
    // Slot 17 (+0x44).
    // @func 0x00763EF0 SplineControlBase::Flag24
    virtual bool Flag24() const { return false; }
};

class SplineFollowerComponent : public SplineControlBase {
public:
    // Flag word +0x94 (the top 13 bits are cleared by the constructor).
    enum Flags : uint32_t {
        kFlag_MirrorX        = 1u << 19,   // positions mirrored about the spline start in x (with kFlag_29)
        kFlag_MirrorY        = 1u << 20,   // ... and in y
        kFlag_DoTarget       = 1u << 21,   // face the axis/part target ("DoTarget")
        kFlag_Reverse        = 1u << 22,   // ping-pong: on the way back (cleared by Configure)
        kFlag_PingPong       = 1u << 23,   // runs back and forth instead of stopping at the end
        kFlag_Finished       = 1u << 24,   // reached the end of a one-way run (slot 17)
        kFlag_TookSplineX    = 1u << 25,   // switched to the "aligned in x" spline (set with 26)
        kFlag_TookSplineY    = 1u << 26,   // switched to the "aligned in y" spline (set with 25)
        kFlag_27             = 1u << 27,   // NOTE: from the settings, not read by the motion
        kFlag_Ease           = 1u << 28,   // ease in/out along the spline (set with 30)
        kFlag_29             = 1u << 29,   // NOTE: enables the mirroring, the end flag on the
                                           // entity and the attractor (set on the pattern boss's ghosts)
        kFlag_ScreenAnchored = 1u << 30,   // the spline start stays at its screen position
        kFlag_AlignToTangent = 1u << 31,   // the owner turns along the spline
    };

    explicit SplineFollowerComponent(const entity::ComponentDesc* desc);
    ~SplineFollowerComponent() override;
    // Slot 5: nothing to bind.
    void OnOwnerSpawned(entity::Entity* owner) override;
    // Slot 6 (0x00280AD0): moves the owner along the spline and turns it
    // towards the nearest player; queues the world callback that turns the
    // facing part.
    void Update(float dt) override;
    // Slot 17 (+0x44): a one-way run has reached the end of the spline.
    bool Flag24() const override;

    // Takes the settings: random speed and values from their ranges, the
    // spline, the flags, the owner moved to its start instance, and the
    // alter ego scripts (0x00282090).
    void Configure(const SplineFollowerSettings& settings);
    // Attaches the level spline named `splineName` (0 detaches): the owner
    // keeps its offset from the spline's start (0x00282408).
    void SetSpline(uint32_t splineName);
    // Speed along the spline in world units per second (+0x54).
    void SetSpeed(float value) { speed = value; }
    // What the owner faces while following (axis and part hashes).
    void SetAxis(uint32_t newAxis, uint32_t newPart, bool doTarget);
    // Chasing the nearest player: the speed and the range it starts at
    // (the scripts pass 100, the "already chasing" range).
    void SetFreeMotion(float value, float rate);

    // World callback (0x00283618) and its work (0x00282638): turns the
    // facing part (or the head bones of the special character) after the
    // world moved the owner.
    static void WorldCallback(void* unused, SplineFollowerComponent* follower);
    void PlaceOwner(float dt);
    // Line of sight filter (0x002824E8): entities of these types do not
    // block the view of the player.
    static bool SightPassesThrough(entity::Entity* entity);

    ape::world::ApeSplineInstance* spline = nullptr;   // 0x50
    float speed = 0.0f;              // 0x54
    float spinRate = 0.0f;           // 0x58 turns per second about z, drawn from the settings' range
    float spin = 0.0f;               // 0x5C current turn (0..1)
    ape::Vec3 offset{};              // 0x60 owner position minus the spline position
    ape::Vec3 startOnScreen{};       // 0x70 screen position of the spline start (screen anchored)
    float chaseRange = 0.0f;         // 0x80 0: no chasing; kChaseEngaged once started
    float chaseSpeed = 0.0f;         // 0x84
    float param = 0.0f;              // 0x88 position along the spline (0..1)
    float facingWeight = 0.0f;       // 0x8C blend towards the target (0..1)
    uint32_t segment = 0;            // 0x90 spline segment holding `param`
    uint32_t flags = 0;              // 0x94 Flags
    uint32_t axis = 0;               // 0x98 axis id that faces the target
    uint32_t part = 0;               // 0x9C definition anim hash of the part that turns
    uint32_t splineOnAlignY = 0;     // 0xA0 spline taken when the player lines up vertically on screen
    uint32_t splineOnAlignX = 0;     // 0xA4 ... horizontally
    ape::Vec3 aimDirection{};        // 0xC0 owner to target, kept for the world callback
    ape::Vec4 startRotation{};       // 0xD0 rotation of the start instance (quaternion)
    ape::Vec3 vecE0{};               // 0xE0
    entity::Entity* attractor = nullptr;   // 0xF0 pulls the special character near the end (kFlag_29)
    ape::Vec3 attractVelocity{};     // 0x100

private:
    // Chase range once the chase has started.
    static constexpr float kChaseEngaged = 100.0f;

    // Finds the segment, moves `param` by the speed and handles the ends;
    // returns the new parameter.
    float StepParam(float dt, entity::AlterEgoEntity* alterEgo);
    // Turns `spin` on by the spin rate.
    void AdvanceSpin(float dt);
    // Pulls the position towards the attractor near the end of the spline.
    void Attract(ape::Vec3& position, float t, float dt);
    // The spline the player lined up with replaces the current one.
    void SwitchSpline(uint32_t splineName, const ape::Vec3& position);
    // Spline switches, chasing and the turn towards the player.
    void FaceTarget(entity::Entity* target, const ape::Vec3& position, ape::Vec4& rotation, float dt);
    // Part of the owner's object that turns towards the target instead of
    // the whole owner (null when there is none or it has no parent).
    ape::world::ApeObj* FacingPart() const;
    // The head bones of the special character look at the nearest player.
    void LookAtNearestPlayer();
    // Player character closest to the owner (player 0 or 1).
    entity::Entity* NearestPlayer() const;
};

} // namespace components
} // namespace sly

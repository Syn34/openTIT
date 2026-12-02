// openTIT - Spline follower controller (<AeSpline>, component type 0x22,
// vtable 0x00B1C4C8, 0x110 bytes): a control component that carries its
// owner along a level spline. Level scripts attach and detach the spline
// and set its speed and facing (SplineFollow* commands); the motion runs in
// Update and a world callback (list 0).
#pragma once

#include "sly/components/Components.h"

namespace ape::world { class ApeSplineInstance; }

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
    float value58Min, value58Max;   // +0x30 random value58
    float value64Min, value64Max;   // +0x38 random value of word +0x64
    float freeRate;              // +0x40
    float freeValue;             // +0x44
    uint32_t valueA4;            // +0x48
    uint32_t valueA0;            // +0x4C
    uint32_t startInstance;      // +0x50 instance the owner starts at
    uint32_t scriptA4;           // +0x54
    uint32_t scriptA0;           // +0x58
};

class SplineFollowerComponent : public ControlComponent {
public:
    // Flag word +0x94 (the top 13 bits are cleared by the constructor).
    enum Flags : uint32_t {
        kFlag_DoTarget = 1u << 21,   // face the axis/part target ("DoTarget")
        kFlag_22       = 1u << 22,   // cleared by Configure
        kFlag_23       = 1u << 23,
        kFlag_27       = 1u << 27,
        kFlag_28       = 1u << 28,   // screen anchored (set with 30)
        kFlag_30       = 1u << 30,   // screen anchored
        kFlag_31       = 1u << 31,
        kFlag_24       = 1u << 24,   // reported by slot 17. NOTE: meaning unknown
    };

    explicit SplineFollowerComponent(const entity::ComponentDesc* desc);
    ~SplineFollowerComponent() override;
    // Slot 5: nothing to bind.
    void OnOwnerSpawned(entity::Entity* owner) override;
    // Slot 6 (0x00280AD0): moves the owner along the spline. TODO: not
    // ported (the follower does not move yet).
    void Update(float dt) override;
    // Slot 17 (+0x44): flag 24. NOTE: name unknown.
    virtual bool Flag24() const;

    // Takes the settings: random speed and values from their ranges, the
    // spline, the flags, the owner moved to its start instance, and the
    // alter ego scripts (0x00282090).
    void Configure(const SplineFollowerSettings& settings);
    // Attaches the level spline named `splineName` (0 detaches): the owner
    // keeps its offset from the spline's start (0x00282408).
    void SetSpline(uint32_t splineName);
    // Speed along the spline (+0x54).
    void SetSpeed(float value) { speed = value; }
    // What the owner faces while following (axis and part hashes).
    void SetAxis(uint32_t newAxis, uint32_t newPart, bool doTarget);
    // Motion once detached: a value and the rate it moves at.
    void SetFreeMotion(float value, float rate);

    // World callback (0x00283618) and its work (0x00282638, TODO).
    static void WorldCallback(void* unused, SplineFollowerComponent* follower);
    void PlaceOwner();

    ape::world::ApeSplineInstance* spline = nullptr;   // 0x50
    float speed = 0.0f;              // 0x54
    float value58 = 0.0f;            // 0x58 drawn from the settings' range
    uint32_t field_5C = 0;           // 0x5C
    ape::Vec3 offset{};              // 0x60 owner position minus the spline start
    ape::Vec3 startOnScreen{};       // 0x70 screen position of the spline start (screen anchored)
    float freeRate = 0.0f;           // 0x80 after detaching
    float freeValue = 0.0f;          // 0x84 after detaching
    float param = 0.0f;              // 0x88 position along the spline
    uint32_t field_8C = 0;           // 0x8C
    uint32_t field_90 = 0;           // 0x90
    uint32_t flags = 0;              // 0x94 Flags
    uint32_t axis = 0;               // 0x98
    uint32_t part = 0;               // 0x9C
    uint32_t valueA0 = 0;            // 0xA0 from the settings
    uint32_t valueA4 = 0;            // 0xA4 from the settings
    uint32_t field_C0[3] = {};       // 0xC0
    ape::Vec4 startRotation{};       // 0xD0 rotation of the start instance (quaternion)
    ape::Vec3 vecE0{};               // 0xE0
    uint32_t field_F0 = 0;           // 0xF0
    ape::Vec3 vec100{};              // 0x100
};

} // namespace components
} // namespace sly

// openTIT - "WheeledVehicle" (0x00229CC4-0x0023E0F0): the vehicle kind built
// on the physics engine's raycast vehicle kit (a chassis body cloned from the
// definition's template, a vehicle instance with wheels, suspension, engine
// and transmission components, extra parts held by constraints), driven by a
// pad or script controller, with engine/impact sounds and contact effects.
//
// Console classes: definition vtable 0x00B1B710 (0x650 bytes, parser
// 0x0022F630 / 0x0022DFD8, constructor 0x0022D44C), entity vtable 0x00B1B740
// (0x450 bytes) with the contact listener (+0x184, vtable 0x00B1B8F4) and
// entity listener (+0x188, vtable 0x00B1B91C) interfaces.
//
// Ported: destruction and release, the body interface (slots 34-36, 71,
// 94-99), the reactions to destruction and hits, contact bookkeeping and the
// controller hand-over. TODO: the definition (parser, constructor, slot 3),
// the constructor 0x00233728 (vehicle set-up 0x002331C0, wheels/parts
// 0x0023099C-0x00232F00), Update 0x00238F78, PostUpdate 0x0023C168, the
// transform reset 0x002300D0 and the vehicle components (0x0023D800..).
#pragma once

#include "ape/math/ApeMath.h"
#include "ape/memory/ApeTArray.h"
#include "sly/objects/Vehicle.h"

#include <cstdint>
#include <vector>

namespace ape { class ApeAnimScriptInstance; class ApeRefCounted; }
namespace sly { namespace hud { class HudObject; } namespace audio { struct SoundName; } }

namespace sly {
namespace objects {

struct PhysicsBody;
struct RaycastVehicle;

// Definition (vtable 0x00B1B710). Only the fields the ported entity code
// reads are modelled, with their offsets.
class WheeledVehicleDef;
// A wheeled vehicle definition named in another one (name hash, resolved on
// first use).
struct WheeledVehicleDefLink {
    uint32_t name = 0;
    WheeledVehicleDef* def = nullptr;
};
// Resolves `link` and, through each definition found, the link it holds in
// turn, until one is resolved already or names nothing. A name that is not a
// wheeled vehicle definition stays unresolved (the console warns)
// (0x0022D3B4).
void ResolveWheeledVehicleDefLinks(WheeledVehicleDefLink* link);

class WheeledVehicleDef : public VehicleDef {
public:
    // Type bit of the wheeled vehicle definitions (EntityDef::registryFlags).
    static constexpr uint32_t kTypeBit = 0x800;

    PhysicsBody* bodyTemplate = nullptr;   // 0x3D4 chassis template (cloned per vehicle)
    float impactSoundSpeed = 0.0f;         // 0x328 separating speed of a hit that plays the impact sound
    float impactSoundInterval = 0.0f;      // 0x32C time between impact sounds
    ape::Vec3 aimOffset{};                 // 0x400 aim point above the position (world axes)
    ape::Vec3 hitImpulse{};                // 0x410 impulse per unit of mass on a hit (vehicle axes)
    bool limitContacts = false;            // 0x420 drop contacts while driving fast
    bool field_550 = false;                // 0x550 NOTE: read by the constructor only
    float contactEffectInterval = 0.0f;    // 0x614
    float contactEffectSpeed = 0.0f;       // 0x618
    float contactDropInterval = 0.0f;      // 0x63C
    float contactDropSpeedSq = -1.0f;      // 0x640 negative: never
    bool contactDropAlways = false;        // 0x644 also while the wheels touch the ground
    // 0x5F8 another wheeled vehicle definition this one names. NOTE: its
    // attribute and role are not identified.
    WheeledVehicleDefLink linkedDef;
};

class WheeledVehicle : public VehicleEntity, public entity::EntityInterface17C, public entity::EntityInterface180 {
public:
    ~WheeledVehicle() override;

    bool Release(bool kill) override;                     // slot 10
    void ResetState() override;                           // slot 11
    void SetTransform(const ape::Matrix34& m) override;   // slot 21
    void SetVelocity(const ape::Vec3& velocity) override; // slot 34
    ape::Vec3 GetVelocity() override;                     // slot 35
    // Slot 36: the chassis body (see HoverVehicle::GetRenderObject).
    ape::world::ApeObj* GetRenderObject() override;
    // Slot 71: the aim point, the definition's offset above the position.
    ape::Vec3 GetAimPoint() override;
    ape::Vec3 GetUpVector() override;                     // slot 72
    ape::Vec3 GetCenterOfMass() override;                 // slot 94
    ape::Vec3 GetAngularVelocity() override;              // slot 95
    void SetAngularVelocity(const ape::Vec3& velocity) override;   // slot 96
    void ApplyPointImpulse(const ape::Vec3& impulse, const ape::Vec3& point) override;   // slot 97
    float GetMass() override;                             // slot 98
    void SetEnabled(bool on) override;                    // slot 99
    void OnDestroyed() override;                          // slot 100
    void OnHitReaction() override;                        // slot 101
    // Slot 102 and contact listener slot 5: a contact point of the chassis.
    virtual void OnContact(const void* event);
    // Slots 103/104: nothing.
    // @func 0x0075D748 WheeledVehicle::Slot103
    virtual void Slot103() {}
    // @func 0x0075D74C WheeledVehicle::Slot104
    virtual void Slot104() {}
    // Slot 105 and contact listener slot 6: a contact point went away.
    virtual void OnContactRemoved(const void* event);
    // Slot 106 and entity listener slot 6: stops listening to a body's
    // contacts.
    virtual void StopContactListening(PhysicsBody* body);

    void Interface17CSlot5(const void* event) override { OnContact(event); }
    void Interface17CSlot6(const void* event) override { OnContactRemoved(event); }
    // @func 0x0075D750 WheeledVehicle::Slot104 (contact listener thunk)
    void Interface17CSlot7() override { Slot104(); }
    void Interface180Slot6(void* body) override { StopContactListening(static_cast<PhysicsBody*>(body)); }

    // Who drives the vehicle: a script through the external controller or
    // the player's pad again.
    // @func 0x00230990 WheeledVehicle::GiveControlToScript
    void GiveControlToScript() { controller = extController; }
    // @func 0x0023DF6C WheeledVehicle::GiveControlToPlayer
    void GiveControlToPlayer() { controller = padController; }

    // The chassis body of the vehicle instance (null without one).
    PhysicsBody* Chassis() const;
    // Picks the state of the vehicle's own script from whether a wheel
    // touches the ground and field_3CC / field_3D4; leaving some states
    // passes through their exit state first (0x002360A8).
    void UpdateScriptState();
    // The same for the rider's script (+0x300), which takes state
    // 0x7D22E5CD while contactDropTimer is zero (0x00235DC0).
    void UpdateRiderScriptState();
    // Called by the update (0x00238F78) and empty in the shipped game.
    // NOTE: name guessed (a stripped debug display, by the look of it).
    // @func 0x00236310 WheeledVehicle::DebugDisplay
    void DebugDisplay() const {}
    // No wheel touches anything (false without a vehicle) (0x00235D48).
    bool IsAirborne() const;

    // One attached part (+0x2A4, 0x80 bytes): a body held to the chassis by a
    // constraint, with five lists of owned effect records (0x14 bytes, the
    // object at +0x08) and an owned buffer.
    struct PartEffect {
        uint32_t field_00 = 0;
        uint32_t field_04 = 0;
        ape::ApeRefCounted* object = nullptr;   // +0x08
        uint32_t field_0C = 0;
        uint32_t field_10 = 0;
    };
    struct Part {
        std::vector<PartEffect> effects[5];         // +0x00, +0x14, +0x28, +0x3C, +0x50 (arrays)
        ape::ApeRefCounted* field_64 = nullptr;     // +0x64 owned
        void* constraint = nullptr;                 // +0x68 holds the body to the chassis
        PhysicsBody* body = nullptr;                // +0x6C
        uint32_t field_70[2] = {};
        void* buffer = nullptr;                     // +0x78 owned (ape::MemFree)
        uint32_t field_7C = 0;
    };

    const WheeledVehicleDef* wheeledDef = nullptr;  // 0x18C
    ape::Vec3 upVector{};                           // 0x190 (slot 72) NOTE: written by the update
    ape::Vec3 velocity{};                           // 0x200 linear velocity at the last update
    ape::Vec3 angularVelocity{};                    // 0x210
    uint32_t field_260 = 0;                         // 0x260
    RaycastVehicle* vehicle = nullptr;              // 0x264
    uint32_t collisionGroup = 0;                    // 0x268 from the spawn description (+0xC8)
    void* field_26C = nullptr;                      // 0x26C physics object (reference) of the vehicle
    void* field_270 = nullptr;                      // 0x270 physics object (reference) of the vehicle
    int32_t contactCount = 0;                       // 0x274 contact points touching the chassis
    ape::Vec3 contactNormalSum{};                   // 0x280 sum of their normals
    PhysicsBody* extraBody = nullptr;               // 0x2A0
    std::vector<Part> parts;                        // 0x2A4 (array of 0x80-byte records)
    ape::ApeTArray<ape::ApeRefCounted*> ownedObjects{4};   // 0x2B8
    ape::ApeTArray<PartEffect> effects{0x14};       // 0x2CC
    entity::Entity* rider = nullptr;                // 0x2E0 NOTE: released (not killed) with the vehicle
    uint32_t field_2E4 = 0;                         // 0x2E4
    uint32_t field_2E8 = 0;                         // 0x2E8
    ape::ApeAnimScriptInstance* script2EC = nullptr;   // 0x2EC
    uint32_t field_2F0 = 0;                         // 0x2F0
    uint32_t field_2F4 = 0;                         // 0x2F4
    ape::ApeAnimScriptInstance* script300 = nullptr;   // 0x300 the rider's script
    uint32_t riderScriptState = 0;                  // 0x304 its state
    ape::ApeAnimScriptInstance* script308 = nullptr;   // 0x308
    hud::HudObject* hudElement = nullptr;           // 0x310
    uint32_t voices[3] = {};                        // 0x360 engine/skid/horn voices (NOTE: roles assumed)
    uint32_t field_36C = 0;                         // 0x36C
    uint32_t field_370 = 0;                         // 0x370
    float impactSoundTimer = 0.0f;                  // 0x374
    uint32_t field_378 = 0;                         // 0x378
    bool field_37C = false;                         // 0x37C
    audio::SoundName* engineSound = nullptr;        // 0x380 played on reset
    audio::SoundName* sounds384[4] = {};            // 0x384
    audio::SoundName* sound394 = nullptr;           // 0x394
    audio::SoundName* impactSound = nullptr;        // 0x398
    audio::SoundName* sounds39C[2] = {};            // 0x39C
    float throttle = 0.0f;                          // 0x3A4 NOTE: cleared with the driver input
    float steering = 0.0f;                          // 0x3A8
    entity::EntityComponent* skin = nullptr;        // 0x3B4 the gun
    entity::EntityComponent* controller = nullptr;  // 0x3B8 the one driving the vehicle
    entity::EntityComponent* padController = nullptr;   // 0x3BC "TmpControl"
    entity::EntityComponent* extController = nullptr;   // 0x3C0 "TmpExtControl"
    uint32_t field_3C4 = 0;                         // 0x3C4
    // 0x3CC / 0x3D4: non-zero values pick the script states of
    // UpdateScriptState. NOTE: their writers (the update) are not ported.
    float field_3CC = 0.0f;
    float field_3D4 = 0.0f;
    float contactEffectTimer = 0.0f;                // 0x3E4
    float field_3E8 = -1.0f;                        // 0x3E8
    float contactDropTimer = 0.0f;                  // 0x3EC
    uint32_t scriptState = 0;                       // 0x3F4 state of the entity's own script
    ape::Vec3 contactEffectPoint{};                 // 0x410
    ape::Vec3 contactEffectNormal{};                // 0x420
    uint32_t wheeledFlags = 0x10000000;             // 0x440 WheeledFlags

    enum WheeledFlags : uint32_t {
        kWheeled_ContactEffect = 0x20000000,   // bit 29: play the contact effect at contactEffectPoint
    };

protected:
    // TODO(0x00233728 WheeledVehicle::WheeledVehicle): the chassis clone, the
    // vehicle instance, its wheels and parts, sounds and controllers. Only
    // the members are set up here.
    explicit WheeledVehicle(WheeledVehicleDef* def) : VehicleEntity(def), wheeledDef(def) {}

private:
    // Drops the attached parts and the owned objects (0x002349E0).
    void ReleaseParts();
    // Zero driver input, the gun stops, the throttle and steering go and the
    // body stops (shared by SetEnabled, OnDestroyed and OnHitReaction).
    void StopDriving();
    void StopSounds();
    // Puts the chassis and wheels back at the entity's transform.
    void ResetTransforms();   // TODO(0x002300D0)
};

} // namespace objects
} // namespace sly

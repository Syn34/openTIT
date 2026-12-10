// openTIT - "WheeledVehicle" (0x00229CC4-0x0023E0F0): the vehicle kind built
// on the physics engine's raycast vehicle kit (a chassis body cloned from the
// definition's template, a vehicle instance with wheels, suspension, engine
// and transmission components, extra parts held by constraints), driven by a
// pad or script controller, with engine/impact sounds and contact effects.
//
// Console classes: definition vtable 0x00B1B710 (0x650 bytes, factory
// 0x0022F630, parser 0x0022DFD8, constructor 0x0022D44C), entity vtable 0x00B1B740
// (0x450 bytes) with the contact listener (+0x184, vtable 0x00B1B8F4) and
// entity listener (+0x188, vtable 0x00B1B91C) interfaces.
//
// Ported: destruction and release, the body interface (slots 34-36, 71,
// 94-99), the reactions to destruction and hits, contact bookkeeping and the
// controller hand-over, the definition with its bounds, physics templates
// and Spawn, the vehicle kit set-up (VehicleKit.h, 0x002331C0/0x00232F00 and
// the component helpers), wheels, effects, scripts, controllers and the
// trigger proxy, PostUpdate 0x0023C168 with its pieces and the driver input
// 0x00236348, the constructor 0x00233728. TODO: Update 0x00238F78 (phantom and world-lock work), the wheel
// visuals 0x002371F8, the transform reset 0x002300D0 and the game's kit
// component overrides (0x0023D800, 0x0023DF90, 0x0023E0F0).
#pragma once

#include "ape/math/ApeMath.h"
#include "ape/memory/ApeTArray.h"
#include "sly/game/GameMath.h"
#include "sly/objects/Vehicle.h"
#include "sly/objects/WheeledVehicleParts.h"

#include <cstdint>
#include <deque>
#include <vector>

namespace ape { class ApeAnimScript; class ApeAnimScriptInstance; class ApeAnimScriptState; class ApeRefCounted; }
namespace ape::world { class ApeDef; class ApeObj; struct ApeSkeletonBone; }
namespace sly { namespace hud { class HudObject; } namespace audio { struct SoundName; } }
namespace agl { class AglMaterial; }

namespace sly {
namespace objects {

// Fixed capacity ring of recent floats (the float form of Vec3History;
// storage owned by the caller).
struct FloatHistory {
    float* begin = nullptr;
    float* end = nullptr;      // one past the storage
    float* write = nullptr;    // next slot to fill
    float* oldest = nullptr;
    uint32_t capacity = 0;
    uint32_t count = 0;
};
// Adds a sample (dropping the oldest when full) and returns the average of
// the samples kept (0x00239C50).
float PushAndAverage(FloatHistory& history, float sample);

struct PhysicsBody;
struct RaycastVehicle;
struct VehicleKitData;
struct VehicleSteering;
struct VehicleTransmission;
struct VehicleBrake;
struct VehicleSuspension;
struct VehicleEngine;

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

// The plain settings of a wheeled vehicle definition, the same in the
// description (+0x2AC..+0x608) and the definition (+0x2EC..+0x648); the
// effect lists, the chassis and the transmission are kept apart (they own
// arrays). Each group is one child element of the definition. The defaults
// are those of the description's constructor (0x0075CBEC).
struct WheeledVehicleSettings {
    WheeledVehicleSoundsDesc sounds;           // desc 0x2AC / def 0x2EC <Sounds>
    WheeledVehicleControlsDesc controls;       // 0x328 / 0x368 <Controls>

    // Element 0xC539E29C: the chassis body and the vehicle's hit reactions.
    char chassisColDefName[0x21] = {};         // 0x370 / 0x3B0 "chassisColDefName" (body of the level cloned per vehicle)
    PhysicsBody* bodyTemplate = nullptr;       // 0x394 / 0x3D4 the clone (made on the first spawn)
    ape::Vec3 field_3A0{};                     // 0x3A0 / 0x3E0 attribute 0x9D34EB3B
    uint32_t field_3B0 = 0;                    // 0x3B0 / 0x3F0 attribute 0x60A7CE08 (hash)
    float field_3B4 = 0.0f;                    // 0x3B4 / 0x3F4 attribute 0x88D30792
    ape::Vec3 aimOffset{};                     // 0x3C0 / 0x400 attribute 0xCC0D6864: aim point above the position (world axes)
    ape::Vec3 hitImpulse{};                    // 0x3D0 / 0x410 attribute 0x118A5989: impulse per unit of mass on a hit (vehicle axes)
    bool limitContacts = false;                // 0x3E0 / 0x420 attribute 0x87D992E4: drop contacts while driving fast

    // <driverInput> (the physics engine's analog driver input).
    float slopeChangePointX = 0.8f;            // 0x4A0 / 0x4E0
    float initialSlope = 0.7f;                 // 0x4A4 / 0x4E4
    float deadzone = 0.0f;                     // 0x4A8 / 0x4E8 "Deadzone"
    bool autoReverse = true;                   // 0x4AC / 0x4EC
    // <Steering>.
    float maxSteeringAngle = 0.6109f;          // 0x4B0 / 0x4F0 radians (35 degrees; degrees in the XML)
    float maxSpeedFullSteeringAngle = 31.2f;   // 0x4B4 / 0x4F4 attribute 0x8A11092E (the steering component's; 70 mph in m/s)
    WheeledVehicleEngineDesc engine;           // 0x4B8 / 0x4F8 <Engine>
    // <brake>.
    float wheelsMinTimeToBlock = 1000.0f;      // 0x544 / 0x584
    // <Aerodynamics>.
    float airDensity = 1.3f;                   // 0x550 / 0x590
    float frontalArea = 1.0f;                  // 0x554 / 0x594
    float dragCoefficient = 0.7f;              // 0x558 / 0x598
    float liftCoefficient = -0.3f;             // 0x55C / 0x59C
    ape::Vec3 extraGravity{0.0f, -5.0f, 0.0f, 0.0f};   // 0x560 / 0x5A0 attribute 0x54BE2A18 (the aerodynamics component's)
    ape::Vec3 field_570{0.0f, -5.0f, 0.0f, 0.0f};   // 0x570 / 0x5B0 attribute 0x5196205B
    float field_580 = -1.0f;                   // 0x580 / 0x5C0 attribute 0x90C9F34E (degrees)
    float field_584 = 1.0f;                    // 0x584 / 0x5C4 cosine of field_580 when that is positive
    // <VelocityDamper>.
    float normalSpinDamping = 0.0f;            // 0x590 / 0x5D0
    float collisionSpinDamping = 4.0f;         // 0x594 / 0x5D4
    float collisionThreshold = 1.0f;           // 0x598 / 0x5D8
    // <TyreMarks>.
    float minTyremarkEnergy = 100.0f;          // 0x59C / 0x5DC
    float maxTyremarkEnergy = 1000.0f;         // 0x5A0 / 0x5E0
    int32_t tyremarkPoints = 128;              // 0x5A4 / 0x5E4 attribute 0x9318184E: points of each wheel's tyre mark strip
    uint32_t tyremarkTexture = 0;              // 0x5A8 / 0x5E8 attribute 0xA3E926E0 (texture name hash)
    float field_5AC = 20.0f;                   // 0x5AC / 0x5EC attribute 0xE65EDF26
    float field_5B0 = -0.3f;                   // 0x5B0 / 0x5F0 attribute 0xE8727A38
    // <Disguise>: the wheeled vehicle definition the vehicle disguises as.
    WheeledVehicleDefLink linkedDef;           // 0x5B4 / 0x5F8 "def"
    float field_5BC = -1.0f;                   // 0x5BC / 0x600 attribute 0x00573D73
    float field_5C0 = 0.0f;                    // 0x5C0 / 0x604 attribute 0x5EEC96C0
    float jumpHeight = 0.0f;                   // 0x5C4 / 0x608 "JumpHeight"
    bool field_5C8 = true;                     // 0x5C8 / 0x60C attribute 0x6AC01BD5
    // <Collision>: the contact effect.
    uint32_t collisionScript = 0;              // 0x5D0 / 0x610 "script"
    float contactEffectInterval = 0.0f;        // 0x5D4 / 0x614 attribute 0xD7D971C4
    float contactEffectSpeed = 0.0f;           // 0x5D8 / 0x618 attribute 0x5C5F952F
    float triggerProxyRadius = -1.0f;          // 0x5DC / 0x61C attribute 0x2AA46FC8: sphere the triggers see (none unless positive)
    ape::Vec3 triggerProxyOffset{};            // 0x5E0 / 0x620 attribute 0x25CD67C9: its offset from the chassis (world axes)
    // Element 0x27AFC5F7.
    uint32_t script5F0 = 0;                    // 0x5F0 / 0x630 "script"
    float field_5F4 = 0.0f;                    // 0x5F4 / 0x634 attribute 0xD7D971C4
    // <Reorient>.
    bool reorient = true;                      // 0x5F8 / 0x638 attribute 0x8DC875B2
    // <Combat>: dropping contacts while driving fast (see limitContacts).
    float contactDropInterval = 0.0f;          // 0x5FC / 0x63C attribute 0xDE42FB0C
    float contactDropSpeedSq = -1.0f;          // 0x600 / 0x640 "MinSpeed" (mph in the XML; squared m/s here); negative: never
    bool contactDropAlways = false;            // 0x604 / 0x644 attribute 0x28CC0379: also while the wheels touch the ground
};

// Description a wheeled vehicle definition is built from (0x608 bytes on
// the console).
struct WheeledVehicleDefDesc : VehicleDefDesc {
    // The vehicle description with the wheeled registry bit and the
    // settings' defaults (0x0075CBEC).
    WheeledVehicleDefDesc(const entity::EntityDefDesc& loader, const char* geomName, const char* templateName,
                          const VehicleCameraBlock& cameraDefaults);
    // Reads the vehicle attributes, then the wheeled child elements; what
    // the element leaves out comes from a wheeled `parent` ("from"), else
    // from the defaults (0x0022DFD8).
    void Parse(ape::xml::XmlElement* root, ape::xml::XmlElement* elem, const entity::EntityDefDesc& loader,
               const entity::EntityDef* parent);

    WheeledVehicleSettings settings;           // 0x2AC (the plain fields)
    WheeledVehicleEffectsDesc effects;         // 0x2F8 <Effects>
    WheeledVehicleChassisDesc chassis;         // 0x3F0 <Chassis>
    WheeledVehicleTransmissionDesc transmission;   // 0x520 <Transmission>

private:
    // The defaults a wheeled parent definition gives (the inlined block of
    // the parser at 0x0022E614).
    void InheritFrom(const WheeledVehicleDef& parent);
};

// Definition (vtable 0x00B1B710, 0x650 bytes).
class WheeledVehicleDef : public VehicleDef {
public:
    // Type bit of the wheeled vehicle definitions (EntityDef::registryFlags).
    static constexpr uint32_t kTypeBit = 0x800;

    // Copies the description, looks up the geometry of each axle and wheel
    // and makes the tyre mark material (0x0022D44C).
    explicit WheeledVehicleDef(const WheeledVehicleDefDesc& desc);
    // Releases the chassis template, the wheels' physics objects and the
    // tyre mark material (0x0022DD9C).
    ~WheeledVehicleDef() override;
    // Slot 3: the box of the chassis template's shape (the entity default
    // until the template exists) (0x0022F860).
    void GetBounds(ape::Aabb& out) const override;
    // Slot 7: makes the physics templates, then the vehicle (0x00234324).
    entity::Entity* Spawn(entity::EntityPlacement* placement) override;

    // Makes the chassis template from the level body named in the settings
    // (with the chassis mass, friction and centre of mass) and a template
    // body for each wheel from its "rbDefName"; both only once. The
    // template bodies leave the level's world. `collisionGroup` keeps the
    // chassis and its wheels from colliding with each other (0x0022FAA0).
    void ResolvePhysicsTemplates(uint32_t collisionGroup);

    WheeledVehicleSettings settings;           // 0x2EC (the plain fields)
    WheeledVehicleEffectsDesc effects;         // 0x338
    WheeledVehicleChassisDesc chassis;         // 0x430
    WheeledVehicleTransmissionDesc transmission;   // 0x560
    agl::AglMaterial* tyremarkMaterial = nullptr;  // 0x5F4 sprite material of settings.tyremarkTexture
};

// Factory of the "WheeledVehicle" definition element (0x0022F630).
entity::EntityDef* CreateWheeledVehicleDef(ape::xml::XmlElement* root, ape::xml::XmlElement* elem,
                                           const entity::EntityDefDesc& loader, const entity::EntityDef* parent);

class WheeledVehicle : public VehicleEntity, public entity::EntityInterface17C, public entity::EntityInterface180 {
public:
    ~WheeledVehicle() override;

    // Slot 4: the rider is spawned on the first update; the trigger proxy
    // joins the physics world and follows the chassis; the controller runs,
    // the disguise switch, the driver input and the physics actions that
    // level the chassis during a big jump; then the script states and the
    // target marker (0x00238F78).
    bool Update(float dt) override;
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
    // Slot 5: the engine sounds, air time, rider, gun, turbo, horn, reorient
    // and the vehicle kit's per-frame settings while alive; then the wheel
    // visuals, the chassis velocity from its motion and the histories.
    bool PostUpdate(float dt) override;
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
    // The same for the turbo script (+0x300), which takes state
    // 0x7D22E5CD ("StartOff") while turbo is zero (0x00235DC0).
    void UpdateTurboScriptState();
    // Called by the update (0x00238F78) and empty in the shipped game.
    // NOTE: name guessed (a stripped debug display, by the look of it).
    // @func 0x00236310 WheeledVehicle::DebugDisplay
    void DebugDisplay() const {}
    // No wheel touches anything (false without a vehicle) (0x00235D48).
    bool IsAirborne() const;

    // One attached part (+0x2A4, 0x80 bytes): a body held to the chassis by a
    // constraint, with five lists of owned effect records (0x14 bytes, the
    // object at +0x08) and an owned buffer.
    // An effect of the definition playing on the vehicle (0x14 bytes): the
    // emitter instance (null when the emitter is missing) with its own copy
    // of the emitter definition, whose emit rate and speed are kept here and
    // zeroed until the effect is driven.
    struct PartEffect {
        const WheeledVehicleEffectDesc* desc = nullptr;   // +0x00
        ape::world::ApeDef* emitterDef = nullptr;         // +0x04 the instance's definition
        ape::world::ApeObj* object = nullptr;             // +0x08 the emitter instance
        float emitRate = -1.0f;                           // +0x0C the desc's rate, else the emitter's
        float speed = -1.0f;                              // +0x10 the desc's speed, else the emitter's
    };
    // One effect record per description: an emitter instance of the named
    // emitter, with its own definition ("<name>_clone") and switched on, its
    // emit rate and speed moved into the record (0x00231208).
    static void CreateEffectInstances(ape::ApeTArray<PartEffect>& out,
                                      const ape::ApeTArray<WheeledVehicleEffectDesc>& descs);
    // One wheel of the vehicle (+0x2A4, 0x80 bytes): its five effect lists
    // (those of the wheel description), the instance of its geometry, the
    // physics body held to the chassis by a constraint (NOTE: not set where
    // the wheels are made; the kinds with wheel bodies fill them), the two
    // bones it may drive with a scratch buffer, and its top spin speed.
    struct Part {
        ape::ApeTArray<PartEffect> effects[5];      // +0x00 (0x14 bytes each)
        ape::world::ApeObj* geometry = nullptr;     // +0x64 instance of the wheel's geometry
        void* constraint = nullptr;                 // +0x68 holds the body to the chassis
        PhysicsBody* body = nullptr;                // +0x6C
        ape::world::ApeSkeletonBone* bone = nullptr;    // +0x70 the wheel desc's field_20
        ape::world::ApeSkeletonBone* bone2 = nullptr;   // +0x74 the wheel desc's field_24
        void* buffer = nullptr;                     // +0x78 0x40 bytes (16-aligned) when a bone is named
        float maxSpinSpeed = 3000.0f;               // +0x7C radians per second at the top speed
    };

    const WheeledVehicleDef* wheeledDef = nullptr;  // 0x18C
    ape::Vec3 upVector{};                           // 0x190 (slot 72) half extents of the chassis shape's box (constructor)
    // 0x1A0..0x1FF: recent samples behind the smoothed values below; the
    // constructor gives each ring kHistoryLength slots (an unsized history
    // keeps the last raw value).
    static constexpr uint32_t kHistoryLength = 10;
    Vec3History velocityHistory;              // 0x1A0 chassis linear velocity
    Vec3History angularHistory;               // 0x1B8 chassis angular velocity
    Vec3History field_240History;             // 0x1D0 field_240
    FloatHistory speedHistory;                      // 0x1E8 length of field_240
    ape::Vec3 velocity{};                           // 0x200 linear velocity, averaged over the history
    ape::Vec3 angularVelocity{};                    // 0x210
    ape::Vec3 lastPosition{};                       // 0x220 chassis position of the last PostUpdate
    ape::Vec3 lastChassisVelocity{};                // 0x230 chassis velocity seen by the last UpdateWheelVisuals
    ape::Vec3 field_240{};                          // 0x240 chassis velocity from its change of position (PostUpdate)
    ape::Vec3 field_250{};                          // 0x250 field_240 averaged
    float averageSpeed = 0.0f;                      // 0x260 length of field_240 averaged
    uint32_t field_260 = 0;                         // 0x260
    RaycastVehicle* vehicle = nullptr;              // 0x264
    uint32_t collisionGroup = 0;                    // 0x268 from the spawn description (+0xC8)
    void* field_26C = nullptr;                      // 0x26C levelling action about the chassis z axis (hkpReorientAction)
    void* field_270 = nullptr;                      // 0x270 levelling action about the chassis x axis
    int32_t contactCount = 0;                       // 0x274 contact points touching the chassis
    ape::Vec3 contactNormalSum{};                   // 0x280 sum of their normals
    ape::Vec3 groundNormal{};                       // 0x290 unit normal of what the chassis and wheels touch (see UpdateGroundNormal)
    PhysicsBody* triggerProxy = nullptr;               // 0x2A0
    std::deque<Part> parts;                         // 0x2A4 the wheels (array of 0x80-byte records)
    ape::ApeTArray<ape::world::ApeObj*> ownedObjects{4};   // 0x2B8 one axle geometry instance per axle (null without one)
    ape::ApeTArray<PartEffect> effects{0x14};       // 0x2CC
    entity::Entity* rider = nullptr;                // 0x2E0 NOTE: released (not killed) with the vehicle
    ape::world::ApeObj* hiddenObject = nullptr;     // 0x2E4 object of effects hash 0, hidden at spawn
    ape::world::ApeObj* gunObject = nullptr;        // 0x2E8 the gun (effects hash 1), the skin's owner object
    ape::ApeAnimScriptInstance* gunScript = nullptr;   // 0x2EC (effects hash 2, states "On"/"End")
    ape::ApeAnimScriptState* gunOnState = nullptr;     // 0x2F0
    ape::ApeAnimScriptState* gunEndState = nullptr;    // 0x2F4
    ape::ApeAnimScript* collisionScript = nullptr;     // 0x2F8 the <Collision> script
    ape::ApeAnimScript* script2FC = nullptr;           // 0x2FC the script of element 0x27AFC5F7
    ape::ApeAnimScriptInstance* turboScript = nullptr; // 0x300 (effects hash 3)
    uint32_t turboScriptState = 0;                     // 0x304 its state
    ape::ApeAnimScriptInstance* hornScript = nullptr;  // 0x308 (effects hash 4)
    entity::Entity* target = nullptr;               // 0x30C what the gun aims at
    hud::HudObject* hudElement = nullptr;           // 0x310
    entity::Entity* lockedTarget = nullptr;         // 0x314 the target the HUD marker sits over
    ape::Matrix34 lockedFrame{};                    // 0x320 its transform at the lock (translation: aim point)
    uint32_t voices[3] = {};                        // 0x360 engine/skid/horn voices (NOTE: roles assumed)
    uint32_t engineBand = 0;                        // 0x36C speed band of the engine loop (sounds384 index)
    float engineStartTimer = 0.0f;                  // 0x370 time since the start sound began
    float impactSoundTimer = 0.0f;                  // 0x374
    float squealTimer = 0.0f;                       // 0x378 time since the full lock squeal
    bool squealed = false;                          // 0x37C squeal played for this full lock
    audio::SoundName* engineSound = nullptr;        // 0x380 played on reset
    audio::SoundName* sounds384[4] = {};            // 0x384
    audio::SoundName* sound394 = nullptr;           // 0x394
    audio::SoundName* impactSound = nullptr;        // 0x398
    audio::SoundName* sounds39C[2] = {};            // 0x39C
    // The smoothed driver input handed to the driver status (UpdateDriverInput).
    float steering = 0.0f;                          // 0x3A4 -1..1 (positionX)
    float throttle = 0.0f;                          // 0x3A8 -1..1 (positionY: negative accelerates, positive brakes)
    float stickFilterX = 0.0f;                      // 0x3AC NOTE: kept but not used further
    float stickFilterY = 0.0f;                      // 0x3B0
    entity::EntityComponent* skin = nullptr;        // 0x3B4 the gun
    entity::EntityComponent* controller = nullptr;  // 0x3B8 the one driving the vehicle
    entity::EntityComponent* padController = nullptr;   // 0x3BC "TmpControl"
    entity::EntityComponent* extController = nullptr;   // 0x3C0 "TmpExtControl"
    // 0x3C4: 0 until the start sound has handed over to the engine loop,
    // then 1 on the ground, 2 in the air.
    uint32_t field_3C4 = 0;
    float airTime = 0.0f;                           // 0x3C8 seconds in the air (capped at settings.field_3B4)
    // 0x3CC / 0x3D4: non-zero values pick the script states of
    // UpdateScriptState. NOTE: their writers (the update) are not ported.
    float field_3CC = 0.0f;                         // 0x3CC accelerate input (0 or 1)
    float field_3D0 = 0.0f;                         // 0x3D0 seconds accelerate has been held
    float field_3D4 = 0.0f;                         // 0x3D4 brake input (0 or 1; also turns the slope torque around)
    float field_3D8 = 0.0f;                         // 0x3D8 seconds brake has been held
    float field_3DC = 0.0f;                         // 0x3DC seconds with neither pedal
    float timer3E0 = 0.0f;                          // 0x3E0 starts at settings.field_5F4
    float contactEffectTimer = 0.0f;                // 0x3E4 starts at settings.contactEffectInterval
    float field_3E8 = -1.0f;                        // 0x3E8
    float turbo = 0.0f;                             // 0x3EC 1 while the turbo is on, else 0 (see UpdateTurbo)
    float turboTime = 0.0f;                         // 0x3F0 seconds the turbo has been on
    uint32_t scriptState = 0;                       // 0x3F4 state of the entity's own script
    ape::Vec3 contactEffectPoint{};                 // 0x410
    ape::Vec3 contactEffectNormal{};                // 0x420
    float field_430 = 0.0f;                         // 0x430 handed to the contact effect script (variable 0x112CB2A1)
    uint32_t wheeledFlags = 0x10000000;             // 0x440 WheeledFlags

    // Storage of the histories (separate bucket blocks on the console).
    ape::Vec3 velocitySamples[kHistoryLength] = {};
    ape::Vec3 angularSamples[kHistoryLength] = {};
    ape::Vec3 field_240Samples[kHistoryLength] = {};
    float speedSamples[kHistoryLength] = {};

    enum WheeledFlags : uint32_t {
        kWheeled_TurboReady = 0x10000000,      // bit 28: the turbo may start (cleared when the power runs out)
        kWheeled_ContactEffect = 0x20000000,   // bit 29: play the contact effect at contactEffectPoint
        kWheeled_80000000 = 0x80000000,        // bit 31: NOTE: puts the rider in its layer 1 state 3
    };

protected:
    friend class WheeledVehicleDef;
    // The chassis (a copy of the definition's chassis template named
    // "<object>_chassis", in the vehicle's collision group) and the vehicle
    // instance around it in the world at the entity's transform, the two
    // levelling actions, effects, scripts, wheels, the hidden object and the
    // gun, sounds, trigger proxy, power meter rate and controllers
    // (0x00233728).
    WheeledVehicle(WheeledVehicleDef* def, const entity::EntityPlacement& placement);
    // The part of the constructor that gives the four histories their
    // storage (ten samples each).
    void SizeHistories();

private:
    // Gives the vehicle instance its components (data, analog driver input
    // knowing this vehicle, steering, engine, transmission, brakes,
    // suspension, aerodynamics, velocity damper, wheel raycasts, driver
    // status), fills them from the definition and makes the chassis this
    // entity's body (owner, contact and entity listeners) (0x002331C0).
    void CreateVehicleComponents(RaycastVehicle& instance);
    // Fills the components from the definition; the tyre marks are made
    // anew (0x00232F00).
    void SetUpVehicleComponents(RaycastVehicle& instance);
    // The chassis frame, torque, inertia and friction settings and one
    // parameter set per wheel (0x00232B60).
    void SetUpVehicleData(const ape::Vec3& gravity, VehicleKitData& data) const;
    // Steering angle limits and which wheels steer (0x002329DC).
    void SetUpSteering(const VehicleKitData& data, VehicleSteering& steering) const;
    // Shift points, gears, the torque share of each wheel and the primary
    // ratio for the top speed (0x002327A8).
    void SetUpTransmission(const VehicleKitData& data, VehicleTransmission& transmission) const;
    // Brake torque and blocking of each wheel (0x00232650).
    void SetUpBrakes(const VehicleKitData& data, VehicleBrake& brake) const;
    // Hardpoint, direction, length and spring of each wheel (0x00232360).
    void SetUpSuspension(const VehicleKitData& data, VehicleSuspension& suspension) const;

    // The player's pad controller ("TmpControl", players' vehicles only)
    // and the script controller ("TmpExtControl"); the pad drives when
    // there is one (0x0023099C).
    void CreateControllers();

    // One wheel record per wheel of the definition (geometry instance,
    // bones, effects, top spin speed) and one geometry instance per axle
    // (0x00231470).
    void CreateWheels();
    // The gun, turbo and horn script instances of the effects block (the
    // latter two registered and run for a frame), the collision scripts and
    // the two effect timers (0x00231928).
    void StartScripts();
    // The "vehicle trigger proxy": a sphere body made like the chassis, at
    // the chassis plus the definition's offset, owned by this entity, when
    // the definition gives it a radius (0x00230CA0).
    void CreateTriggerProxy();
    // Drops the attached parts and the owned objects (0x002349E0).
    void ReleaseParts();
    // Zero driver input, the gun stops, the throttle and steering go and the
    // body stops (shared by SetEnabled, OnDestroyed and OnHitReaction).
    void StopDriving();
    void StopSounds();
    // Settles the vehicle on the ground: each wheel casts a ray along its
    // suspension (one direction length either side of the hardpoint, in
    // the chassis frame); the deepest wheel (spring length plus radius
    // past the hit) gives the lift that moves the entity transform up
    // along the suspension direction (0x002300D0).
    void ResetTransforms();

    // Pieces of Update.
    // Spawns the rider of settings.field_3B0 at the seat offset (player
    // slot of the vehicle), riding (layer 0 state 4, layer 1 straight).
    void SpawnRider(entity::EntityDef* riderDef);
    // Adds the two levelling actions to the world while a big jump is
    // marked (bit 31) and takes them out otherwise; their strength follows
    // the chassis pitch (forward axis, 0.5) and roll (side axis, 0.1).
    void UpdateLevellingActions();
    // Rebuilds the vehicle as `newDef` (the <Disguise> definition): the
    // definition's components, world object, parts, sounds, scripts and
    // trigger proxy are dropped and made again from the new definition
    // (0x00238270).
    void ChangeDefinition(WheeledVehicleDef* newDef);
    // The HUD marker (+0x310) over the gun's target (the shared update,
    // VehicleTargetMarker.cpp, where its @func tag sits).
    void UpdateTargetMarker();

    // Pieces of the post update (0x0023C168).
    // Pushes this frame's chassis velocities, field_240 and its length into
    // their histories and keeps the averages (0x00239DA4).
    void UpdateMotionHistory();
    // groundNormal from the chassis contacts and the wheels' contact
    // normals (0x00239AA0).
    void UpdateGroundNormal();
    // Extra gravity for the aerodynamics component: the world gravity plus
    // a blend of the two definition vectors by the share of wheels on the
    // ground, turned along the vehicle's up axis while some wheel touches
    // and the up axis is within settings.field_580 of the vertical; less
    // the world gravity again (0x0023A6F0).
    ape::Vec3 ExtraGravity() const;
    // The ram attack: while faster than the <Combat> minimum speed (and the
    // contact drop interval has run, with the wheels' state allowing it)
    // the combat state is put in mode 1; otherwise the attack ends and its
    // hit volumes go (0x00238DC8).
    void UpdateRamAttack();
    // Timer of settings.field_5BC/5C0: runs once started, true when it
    // reaches field_5C0 seconds (0x00238CA0). NOTE: purpose unknown.
    bool UpdateTimer3E8(float dt);
    // The turbo (<Controls> flag44, enabled vehicles only): held boost turns
    // it on while the power meter has charge; starting costs engine
    // field_34[2] and every second on field_34[3] of the power. It stops
    // when the boost is let go after the minimum time (engine field_34[6]),
    // after the maximum time (field_34[7], when positive) or when the power
    // is gone; it is ready again once the meter is back at field_34[8]
    // with the boost released (0x0023B628).
    void UpdateTurbo(float dt);
    // The rider's lean (its state machine layer 1 while it rides, layer 0
    // state 4): 0 straight, 1 / 2 by the sign of the throttle (accelerating
    // or braking), 3 while
    // bit 31 of the flags is set, until field_3C4 is 1 (0x0023B9D8).
    void UpdateRiderLean();
    // The gun of an enabled vehicle: the first target of the targeting list
    // other than the vehicle itself, firing while the shoot action is held,
    // and the gun script's "On"/"End" state to match (0x0023B870).
    void UpdateGun();
    // The chassis torque factors (the contact set while the chassis itself
    // touches something) and each wheel's friction from its <Friction>
    // curve over the tilt of the vehicle (0x0023AD48).
    void UpdateChassisTuning(VehicleKitData& data) const;
    // Starts a one-shot instance of the script of element 0x27AFC5F7 once
    // timer3E0 has reached settings.field_5F4 (0x0023BCA0).
    void SpawnScript2FC();
    // Air time: counts up to settings.field_3B4 while no wheel touches,
    // marking a big jump (bit 31) when it gets there; landing from one plays
    // sounds39C[0] and the landing script (0x0023BE10).
    void UpdateAirTime(float dt);
    // Hands the start sound over to the engine loop when it ends or after
    // sounds.field_38 seconds (0x0023BFB8).
    void UpdateEngineStart(float dt);
    // The transmission redone each frame: shift points, gears and the
    // primary ratio for the top speed with the turbo's extra (0x0023A4B8).
    void UpdateTransmission(const VehicleKitData& data, VehicleTransmission& transmission) const;
    // Engine torque (turbo, steering and uphill extras) and the chassis
    // speed limit (0x0023A918).
    void UpdateEngine(VehicleEngine& engine, float dt) const;
    // The engine loop by speed band, its pitch register, the full lock
    // squeal and the skid loop (0x0023AF58).
    void UpdateEngineSounds(float dt);
    // Plays the <Collision> script at the point recorded by OnContact, in a
    // frame built on the contact normal, with the state picked by the side
    // of the vehicle that was hit (0x00239F20).
    void PlayContactEffect();
    // Puts the chassis upright `lift` metres up along the ground normal
    // (more on steep ground), facing its flattened forward direction, and
    // throws it up hard enough to rise `hopHeight` metres against the
    // gravity the vehicle feels in the air (0x00236868).
    void HopUpright(float lift, float hopHeight);
    // <Reorient>: once field_3D0 or field_3D8 has passed a second at low
    // speed, a vehicle tilted more than 60 degrees or not standing on all
    // its wheels hops upright and resets (0x0023B3E8).
    void UpdateReorient();
    // Moves the entity onto the chassis body (smoothed by the chassis
    // velocity for entities with flag 0x20 but not 0x40), seats the rider
    // and drives the chassis effects by speed; then places each axle's wheels
    // from the vehicle's wheel transforms (wheel geometry, or the bone
    // buffer applied later by ApplyWheelBones), drives the wheel effect lists
    // by spin and slip, and centres each axle geometry between its outer
    // wheels (0x002371F8).
    void UpdateWheelVisuals(float dt);
    // Drives one effect list: effects whose range (+0x2C..+0x30) holds
    // `value` scale emit rate / speed between the description's minimum and
    // the record's value; each effect is placed at its offset in `frame`
    // (0x00236DB8).
    static void UpdateEffectList(ape::ApeTArray<PartEffect>& effects, const ape::Matrix34& frame,
                                 float value, bool enabled);
    // SlyGame callback queued by UpdateWheelVisuals when a bone buffer was
    // written (0x0023DF48).
    static void QueuedApplyWheelBones(void* unused, void* context);
    // Copies the world placement in each wheel's bone buffer onto its bones,
    // as local matrices under their parent bones: the whole frame onto
    // `bone`, only the position onto `bone2`; then refreshes the world
    // object and marks its skeleton dirty (0x0023D800).
    void ApplyWheelBones();
    // The pad (through the driving controller) to the driver status: the
    // stick's x past the dead zone eases the steering, the accelerate and
    // brake actions ease the throttle (rates from <Controls>), handbrake
    // while braking, reverse on its action; and the pedal timers
    // (0x00236348).
    void UpdateDriverInput(float dt);
};

} // namespace objects
} // namespace sly

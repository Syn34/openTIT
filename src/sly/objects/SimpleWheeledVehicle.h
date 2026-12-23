// openTIT - "SimpleWheeledVehicle" (0x00244980-0x0024EEDC): the arcade car
// the player drives in a few jobs. One physics body with a sphere/box
// compound shape, four visual wheels, a phantom sphere that probes ahead, an
// optional gun (the skin component), a turbo that drains the power meter, a
// horn, a costume swap to another vehicle definition, and a small state
// machine that shows the controls help text.
//
// Console classes: definition vtable 0x00B1BC00 (0x410 bytes), entity vtable
// 0x00B1BC60 (0x5A0 bytes) with the contact listener interface (+0x184,
// vtable 0x00B1BE04) and the help text state machine member (+0x570,
// vtable 0x00B1BC30). The definition element is "SimpleWheeledVehicle".
#pragma once

#include "ape/core/ApeString.h"
#include "sly/gameplay/StateMachine.h"
#include "sly/objects/Vehicle.h"

#include <cstdint>

namespace ape { class ApeAnimScriptInstance; class ApeAnimScriptState; }
namespace sly { namespace hud { class HudObject; } }
namespace sly { namespace camera { class CameraMode; } }

namespace sly {
namespace objects {

struct PhysicsBody;
class SimpleWheeledVehicle;

inline constexpr ape::Matrix34 kVehicleIdentity{
    {1.0f, 0.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 1.0f, 0.0f}, {0.0f, 0.0f, 0.0f, 0.0f}};

// The vehicle settings (definition +0x310..+0x40C, copied from the parse
// description where the same block sits 0x40 bytes lower). Attribute names
// in quotes are recovered (some from hash pairs); the others keep their hash.
struct SimpleWheeledVehicleSettings {
    float mass = 10.0f;                 // 0x310 "Mass" (>= 0)
    float field_314[3] = {};            // 0x314 NOTE: not copied by the constructor
    ape::Vec3 colSize{};                // 0x320 "ColSize": box size of the body
    float field_330 = 0.2f;             // 0x330 attribute 0x08DE1355
    float field_334 = 0.1f;             // 0x334 attribute 0xFA3B9D65
    float wheelValues[4] = {0.1f, 0.1f, 0.1f, 0.1f};   // 0x338 attributes 0x3FE174A3, 0xBCA380E0, 0xF8352638, 0x0EC601EB
    uint32_t wheelNames[4] = {ape::NameHash("Wheel_Front_L"), ape::NameHash("Wheel_Front_R"), ape::NameHash("Wheel_Rear_L"), ape::NameHash("Wheel_Rear_R")};  // 0x348 attributes 0x507A8FF1, 0xBF2DCF52, 0x1184692A, 0x1F5F1D39
    uint32_t wheelNames2[4] = {0x5E850934u, 0x5E85093Au, 0xED7EE313u, 0xED7EE319u};   // 0x358 attributes 0x4ACDEE8F, 0x0F464474, 0x2A1BBECC, 0x19B27BD7
    uint32_t turboScript = 0;           // 0x368 "TurboScript"
    uint32_t hornScript = 0;            // 0x36C "HornScript"
    uint32_t gunScript = 0;             // 0x370 attribute 0xAEFB8B49 (states "On"/"End")
    float gravityScaler = 1.0f;         // 0x374 "GravityScaler"
    float maxSpeed = 6.7f;              // 0x378 "MaxSpeed"
    float field_37C = 0.3f;             // 0x37C attribute 0x34FDB56B
    float maxAcceleration = 10.0f;      // 0x380 "maxAcceleration"
    float turboMaxSpeed = 16.0f;        // 0x384 "TurboMaxSpeed"
    float field_388 = 0.5f;             // 0x388 attribute 0xB2858F69
    float turboMaxAcceleration = 20.0f; // 0x38C "TurboMaxAcceleration"
    bool turboEnabled = false;          // 0x390 "TurboEnabled"
    float handling[10] = {5.0f, 0.3f, 15.0f, 25.0f, 12.0f, 9.0f, 2.0f, 60.0f, 40.0f, 10.0f};   // 0x394 attributes 0xF477B0AC .. 0xE0C6D2DD
    float turboPowerThreshold = 0.0f;   // 0x3BC "TurboPowerThreshold"
    float field_3C0[5] = {15.0f, 50.0f, 45.0f, 240.0f, 720.0f};   // 0x3C0 attributes 0x834837A3 .. 0x0FCF303D
    float field_3D4[3] = {};            // 0x3D4 NOTE: not copied by the constructor
    ape::Vec3 field_3E0{};              // 0x3E0 attribute 0x118A5989
    float probeMinSpeed = -1.0f;        // 0x3F0 attribute 0xF62C2C29: probe ahead above this speed
    float probeMinSpeed2 = -1.0f;       // 0x3F4 attribute 0x45E5E8A8
    bool probeReversing = true;         // 0x3F8 attribute 0x1F25286D: probe when backing up too
    uint32_t hudElement = 0;            // 0x3FC attribute 0x6350BDB4: HUD element shown while driving
    float field_400 = 0.0f;             // 0x400 attribute 0xC4EC7385
    uint32_t disguiseDef = 0;           // 0x404 "DisguiseDef" (hash match): definition the costume button swaps to
    uint32_t field_408 = 0;             // 0x408 attribute 0xD5494862
    bool autoCollect = true;            // 0x40C "AutoCollect"

    // Reads every attribute, keeping the current value as the default;
    // the mass is clamped at zero (the inlined part of 0x00244CF8).
    void Parse(ape::xml::XmlElement* e);
};

// Description of the simple wheeled vehicle definitions (0x410 bytes on the
// console; the defaults are set by the factory 0x00245A30, which also adds
// the registry bit 0x2000).
struct SimpleWheeledVehicleDefDesc : VehicleDefDesc {
    static constexpr uint32_t kTypeBit = 0x2000;
    SimpleWheeledVehicleDefDesc(const entity::EntityDefDesc& loader, const char* geomName, const char* templateName,
                                const VehicleCameraBlock& cameraDefaults)
        : VehicleDefDesc(loader, geomName, templateName, cameraDefaults)
    {
        registryFlags |= kTypeBit;
    }

    // Reads the vehicle attributes, then the settings; what the element
    // leaves out comes from a simple wheeled `parent`, else from the
    // defaults (a parent of another kind only earns a warning) (0x00244CF8).
    void Parse(ape::xml::XmlElement* root, ape::xml::XmlElement* elem, const entity::EntityDefDesc& loader,
               const entity::EntityDef* parent);

    char bodyName[0x20] = {};               // 0x2A9 "colDefName"
    SimpleWheeledVehicleSettings settings;  // 0x2D0
};

// Factory of the "SimpleWheeledVehicle" definition element (0x00245A30).
entity::EntityDef* CreateSimpleWheeledVehicleDef(ape::xml::XmlElement* root, ape::xml::XmlElement* elem,
                                                 const entity::EntityDefDesc& loader,
                                                 const entity::EntityDef* parent);

// Definition (vtable 0x00B1BC00).
class SimpleWheeledVehicleDef : public VehicleDef {
public:
    // Copies the description; the template body is cloned on the first
    // spawn (0x00244980).
    explicit SimpleWheeledVehicleDef(const SimpleWheeledVehicleDefDesc& desc);
    ~SimpleWheeledVehicleDef() override;
    entity::Entity* Spawn(entity::EntityPlacement* placement) override;   // slot 7

    // Clones the template body named bodyName from the level's physics world
    // the first time (0x00245DD0).
    void ResolveBodyTemplate();

    char bodyName[0x20] = {};           // 0x2E9 "colDefName"
    PhysicsBody* bodyTemplate = nullptr;   // 0x30C
    SimpleWheeledVehicleSettings settings; // 0x310
};

// The controls help text (member +0x570, vtable 0x00B1BC30): layer 0 walks
// 0 idle -> 1 wait -> 2 driving prompts -> 3 wait -> 4 shooting prompts, each
// prompt page shown a limited number of times per vehicle.
class VehicleHelpText : public gameplay::StateMachine {
public:
    enum State : uint8_t {
        kHelp_Idle = 0,
        kHelp_WaitDrive = 1,
        kHelp_Drive = 2,
        kHelp_WaitShoot = 3,
        kHelp_Shoot = 4,
    };
    VehicleHelpText() : StateMachine(1, 4, kHelp_Idle) {}
    // @func 0x0075D348 VehicleHelpText::~VehicleHelpText
    // @func 0x0075DBBC VehicleHelpText::~VehicleHelpText (deleting)
    ~VehicleHelpText() override = default;
    bool OnMessage(const Message& message) override;   // slot 9

    SimpleWheeledVehicle* owner = nullptr;   // +0x1C
    uint8_t drivePagesShown = 0;             // +0x20
    uint8_t shootPagesShown = 0;             // +0x21

private:
    static void HidePrompts();
};

class SimpleWheeledVehicle : public VehicleEntity, public entity::EntityInterface17C {
public:
    // Driving modes (+0x4C1).
    enum DriveMode : uint8_t { kDrive_Idle = 0, kDrive_Forward = 1, kDrive_Backward = 2 };

    // 0x00247AB8
    SimpleWheeledVehicle(SimpleWheeledVehicleDef* def, const entity::EntityPlacement& placement);
    ~SimpleWheeledVehicle() override;

    bool Update(float dt) override;                       // slot 4
    // Slot 5: after the base, the transform follows the body, the body's
    // acceleration is limited, the ground is probed and the transform and
    // the wall contacts of the frame are kept for the next update.
    bool PostUpdate(float dt) override;
    bool Release(bool kill) override;                     // slot 10
    void ResetState() override;                           // slot 11
    void UpdateTransform(float dt = 0.0f) override;       // slot 12
    void UpdateFade() override;                           // slot 14
    void SetTransform(const ape::Matrix34& m) override;   // slot 21
    void SetVelocity(const ape::Vec3& velocity) override; // slot 34
    ape::Vec3 GetVelocity() override;                     // slot 35
    // Slot 36: the body (see HoverVehicle::GetRigidBody).
    void* GetRigidBody() override;
    // Slot 72: the box size of the body (the definition's ColSize).
    ape::Vec3 GetUpVector() override;
    // Slot 94: the vehicle's position.
    ape::Vec3 GetCenterOfMass() override;
    void ApplyPointImpulse(const ape::Vec3& impulse, const ape::Vec3& point) override;   // slot 97
    float GetMass() override;                             // slot 98
    void SetEnabled(bool on) override;                    // slot 99
    // Slot 101: a hit that did not destroy the vehicle stops it, pushes it
    // and holds the input for half a second.
    void OnHitReaction() override;
    // Slot 102 and contact listener slot 0: a contact point of the body.
    virtual void OnContact(const void* event);
    void OnStep(const void* event) override { OnContact(event); }
    // Slot 9 of the state machine: layer 0 state kState_Dying runs
    // OnDyingMessage; every other message is accepted as is.
    bool OnMessage(const Message& message) override;

    // Layer 0 states.
    enum VehicleState : uint8_t { kState_Dying = 1 };
    // Layer 1 state set when the death has been handed to the game.
    static constexpr uint8_t kLayer1_DeathReported = 2;

    // Who drives the vehicle: a script through the external controller or
    // the player's pad again.
    // @func 0x00246D50 SimpleWheeledVehicle::GiveControlToScript
    void GiveControlToScript() { controller = extController; }
    // @func 0x0024DDBC SimpleWheeledVehicle::GiveControlToPlayer
    void GiveControlToPlayer() { controller = padController; }
    // Swaps to another vehicle definition (the costume button).
    void ChangeDefinition(SimpleWheeledVehicleDef* newDef);   // 0x0024B1E8

    const SimpleWheeledVehicleDef* WheeledDef() const { return static_cast<const SimpleWheeledVehicleDef*>(def); }

    // One visual wheel (+0x210, stride 0x90).
    struct Wheel {
        float radius = 0.0f;            // +0x00 from the settings' wheelValues
        float spin = 0.0f;              // +0x04 NOTE: cleared on reset
        uint32_t field_08[2] = {};
        ape::Matrix34 local = kVehicleIdentity;   // +0x10
        ape::Matrix34 world = kVehicleIdentity;   // +0x50
    };

    float spawnDelay = 0.0f;                    // 0x188 input is ignored while positive
    entity::EntityComponent* skin = nullptr;    // 0x18C the gun
    entity::EntityComponent* controller = nullptr;      // 0x190
    entity::EntityComponent* padController = nullptr;   // 0x194 "TmpControl"
    entity::EntityComponent* extController = nullptr;   // 0x198 "TmpExtControl"
    void* shape = nullptr;                      // 0x19C NOTE: the body's shape, released with the vehicle
    PhysicsBody* body = nullptr;                // 0x1A0
    float mass = 0.0f;                          // 0x1A4
    uint32_t collisionGroup = 0;                // 0x1A8 collision group of the body
    float field_1AC = 0.0f;                     // 0x1AC steering input (stick x)
    float field_1B0 = 0.0f;                     // 0x1B0 throttle (-1, 0, +1)
    float speed = 0.0f;                         // 0x1B4 forward speed along the chassis (negative: reversing)
    float steerAngle = 0.0f;                    // 0x1B8 steering angle of the driving model (radians)
    float wheelSteer = 0.0f;                    // 0x1BC steering angle shown on the front wheel bones (radians)
    ape::Vec3 lastVelocity{};                   // 0x1C0 field_4A0 of the last wheel placement (for the lean)
    float lean = 0.0f;                          // 0x1D0 sideways lean of the chassis from cornering
    float field_1D4[3] = {};                    // 0x1D4
    ape::Vec3 groundNormal{};                   // 0x1E0 normal of the supporting surface (world up after a reset)
    float groundDistance = 0.0f;                // 0x1F0 how far the body floats above that surface
    // 0x1F4: the body stands on the ground ([0], supported) or slides on a
    // slope too steep to stand on ([1]); neither while airborne.
    bool grounded[2] = {};
    float airTime = 0.0f;                       // 0x1F8 seconds without support
    float stepSide = 0.0f;                      // 0x1FC -1: the last raised contact was ahead, +1: behind
    float field_200 = 90.0f;                    // 0x200
    Wheel wheels[4];                            // 0x210
    ape::Matrix34 chassis = kVehicleIdentity;   // 0x450 transform at the last reset
    ape::Vec3 velocity{};                       // 0x490 velocity without a body in the world; the last frame's with one
    ape::Vec3 field_4A0{};                      // 0x4A0 the body's velocity (after the acceleration limit); gravity and impulses are added to it
    ape::Vec3 impulse{};                        // 0x4B0 impulses received this frame
    bool turbo = false;                         // 0x4C0
    DriveMode driveMode = kDrive_Idle;          // 0x4C1
    ape::Vec3 wallNormal{};                     // 0x4D0 sum of the steep contact normals
    ape::Vec3 lastWallNormal{};                 // 0x4E0 wallNormal of the last frame, normalised (zero: none)
    entity::Entity* target = nullptr;           // 0x4F0 what the gun aims at
    hud::HudObject* hudElement = nullptr;      // 0x4F4
    entity::Entity* lockedTarget = nullptr;     // 0x4F8 the target the HUD marker sits over
    ape::Matrix34 lockedFrame = kVehicleIdentity;   // 0x500 its transform at the lock (translation: aim point)
    void* phantom = nullptr;                    // 0x540 probe sphere
    float phantomRadius = 0.0f;                 // 0x544
    ape::ApeAnimScriptInstance* turboScript = nullptr;   // 0x548
    uint32_t turboScriptState = 0;              // 0x54C
    ape::ApeAnimScriptInstance* hornScript = nullptr;    // 0x550
    ape::ApeAnimScriptInstance* gunScript = nullptr;     // 0x554
    ape::ApeAnimScriptState* gunOnState = nullptr;       // 0x558 "On"
    ape::ApeAnimScriptState* gunEndState = nullptr;      // 0x55C "End"
    uint32_t scriptState = 0;                   // 0x560 state of the entity's own script
    float fireTimer = 0.0f;                     // 0x564 time since the last reset (the gun waits 0.25 s)
    bool fadeActive = false;                    // 0x568 bit 7
    bool fadeVisible = true;                    // 0x568 bit 6
    uint8_t fadeColor[4] = {};                  // 0x569
    VehicleHelpText helpText;                   // 0x570

private:
    void CreateControllers();                   // 0x00246D5C
    void StartScripts();                        // 0x002464F0
    void CreateProbePhantom();                  // 0x002462D8
    void MarkWheelMaterials();                  // 0x00245F70
    void CreateBody();                          // 0x00247068
    void SyncFromBody();                        // 0x0024B064
    void ProbeGround(float dt);                 // 0x0024BD80
    void UpdateGun(float dt);                   // 0x0024A2E0
    void UpdateTurboScript();                   // 0x00248958
    void UpdateScriptState();                   // 0x00248BB0
    // Script state of the current motion (driving, idle or airborne).
    uint32_t MotionState() const;
    static void QueuedUpdateTransform(void* unused, void* context, float dt);   // 0x0024C784
    void UpdateDriving(float dt);               // 0x0024A4D0
    void UpdateTargetMarker();                  // 0x00249C18 (VehicleTargetMarker.h)
    void ProbeAhead(float dt);                  // 0x00248E00
    void IntegrateBody(float dt);               // 0x00248470
    void PlaceWheels(float dt);                 // 0x0024C860
    // Layer 0 state data of kState_Dying.
    struct DyingStateData {
        uint32_t deathType;                     // +0x00 death trigger type hash
        camera::CameraMode* cameraMode;         // +0x04 the camera hold pushed on entry
    };
    bool OnDyingMessage(const Message& message);   // 0x0024DF08
};

} // namespace objects
} // namespace sly

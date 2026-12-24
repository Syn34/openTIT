// openTIT - Vehicle entities: the definition and entity base shared by the
// player vehicles (0x00226A28-0x00229CC4). The three vehicle kinds (vtables
// 0x00B1B740, 0x00B1B9E8, 0x00B1BC60) derive from this base (HoverVehicle.h,
// SimpleWheeledVehicle.h, WheeledVehicle.h; 0x00229CC4-0x0024EEDC).
#pragma once

#include "sly/camera/CameraHooks.h"
#include "sly/camera/CameraSettings.h"
#include "sly/entity/ScriptedEntity.h"
#include "sly/objects/EntityPlacements.h"

#include <cstdint>

namespace sly {
namespace objects {

// ---------------------------------------------------------------------------
// Camera settings of a vehicle definition (0x1D0 bytes at definition +0xF0,
// description +0xB0). One set per camera "behavior" of the <Camera> element;
// the defaults come from the camera tuning (0x002266C0).
// ---------------------------------------------------------------------------

// "Normal": the vehicle chase camera (Camera.Vehicle.*). Same layout as
// camera::VehicleCameraDesc, which the chase camera mode reads.
struct VehicleChaseCameraDesc {
    float fov = 0.0f;                         // 0x00 "FOV"
    ape::Vec3 localLookAtOffset{};            // 0x10 "LocalLookAtOffset"
    float horzInputRotScalar = 0.0f;          // 0x20
    float horzInputRotInterp = 0.0f;          // 0x24
    float lookAtXZInterp = 0.0f;              // 0x28
    float lookAtYUpInterp = 0.0f;             // 0x2C
    float lookAtYDownInterp = 0.0f;           // 0x30
    float gimbalRadius = 0.0f;                // 0x34
    float vertGimbalMin = 0.0f;               // 0x38
    float vertGimbalMax = 0.0f;               // 0x3C
    float vertGimbalRestShift = 0.0f;         // 0x40
    ape::Vec3 gimbalOffset{};                 // 0x50
    float vertInputRotScalar = 0.0f;          // 0x60
    float vertInputRotAccelInterp = 0.0f;     // 0x64
    float vertInputRotVelInterp = 0.0f;       // 0x68
    float gimbalReturnInterp = 0.0f;          // 0x6C
    float colRadius = 0.0f;                   // 0x70
    float colFractHS = 0.0f;                  // 0x74
    float colInterp = 0.0f;                   // 0x78
    float colConeMin = 0.0f;                  // 0x7C
    float colMomentMax = 0.0f;                // 0x80
    float colRetract = 0.0f;                  // 0x84
    // <HeadingReturn> child (angles in degrees).
    float headingReturnMinTimeDefault = 0.0f; // 0x88
    float headingReturnMinTimeFwd = 0.0f;     // 0x8C
    float headingReturnMinTimeReverse = 0.0f; // 0x90
    float headingReturnLowMaxRotSpeed = 0.0f; // 0x94
    float headingReturnHighMaxRotSpeed = 0.0f;// 0x98
    float headingReturnLowAngle = 0.0f;       // 0x9C
    float headingReturnHighAngle = 0.0f;      // 0xA0
    float headingReturnFullSpeedElapsedTime = 0.0f;   // 0xA4
};

// "Havok" behavior: two groups of a direction pair and four values.
// NOTE: the attribute names are unknown; the defaults are a zero vector, +Z
// and (50, 10, 1, 3.5) / (50, 50, 1, 4.5).
struct VehicleHavokCameraGroup {
    ape::Vec3 field_00{};                       // 0x00
    ape::Vec3 field_10{0.0f, 0.0f, 1.0f, 0.0f}; // 0x10
    float field_20 = 50.0f;                     // 0x20
    float field_24 = 10.0f;                     // 0x24
    float field_28 = 1.0f;                      // 0x28
    float field_2C = 3.5f;                      // 0x2C
};

struct VehicleCameraBlock {
    // Camera behaviors (attribute "behavior").
    enum Behavior : int32_t { kNormal = 0, kDefault = 1, kHavok = 2, kOrtho = 3 };

    // Every set at its tuning default (0x002266C0).
    VehicleCameraBlock();

    int32_t behavior = kNormal;                 // 0x00
    VehicleChaseCameraDesc chase;               // 0x10 "Normal"
    camera::CameraSettings follow;              // 0xC0 "default": the follow camera
    VehicleHavokCameraGroup havok[2];           // 0x140 "Havok"
    camera::OrthoCameraDesc ortho;              // 0x1A0 "Ortho"
};

class VehicleDef;

// ---------------------------------------------------------------------------
// Description a vehicle definition is built from (0x2AC bytes on the
// console; the vehicle kinds extend it).
// ---------------------------------------------------------------------------
struct VehicleDefDesc : entity::ScriptedEntityDefDesc {
    // Damage taken per hit category (see VehicleDef).
    struct DamageScales {
        float collisionScale = 0.0f;      // 0x84 attribute 0x9AB17C61
        float collisionMax = 100.0f;      // 0x88 attribute 0x4AD59CEF
        float collisionThreshold = 3.0f;  // 0x8C attribute 0x9FF13A0A
        float impactScale = 0.0f;         // 0x90 attribute 0x824F3B6F
        float blastScale = 1.0f;          // 0x94 attribute 0xAD6099F3
        float meleeScale = 0.0f;          // 0x98 attribute 0x825857B0
        float projectileScale = 1.0f;     // 0x9C attribute 0x86D97BF8
        float meleeScaleSpecial = 1.0f;   // 0xA0 attribute 0x0E2D1692
    };

    // The inlined initialiser of every vehicle kind's factory: scripted class
    // with the vehicle registry bit, the damage stages of the scripted
    // default (bits 9 and 15), the given camera settings and the default
    // damage scales (0x0075C364).
    VehicleDefDesc(const entity::EntityDefDesc& loader, const char* geomName, const char* templateName,
                   const VehicleCameraBlock& cameraDefaults);
    ~VehicleDefDesc();
    VehicleDefDesc(const VehicleDefDesc&) = delete;
    VehicleDefDesc& operator=(const VehicleDefDesc&) = delete;

    // Reads the scripted attributes, then the vehicle ones; whatever the
    // element leaves out comes from a vehicle `parent` ("from"), else from
    // the defaults (0x00226FA8).
    void Parse(ape::xml::XmlElement* root, ape::xml::XmlElement* elem, const entity::EntityDefDesc& loader,
               const entity::EntityDef* parent);

    // Takes the display name (an owned copy).
    void SetDisplayName(const char* text);

    uint8_t targetingFlags[6] = {1, 1, 1, 1, 1, 1};   // 0x7C "targetingFlags" ("%d,%d,%d,%d,%d,%d")
    DamageScales damage;                // 0x84 <Damage>
    VehicleCameraBlock camera;          // 0xB0 <Camera>
    ape::Vec3 aimOffset{};              // 0x280 <Camera OffsetPos=>
    uint32_t destroyAnim = 0;           // 0x290 attribute "DeathAnim"
    float hitInvulnerableTime = 0.0f;   // 0x294 "InvulnerableTime"
    bool flag298 = false;               // 0x298 bit 31, attribute "IsAnimated". NOTE: meaning unknown
    uint32_t displayNameSize = 0;       // 0x29C
    char* displayName = nullptr;        // 0x2A0 "playerName" (owned, std::malloc)
    uint32_t team = 0;                  // 0x2A4 "Team": Friendly, Hostile, Neutral, Boss
    bool classBit5 = false;             // 0x2A8 bit 31, attribute 0x4F07753B: entity class bit 5

private:
    // The defaults a vehicle parent definition gives (the inlined block of
    // the parser at 0x002283A0).
    void InheritFrom(const VehicleDef& parent);
    void ParseCamera(ape::xml::XmlElement* camera);
};

// Definition of a vehicle (vtable 0x00B1B4C8).
class VehicleDef : public entity::ScriptedEntityDef {
public:
    // Registry bit of every vehicle definition (EntityDef::registryFlags).
    static constexpr uint32_t kTypeBit = 0x400;

    // Copies the description (0x00226A28).
    explicit VehicleDef(const VehicleDefDesc& desc);
    ~VehicleDef() override;
    // Slot 2: the display text from the XML, else the definition's name.
    const char* GetDisplayName() const override;

    // Damage taken per hit category (see VehicleEntity::OnHitCategory*).
    float collisionScale = 0.0f;      // 0xC8 per unit of speed above the threshold
    float collisionMax = 0.0f;        // 0xCC
    float collisionThreshold = 0.0f;  // 0xD0
    float impactScale = 0.0f;         // 0xD4
    float blastScale = 0.0f;          // 0xD8
    float meleeScale = 0.0f;          // 0xDC
    float projectileScale = 0.0f;     // 0xE0 (also slot 89 of the entity)
    float meleeScaleSpecial = 0.0f;   // 0xE4 melee hits of reaction 0x04E8CCF7
    uint8_t targetingFlags[6] = {};   // 0xC0
    VehicleCameraBlock camera;        // 0xF0 (chase camera 0x100, follow camera 0x1B0, ortho 0x290)
    ape::Vec3 aimOffset{};            // 0x2C0 aim point in the vehicle's frame
    uint32_t destroyAnim = 0;         // 0x2D0 played when the vehicle is destroyed
    float hitInvulnerableTime = 0.0f; // 0x2D4 after a hit that did not destroy it
    bool flag2D8 = false;             // 0x2D8 bit 31 (VehicleDefDesc::flag298)
    uint32_t displayNameSize = 0;     // 0x2DC
    char* displayName = nullptr;      // 0x2E0 owned, displayNameSize bytes
    uint32_t team = 0;                // 0x2E4 bits 0-1 go to entity flag bits 22-23
    uint32_t defFlags = 0;            // 0x2E8 bit 31: entity class bit 5

protected:
    // For subclasses that set every field themselves.
    VehicleDef() = default;
};

// Instance description of the vehicles (scripted description + 4 bytes): built by the kinds' Spawn functions
// with four state layers, 0x80 bytes of state data and the kind's class bits, completed by the placement, with a
// collision group of its own for every vehicle.
struct VehicleInstanceDesc : ScriptedInstanceDesc {
    VehicleInstanceDesc(VehicleDef* def, uint32_t kindBits, entity::EntityPlacement* placement);
    uint32_t collisionGroup = 0;       // 0xC8
};

// Vehicle entity base (vtable 0x00B1B500): a scripted entity with damage
// scaled per hit category, a short invulnerability after each hit and a
// destruction sequence driven by layer 0/1 states:
//   layer 0: 0 alive, 1 destroyed; layer 1 (while destroyed): 0 starting,
//   1 destruction animation playing, 3 done.
class VehicleEntity : public entity::ScriptedEntity {
public:
    enum VehicleFlags : uint32_t {
        kVehicle_ShowHelp = 0x20000000u,       // show the controls help text (NOTE: name from the help text state machine)
        kVehicle_FlashPending = 0x40000000u,   // play the hit reaction on the next update
        kVehicle_Enabled = 0x80000000u,        // input and physics run (NOTE: name from how the kinds use it)
    };

    // 0x00228AC0
    explicit VehicleEntity(const VehicleInstanceDesc& desc);
    ~VehicleEntity() override;

    bool Update(float dt) override;                                     // slot 4
    bool PostUpdate(float dt) override;                                 // slot 5
    bool Release(bool kill) override;                                   // slot 10
    ape::Vec3 GetLocatorPosition(const ape::Matrix34* locator) override; // slot 39
    uint32_t InteractionOffer(int kind, entity::Entity* other) override; // slot 74
    uint32_t InteractionNeeds(int kind, entity::Entity* other) override; // slot 75
    bool CanInteractWith(entity::Entity* other, int kind, float* priority = nullptr) override; // slot 76
    void OnHitCategory0(entity::EntityHitRecord& hit) override;          // slots 83-87
    void OnHitCategory1(entity::EntityHitRecord& hit) override;
    void OnHitCategory2(entity::EntityHitRecord& hit) override;
    void OnHitCategory3(entity::EntityHitRecord& hit) override;
    void OnHitCategory4(entity::EntityHitRecord& hit) override;
    bool Damage(float amount, entity::Entity* source, uint32_t type) override;   // slot 88
    float ProjectileDamageScale() const override;                       // slot 89
    // Slots 94-99: the physics body interface the vehicle kinds implement
    // (names from the kinds' overrides).
    // Slot 94: centre of mass; the local position of the world object here.
    virtual ape::Vec3 GetCenterOfMass();
    // Slot 95: angular velocity (zero here).
    virtual ape::Vec3 GetAngularVelocity();
    // Slot 96: sets the angular velocity (nothing here).
    virtual void SetAngularVelocity(const ape::Vec3& velocity);
    // Slot 97: applies an impulse at a world point (nothing here).
    virtual void ApplyPointImpulse(const ape::Vec3& impulse, const ape::Vec3& point);
    // Slot 98: mass of the body (zero here).
    virtual float GetMass();
    // Slot 99: sets or clears kVehicle_Enabled (the kinds also stop the
    // body when the state changes).
    virtual void SetEnabled(bool on);
    // Slot 100 (+0x190): the destruction starts.
    virtual void OnDestroyed();
    // Slot 101 (+0x194): reaction to a hit that did not destroy the vehicle.
    virtual void OnHitReaction();

    // Player-team vehicle: class bit 5 with team 1.
    bool IsPlayerTeamVehicle() const;

    const VehicleDef* Def() const { return static_cast<const VehicleDef*>(def); }

    float invulnerableTimer = 0.0f;   // 0x17C
    uint32_t vehicleFlags = 0;        // 0x180 VehicleFlags

protected:
    // The checks every hit category makes before any damage is applied.
    bool CanTakeHit() const;
    void ApplyHitDamage(entity::EntityHitRecord& hit, float amount, uint32_t type);
};

} // namespace objects
} // namespace sly

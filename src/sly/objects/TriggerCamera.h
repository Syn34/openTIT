// openTIT - Camera trigger volumes: switch the player camera to a scripted
// behaviour ("Spline": a position/target spline pair, or "Track": a tracking
// offset) while a player in an allowed physics state is inside.
#pragma once

#include "ape/core/ApeString.h"
#include "sly/objects/Trigger.h"

#include <cstdint>

namespace sly {
namespace entity { class GameCamera; }
namespace objects {

constexpr uint32_t kAttr_EaseIn       = ape::NameHash("EaseIn");
constexpr uint32_t kAttr_EaseOut      = ape::NameHash("EaseOut");
constexpr uint32_t kAttr_Behavior     = ape::NameHash("Behavior");
constexpr uint32_t kAttr_SplinePos    = ape::NameHash("SplinePos");
constexpr uint32_t kAttr_SplineTgt    = ape::NameHash("SplineTgt");
constexpr uint32_t kAttr_SplineParent = ape::NameHash("SplineParent");
constexpr uint32_t kAttr_OffsetPos    = ape::NameHash("OffsetPos");
constexpr uint32_t kAttr_OffsetRot    = ape::NameHash("OffsetRot");  // "OffsetRot" (degrees)
constexpr uint32_t kAttr_Fov          = ape::NameHash("FOV");
constexpr uint32_t kAttr_InvertDir    = ape::NameHash("InvertDir");
constexpr uint32_t kAttr_Name         = ape::NameHash("Name");

constexpr uint32_t kCameraBehavior_Spline = ape::NameHash("Spline");
constexpr uint32_t kCameraBehavior_Track  = ape::NameHash("Track");

// Physics states a camera volume reacts to (bit mask).
enum CameraStateBits : uint16_t {
    kCamState_Ground = 0x01,
    kCamState_Air    = 0x02,
    kCamState_Climb  = 0x04,
    kCamState_Crawl  = 0x08,
    kCamState_All    = 0xFFFF,
};

// Reads the <PhysicsState Name=".."/> children and the PhysicsState attribute
// into an allowed mask and an excluded mask (shared by the def and placement).
void ParseCameraStates(ape::xml::XmlElement* elem, uint16_t& allowed, uint16_t& excluded);

struct CameraTriggerDefDesc : TriggerDefDesc {
    uint16_t allowedStates = 0xFFFF;   // 0x54
    uint16_t excludedStates = 0;       // 0x56
    uint32_t field_58 = 0;             // 0x58
    explicit CameraTriggerDefDesc(const EntityDefDesc& loader);
    void Parse(ape::xml::XmlElement* root, ape::xml::XmlElement* elem, const EntityDefDesc& loader,
               const EntityDef* parent);
};

class CameraTriggerDef : public TriggerDef {
public:
    explicit CameraTriggerDef(const CameraTriggerDefDesc& desc);
    Entity* Spawn(EntityPlacement* placement) override;
    // The member-wise destruction is TriggerDef::~TriggerDef (its copies are
    // tagged there); the deleting variant returns the block to the bucket
    // allocator.
    // @func 0x0075B210 CameraTriggerDef::~CameraTriggerDef (deleting)
    ~CameraTriggerDef() override = default;
    uint16_t allowedStates = 0xFFFF;   // 0xB0
    uint16_t excludedStates = 0;       // 0xB2
    uint32_t field_B4 = 0;             // 0xB4
};

class CameraTriggerPlacement : public TriggerPlacement {
public:
    explicit CameraTriggerPlacement(const char* placementName);
    // @func 0x007460D0 CameraTriggerPlacement::~CameraTriggerPlacement
    // @func 0x0075B268 CameraTriggerPlacement::~CameraTriggerPlacement (deleting)
    ~CameraTriggerPlacement() override = default;
    void FillInstanceDesc(EntityInstanceDesc& desc) const override;

    uint32_t field_BC = 0;             // 0xBC
    uint16_t allowedStates = 0xFFFF;   // 0xC0
    uint16_t excludedStates = 0;       // 0xC2
    uint32_t behavior = kCameraBehavior_Spline;   // 0xC4
    float easeIn = -1.0f;              // 0xC8
    float easeOut = -1.0f;             // 0xCC
    uint32_t splinePos = 0;            // 0xD0
    uint32_t splineTgt = 0;            // 0xD4
    uint32_t splineParent = 0;         // 0xD8
    ape::Vec3 offsetPos{};             // 0xE0
    float offsetRot[2] = {};           // 0xF0 (radians)
    float fov = 0.0f;                  // 0xF8
    bool invertDir = false;            // 0xFC
};

struct CameraTriggerInstanceDesc : TriggerInstanceDesc {
    CameraTriggerInstanceDesc(const char* instanceName, CameraTriggerDef* ownerDef);
    uint32_t field_9C = 0;             // 0x9C
    uint16_t allowedStates = 0xFFFF;   // 0xA0
    uint16_t excludedStates = 0;       // 0xA2
    uint32_t behavior = kCameraBehavior_Spline;   // 0xA4
    float easeIn = -1.0f;              // 0xA8
    float easeOut = -1.0f;             // 0xAC
    uint32_t splinePos = 0;            // 0xB0
    uint32_t splineTgt = 0;            // 0xB4
    uint32_t splineParent = 0;         // 0xB8
    ape::Vec3 offsetPos{};             // 0xC0
    float offsetRot[2] = {};           // 0xD0
    float fov = 0.0f;                  // 0xD8
    bool invertDir = false;            // 0xDC
};

class CameraTrigger : public TriggerBase {
public:
    explicit CameraTrigger(const CameraTriggerInstanceDesc& desc);
    ~CameraTrigger() override;
    // Slot 4: while active, the camera follows the newest occupant's
    // state: a mode is built when the occupant enters an allowed state and
    // dropped when it enters an excluded one; the spline modes below this
    // trigger's own get stick panning back.
    bool Update(float dt) override;
    void OnEnter(Entity* entity) override;
    void OnExit(Entity* entity) override;
    bool IsDebugDisplayed() const override;
    // Slot 46: attached to a parent entity, the splines are looked up again
    // among the parent's objects (same names).
    void SetAttachParent(Entity* parent) override;
    // Removes this trigger's camera mode from the game camera and frees it
    // (0x002169C0, called by the camera when it drops the mode).
    void ReleaseCameraMode();
    // Lets entities other than the players trip the trigger and keep its mode
    // (BismarqueAI::Attach does it to the strafe triggers).
    void AcceptAnyEntity()
    {
        m_playersOnly = false;
        m_state &= ~kCamTrig_PlayersOnly;
    }

    // Camera states an occupant can be in (allowed / excluded masks).
    enum CameraState : uint32_t {
        kCamState_Ground = 1,
        kCamState_Air    = 2,
        kCamState_Climb  = 4,
        kCamState_Crawl  = 8,
    };
    // The camera state of `entity`: characters from their state machine,
    // wheeled vehicles on the ground or in the air, other vehicles always on
    // the ground. False for anything else (0x0021612C).
    static bool CameraStateOf(Entity* entity, uint32_t& state);

private:
    // Builds this trigger's camera mode for `entity` and pushes it on the
    // game camera (0x00215D98).
    void BuildCameraMode(Entity* entity);
    // Takes the mode off the camera again (0x002163A8).
    void DeactivateCamera(Entity* entity);
    // Gives every spline mode on the camera its stick panning back.
    static void AllowSplinePanning(entity::GameCamera* camera, const void* except);

    enum TriggerCameraFlags : uint32_t {
        kCamTrig_Built    = 0x80000000u,   // a spline mode was built
        kCamTrig_Active   = 0x40000000u,   // the mode is on the camera
        kCamTrig_Resolved = 0x20000000u,   // the splines were looked up under their parent
        kCamTrig_PlayersOnly = 0x10000000u,   // only players keep the mode (the default)
    };

    uint16_t m_allowedStates;          // 0x1AC
    uint16_t m_excludedStates;         // 0x1AE
    uint32_t m_behavior;               // 0x1B0
    uint32_t m_state = kCamTrig_PlayersOnly;   // 0x1B4 (top bits: TriggerCameraFlags)
    void* m_cameraMode = nullptr;      // 0x1B8
    float m_easeIn;                    // 0x1BC
    float m_easeOut;                   // 0x1C0
    // Spline behaviour: position/target splines and the parent object hash.
    void* m_splinePos = nullptr;       // 0x1C4
    void* m_splineTgt = nullptr;       // 0x1C8
    uint32_t m_splineParent = 0;       // 0x1CC
    // Track behaviour.
    ape::Vec3 m_offsetPos{};           // 0x1C4
    float m_offsetRot[2] = {};         // 0x1D0
    float m_fov = 0.0f;                // 0x1D8
    bool m_invertDir = false;          // 0x1DC
};

EntityDef* CreateCameraTriggerDef(ape::xml::XmlElement* root, ape::xml::XmlElement* elem,
                                  const EntityDefDesc& loader, const EntityDef* parent);
EntityPlacement* ParseCameraTriggerPlacement(ape::xml::XmlElement* root, ape::xml::XmlElement* elem,
                                             const char* name);

} // namespace objects
} // namespace sly

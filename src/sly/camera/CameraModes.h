// openTIT - The simpler camera modes (anim, fixed, ortho, shooter).
#pragma once

#include "sly/camera/CameraMode.h"
#include "sly/camera/CameraSprings.h"
#include "sly/entity/EntityInterfaces.h"

namespace ape::world { class ApeCameraDef; class ApeObj; class ApeSplineInstance; }

namespace sly {
namespace camera {

// Builds a camera basis looking along `forward` (normalised), keeping the
// world Y axis up unless the direction is (nearly) vertical, where Z is used.
// The translation of `out` is left alone (0x000FD040).
void LookAlong(const ape::Vec3& forward, ape::Matrix34& out);
// Turns the direction `from` toward `to` by at most `maxAngle` radians
// (clamped to 0..pi); the result is a unit vector (0x001007D0). Used by the
// cameras, the characters and the vehicles.
void BlendDirection(ape::Vec3& out, const ape::Vec3& from, const ape::Vec3& to, float t);
void RotateTowards(float maxAngle, ape::Vec3& out, const ape::Vec3& from, const ape::Vec3& to);
// Keeps the direction `dir` between two pitch angles (radians, either order,
// limited to +-89 degrees) by turning it away from straight up and straight
// down (0x00101958).
void ClampDirectionPitch(float pitchA, float pitchB, ape::Vec3& out, const ape::Vec3& dir);
// Point of the segment [a, b] closest to `point` (0x000FD1A0).
ape::Vec3 ClosestPointOnSegment(const ape::Vec3& a, const ape::Vec3& b, const ape::Vec3& point);

// "Anim" (type 5, vtable 0x00B13AE0, 0x0C bytes): shows the camera's own
// animated world object (an ApeCameraInstance driven by a cutscene).
class AnimCameraMode : public CameraMode {
public:
    explicit AnimCameraMode(GameCamera* owner) : CameraMode(owner) {}
    // @func 0x00748A88 AnimCameraMode::~AnimCameraMode
    // @func 0x007494C8 AnimCameraMode::~AnimCameraMode (deleting)
    ~AnimCameraMode() override = default;
    // @func 0x00749478 AnimCameraMode::GetType
    int32_t GetType() const override { return 5; }
    // @func 0x00749480 AnimCameraMode::GetName
    const char* GetName() const override { return "Anim"; }
    void Update(float dt, CameraViewState& view) override;
    // The view is taken again once the animation has moved this frame.
    // @func 0x0074948C AnimCameraMode::PostUpdate
    void PostUpdate(float dt, CameraViewState& view) override { Update(dt, view); }

    bool useAnimFov = true;   // 0x09
};

// "Fixed" (type 3, vtable 0x00B13B38, 0x70 bytes): a placed view, optionally
// turned toward a target entity. Built by camera triggers.
class FixedCameraMode : public CameraMode {
public:
    explicit FixedCameraMode(GameCamera* owner) : CameraMode(owner) {}
    // The view `transform` (rotation and position), the field of view and
    // an optional followed entity (counted reference); depth of field off.
    FixedCameraMode(GameCamera* owner, const ape::Matrix34& view, float fieldOfView, Entity* follow);
    ~FixedCameraMode() override;
    // Moves the view (rotation and position).
    void SetView(const ape::Matrix34& view);
    // Depth of field: on/off, blur passes, blend, range and focus distance.
    // @func 0x0074D1F8 FixedCameraMode::SetDepthOfField
    void SetDepthOfField(bool enabled, float blendAlpha, float range, float focus, uint8_t iterations)
    {
        dofEnabled = enabled;
        dofIterations = iterations;
        dofBlendAlpha = blendAlpha;
        dofRange = range;
        focusDistance = focus;
    }
    // @func 0x0074961C FixedCameraMode::GetType
    int32_t GetType() const override { return kCamMode_Fixed; }
    // @func 0x00749624 FixedCameraMode::GetName
    const char* GetName() const override { return "Fixed"; }
    void Update(float dt, CameraViewState& view) override;
    // @func 0x00749630 FixedCameraMode::GetTarget
    Entity* GetTarget() const override { return target; }

    ape::Matrix34 transform{};       // 0x10
    float fov = -1.0f;               // 0x50 negative: keep the current one
    Entity* target = nullptr;        // 0x54 counted reference
    bool dofEnabled = false;         // 0x58 bit 31
    uint8_t dofIterations = 0;       // 0x58 bits 23-30
    float dofBlendAlpha = 0.0f;      // 0x5C
    float dofRange = 0.0f;           // 0x60
    float focusDistance = 0.0f;      // 0x64
};

// "Ortho" (type 13, vtable 0x00B13F70, 0x80 bytes): a fixed offset from a
// vehicle, oriented by the vehicle definition's ortho camera block.
class OrthoCameraMode : public CameraMode {
public:
    // 0x00113608
    OrthoCameraMode(float fov, GameCamera* owner, Entity* target);
    ~OrthoCameraMode() override;
    // @func 0x0074986C OrthoCameraMode::GetType
    int32_t GetType() const override { return kCamMode_Ortho; }
    // @func 0x00749874 OrthoCameraMode::GetName
    const char* GetName() const override { return "Ortho"; }
    void Update(float dt, CameraViewState& view) override;
    // @func 0x00749880 OrthoCameraMode::GetTarget
    Entity* GetTarget() const override { return target; }
    // Replaces the followed entity (0x001138D8 is the Track mode's copy).
    void SetTarget(Entity* entity);
    // Reads offset, up vector and field of view from the target (0x001134D8).
    void LoadFromTarget();

    ape::Matrix34 transform{};                  // 0x10
    float fov = -1.0f;                          // 0x50
    Entity* target = nullptr;                   // 0x54
    ape::Vec3 offset{ 0.0f, 2.0f, 0.0f, 0.0f }; // 0x60 from the target to the camera
    ape::Vec3 up{ 0.0f, 0.0f, 1.0f, 0.0f };     // 0x70
};

// "Shooter" (type 12, vtable 0x00B13F18, 0x70 bytes): the camera of the
// on-rails shooting sections, carried along a spline with the orientation of
// a placed camera definition.
class ShooterCameraMode : public CameraMode {
public:
    explicit ShooterCameraMode(GameCamera* owner);   // 0x00112BC8
    ~ShooterCameraMode() override = default;
    // @func 0x00749858 ShooterCameraMode::GetType
    int32_t GetType() const override { return kCamMode_Shooter; }
    // @func 0x00749860 ShooterCameraMode::GetName
    const char* GetName() const override { return "Shooter"; }
    void Update(float dt, CameraViewState& view) override;
    void Finish() override;
    // Offset from the spline start to the camera definition (height only) (0x00113458).
    void ComputeOffset();

    ape::world::ApeSplineInstance* spline = nullptr;   // 0x0C
    ape::world::ApeCameraDef* cameraDef = nullptr;     // 0x10
    ape::Vec3 offset{};                  // 0x20
    float progress = 0.0f;               // 0x30 0..1 along the spline
    float field_34 = -1.0f;              // 0x34 NOTE: never read here
    float speed = 5.0f;                  // 0x38
    uint32_t segment = 0;                // 0x3C point index bracketing the progress
    ape::Vec3 aimOffset{};               // 0x40 used while following the game camera
    bool followCamera = false;           // 0x50
    float speedScale = 1.0f;             // 0x54
    float rewindStop = 0.0f;             // 0x58 rewinding ends at this progress
    bool rewinding = false;              // 0x5C
    float rampTimer = 0.0f;              // 0x60 speed ramps up while positive
    float rampTime = 5.0f;               // 0x64
};

// "Crawl" (type 10, vtable 0x00B13D48, 0x80 bytes): the close camera of the
// crawl spaces. Shows a placed view with a shallow depth of field and lets the
// right stick pan it; left alone for a while it glances around on its own.
class CrawlCameraMode : public CameraMode {
public:
    explicit CrawlCameraMode(GameCamera* owner) : CameraMode(owner) {}
    // Placed at `view` for `player` (the character crawling): keeps the
    // camera's field of view to put back and draws the first idle limit
    // from Camera.Crawl.IdleTimeMinMax.
    CrawlCameraMode(GameCamera* owner, const ape::Matrix34& view, Entity* player);
    // @func 0x00748C1C CrawlCameraMode::~CrawlCameraMode
    // @func 0x00749780 CrawlCameraMode::~CrawlCameraMode (deleting)
    ~CrawlCameraMode() override = default;
    // @func 0x0074976C CrawlCameraMode::GetType
    int32_t GetType() const override { return kCamMode_Crawl; }
    // @func 0x00749774 CrawlCameraMode::GetName
    const char* GetName() const override { return "Crawl"; }
    void Update(float dt, CameraViewState& view) override;
    void UpdateStage2(float dt, CameraViewState& view) override;
    // Pulls the near plane in while active and restores it afterwards.
    void Activate() override;
    void Deactivate() override;
    void Finish() override;

    // Pan states (flags bits 29-30).
    enum PanState : uint8_t { kPan_Stick = 0, kPan_Glance = 1 };

    ape::Matrix34 transform{};       // 0x10
    float panTargetPitch = 0.0f;     // 0x50 degrees
    float panTargetYaw = 0.0f;       // 0x54 degrees
    float panPitch = 0.0f;           // 0x58
    float panYaw = 0.0f;             // 0x5C
    Entity* player = nullptr;        // 0x60
    float savedFov = 0.0f;           // 0x64 put back on the camera when deactivated
    float savedNear = 0.0f;          // 0x68 near plane of the main view before activation
    float idleLimit = 0.0f;          // 0x6C
    float idleTime = 0.0f;           // 0x70
    bool lookLocked = false;         // 0x74 bit 31 (toggled by the pad)
    PanState panState = kPan_Stick;  // 0x74 bits 29-30
};

// "Spotlight" (type 8, vtable 0x00B13EB8, 0xE0 bytes): the player steers a
// searchlight entity with the right stick and the camera rides on it.
class SpotlightCameraMode : public CameraMode {
public:
    explicit SpotlightCameraMode(GameCamera* owner) : CameraMode(owner) {}
    // Remembers where the light is and puts the camera at the definition's
    // offset from it, turned by the definition's rotation (0x00111FE0).
    SpotlightCameraMode(GameCamera* owner, Entity* user, Entity* light);
    // Puts the searchlight back where it was.
    ~SpotlightCameraMode() override;
    // @func 0x0074983C SpotlightCameraMode::GetType
    int32_t GetType() const override { return kCamMode_Spotlight; }
    // @func 0x00749844 SpotlightCameraMode::GetName
    const char* GetName() const override { return "Spotlight"; }
    void Update(float dt, CameraViewState& view) override;
    // Stick steering (slot 5).
    void UpdateStage2(float dt, CameraViewState& view) override;
    // @func 0x00749850 SpotlightCameraMode::GetTarget
    Entity* GetTarget() const override { return field_C0; }

    Entity* player = nullptr;          // 0x0C
    Entity* spotlight = nullptr;       // 0x10
    ape::Matrix34 savedSpotlight = { { 1, 0, 0, 0 }, { 0, 1, 0, 0 }, { 0, 0, 1, 0 }, { 0, 0, 0, 0 } };   // 0x20
    ape::Vec3 field_60{};              // 0x60
    ape::Matrix34 transform = { { 1, 0, 0, 0 }, { 0, 1, 0, 0 }, { 0, 0, 1, 0 }, { 0, 0, 0, 0 } };        // 0x70
    float pitchSpeed = 0.0f;           // 0xB0
    float yawSpeed = 0.0f;             // 0xB4
    Entity* field_C0 = nullptr;        // 0xC0 reported as the target. NOTE: role unknown
};

// "Default" (type 11, vtable 0x00B13B90 + 0x00B13BE4 at +0x0C, 0x410 bytes;
// it mixes in the entities' +0x17C listener interface at +0x0C):
// the follow camera of the player characters. It keeps two sets of
// CameraSettings (current and target, blended), a stack of setting
// overrides pushed by character states and triggers, and Havok probe
// bodies/phantoms for collision.
// Update stages: Update (0x00101CC0), UpdateStage2 (0x00102BE8), UpdateStage3 (0x00104508).
class DefaultCameraMode : public CameraMode, public entity::EntityInterface17C {
public:
    static constexpr int kMaxOverrides = 17;

    // Follows `entity` (may be null) with two probe bodies and two phantoms
    // in the physics world (0x000FF0D8).
    explicit DefaultCameraMode(GameCamera* owner, Entity* entity = nullptr);
    ~DefaultCameraMode() override;
    // @func 0x00749638 DefaultCameraMode::GetType
    int32_t GetType() const override { return kCamMode_Default; }
    // @func 0x00749640 DefaultCameraMode::GetName
    const char* GetName() const override { return "Default"; }
    void Deactivate() override;
    void ResetSettings() override;
    bool Tick(float dt, CameraViewState& view) override;
    // Stage 1 (0x00101CC0): eye from the probe, settings blended toward the
    // resolved ones, depth of field, focus easing and the final look
    // direction at the current distance.
    void Update(float dt, CameraViewState& view) override;
    // Stage 2 (0x00102BE8): stick, TurnToward and heading-follow steering of
    // the look direction; eye placed behind the focus.
    void UpdateStage2(float dt, CameraViewState& view) override;
    // Stage 3 (0x00104508): probe bodies driven toward the locator and eye;
    // the view taken from the probe frame of the last step.
    void UpdateStage3(float dt, CameraViewState& view) override;
    // Takes over from `previous`: settings resolved, focus and probe placed
    // at the previous view (slot 8, 0x00105F90).
    void ActivateFrom(const CameraViewState& previous) override;
    // Starts behind the target at the home pitch, from the camera's current
    // field of view (slot 7, 0x00104F80); after StartToward it looks that way
    // instead.
    void Activate() override;
    // PC: the next Activate() looks along `direction` (its pitch is not taken)
    // rather than the way the target faces.
    void StartToward(const ape::Vec3& direction) { startDirection = direction; }
    const char* GetDebugText() override;
    // @func 0x0074964C DefaultCameraMode::GetTarget
    Entity* GetTarget() const override { return target; }
    // Slot 17: empty.
    // @func 0x001066FC DefaultCameraMode::Slot17
    virtual void Slot17() {}
    // Slot 18, also reached through the listener interface (0x00106B80).
    void OnStep(const void* info) override;

    // Follows `entity` and takes its camera settings (0x000FEEBC).
    void SetTarget(Entity* entity);
    // Target settings from the followed character or vehicle definition, or
    // the tuning defaults (0x000FEACC).
    void LoadTargetSettings();
    // Gives the probe bodies and phantoms the target's collision group (0x000FE828).
    void UpdateCollisionFilter();
    // Secondary target (lock-on): switches the target field of view (0x00106700).
    void SetSecondaryTarget(Entity* entity);
    // Settings overrides; entries flagged keepOnTop (CameraSettings::field_78)
    // stay above unflagged ones (0x000FEF54 / 0x001071CC). The bottom entry is
    // never removed.
    void PushOverride(CameraSettings* settings, bool keepOnTop);
    CameraSettings* RemoveOverride(CameraSettings* settings);
    // The target settings with every override applied in stack order (0x000FE3E8).
    void ResolveSettings(CameraSettings& out) const;
    // @func 0x001071C4 DefaultCameraMode::SetField214
    void SetField214(bool value) { field_214 = value; }
    // Frame looking at `focus` from `eye`'s distance, with the direction's
    // pitch kept inside the current angle limits; returns the distance (0,
    // leaving `out` alone, when the two points meet) (0x00101A60).
    float ClampedLookAt(const ape::Vec3& eye, const ape::Vec3& focus, ape::Matrix34& out) const;
    // Turns the camera toward `direction` (pitch kept inside the angle
    // limits); the turn takes longer the larger the angle, scaled by
    // Camera.Default.ColMaxAngularVelocity (0x00106FB8). NOTE: called by the
    // characters and the level AI.
    void TurnToward(const ape::Vec3& direction);
    // Keeps probe body A on probe body B's axis, between 0.5 and the probe
    // length from B; an existing link gets the new length (0x000FE050).
    void UpdateProbeLink();
    // Probe length from `distance` (kept within 0.5..16, plus 1): stretches
    // body B's capsule and its link to body A when it changes (0x00104310).
    void SetProbeLength(float distance);
    // Whether anything but the probe bodies overlaps phantom B placed at
    // probe body B; false for dt <= 0 (0x001016A0).
    bool ProbeBlocked(float dt);
    // Puts probe body A at rest on the target's locator, then the probe
    // toward `eye` (0x00105360).
    void ResetProbe(const ape::Vec3& eye, bool place);
    // Moves the probe bodies toward the camera position `eye` (0x00103AC0).
    void MoveProbeTo(const ape::Vec3& eye, bool place);
    // Computes wantedFocus from the target's locator, look-ahead and the
    // soft height limits (0x00100C18).
    void UpdateFocus(float dt);
    // When the eye, or the first obstacle between the target and the eye,
    // is within 2 units of the target, tries twelve headings around the
    // target for a clear spot at the current distance and moves `eye`
    // there (0x00105610).
    void FindClearEye(ape::Vec3& eye);

    ape::Vec3 startDirection{};          // PC: see StartToward; zero when not set
    Entity* target = nullptr;            // 0x10 counted
    void* probeBodyA = nullptr;          // 0x14 physics::Body at the target (sphere)
    void* probeBodyB = nullptr;          // 0x18 physics::Body at the camera (capsule toward A)
    void* probeLink = nullptr;           // 0x1C constraint joining the two (see UpdateProbeLink)
    // 0x20 far end of body B's capsule in its own frame, where it is joined
    // to body A; z is the probe length.
    float probeEndX = 0.0f;              // 0x20
    float probeEndY = 0.0f;              // 0x24
    float probeLength = 7.0f;            // 0x28
    uint32_t collisionFilter = 0;        // 0x30
    // Probe frame cached by OnStep: the positions of probe bodies B (0x40)
    // and A (0x50), body B's frame (0x60..0x9F) and how far A lies ahead of
    // B along B's z axis (0xA0).
    ape::Vec3 probeBPosition{};          // 0x40
    ape::Vec3 probeAPosition{};          // 0x50
    ape::Matrix34 probeFrame{};          // 0x60
    float probeSpan = 0.0f;              // 0xA0
    int32_t probeContacts = 0;           // 0xA4 contacts kept this step (cleared after every tick)
    float stretchTime = 0.0f;            // 0xA8 how long the probe has been past its length (UpdateStage3)
    float relinkCooldown = 0.0f;         // 0xAC time before the probe may be snapped back again
    // 0xB0 the locator position whose height the focus keeps while the
    // target is in the air (see UpdateFocus); refreshed whenever
    // followHeight is set.
    ape::Vec3 heightAnchor{};            // 0xB0
    bool followHeight = false;           // 0xC0 focus height follows the target this frame
    bool field_C1 = false;               // 0xC1 set on activation, cleared after every tick
    // 0xD0 the view frame of the last frame; its z axis is compared with the
    // wanted direction by TurnToward.
    ape::Matrix34 viewFrame = { { 1, 0, 0, 0 }, { 0, 1, 0, 0 }, { 0, 0, 1, 0 }, { 0, 0, 0, 0 } };
    void* phantomA = nullptr;            // 0x110
    ape::Vec3 focus{};                   // 0x120 point the camera looks at
    ape::Vec3 wantedFocus{};             // 0x130 focus point computed this frame (UpdateFocus)
    uint32_t field_150 = 0;              // 0x150 bit 31 cleared on activation. NOTE: meaning unknown
    // 0x170 view frame stored on activation; its z axis is the probe
    // direction used when body B sits on body A.
    ape::Matrix34 lastView = { { 1, 0, 0, 0 }, { 0, 1, 0, 0 }, { 0, 0, 1, 0 }, { 0, 0, 0, 0 } };
    float lastStickTime = 0.0f;          // 0x1B0 frame clock total time of the last stick input
    Entity* secondaryTarget = nullptr;   // 0x1B8 (not counted)
    float dofDistance = 100.0f;          // 0x1BC eased depth-of-field focus distance (Target.DOF.*)
    ape::Vec3 lastLocator{};             // 0x1D0 anchored locator position of the last focus update
    ape::Vec3 locatorVelocity{};         // 0x1E0 smoothed velocity of lastLocator (look-ahead)
    float angleInterp = 0.0f;            // 0x1F0
    ape::Vec3 wantedDirection{};         // 0x200 TurnToward
    float turnTime = -1.0f;              // 0x210 TurnToward
    bool field_214 = false;              // 0x214
    int32_t overrideCount = 0;           // 0x218
    CameraSettings* overrides[kMaxOverrides] = {};   // 0x21C
    CameraSettings current;              // 0x260
    CameraSettings targetSettings;       // 0x2E0
    SpringFloat dtSpring;                // 0x360 smooths the frame time
    float smoothingTime = 0.0f;          // 0x380
    // 0x390 eases the focus offset (posAdjust plus look-ahead, in the
    // target's heading frame) toward the wanted one; value at 0x3A0.
    SpringVec3 focusOffset;
    ape::Vec3 probeDirection{};          // 0x3F0 direction the contact normals are measured against
    // 0x400 the largest -dot(probeDirection, normal) of the contacts behind
    // probeFarLimit this step.
    float probeFacing = 0.0f;
    void* phantomB = nullptr;            // 0x404
    float probeFarLimit = 0.0f;          // 0x408 contacts this far along the probe count for probeFacing
};

// Settings of the over-the-shoulder camera (Camera.Shoulder.*).
struct ShoulderSettings {
    void LoadDefaults();               // 0x001072BC
    ape::Vec3 offset{};                // 0x00
    ape::Vec3 colOffset{};             // 0x10 collision probe position
    float fov = 0.0f;                  // 0x20
};

// "Shoulder" (type 14, vtable 0x00B13C18, 0x60 bytes): over the target's
// shoulder, with a sphere phantom probing for walls.
class ShoulderCameraMode : public CameraMode {
public:
    ShoulderCameraMode(GameCamera* owner, Entity* target);   // 0x00107320
    ~ShoulderCameraMode() override;
    // @func 0x00749654 ShoulderCameraMode::GetType
    int32_t GetType() const override { return kCamMode_Shoulder; }
    // @func 0x0074965C ShoulderCameraMode::GetName
    const char* GetName() const override { return "Shoulder"; }
    void Update(float dt, CameraViewState& view) override;
    void Activate() override;
    void ActivateFrom(const CameraViewState& previous) override;
    bool Tick(float dt, CameraViewState& view) override;
    // Field of view in degrees, kept within 1..179.
    void SetFov(float fov);

    ShoulderSettings settings;         // 0x10
    Entity* target = nullptr;          // 0x40 (not counted)
    // 0x44 the probe state: the view moves to the collision position while
    // the sweep from the target to the shoulder position is blocked.
    enum BlockState : uint8_t { kBlock_Free = 0, kBlock_EaseIn = 1, kBlock_Held = 2, kBlock_EaseOut = 3 };
    uint8_t blockState = kBlock_Free;
    float blockTime = 0.0f;            // 0x48 time in the current block state
    void* phantom = nullptr;           // 0x4C Havok sphere phantom
    bool justActivated = false;        // 0x50 cleared after the first tick
};

// "Spline" (type 2, vtable 0x00B13CF0, 0x150 bytes): moves along a position
// spline while looking at a target, both tunable per spline through tags.
class SplineCameraMode : public CameraMode {
public:
    explicit SplineCameraMode(GameCamera* owner) : CameraMode(owner) {}
    // A camera moving along `positionSpline` and looking along
    // `targetSpline` (or at the target alone without one); the
    // Camera.Spline.* tuning values can be overridden by the position
    // spline's tag set 0x922D3BD1 (0x00108AF8).
    SplineCameraMode(GameCamera* owner, Entity* targetEntity, ape::world::ApeObj* positionSpline,
                     ape::world::ApeObj* targetSpline);
    ~SplineCameraMode() override;
    // @func 0x00749714 SplineCameraMode::GetType
    int32_t GetType() const override { return kCamMode_Spline; }
    // @func 0x0074971C SplineCameraMode::GetName
    const char* GetName() const override { return "Spline"; }
    void Finish() override;
    const char* GetDebugText() override;
    // @func 0x00749764 SplineCameraMode::GetTarget
    Entity* GetTarget() const override { return target; }
    // Starts at the spline point closest to the target (0x0010B0E4).
    void Activate() override;
    // Places and aims the camera along the splines (0x00109B38).
    void Update(float dt, CameraViewState& view) override;
    // Lets the player look around with the right stick (0x0010AD50).
    void UpdateStage2(float dt, CameraViewState& view) override;
    // Draws the splines (flag bit 0) (0x0010B348).
    void DebugDraw(uint32_t flags) override;
    // A blend-in starts the same way as a cut.
    // @func 0x00749728 SplineCameraMode::ActivateFrom
    void ActivateFrom(const CameraViewState& previous) override { (void)previous; Activate(); }
    // A null target also drops the look-at entity (0x00108A34).
    void SetTarget(Entity* entity);
    // 0x001089A8
    void SetLookAt(Entity* entity);
    // Eases trackPoint a tenth of the way towards `point`, or towards the
    // middle between it and the look-at entity while that middle stays
    // within 40 degrees of `point` seen from `view`'s position; without a
    // look-at entity trackPoint becomes `point` (0x00109878).
    void UpdateTrackPoint(const ape::Vec3& point, const ape::Matrix34& view);
    // The pan towards the tracked point with a target spline (part of Update).
    bool PanTowards(float dt, float param, const ape::Vec3& position, const ape::Vec3& toTrack,
                    CameraViewState& view);

    Entity* target = nullptr;                          // 0x0C
    Entity* lookAt = nullptr;                          // 0x10
    ape::world::ApeObj* positionSpline = nullptr;      // 0x14
    ape::world::ApeObj* targetSpline = nullptr;        // 0x18
    // 0x1C..0x3C: Camera.Spline.* tuning (tags 0xAF9EDBBD, 0x216839FB,
    // 0x000110AD, 0x216C76DA, 0x216C76E8, 0x66BCC076, 0x6A96433A, 0x492B3B23,
    // 0x492B3B31 of the position spline override them).
    float speedMax = 0.0f;                             // 0x1C
    float speedInterp = 0.0f;                          // 0x20
    float splineFov = 0.0f;                            // 0x24
    float panAngleMaxH = 0.0f;                         // 0x28
    float panAngleMaxV = 0.0f;                         // 0x2C
    float panResistance = 0.0f;                        // 0x30
    float panSpeedMax = 0.0f;                          // 0x34
    float panDampingH = 0.0f;                          // 0x38
    float panDampingV = 0.0f;                          // 0x3C
    float targetBlend = 0.0f;                          // 0x40 between the target spline and the target (tag 0x9A056C52)
    // 0x44/0x48 blend times into and out of the mode (from the splines'
    // tags; used by camera triggers without their own ease times).
    float easeIn = 0.0f;
    float easeOut = 0.0f;
    ape::Vec3 trackPoint{};                            // 0x50
    float t = 0.0f;                                    // 0x60
    float panV = 0.0f;                                 // 0x90 pitch pan (degrees)
    float panH = 0.0f;                                 // 0x94 yaw pan (degrees)
    float stickPitch = 0.0f;                           // 0xA0 degrees, from the right stick
    float stickYaw = 0.0f;                             // 0xA4 degrees
    // 0xB0: bit 31 stick panning locked, bit 30/28 stick panning allowed,
    // bit 29 placed. Tags 0x9C5022BE, 0x6199CD19 and 0x791455E7 set bits
    // 28, 27 and 26.
    uint32_t splineFlags = 0;
    ape::Vec3 field_70{};                              // 0x70 starts as the x axis
    float field_80 = 0.0f;                             // 0x80
    ape::Vec3 tagOffset{};                             // 0xC0 tags 0x2F3F8EDB/DC/DD
    ape::Vec3 field_D0{};                              // 0xD0 starts as the z axis
    // 0xE0 the last view placed (held while the mode is not set up).
    CameraViewState savedView{};
};

// "Binocucom" (type 6, vtable 0x00B13DA0, 0x2B0 bytes): Bentley's binocucom
// view. NOTE: only the small members are ported.
class BinocucomCameraMode : public CameraMode {
public:
    explicit BinocucomCameraMode(GameCamera* owner) : CameraMode(owner) {}
    // Starts the view at `viewPoint`'s world transform, or at the camera's
    // when there is none, then moves the eye to the player's head bone
    // (levelled to the world up axis), or without one to a point offset
    // from the player's position by Camera.Binocucom.OffsetY/OffsetZ.
    // Adds the photo targeting component to the player (0x0010BD88).
    BinocucomCameraMode(GameCamera* owner, Entity* player, const ape::world::ApeObj* viewPoint);
    // Drops the photo component, hides the photo GUI and turns the player
    // to where the binocucom looked (0x0010C3C8).
    ~BinocucomCameraMode() override;
    // @func 0x007497C4 BinocucomCameraMode::GetType
    int32_t GetType() const override { return kCamMode_Binocucom; }
    // @func 0x007497CC BinocucomCameraMode::GetName
    const char* GetName() const override { return "Binocucom"; }
    void Deactivate() override;
    // @func 0x007497D8 BinocucomCameraMode::GetTarget
    Entity* GetTarget() const override { return target; }
    // Becoming the top mode, by cut or blend, flags a restart of the view.
    // NOTE: meaning of zoomFlags bit 13 assumed.
    // @func 0x007497F0 BinocucomCameraMode::Activate
    void Activate() override { zoomFlags |= kZoom_Restart; }
    // @func 0x007497E0 BinocucomCameraMode::ActivateFrom
    void ActivateFrom(const CameraViewState& previous) override { (void)previous; zoomFlags |= kZoom_Restart; }
    // Counts requests to hold the zoom; returns true while any is held (0x0010D9B0).
    bool HoldZoom(bool hold);
    // The target of the photo component (kind 0) nearest the middle of the
    // view: only entities with type bit 2 or 3 the camera can see, at most
    // `maxAngle` radians off the view direction when that is positive
    // (0x0010C680). Null when there is none.
    Entity* FindTargetInView(float maxAngle) const;
    // Casts a ray of Camera.Binocucom.CollisionRange through the reticle:
    // the first entity hit (other than the player's gadget) becomes the
    // target and sets the collision distance to its position; without one
    // the first level body hit sets the distance (0 when nothing is hit).
    // True when an entity was found (0x0010C970).
    bool ProbeReticle();
    // Hands the view on, eases the focus distance towards the reticle
    // probe's distance and, on a restart with an auto-aim angle on the
    // gadget, turns the view onto the nearest photo target (0x0010CF90).
    void Update(float dt, CameraViewState& out) override;
    // Turns the view with the right stick (squared response, faster after
    // AngVelThresholdTime at full tilt, slower when zoomed in or when a
    // photo target is in the gadget's assist cone), keeps the pitch inside
    // the limits, keeps the eye at the head and zooms with the left stick
    // (0x0010D258).
    void UpdateStage2(float dt, CameraViewState& out) override;

    static constexpr uint16_t kZoom_Restart = 0x2000;
    static constexpr uint16_t kZoom_In = 0x8000;       // zooming in this frame
    static constexpr uint16_t kZoom_Out = 0x4000;      // zooming out this frame
    static constexpr uint16_t kZoom_InputModeMask = 0x1C00;
    // Six records of 0x50 bytes at 0xD0 set up by the constructor.
    // NOTE: role unknown (ease/smoothing state); only the set fields are named.
    struct Slot {
        uint32_t pad00[4] = {};
        float value10 = 1.0f;            // +0x10
        int32_t index14 = -1;            // +0x14
        uint32_t pad18[2] = {};
        int32_t index20 = -1;            // +0x20
        uint32_t pad24[7] = {};
        uint32_t value40 = 0;            // +0x40
        uint32_t value44 = 0;            // +0x44
        uint32_t pad48[2] = {};
    };
    Entity* player = nullptr;            // 0x0C
    int32_t headBone = -1;               // 0x10 player's head bone (name hash 0x0021C5E0), -1 none
    ape::Vec3 field_20{};                // 0x20
    ape::Matrix34 view{};                // 0x30 orientation and eye (zAxis: look direction)
    float fov = 0.0f;                    // 0x70 degrees
    ape::Vec3 angularVelocity{};         // 0x80 x: pitch, y: yaw (radians per second)
    Entity* target = nullptr;            // 0x90 entity being looked at
    float collisionDistance = 0.0f;      // 0x94 distance found by ProbeReticle
    float focusDistance = 0.0f;          // 0x98 eased towards collisionDistance
    ape::Vec4 field_A0{};                // 0xA0
    uint32_t field_B0 = 0;               // 0xB0
    int16_t zoomHolds = 0;               // 0xB4
    uint16_t zoomFlags = 0;              // 0xB6 bits 14-15 cleared by a new hold
    float savedFov = 0.0f;               // 0xB8
    float fullStickTime = 0.0f;          // 0xBC time the right stick has been held near full
    entity::EntityComponent* photoComponent = nullptr;   // 0xC0 added to the player
    Slot slots[6];                       // 0xD0
};

// Settings of the vehicle chase camera (Camera.Vehicle.*; vehicle definitions
// carry their own copy at +0x100). Console block of 0xA8 bytes.
struct VehicleChaseSettings {
    // From the tuning variables; the heading-return fields are left alone.
    void LoadTuningDefaults();

    float fov = 0.0f;                        // 0x00
    ape::Vec3 localLookAtOffset{};           // 0x10
    float horzInputRotScalar = 0.0f;         // 0x20
    float horzInputRotInterp = 0.0f;         // 0x24
    float lookAtXZInterp = 0.0f;             // 0x28
    float lookAtYUpInterp = 0.0f;            // 0x2C
    float lookAtYDownInterp = 0.0f;          // 0x30
    float gimbalRadius = 0.0f;               // 0x34
    float vertGimbalMin = 0.0f;              // 0x38
    float vertGimbalMax = 0.0f;              // 0x3C
    float vertGimbalRestShift = 0.0f;        // 0x40
    ape::Vec3 gimbalOffset{};                // 0x50
    float vertInputRotScalar = 0.0f;         // 0x60
    float vertInputRotAccelInterp = 0.0f;    // 0x64
    float vertInputRotVelInterp = 0.0f;      // 0x68
    float gimbalReturnInterp = 0.0f;         // 0x6C
    float colRadius = 0.0f;                  // 0x70
    float colFractHS = 0.0f;                 // 0x74
    float colInterp = 0.0f;                  // 0x78
    float colConeMin = 0.0f;                 // 0x7C
    float colMomentMax = 0.0f;               // 0x80
    float colRetract = 0.0f;                 // 0x84
    float headingReturnMinTimeDefault = 0.0f;   // 0x88
    float headingReturnMinTimeFwd = 0.0f;       // 0x8C
    float headingReturnMinTimeReverse = 0.0f;   // 0x90
    float headingReturnLowMaxRotSpeed = 0.0f;   // 0x94
    float headingReturnHighMaxRotSpeed = 0.0f;  // 0x98
    float headingReturnLowSin = 0.0f;           // 0x9C sine of the low angle
    float headingReturnHighSin = 0.0f;          // 0xA0 sine of the high angle
    float headingReturnFullSpeedElapsedTime = 0.0f;   // 0xA4
};
// Vehicle definition data the camera reads (definition +0x100, angles in
// degrees at +0x19C/+0x1A0 where the settings keep their sines).
struct VehicleCameraDesc {
    float fov;
    float pad04[3];
    ape::Vec3 localLookAtOffset;
    float values20[12];          // 0x20..0x4C
    ape::Vec3 gimbalOffset;      // 0x50
    float values60[15];          // 0x60..0x98
    float headingReturnLowAngle;    // 0x9C
    float headingReturnHighAngle;   // 0xA0
    float headingReturnFullSpeedElapsedTime;   // 0xA4
};

// "Vehicle" (type 7, vtable 0x00B13E00, 0x260 bytes): chase camera of the
// driving sections. A point ahead of the vehicle is followed (lookAt); the
// camera sits on a gimbal of radius gimbalRadius around it, turned by the
// right stick and returned behind the vehicle after a while without input.
// The view the player sees is that of a small dynamic sphere body pushed
// toward the wanted camera position every frame (bodyView), so the camera
// slides along walls instead of passing through them; a sphere phantom cast
// from the look-at point keeps the wanted position out of the level first.
class VehicleCameraMode : public CameraMode {
public:
    // Settings from the tuning variables, follows `vehicle` and builds the
    // collision phantom and body (0x0010DE30).
    explicit VehicleCameraMode(GameCamera* owner, Entity* vehicle = nullptr);
    ~VehicleCameraMode() override;
    // @func 0x00749800 VehicleCameraMode::GetType
    int32_t GetType() const override { return kCamMode_Vehicle; }
    // @func 0x00749808 VehicleCameraMode::GetName
    const char* GetName() const override { return "Vehicle"; }
    // @func 0x00749814 VehicleCameraMode::GetTarget
    Entity* GetTarget() const override { return target; }
    // Settings easing, look-at point and the gimbal at rest (0x0010EDD8).
    void Update(float dt, CameraViewState& view) override;
    // Stick input and the automatic heading return (0x0010F990).
    void UpdateStage2(float dt, CameraViewState& view) override;
    // Collision and the camera body; the view becomes the body's (0x00110E08).
    void UpdateStage3(float dt, CameraViewState& view) override;
    // Follows `entity` and takes its camera settings (0x0010DD60).
    void SetTarget(Entity* entity);
    // Slot 7: restarts the follow state and puts the collision body into the
    // world, at rest.
    void Activate() override;
    // Target settings from the vehicle definition, or the tuning defaults (0x0010DA30).
    void LoadTargetSettings();

    // Settings that are still easing are flagged in a bit set; these step one
    // flagged value toward its target and clear the flag once it arrived
    // (0x0010EB20 / 0x0010EBE8).
    static void EaseFlagged(float target, float rate, float dt, uint32_t* dirtyBits, uint32_t bit, float& value);
    static void EaseFlagged(float rate, float dt, uint32_t* dirtyBits, uint32_t bit, ape::Vec3& value,
                            const ape::Vec3& target);

    enum : uint32_t {
        kFlag_Restart  = 0x80000000u,   // snap the follow state at the next update
        kFlag_Collided = 0x40000000u,   // the phantom cast hit something last frame
    };

    uint32_t easingBits = 0;           // 0x0C one bit per settings value still easing
    VehicleChaseSettings settings;     // 0x10 values in use (eased toward goalSettings)
    VehicleChaseSettings goalSettings; // 0xB8
    ape::Vec3 lookAt{};                // 0x160 followed point
    ape::Vec3 lookAtGoal{};            // 0x170 localLookAtOffset placed on the vehicle
    ape::Vec3 cameraPosition{};        // 0x180 wanted camera position
    ape::Vec3 pushOffset{};            // 0x190 eased push away from what the cast hit
    ape::Vec3 back{};                  // 0x1A0 unit direction from lookAt to the camera
    float headingSpeed = 0.0f;         // 0x1B0 stick turn speed (degrees per second)
    ape::Vec3 gimbalLocal{};           // 0x1C0 camera offset in the heading frame
    float pitchSpeed = 0.0f;           // 0x1D0 stick pitch speed
    float pitchSmoothed = 0.0f;        // 0x1D4
    float pitch = 0.0f;                // 0x1D8 between vertGimbalMin and vertGimbalMax
    float idleTime = 0.0f;             // 0x1DC time without stick input
    float returnTime = 0.0f;           // 0x1E0 time the heading return has been running
    uint32_t flags1E4 = 0;             // 0x1E4 kFlag_*
    ape::Vec3 hitNormal{};             // 0x1F0 mean normal of the last cast's hits
    ape::Matrix34 bodyView = {{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}, {0, 0, 0, 0}};   // 0x200
    ape::Vec3 bodyVelocity{};          // 0x240 velocity given to the camera body
    Entity* target = nullptr;          // 0x250
    void* phantom = nullptr;           // 0x254 sphere phantom of colRadius (physics::Phantom)
    void* body = nullptr;              // 0x258 sphere body carrying the camera (physics::Body)

private:
    // Casts the phantom from lookAtGoal to the view position and moves the
    // view out of what it hits; true when something was hit (0x001104B8).
    bool Collide(float dt, CameraViewState& view);
};

// "Havok vehicle" (type 9, vtable 0x00B13E58, 0x110 bytes): uses Havok's
// vehicle follow camera (constructed in place at +0x10).
class HavokVehicleCameraMode : public CameraMode {
public:
    // Follows `vehicle` with the definition's two follow camera sets
    // (0x00111410).
    explicit HavokVehicleCameraMode(GameCamera* owner, Entity* vehicle = nullptr);
    ~HavokVehicleCameraMode() override;
    // @func 0x0074981C HavokVehicleCameraMode::GetType
    int32_t GetType() const override { return kCamMode_HavokVehicle; }
    // @func 0x00749824 HavokVehicleCameraMode::GetName
    const char* GetName() const override { return "Havok vehicle"; }
    // @func 0x00749834 HavokVehicleCameraMode::GetTarget
    Entity* GetTarget() const override { return target; }
    // Nothing to do in the second stage.
    // @func 0x00749830 HavokVehicleCameraMode::UpdateStage2
    void UpdateStage2(float dt, CameraViewState& view) override { (void)dt; (void)view; }
    // Places the view behind the vehicle (0x001119A8).
    void Update(float dt, CameraViewState& view) override;
    // 0x0011135C
    void SetTarget(Entity* entity);

    // One parameter set of the follow camera (hkp1dAngularFollowCam's
    // CameraSet on the console; VehicleHavokCameraGroup in the definition).
    // Positions are in the vehicle's "up space": x right, y up, z forward.
    struct FollowSet {
        ape::Vec3 position{};                         // camera position
        ape::Vec3 lookAt{0.0f, 0.0f, 1.0f, 0.0f};     // point looked at
        float fov = 50.0f;                            // degrees
        float speed = 10.0f;                          // vehicle speed this set applies at
        float velocityInfluence = 1.0f;               // pull of the travel direction on the heading
        float angularRelaxation = 3.5f;               // rate the heading follows (1/s)
    };

    Entity* target = nullptr;                       // 0x0C
    // 0x10 the follow camera (an hkp1dAngularFollowCam on the console):
    // the slow and fast sets and the camera heading about the world up.
    FollowSet sets[2];
    float heading = 0.0f;
    bool headingValid = false;
    ape::Matrix34 transform = { { 1, 0, 0, 0 }, { 0, 1, 0, 0 }, { 0, 0, 1, 0 }, { 0, 0, 0, 0 } };   // 0xD0
};

// "Track" (type 15, vtable 0x00B13FC8, 0xA0 bytes): follows a target at an
// offset.
class TrackCameraMode : public CameraMode {
public:
    explicit TrackCameraMode(GameCamera* owner) : CameraMode(owner) {}
    // Starts at the given offset (position in the frame, rotation in
    // radians about x / y) and field of view, following `follow`.
    TrackCameraMode(GameCamera* owner, Entity* follow, const ape::Vec3& offset, const float rotation[2], float fieldOfView,
                    bool invert);
    ~TrackCameraMode() override;
    // @func 0x00749998 TrackCameraMode::GetType
    int32_t GetType() const override { return kCamMode_Track; }
    // @func 0x007499A0 TrackCameraMode::GetName
    const char* GetName() const override { return "Track"; }
    void Update(float dt, CameraViewState& view) override;
    const char* GetDebugText() override;
    // @func 0x007499AC TrackCameraMode::GetTarget
    Entity* GetTarget() const override { return target; }
    // 0x001138D8
    void SetTarget(Entity* entity);

    // 0x10 frame the camera tracks along (the target's position, facing
    // along the spline the target climbs, if any).
    ape::Matrix34 frame = {{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}, {0, 0, 0, 1}};
    ape::Vec3 targetOffsetPos{};    // 0x50 offsetPos eases towards it
    ape::Vec3 offsetPos{};          // 0x60 camera position in the frame
    float targetOffsetRot[2] = {};  // 0x70
    // 0x78 radians: [0] about the frame's x axis, [1] about its y axis.
    float offsetRot[2] = {};
    float targetFov = 0.0f;         // 0x80
    float fov = 0.0f;               // 0x84
    Entity* target = nullptr;       // 0x88
    // 0x8C/0x90 extra side / up offsets, sprung back to zero
    // (Camera.Track.OffsetXDamping / OffsetYDamping).
    float sideOffset = 0.0f;
    float upOffset = 0.0f;
    bool invertDir = false;         // 0x94 bit 31: look against the spline's direction
};

// Orbit camera styles (tuning "Camera.Orbit.Mode.<style>.*").
enum OrbitStyle : uint8_t { kOrbit_Standard = 0, kOrbit_Sprint = 1 };

// "Orbit" (type 16, vtable 0x00B14020, 0xB0 bytes): orbits a target under
// stick control (the free camera of the debug menu). The focus point trails
// the target on springs; yaw and pitch turn with the right stick and swing
// back behind a moving target when the stick is left alone.
class OrbitCameraMode : public CameraMode {
public:
    OrbitCameraMode(GameCamera* owner, Entity* target, OrbitStyle style);   // 0x00114298
    ~OrbitCameraMode() override;
    // @func 0x007499B4 OrbitCameraMode::GetType
    int32_t GetType() const override { return kCamMode_Orbit; }
    // @func 0x007499BC OrbitCameraMode::GetName
    const char* GetName() const override { return "Orbit"; }
    // 0x00114650
    void Update(float dt, CameraViewState& view) override;
    // @func 0x007499C8 OrbitCameraMode::GetTarget
    Entity* GetTarget() const override { return target; }
    // Snaps to the target on the next update.
    // @func 0x001158E4 OrbitCameraMode::Activate
    void Activate() override { snap = true; }
    // 0x00114208
    void SetTarget(Entity* entity);

    Entity* target = nullptr;            // 0x0C
    // 0x10 height the focus is held at while a character target is in the
    // air (follows the target's height otherwise).
    float referenceY = 0.0f;
    ape::Vec3 focus{};                   // 0x20 smoothed point the camera orbits
    float xzOffset[2] = {};              // 0x30 focus - target (x, z), on a spring
    float xzVelocity[2] = {};            // 0x38
    float yOffset = 0.0f;                // 0x40 focus height above the held height, on a spring
    float yVelocity = 0.0f;              // 0x44
    ape::Vec3 lookAhead{};               // 0x50 look-at point relative to the focus
    ape::Vec3 gimbalLimit{};             // 0x60 radians (min pitch, max pitch, default pitch)
    float yaw = 0.0f;                    // 0x70 radians, starts at the target's heading
    float pitch = 0.0f;                  // 0x74 radians
    float angularVelocity[2] = {};       // 0x78 yaw, pitch (radians/s)
    float restAngle[2] = {};             // 0x80 yaw, pitch the camera swings back to
    ape::Vec3 gimbalOffset{};            // 0x90
    float radius = 0.0f;                 // 0xA0
    float fov = 0.0f;                    // 0xA4
    bool snap = true;                    // 0xA8 bit 31
    OrbitStyle style = kOrbit_Standard;  // 0xA8 bits 29-30
    // 0xA8 bits 27/28: pitch / yaw swing back to restAngle.
    bool returning[2] = {};              // [0] yaw (bit 27), [1] pitch (bit 28)
    // 0xA8 bit 26: toggled by the player's button 0x2000. NOTE: not read
    // by the update; its use is unknown.
    bool toggle26 = false;
};

// Blended settings of the strafe camera (console block of 0x40 bytes).
struct StrafeSettings {
    void LoadDefaults(float height);
    // Eases toward `target` at the target's rates (0x00115900).
    void BlendToward(float dt, const StrafeSettings& target);
    // Setters used on a strafe mode's target block (out of line on the
    // console, called by the Bismarque fight).
    // @func 0x00735A90 StrafeSettings::SetFov
    void SetFov(float value) { fov = value > 179.0f ? 179.0f : (value < 1.0f ? 1.0f : value); }
    // @func 0x00735AE0 StrafeSettings::SetGimbalRadius
    void SetGimbalRadius(float value) { gimbalRadius = value < 0.1f ? 0.1f : value; }
    // @func 0x00735B28 StrafeSettings::SetAngleHome
    void SetAngleHome(float value) { angleHome = value > 89.9f ? 89.9f : (value < -89.9f ? -89.9f : value); }
    // @func 0x00735B68 StrafeSettings::SetPosAdjust
    void SetPosAdjust(const float value[3]) { posAdjust = {value[0], value[1], value[2], posAdjust.pad}; }

    float interp = 0.0f;          // 0x00
    float fovInterp = 0.0f;       // 0x04
    float fov = 0.0f;             // 0x08
    ape::Vec3 posAdjust{};        // 0x10
    float gimbalRadius = 0.0f;    // 0x20
    float angleHome = 0.0f;       // 0x24
    float angleMin = 0.0f;        // 0x28
    float angleMax = 0.0f;        // 0x2C
    float height = 0.0f;          // 0x30 NOTE: camera height, from the creator
};

// "Strafe" (type 17, vtable 0x00B14078, 0xE0 bytes): keeps two entities in
// view side by side.
class StrafeCameraMode : public CameraMode {
public:
    StrafeCameraMode(float height, GameCamera* owner, Entity* subject, Entity* opponent);   // 0x00115B90
    ~StrafeCameraMode() override;
    // @func 0x007499D0 StrafeCameraMode::GetType
    int32_t GetType() const override { return kCamMode_Strafe; }
    // @func 0x007499D8 StrafeCameraMode::GetName
    const char* GetName() const override { return "Strafe"; }
    void Update(float dt, CameraViewState& view) override;
    bool Tick(float dt, CameraViewState& view) override;
    // Slot 17 (strafe only); empty.
    // @func 0x00116434 StrafeCameraMode::Slot17
    virtual void Slot17() {}
    // 0x00115B0C
    void SetSubject(Entity* entity);

    Entity* subject = nullptr;           // 0x0C
    Entity* opponent = nullptr;          // 0x10
    ape::Matrix34 transform = { { 1, 0, 0, 0 }, { 0, 1, 0, 0 }, { 0, 0, 1, 0 }, { 0, 0, 0, 0 } };   // 0x20
    StrafeSettings current;              // 0x60
    StrafeSettings target;               // 0xA0
};

} // namespace camera
} // namespace sly

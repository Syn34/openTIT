// openTIT - The effect kinds the FX manager plays (0x002EC2F8-0x002F5D6C).
//
// A play request (FxManager::Play, 0x002F0E0C) takes an effect description
// whose first word names the kind. Every description starts with the same
// head (kind, time scale, world object); the rest is kind specific. Script
// commands (FxObjShake, FxTrail), the actor effect lists and the sequencer
// keep such descriptions inside their own data and hand them over as is.
//
// Kinds (description hash -> class):
//   0x489EBD81 object shake       FxObjShakeEffect   (vtable 0x00B1D5A0, 0x84 bytes)
//   "TrailFX" trail              FxTrailEffect      (vtable 0x00B1D550, 0x100 bytes)
//   0xD0E940EF geometry display   FxGeoDisplayEffect (vtable 0x00B1D500, 0xD0 bytes)
//   "StreakFX" motion trail       FxMotionTrailEffect(vtable 0x00B1D578, 0x14 bytes)
//   "DelayFX" delayed copies     FxDelayEffect      (vtable 0x00B1D528, 0x9C bytes)
// The trail (update) and geometry display (drawing) are only partly ported.
#pragma once

#include "ape/core/ApeString.h"
#include "sly/game/FxManager.h"

namespace ape::world { class ApeDef; struct ApeSkeletonBone; }
namespace agl { class AglMaterial; }
namespace sly { namespace entity { class Entity; } }

#include "ape/math/ApeMath.h"

#include <cstdint>
#include <vector>

namespace ape { namespace world { class ApeObj; struct ApeSkeletonBone; class ApeGeomDef; } }

namespace sly {
namespace game {

enum FxEffectKind : uint32_t {
    kFx_ObjShake    = ape::NameHash("ObjShakeFX"),
    kFx_Trail       = ape::NameHash("TrailFX"),
    kFx_GeoDisplay  = 0xD0E940EFu,
    kFx_MotionTrail = ape::NameHash("StreakFX"),
    kFx_Delay       = ape::NameHash("DelayFX"),
};

// Head shared by every effect description.
struct FxEffectDesc {
    uint32_t kind = 0;                        // +0x00 FxEffectKind
    // +0x04 the owner's time scale (entity +0xD4, see FxEffect::value).
    float timeScale = 1.0f;
    ape::world::ApeObj* object = nullptr;     // +0x08 object the effect is attached to
};

// Object shake (the FxObjShake script command's block from its +0x20).
struct FxObjShakeDesc : FxEffectDesc {
    uint32_t bone = 0;                        // +0x0C bone (or child object) that shakes
    float duration = 1.0f;                    // +0x10 negative: until stopped
    float magnitude = 1.0f;                   // +0x14
    float startMagnitude = 0.0f;              // +0x18
    uint32_t falloffMode = ape::NameHash("Linear");  // +0x1C FxShakeFalloff
    float falloffStartTime = 0.0f;            // +0x20
    float angles[3] = {1.0f, 0.0f, 1.0f};     // +0x24 pitch, yaw, roll amplitude (degrees)
    float frequencies[3] = {4.0f, 6.5f, 2.5f};// +0x30 per axis (Hz)
    float offsets[3] = {};                    // +0x3C X/Y/Z offset
    float extra[8] = {};                      // +0x48 NOTE: further shape parameters
    float field_68 = 0.0f;                    // +0x68
    float cullDistance = -1.0f;               // +0x6C negative: the tuning default
    bool flags[4] = {};                       // +0x70 per axis "no oscillation", flag 3 unknown
};

// Fall-off curves of an object shake once falloffStartTime has passed.
enum FxShakeFalloff : uint32_t {
    kShakeFalloff_Linear      = ape::NameHash("Linear"),
    kShakeFalloff_Smooth      = ape::NameHash("Smooth"),  // "Smooth" (half sine)
    kShakeFalloff_Exponential = ape::NameHash("Exponential"),  // "Exponential" (squared)
    kShakeFalloff_ToStart     = ape::NameHash("Inverse"),  // NOTE: name unknown; blends towards startMagnitude
};

// Trail ribbon between two bones (the FxTrail script command's block from
// its +0x20). The ribbon's two edges follow the two bones (or child objects
// of those names), each edge point at `offsets` from its bone.
struct FxTrailDesc : FxEffectDesc {
    // +0x0C "Length": seconds of motion the ribbon shows (negative: as many
    // points as allowed).
    float length = 0.5f;
    float lifetime = 1.0f;                    // +0x10 "lifetime" (negative: endless)
    uint32_t texture = 0;                     // +0x14 "Texture"
    float wrap = 1.0f;                        // +0x18 "Wrap": texture repeats along the ribbon
    uint8_t color[4] = {0xFF, 0xFF, 0xFF, 0xFF}; // +0x1C "color" (RGBA)
    uint32_t blendMode = 2;                   // +0x20 "blendmode" index (Opaque, Replace, Blend, Additive, Subtractive)
    uint32_t bones[2] = {};                   // +0x24 "Bone1", "Bone2"
    ape::Vec3 offsets[2] = {};                // +0x30 "Offset1", "Offset2"
    ape::Vec3 pivots[2] = {};                 // +0x50 "Pivot1", "Pivot2"
    ape::Vec3 hints[2] = {};                  // +0x70 "Hint1", "Hint2"
    float alphaSpeed = 75.0f;                 // +0x90 "AlphaSpeed"
    // +0x94 attribute 0xC1C61801. NOTE: negative selects the
    // FX.Trail.PointAccelMax tuning value, hence the name.
    float pointAccelMax = -1.0f;
    float fadeTime = 0.05f;                   // +0x98 "FadeTime"
    float frameRate = -1.0f;                  // +0x9C "FrameRate" (negative: FX.Trail.FrameRate)
    bool objectSpace = false;                 // +0xA0 "ObjSpace"
    // +0xA1 attribute 0xCD7B5B32: the trail stays attached while the object
    // is hidden (otherwise it detaches; the parser warns about endless
    // trails with it set).
    bool keepWhenHidden = false;
    bool noDepthTest = false;                 // +0xA2 attribute "DisableZTest": depth compare "always"
    int32_t strips = 1;                       // +0xA4 attribute "Subdivisions": strips across the ribbon (1..7)
};

// Delayed copies.
struct FxDelayDesc : FxEffectDesc {
    ape::world::ApeObj* source = nullptr;   // +0x0C object the copies are made of (needs the same skeleton)
    bool hideOriginal = false;              // +0x10
    uint16_t historySize = 0;               // +0x12 frames kept (at least 1)
    uint16_t copyCount = 0;                 // +0x14 (at most 8)
    struct Copy { float delay; float alpha; };
    Copy copies[8] = {};                    // +0x18
    bool ownGeometry = false;               // +0x58 the copies get their own geometry definition
};

// Motion trail: the object is drawn into the motion trail post-process.
struct FxMotionTrailDesc : FxEffectDesc {
    float timeStep = 0.016f;                  // +0x0C clamped to the effect's limits
    float alpha = 0.75f;                      // +0x10 tint alpha
    uint32_t pad14[3] = {};
    float tint[3] = {1.0f, 1.0f, 1.0f};       // +0x20
    uint32_t pad2C = 0;
    float params[6] = {};                     // +0x30 copied to the effect (+0x70..+0x84)
    float distance = 0.0f;                    // +0x48 squared into the effect (+0x88)
    bool drawHidden = false;                  // +0x4C also while the object is hidden
    bool children = false;                    // +0x4D also the geometry children
};

// -- the effect classes ------------------------------------------------------------

// Object shake: rotates a bone (or the object) with up to three sine waves
// whose amplitude follows the fall-off curve.
class FxObjShakeEffect : public FxEffect {
public:
    explicit FxObjShakeEffect(const FxObjShakeDesc& desc);
    ~FxObjShakeEffect() override;
    // Slot 2: queues the shake on the game world's callback list 3.
    void Slot2(float dt) override;
    void KillIfAttachedTo(ape::world::ApeObj* object) override;
    void SetValueIfAttachedTo(ape::world::ApeObj* object, float newValue) override;
    // Advances the shake by `dt` and poses the bone (0x002F4A38).
    void Tick(float dt);

    ape::world::ApeObj* attachedTo = nullptr;          // +0x0C
    ape::world::ApeObj* child = nullptr;               // +0x10 child object named like the bone
    ape::world::ApeSkeletonBone* bone = nullptr;       // +0x14
    ape::world::ApeSkeletonBone* parentBone = nullptr; // +0x18
    float elapsed = 0.0f;                              // +0x1C
    float duration = 0.0f;                             // +0x20
    float magnitude = 0.0f;                            // +0x24
    float startMagnitude = 0.0f;                       // +0x28
    uint32_t falloffMode = 0;                          // +0x2C
    float falloffStartTime = 0.0f;                     // +0x30
    float angles[3] = {};                              // +0x34 radians
    float frequencies[3] = {};                         // +0x40
    float offsets[3] = {};                             // +0x4C
    float extra[8] = {};                               // +0x58
    float field_78 = 0.0f;                             // +0x78
    float cullDistanceSq = 0.0f;                       // +0x7C
    bool flags[4] = {};                                // +0x80
};

// Trail ribbon between two bones: a ring of edge point pairs sampled at the
// trail frame rate, drawn as triangle strips that fade towards the old end.
class FxTrailEffect : public FxEffect {
public:
    static constexpr uint16_t kMaxPoints = 0x240;

    // One sample: the two edge points; w is the point's alpha weight.
    struct Point {
        ape::Vec4 edge[2];
    };

    enum Flags : uint16_t {
        kFlag_StaggerMask    = 0x0060,  // creation counter & 3
        kFlag_Hint0          = 0x0080,  // hints[0] is not zero
        kFlag_Hint1          = 0x0100,  // hints[1] is not zero
        kFlag_StripsMask     = 0x0E00,  // strips across the ribbon (1..7)
        kFlag_Detached       = 0x1000,  // no longer follows the object
        kFlag_DetachOnExpiry = 0x2000,  // finite life no longer than the trail length
        kFlag_KeepWhenHidden = 0x4000,
        kFlag_ObjectSpace    = 0x8000,  // points are kept relative to the object
    };
    static constexpr int kStripsShift = 9;

    explicit FxTrailEffect(const FxEffectDesc& desc);
    ~FxTrailEffect() override;
    // Slot 2: samples the bones at the trail frame rate and ages the trail.
    void Slot2(float dt) override;
    // Slot 3: draws the ribbon (and the debug outline).
    void Update() override;
    void KillIfAttachedTo(ape::world::ApeObj* object) override;
    void SetValueIfAttachedTo(ape::world::ApeObj* object, float newValue) override;

    // Lets go of the object: the trail keeps its points (moved to world space
    // when they were object relative) and fades out over its full length.
    void Detach();

    ape::Vec3 offsets[2] = {};                    // +0x10 edge points in bone space
    ape::Vec3 pivots[2] = {};                     // +0x30
    ape::Vec4 rotations[2] = {};                  // +0x50 last bone rotations (quaternions)
    ape::Vec3 pivotPositions[2] = {};             // +0x70 last pivot positions
    ape::Vec3 hints[2] = {};                      // +0x90
    float edgeSpeed[2] = {};                      // +0xB0 distance each edge travels per sample
    float frameInterval = 1.0f;                   // +0xB8 seconds per sample
    float lifetime = 0.0f;                        // +0xBC seconds left (FLT_MAX: endless)
    float stepTime = 0.0f;                        // +0xC0 time not yet sampled
    float alphaSteps = 0.0f;                      // +0xC4 samples per unit of alpha (1 / alphaSpeed)
    float pointAccel = 0.0f;                      // +0xC8 pointAccelMax per sample
    float fadeTime = 0.0f;                        // +0xCC
    float wrap = 1.0f;                            // +0xD0
    ape::world::ApeObj* attachedTo = nullptr;     // +0xD4
    agl::AglMaterial* material = nullptr;         // +0xD8
    uint8_t color[4] = {};                        // +0xDC
    int16_t boneIndex[2] = {-1, -1};              // +0xE0
    ape::world::ApeObj* boneObject[2] = {};       // +0xE4 child objects used without a bone
    uint16_t flags = 0;                           // +0xEC Flags
    uint16_t capacity = 0;                        // +0xEE points in the ring
    uint16_t end = 0;                             // +0xF0 next point written
    uint16_t start = 0;                           // +0xF2 oldest point
    uint32_t sampleCount = 0;                     // +0xF4 samples taken since detaching
    Point* points = nullptr;                      // +0xF8

private:
    // Frame of edge `edge`: its bone (model space) or child object, in world
    // space or, for object space trails, relative to `world` (0x002EFBF0).
    ape::Matrix34 EdgeFrame(const ape::Matrix34& world, int edge) const;
    // Appends one sample (dropping the oldest when the ring is full).
    void PushPoint(const ape::Vec3& a, const ape::Vec3& b);
    uint16_t PointCount() const { return uint16_t(end >= start ? end - start : end + capacity - start); }
    int StripCount() const { return (flags & kFlag_StripsMask) >> kStripsShift; }
};

// Geometry display. NOTE: on the console the definition name sits at +0x08
// (where the other descriptions keep the attached object), the entity at
// +0x0C, the offset matrix at +0x10, the bone name at +0x14 and the bone
// flag at +0x18.
struct FxGeoDisplayDesc : FxEffectDesc {
    const char* geomDefName = nullptr;        // geometry definition shown
    entity::Entity* entity = nullptr;         // entity it is shown on
    const ape::Matrix34* offset = nullptr;    // placement on the bone (identity without one)
    const char* boneName = nullptr;           // bone of the entity's skeleton (none: the entity)
    bool boneFlag = false;                    // NOTE: kept with the bone, meaning unknown
};

// "FXAnimControlGeoDisplay": draws the triangles of a geometry definition
// on an entity's bone (or the entity), revealed in proportion to `reveal`.
class FxGeoDisplayEffect : public FxEffect {
public:
    explicit FxGeoDisplayEffect(const FxEffectDesc& desc);
    ~FxGeoDisplayEffect() override;
    // Slot 2: while the entity's combat component has bit 31 of its word
    // +0x28 set the reveal is cleared for three more frames, otherwise at once.
    void Slot2(float dt) override;
    // Slot 3 (0x002ECE10): draws the revealed triangles (the innermost
    // `reveal` share) at the bone or entity frame times the offset.
    void Update() override;

    ape::world::ApeDef* geomDef = nullptr;      // +0x0C
    entity::Entity* entity = nullptr;           // +0x10 (one reference held)
    float reveal = 0.0f;                        // +0x14 share of the triangles drawn
    void* vertices = nullptr;                   // +0x18 32-byte vertices copied from the mesh
    uint32_t vertexCount = 0;                   // +0x1C
    uint16_t* indices = nullptr;                // +0x20 triangle list
    uint32_t stripLength = 0;                   // +0x24 (triangles = stripLength - 2)
    ape::Matrix34 offset{};                     // +0x30
    uint8_t clearFrames = 0;                    // +0x70
    const ape::world::ApeSkeletonBone* bone = nullptr;  // +0x74 or null
    bool boneFlag = false;                      // +0x78

private:
    // 0x002EC2F8: copies the vertices of the definition's first mesh and
    // turns its strip into a triangle list sorted from the centre outwards.
    void CopyMesh(ape::world::ApeDef* def);
};

// Delayed copies ("FXDly%02d_<name>"): clones of the object that replay its
// recorded transforms and poses a little later.
class FxDelayEffect : public FxEffect {
public:
    static constexpr int kMaxCopies = 8;

    explicit FxDelayEffect(const FxDelayDesc& desc);
    ~FxDelayEffect() override;
    // Slot 2: records this frame's transform and pose and shows each copy at
    // the newest record that is at least its delay old.
    void Slot2(float dt) override;
    void KillIfAttachedTo(ape::world::ApeObj* object) override;
    void SetValueIfAttachedTo(ape::world::ApeObj* object, float newValue) override;

    ape::world::ApeObj* attachedTo = nullptr;   // +0x0C
    ape::world::ApeObj* source = nullptr;       // +0x10 object the copies follow
    ape::world::ApeGeomDef* ownDef = nullptr;   // +0x14 the copies' own geometry definition
    bool hideOriginal = false;                  // +0x18 bit 0
    uint8_t copyCount = 0;                      // +0x18 bits 1-5
    uint16_t boneCount = 0;                     // +0x18 bits 6-15
    uint16_t historySize = 1;                   // +0x1A
    uint16_t writeIndex = 0;                    // +0x1C
    uint16_t oldestIndex = 0;                   // +0x1E
    std::vector<ape::Matrix34> transforms;      // +0x24 per record
    std::vector<ape::Matrix34> poses;           // +0x28 per record and bone
    std::vector<float> times;                   // +0x2C per record
    float elapsed = 0.0f;                       // +0x30
    FxDelayDesc::Copy copySettings[kMaxCopies] = {};   // +0x34
    ape::world::ApeObj* copies[kMaxCopies] = {};       // +0x74
    bool ownGeometry = false;                   // +0x94

private:
    void CreateCopies();
};

// Motion trail (see FxMotionTrailDesc).
class FxMotionTrailEffect : public FxEffect {
public:
    explicit FxMotionTrailEffect(const FxMotionTrailDesc& desc);
    ~FxMotionTrailEffect() override;
    // Slot 3: queues the object (and its children when asked) for the trail.
    void Update() override;
    // Slot 5: ends the effect and switches the post-process off.
    void Stop() override;
    void KillIfAttachedTo(ape::world::ApeObj* object) override;
    void SetValueIfAttachedTo(ape::world::ApeObj* object, float newValue) override;

    ape::world::ApeObj* attachedTo = nullptr;   // +0x0C
    bool drawHidden = false;                    // +0x10
    bool children = false;                      // +0x11

private:
    void QueueObject(ape::world::ApeObj* object);
};

// Applies a pending switch of the motion trail post-process (0x01068841 /
// 0x01068840) to the main view; called once per frame.
void ApplyMotionTrailState();

// Draws `object` into the motion trail mask this frame: 0x005A1548 pushed
// on the game world's draw call buffer (+0x1285E8).
void QueueMotionTrailDraw(ape::world::ApeObj* object);

} // namespace game
} // namespace sly

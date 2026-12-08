// openTIT - <Projector> component (type 0x14, vtable 0x00B1C680, 0x290
// bytes): a texture projector fixed to a part of the owner (the sentry
// light's beam, spot lights, gobos). Each frame it places a record of the
// world renderer's projector pool (the projection frame, its extent, texture
// and colour). An optional light source block describes the visible light
// volume (a cone or a tube mesh) and, for cone sources, the volume the
// sentry light uses to spot the player: once the player stands in it the
// projector switches to its alert colours and the game records an alert
// event.
#pragma once

#include "sly/components/ComponentDescs2.h"
#include "sly/entity/Entity.h"

#include "agl/AglTypes.h"
#include "ape/math/ApeMath.h"
#include "ape/xml/ApeXml.h"

#include <cstdint>

namespace ape::world { class ApeObj; struct ApeProjector; }
namespace agl { class AglTexture; struct AglRenderCallbackList; class AglRenderTarget; }

namespace sly {
namespace components {

using RenderProjector = ape::world::ApeProjector;

// Index mesh of a light volume (0x40 bytes on the console). The two vertex
// buffers (24 bytes per vertex) are filled by the light volume renderer.
struct LightVolumeMesh {
    // Primitive types. NOTE: names assumed from the index layouts.
    static constexpr uint32_t kPrim_TriangleList  = 5;
    static constexpr uint32_t kPrim_TriangleStrip = 6;

    uint32_t primitive = 0;              // +0x00
    agl::AglMemBlock vertices[2];        // +0x04 / +0x14
    agl::AglMemBlock indices;            // +0x24 16-bit indices
    uint32_t field_34 = 1;               // +0x34 NOTE: always 1, meaning unknown
    uint16_t indexCount = 0;             // +0x38
    uint16_t vertexCount = 0;            // +0x3A
    uint16_t field_3C = 0;               // +0x3C

    // Releases the three buffers (0x0028D6F8; queued on the light volume
    // call buffer so the renderer is done with them first).
    static void FreeBuffers(void* mesh);
};

// What the light volume renderer draws for one projector (0x98 bytes, kept
// in the component from +0x1D0 and copied into the light volume call
// buffer each frame).
struct LightVolumeDraw {
    // +0x00 Frame of a tube volume (its z axis runs against the beam). The
    // pad lanes carry values: tube volumes keep the far end's radius ratio in
    // xAxis.pad and the volume's length in yAxis.pad; cone volumes keep the
    // apex in the three axis pads and the rim radius in translation.pad,
    // with the rim circle's two axes in xAxis / zAxis and its centre in
    // translation.
    ape::Matrix34 frame{};
    float alpha = 1.0f;                  // +0x40 visibility times flicker
    LightVolumeMesh mesh;                // +0x44 view of the component's mesh
    float fadeDist = 0.0f;               // +0x84 distance along the beam where the fade starts
    float fadeRange = 0.0f;              // +0x88 length of the fade
    agl::AglTexture* texture = nullptr;  // +0x8C
    ape::xml::Color8 color{};            // +0x90
    uint16_t segments = 12;              // +0x94 around the volume (12..32)
    uint16_t rings = 2;                  // +0x96 along it (8 with a texture)
};

// The light volume renderer: the draw and release call buffers and the
// callback that draws the queued volumes after the world's instances.
// Level start (0x0028BDB0): creates the buffers and registers the callback.
void LightVolumeLevelStart();
// The world renderer's callback list the light volumes are drawn from.
// NOTE: on the console the list lives in the world renderer (0x0119582C,
// run by 0x00575C34, not ported); it is kept here until that code is.
agl::AglRenderCallbackList& LightVolumeRenderCallbacks();
// Frame start of the projectors' light volumes (0x0028E320): runs the queued
// releases, then queues a draw of every drawn projector's volume.
void QueueLightVolumes();
// After the instance render pass of the main view (0x0028D7B0): queues the
// world's visible projectors (ape::world::SubmitProjectors) and keeps only
// the drawn projectors whose record made it into the queue, in queue order;
// each gets its volume's frame and strength for the light volume renderer.
void PlaceLightVolumes(const agl::AglRenderTarget* view);

class ProjectorComponent : public entity::EntityComponent {
public:
    // Flag byte +0x1C8.
    enum Flags : uint8_t {
        kFlag_FrameDirty = 0x40,   // cone apex/axis follow the projector record again
        kFlag_ShapeDirty = 0x80,   // cone angle changed (extent or scale)
    };

    // 0x0025D370
    explicit ProjectorComponent(const ProjectorComponentDesc* desc);
    // 0x00289AA8 / 0x00289D7C
    ~ProjectorComponent() override;
    // Slot 5 (0x007642A0): places the projector at once.
    void OnOwnerSpawned(entity::Entity* owner) override;
    // Slot 6 (0x0028AC68): places the record, flickers and watches for the player.
    void Update(float dt) override;
    // Slot 11 (0x0028BBD0): switches the component and shows/hides it with it.
    void SetOption(bool value) override;
    // Slot 12 (0x0028BB84): shows or hides the projection.
    void SetVisible(bool visible, bool immediate) override;

    // 0x00289DC4: alert or normal colours (projection and light source).
    void SetAlert(bool alert);
    // 0x0028BC28: the projection's angle in degrees (perspective: field of
    // view, orthographic: twice the value as width and height). Ignored
    // unless positive.
    void SetConeAngle(float degrees);
    // 0x0028A590: depth of the projection beyond its near plane; the light
    // fade distances scale with it.
    void SetLength(float length);
    // 0x0028A300: `entity` stands in the light cone (its body checked at two
    // heights (its physics capsule), or its world object's bounding sphere).
    bool ContainsEntity(entity::Entity* entity);

    // Pose overrides used by the entity code (fields +0x60/+0x80/+0xAC).
    void SetPose(const ape::Vec3& position, const ape::Vec4& rotation);
    const ape::Vec3& BaseOffset() const { return baseOffset; }
    const ape::Vec3& BaseAngles() const { return baseAngles; }
    // Projection scale (+0xA8); 0 hides the projection.
    void SetScale(float value);
    // Alpha byte of the current colour, mirrored into the record.
    void SetColorAlpha(uint8_t alpha);

    RenderProjector* Record() const;

    // Projectors that were placed this frame (0x01057770, at most 64,
    // count 0x01057870); emptied by ResetDrawList (0x0028BF1C).
    static constexpr uint32_t kMaxDrawn = 64;
    static void ResetDrawList();
    static uint32_t DrawnCount();
    static ProjectorComponent* Drawn(uint32_t index);
    // Keeps the drawn projectors whose record is in the world's projector
    // queue, in queue order (part of 0x0028D7B0).
    static void MatchDrawListToQueue();
    // The volume's frame for the light volume renderer (part of 0x0028D7B0).
    void PlaceLightVolume(float intensity);

    // -- the description's values -------------------------------------------
    uint32_t projection = 0;             // 0x18 ProjectionKind
    float aspect = 0.0f;                 // 0x1C perspective aspect ratio
    float depth = 0.0f;                  // 0x20 |far - near| of the description
    float extentX = 0.0f;                // 0x24 width / FOV
    float extentY = 0.0f;                // 0x28 height / aspect ratio
    float extra2C = 0.0f;                // 0x2C desc valueBC. NOTE: meaning unknown
    float extra30 = 0.0f;                // 0x30 desc valueC0. NOTE: meaning unknown
    float coneWidthScale = 0.0f;         // 0x34 desc valueC4: scales the cone width when positive
    ape::xml::Color8 alertColor{};       // 0x38
    ape::xml::Color8 normColor{};        // 0x3C
    ape::xml::Color8 sourceAlertColor{}; // 0x40
    ape::xml::Color8 sourceNormColor{};  // 0x44
    ape::xml::Color8 color{};            // 0x48 current projection colour
    int32_t bone = -1;                   // 0x4C part bone
    ape::world::ApeObj* partObject = nullptr;   // 0x50 part sub-object (preferred over the bone)
    // -- pose ------------------------------------------------------------------
    ape::Vec3 position{};                // 0x60 offset from the part
    ape::Vec3 baseOffset{};              // 0x70 offset of the description
    ape::Vec4 rotation{};                // 0x80 quaternion relative to the part
    ape::Vec3 baseAngles{};              // 0x90 Euler angles of the description (degrees)
    float pivotX = 0.0f;                 // 0xA0 "PivotOffset": the point the
    float pivotY = 0.0f;                 // 0xA4   projection shrinks towards
    float scale = 1.0f;                  // 0xA8 "Scale"
    bool poseSet = false;                // 0xAC position/rotation are absolute
    bool useOwnerRotation = false;       // 0xAD the owner's rotation replaces the part's
    // -- light direction: from the second part's point to the first's -------
    int32_t lightBone = -1;              // 0xB0 "LightPart"
    ape::world::ApeObj* lightObject = nullptr;    // 0xB4
    ape::Vec3 lightOffset{};             // 0xC0
    int32_t lightTargetBone = -1;        // 0xD0
    ape::world::ApeObj* lightTargetObject = nullptr;   // 0xD4
    ape::Vec3 lightTargetOffset{};       // 0xE0
    int32_t recordHandle = -1;           // 0xF0 slot in the projector pool
    LightVolumeMesh volume;              // 0xF4 light volume (cone or tube)
    // -- light source (0x140..0x1C8) -----------------------------------------
    ProjectorComponent* self = this;     // 0x140
    ape::world::ApeObj* targetObject = nullptr;   // 0x144 "TargetPart" sub-object
    int32_t targetBone = -1;             // 0x148 "TargetPart" bone
    ape::Matrix34 fixedTargetFrame{};    // 0x150 part source: target frame used while sourceFixed
    bool sourceFixed = false;            // 0x190 NOTE: never set here; stops the target tracking
    uint32_t sourceKind = kProjectorSource_None;   // 0x194 ProjectorSourceKind
    float fadeDist = 0.0f;               // 0x198 base light fade distance
    float fadeRange = 0.0f;              // 0x19C
    // Kind 0 (part source).
    int32_t sourceBone = -1;             // 0x1A0
    ape::world::ApeObj* sourceObject = nullptr;   // 0x1A4
    ape::Vec3 sourceOffset{};            // 0x1A8
    ape::Vec3 sourceVec{};               // 0x1B4
    float sourceRadius = 0.0f;           // 0x1C0
    // Kinds 1/2 (cone and tube sources). NOTE: on the console these share
    // the storage of the part source fields above.
    float sourceScale = 1.0f;            // 0x1A0 scale of the volume
    ape::Vec3 coneApex{};                // 0x1A4
    ape::Vec3 coneAxis{};                // 0x1B0 unit, pointing into the cone
    float coneCos2 = 0.0f;               // 0x1BC cos^2 of the half angle
    float coneSin2 = 0.0f;               // 0x1C0 sin^2 of the half angle
    float coneInvSin = 0.0f;             // 0x1C4
    // Offset of the tracked target point in the target part's space. NOTE:
    // the console reads it from +0x1B4, which the cone fields overwrite;
    // kept apart (zero) here.
    ape::Vec3 targetOffset{};
    uint8_t sourceFlags = 0;             // 0x1C8 Flags
    LightVolumeDraw draw;                // 0x1D0 light volume as drawn
    bool visible = true;                 // 0x270
    bool checkAlert = false;             // 0x271
    bool alerted = false;                // 0x272
    bool flickerEnable = false;          // 0x273
    float flickerMin = 1.0f;             // 0x274
    float flickerMax = 1.0f;             // 0x278
    float flickerPeriod = 1.0f;          // 0x27C
    float flickerTimer = 0.0f;           // 0x280
    float flicker = 1.0f;                // 0x284 current intensity (scales the colour's alpha)
    float flickerTarget = 1.0f;          // 0x288
    float flickerRate = 0.0f;            // 0x28C

private:
    // 0x0025D114: index buffer of a cone (apex plus `rings` vertices along
    // each of `segments` spokes).
    static void BuildConeMesh(LightVolumeMesh& mesh, uint32_t rings, uint32_t segments);
    // 0x0025CF78: index buffer of an open tube (`rings` + 1 circles of
    // `segments` vertices) as one triangle strip.
    static void BuildTubeMesh(LightVolumeMesh& mesh, uint32_t rings, uint32_t segments);
    // 0x0028AAE0: moves the flicker intensity toward a new random target
    // every period.
    void UpdateFlicker(float dt);
    // 0x0028A630: world frame of the projector.
    ape::Matrix34 ComputeTransform() const;
    // 0x00289EC0: refreshes the cone apex/axis and angle terms when dirty.
    void UpdateConeShape();
    // 0x0028A0E8: a sphere (xyz centre, w radius) touches the light cone.
    bool ConeContainsSphere(const ape::Vec4& sphere);
    // Anim event listener (0x0028BD40): "Projection_Scale" events set the scale.
    static void AnimEventCallback(float value, void* unused, ProjectorComponent* projector, const char* event);
    void AddToDrawList();
    void RemoveFromDrawList();
};

} // namespace components
} // namespace sly

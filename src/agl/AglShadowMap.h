// openTIT - Agl shadow maps: cascade settings and the shadow map object.
#pragma once

#include "agl/AglRenderTarget.h"
#include "ape/math/ApeBounds.h"
#include "agl/AglStencilShadow.h"

#include <atomic>
#include <cstdint>
#include <vector>

namespace agl {

class AglRenderTarget;
class AglShadowMap;
class AglTopology;

// Shadow settings: the cascades of the sun's shadow map and the light that
// casts them. On the console this is also the renderer's hook object
// (agl::AglRenderHook): the world creates the derived class
// AglSunShadowSettings (vtable 0x00B24228) with its two cascades and
// installs it as the render hook. A static instance of the vtable 0x00B23D50
// class serves as global default settings.
class AglShadowSettings : public AglRenderHook {
public:
    static constexpr int kMaxCascades = 4;

    enum Flags : uint8_t {
        // NOTE: named after the level code that sets it when the sun light
        // changes; the deferred shadow draw then adds a half strength pass
        // over the pixels whose stencil holds 0x40.
        kFlag_Dirty     = 0x20,
        // Debug view: the cascades are not rendered; the shadow pass shows
        // the casters' boxes as seen from the light instead.
        kFlag_DebugView = 0x40,
        // The cascades were rendered this frame (cleared when the render
        // frame ends); the deferred shadows are only drawn after that.
        kFlag_Rendered  = 0x80,
    };

    AglShadowSettings();
    // NOTE: on the console this is the abstract base (vtable 0x00B23CF8) of two
    // settings classes (0x00B24158, 0x00B23D50) whose own destructors
    // (0x0079E9A4/0x007A3AD8, 0x0079E9E4/0x007A2390) add nothing.
    // @func 0x007A22D4 AglShadowSettings::~AglShadowSettings
    // @func 0x007A22E4 AglShadowSettings::~AglShadowSettings (deleting)
    // Copies in the derived settings classes (a third one, vtable
    // 0x00B24228, has the same empty destructor):
    // @func 0x0079E9A4 AglShadowSettings::~AglShadowSettings (subclass 0x00B24158)
    // @func 0x0079E9E4 AglShadowSettings::~AglShadowSettings (subclass 0x00B23D50)
    // @func 0x007A342C AglShadowSettings::~AglShadowSettings (subclass 0x00B24228)
    // @func 0x007A3AD8 AglShadowSettings::~AglShadowSettings (deleting, subclass 0x00B24158)
    // @func 0x007A2390 AglShadowSettings::~AglShadowSettings (deleting, subclass 0x00B23D50)
    // @func 0x007A3CB8 AglShadowSettings::~AglShadowSettings (deleting, subclass 0x00B24228)
    ~AglShadowSettings() override = default;

    // Slot 3 (hook installed): sets up the position-only vertex layout of
    // the shadow casters and lets every cascade create its surfaces.
    void OnInstall() override;
    // Slot 4 (the scene draw's render hook call): renders the cascades
    // once per frame, then draws the deferred shadows into the view.
    void OnFrame() override;
    // End of the render frame: clears kFlag_Rendered, flips every
    // cascade's job buffer and starts its next caster list.
    void OnRenderEnd() override;
    // Slot 5: fits every cascade to the view being drawn. 'worldBounds'
    // holds the scene's box (minimum, maximum).
    void PrepareView(const AglRenderTarget& view, const ape::Vec3* worldBounds);
    // Slot 2: draws the deferred shadows into the bound view. NOTE: pure
    // virtual on the console except in AglSunShadowSettings.
    virtual void DrawShadows() {}

    // Renders the queued casters of every cascade into the depth target.
    void RenderCascades();
    // Lays the shadows over the view being drawn (or the debug view).
    void ComposeShadows();
    // One full screen pass of the deferred shadows: every cascade's slice
    // of the depth range is shaded through its shadow map.
    void DrawDeferredShadowPass(uint32_t variantFlags, float strength);
    // Light space boxes of the casters, drawn over the view (debug view).
    void DrawDebugView();
    // Marks the pixels inside a box (min, max) placed with 'transform' in
    // the stencil (front faces behind the scene count up, back faces down).
    void DrawCasterBox(const ape::Aabb& box, const ape::Matrix34& transform) const;

    // Slots 6/7: the shadow range (distance covered by the cascades).
    // @func 0x007A2330 AglShadowSettings::SetRange
    virtual void SetRange(float value) { range = value; }
    // @func 0x007A2328 AglShadowSettings::Range
    virtual float Range() const { return range; }

    // Installs the cascades (at most four).
    void SetCascades(AglShadowMap* const* maps, uint8_t count);
    // Deferred shadow fragment program variant (index into the
    // ShadowMap_DeferredShadow* table) for a cascade.
    int GetDeferredVariant(uint32_t flags, int cascade) const;

    enum VariantFlags : uint32_t {
        kVariant_Soft     = 1,   // fewer taps, "_OFRF" programs
        kVariant_NoFilter = 2,   // "_ONF" program
    };

    AglShadowMap* cascades[kMaxCascades] = {};   // 0x04
    uint8_t cascadeCount = 0;                    // 0x14
    int32_t fitMode = 0;                         // 0x18: cascade fitting (0: slice corners, else bounding sphere)
    AglRenderTarget* renderTarget = nullptr;     // 0x1C: the depth target the cascades share
    // 0x20 sunDirection (default straight down) and 0x30 sunColor: AglRenderHook.
    // Depth offset of the casters: slope factor and (in units of the depth
    // format's precision) constant bias; no offset when both are zero.
    float field_40 = 1.0f;
    // NOTE: the game's sun animation calls this the light intensity, but
    // the cascade pass uses it as the constant depth bias.
    float intensity = 0.0015f;                   // 0x44
    // 0x48..0x50: filter offsets of the soft variants, divided by a
    // cascade's depth extent ("gps_vShadowParams1"); the soft variants are
    // used while 0x4C or 0x50 is non-zero.
    float field_48 = 2.0f;
    float field_4C = 0.0f;
    float field_50 = 0.0f;
    float range = 50.0f;                         // 0x54
    float field_58 = 5.0f;
    int32_t mode = 1;                            // 0x5C shadow mode (the game uses 0 and 1)
    uint8_t flags = kFlag_Dirty;                 // 0x60
    // Caster jobs still running (the cascade pass waits for zero).
    std::atomic<uint32_t> field_80{0};
    // Written by the game's sun light presets. NOTE: past the end of the
    // 0x100-byte console object; their meaning is unknown.
    float value100 = 0.0f;
    float value108 = 0.0f;
    float value10C = 0.0f;
};

// The settings object the world creates with its shadow maps (vtable
// 0x00B24228); the level's sun light (levels::SunLightSettings) is this
// object, reached through the render hook.
class AglSunShadowSettings : public AglShadowSettings {
public:
    AglSunShadowSettings() = default;
    ~AglSunShadowSettings() override = default;
    void DrawShadows() override;
};

AglShadowSettings& GetShadowSettings();
// Vertex layout of the shadow casters (float3 position, set up when the
// shadow settings are installed as the render hook).
const AglVertexDecl* GetShadowCasterVertexDecl();
void InitShadowSettings();
// State of the cascade pass (depth offset from `settings`, depth test and
// writes, no blending, back faces culled, colour writes off) and back.
void BeginShadowCasterState(const AglShadowSettings& settings);
void EndShadowCasterState();

// Per-view values the shadow settings work out for their cascades
// (AglShadowSettings::PrepareView; a stack record on the console).
struct alignas(16) AglShadowViewInfo {
    ape::Matrix44 invProjection;     // +0x00: clip to camera space
    // +0x40: screen texture coordinates and depth (u, v, z) to world space
    // (the clip-from-texture matrix times the inverse view-projection).
    ape::Matrix44 screenToWorld;
    ape::Matrix34 camera;            // +0x80: camera to world
    ape::Vec3 cameraPosition;        // +0xC0
    float zNear = 0.0f;              // +0xD0
    float shadowDepth = 0.0f;        // +0xD4: depth the cascades cover beyond the near plane
};

// One shadow caster queued for a cascade (a 64-byte record on the console,
// whose three axis rows and translation row carry the mesh, the material,
// a draw argument and a change key in their unused fourth lanes).
struct AglShadowCasterDraw {
    ape::Matrix34 world;                    // object to world
    const AglSubMesh* mesh = nullptr;
    const AglMaterial* material = nullptr;  // casts only when kFlag_20 (the part is shown) is set
    uint32_t drawArg = 0;                   // passed to the platform mesh path
    const void* matrixKey = nullptr;        // the matrix is uploaded again when this changes
    // PC: the skeleton's matrices of a skinned caster (the console's platform
    // mesh path finds them through the instance).
    const ape::Matrix34* bones = nullptr;
    uint32_t boneCount = 0;
};

// One object found to cast into a cascade (a 16-byte record on the console:
// the instance, its shadow mesh and the fade). The world's caster gather
// (ape/world/ApeShadowCasters.cpp) adds them; the debug view draws their
// boxes.
struct AglShadowCasterRecord {
    const ape::Matrix34* world = nullptr;   // the instance's world transform
    const ape::Aabb* localBounds = nullptr; // its definition's box
    const AglTopology* mesh = nullptr;      // the shadow mesh
    // 1 inside the shadow distance, falling to 0 over its last 5 units
    // (the world's caster draw shrinks the caster with it).
    float fade = 1.0f;
    // The instance's opacity (ApeObj::m_opacity; 0x80 and below: no shadow).
    uint8_t opacity = 0xFF;
    // Bone palette of a skinned instance (its skeleton's model matrices).
    const ape::Matrix34* bones = nullptr;
    uint32_t boneCount = 0;
};

// Record a cascade fills for the SPU caster job (two of them, at 0x500 and
// 0x580, selected by the cascade's buffer index).
struct alignas(16) AglShadowJobRecord {
    uint16_t viewport[4] = {};       // +0x00
    float zMin = 0.0f;               // +0x08
    float zMax = 1.0f;               // +0x0C
    ape::Matrix44 lightViewProjT;    // +0x10: transposed for the vertex constants
    float viewportScale[4] = {};     // +0x50: (w/2, -h/2, 1, 0)
    float viewportOffset[4] = {};    // +0x60: (x + w/2, y + h/2, 0, 0)
    bool field_70 = false;
};

// Abstract root of the shadow map classes (vtable 0x00B23CD0): slot 3 latches the frame (0x0052AA48), slots 4 and 7 are
// empty hooks. NOTE: the meaning of slots 4-7 is unknown.
class AglShadowCaster {
public:
    AglShadowCaster() = default;
    virtual ~AglShadowCaster();
    // Slot 2: creates the cascade's surfaces inside the settings' depth
    // target (called when the settings are installed as the render hook).
    virtual void Install(AglShadowSettings& settings) = 0;
    virtual void Slot4();
    // Slot 5: makes the caster programs current (static or skinned).
    virtual void Slot5() = 0;
    // Slot 7: refines the light frustum just fitted to the view slice whose
    // corners (camera space) are given; empty in the base classes.
    virtual void RefineLightFrustum(const ape::Vec4 corners[8], const ape::Matrix34& camera);
};

// Base of the shadow map object (vtable 0x00B24130); the shadow map class
// (vtable 0x00B23D28) adds the render pass.
class AglShadowMapBase : public AglShadowCaster {
public:
    AglShadowMapBase();
    ~AglShadowMapBase() override;
    void Install(AglShadowSettings& settings) override;
    void Slot5() override;

    void ToggleDebugView();
    // Starts a new frame of shadow casters.
    void Reset();
    // Slot 6: fits the cascade to its slice of the view and fills the job
    // record of the caster job.
    void PrepareView(const AglShadowSettings& settings, const AglShadowViewInfo& view,
                     const ape::Vec3* worldBounds);
    // Light frustum and receiver matrix of the cascade for a view (the
    // light frustum is kept while the settings hold kFlag_Rendered).
    void UpdateLightMatrices(const AglShadowSettings& settings, const AglShadowViewInfo& view,
                             const ape::Vec3* worldBounds);
    // Fits the light's orthographic projection around the cascade's slice
    // of the view and the scene's bounds.
    void FitLightFrustum(const ape::Vec3& lightDirection, int32_t mode, const AglShadowViewInfo& view,
                         const ape::Vec3* worldBounds);
    // Fills the job record of the current buffer.
    void FillJobRecord();
    // Draws the queued casters into the cascade (viewport already bound).
    void DrawCasters() const;
    // The world's caster draw: every caster record (at most 256) with its
    // transform shrunk by its opacity and fade, skinned through its bone
    // palette, each casting part of its shadow mesh with the caster
    // programs (viewport already bound).
    void DrawCasterRecords() const;
    // Whether anything was queued for this frame.
    bool HasCasters() const;
    // Queues a caster: its record, and one caster draw per part of its
    // shadow mesh (on the console the SPU caster job wrote these draws).
    void AddCaster(const AglShadowCasterRecord& record);
    // Makes the caster programs current: the skinned depth program for
    // meshes with a bone table, else the static one.
    static void BindCasterPrograms(const AglSubMesh* mesh);

    float splitStart = 0.0f;         // 0x04: part of the shadow range this cascade covers (0..1)
    float splitEnd = 0.0f;           // 0x08
    float splitNearDepth = 0.0f;     // 0x0C: the same as view depths
    float splitFarDepth = 0.0f;      // 0x10
    // Depth range of the light's projection around the view.
    float depthMin = 0.0f;           // 0x14
    float depthMax = 0.0f;           // 0x18
    // Viewport of the cascade inside the shared depth target: x, y, width, height.
    uint16_t viewport[4] = {};       // 0x1C
    ape::Matrix44 lightViewProj;     // 0x30: world to the cascade's light clip space
    AglFrustum lightFrustum;         // 0x70
    float depthExtent = 0.0f;        // 0x150: depth range of the light projection
    // 0x160: screen (u, v, depth) of the view to shadow map texture
    // coordinates, transposed for the vertex constants.
    ape::Matrix44 screenToShadow;
    // 0x1A0..0x200: the caster records of this frame (a 0x1000-byte render
    // stack block and its write cursor on the console, so at most 256).
    std::vector<AglShadowCasterRecord> casterRecords;
    AglSurface* depthView = nullptr;            // 0x280: the cascade's part of the depth target
    AglTextureImage* depthImage = nullptr;      // 0x284: sampled with depth compare
    AglTextureImage* rawDepthImage = nullptr;   // 0x288: the same memory read as plain depth
    // 0x28C. NOTE: named after its toggle; the caster job uses it to pick
    // one of the two job records, so it is more likely a buffer index.
    bool debugView = false;
    // 0x300/0x380: command block the SPU caster job recorded (call target
    // and the return jump to patch). Nothing records one on the PC.
    const void* jobBlock = nullptr;
    void* jobBlockReturn = nullptr;
    // 0x400..0x480: casters queued for this frame (at most 512 are drawn).
    std::vector<AglShadowCasterDraw> casterDraws;
    AglShadowJobRecord jobRecords[2];           // 0x500, 0x580
};

class AglShadowMap : public AglShadowMapBase {
public:
    AglShadowMap();
    // @func 0x0079E9B4 AglShadowMap::~AglShadowMap
    // @func 0x007A2338 AglShadowMap::~AglShadowMap (deleting)
    ~AglShadowMap() override = default;
    // Slot 5 (0x0052D938): the static caster programs.
    void Slot5() override { BindCasterPrograms(nullptr); }
    // Turns and stretches the light projection so the far end of the view
    // slice fills the shadow map along the view direction.
    void RefineLightFrustum(const ape::Vec4 corners[8], const ape::Matrix34& camera) override;

    float field_600 = 1.0f;          // 0x600: filter radius in texels of the deferred shadow
};

} // namespace agl

// openTIT - Agl post-process chain: the screen effects applied after a render target's scene.
//
// Every render target owns an AglPostProcChain with ten effects (thermal
// vision, bloom, depth of field, blur, radial blur, desaturation, screen
// warp, god rays, motion trail and bloom noise). Game code enables effects
// and sets their parameters; AglRenderTarget::RunPostProcess applies the
// active ones in chain order. The passes themselves (shader sets in
// AglPostProcShaders.h) draw full-screen quads with the scene as input.
#pragma once

#include "agl/AglTypes.h"

#include <cstdint>

namespace agl {

class AglTexture;

// Base of all effects (console vtable slots: 2 SetEnabled, 3 IsActive,
// 4 Apply, 5 CopySettings).
class AglPostProcEffect {
public:
    explicit AglPostProcEffect(const char* effectName);
    virtual ~AglPostProcEffect();

    AglPostProcEffect(const AglPostProcEffect&) = delete;
    AglPostProcEffect& operator=(const AglPostProcEffect&) = delete;

    // @func 0x007A16BC AglPostProcEffect::SetEnabled
    virtual void SetEnabled(bool on) { enabled = on; }
    // @func 0x007A16C4 AglPostProcEffect::IsActive
    virtual bool IsActive() const { return enabled; }
    // Takes over the user settings of the same effect of another chain
    // (the base part only copies the enable flag).
    // @func 0x00788258 AglPostProcEffect::CopySettings
    virtual void CopySettings(const AglPostProcEffect& other) { enabled = other.enabled; }
    // Draws the effect (render thread).
    virtual void Apply() {}
    // One-time set-up on first use (console vtable slot 6).
    virtual void Init() {}
    // Reads the effect's tunable defaults (slot 7).
    virtual void LoadTuning() {}
    // Draws the effect's passes (slot 8; Apply calls it once the effect is
    // ready). NOTE: pure on the console; the passes of most effects are not
    // ported yet.
    virtual void Render() {}
    const char* GetName() const { return name; }

    bool enabled = false;          // 0x04
    uint8_t field_5 = 0;
    const char* name = nullptr;    // 0x08
    uint8_t field_C = 0;
    uint32_t nameHash = 0;         // 0x10
};

// An effect that fades out over 'fadeTime' seconds when disabled.
// (vtable 0x00B23630; the motion trail derives from it)
class AglFadingEffect : public AglPostProcEffect {
public:
    using AglPostProcEffect::AglPostProcEffect;
    ~AglFadingEffect() override;
    void Apply() override;

    void SetEnabled(bool on) override;
    // Advances the fade-out; the effect switches off at the end.
    void UpdateFade(float dt);

    float fadeTime = 0.0f;         // 0x50
    float fadeTimer = 0.0f;        // 0x54
    bool fadingOut = false;        // 0x58 bit 7
    bool fadingIn = false;         // 0x58 bit 6
};

// An effect that owns a helper object released with it (screen warp).
class AglOwningEffect : public AglPostProcEffect {
public:
    using AglPostProcEffect::AglPostProcEffect;
    ~AglOwningEffect() override;

    class AglResource* resource = nullptr;   // 0x14
};

// Engine part of the thermal vision effect (vtable 0x00B23670); the game's
// effect (AglThermalVisionEffect, vtable 0x00B24090) draws it.
class AglThermalVisionBase : public AglPostProcEffect {
public:
    AglThermalVisionBase();
    ~AglThermalVisionBase() override;
    void Apply() override;

    // The pass samples field_14 (the frame, unit 0), field_1C (tiled noise,
    // unit 1) and field_18 (unit 2); all are AglTexture*.
    void* field_14 = nullptr;
    void* field_18 = nullptr;
    void* field_1C = nullptr;
    uint8_t field_20 = 1;          // monochrome: draws with the "_MN" fragment program
    uint8_t color[4] = { 0x00, 0x80, 0xFF, 0xFF };   // 0x21 gps_vColorTint
    float field_30 = 0.005f;       // 0x30..0x3C: gps_vVisionParams (0x30 the vision offset)
    float field_34[3] = {};
    float noiseOffset[2] = {};     // 0x40 random texture offset of the frame
    float gridSize[2] = { 8.0f, 8.0f };   // 0x48 (vertex constant 1 with noiseOffset)
    float field_50[2] = { 0.75f, 1.0f };  // 0x50..0x5C: gps_vNoiseParams
    float field_58[2] = {};
    float field_60[2] = { 0.75f, 1.0f };  // 0x60..0x6C: gps_vScanLineParams (0x68 the frequency)
    float field_68 = 840.0f;
    float field_6C = 0.0f;
};

class AglThermalVisionEffect : public AglThermalVisionBase {
public:
    ~AglThermalVisionEffect() override;
    // While on: missing textures fall back to the default texture (once),
    // the display texture becomes the source, the noise moves and the
    // passes draw (0x0054664C).
    void Apply() override;

private:
    // Copies the frame into field_14 and draws it back through the thermal
    // vision programs, alpha blended (0x00545B60).
    void DrawPasses();
};

// A new random noise texture offset in [0, 1) x [0, 1) (shared by the bloom
// noise and the thermal vision; 0x0051F660 on the bloom noise effect).
void NextNoiseOffset(float out[2]);

// Distorts the screen with a grid of displaced vertices.
class AglScreenWarpEffect : public AglOwningEffect {
public:
    static constexpr int kMaxGrid = 15;
    static constexpr int kMaxIndices = 0x11E;

    AglScreenWarpEffect();
    // Frees the three GPU blocks of the game's warp passes (vtable 0x00B24070).
    ~AglScreenWarpEffect() override;
    // Draws the warp when its screen area is not empty; the first use
    // doubles the grid for the GPU version (0x00545A38).
    void Apply() override;
    // Rebuilds the triangle strip of a columns x rows grid (at most 15 x 15).
    void SetGridSize(uint8_t columns, uint8_t rows);

    uint8_t vertexData[0x1418 - 0x18] = {};  // 0x18: displaced grid vertices
    uint16_t indices[kMaxIndices] = {};      // 0x1418
    uint8_t columns = 8;                     // 0x1651
    uint8_t rows = 8;                        // 0x1652
    uint16_t indexCount = 0;                 // 0x1654
    uint8_t field_1650 = 0;
    float amplitude[2] = {};                 // 0x1658 warp amplitude (x, y)
    float strength[2] = { 1.0f, 1.0f };      // 0x1660 NOTE: set from the script's "frequency"
    uint8_t color[4] = {};                   // 0x1668
    uint8_t field_166C = 1;                  // NOTE: set: the effect does not draw
    // 0x1670: the warped area's corners on the screen: top left (0x1670),
    // top right, bottom right and bottom left (rect, 0x1678..0x168C).
    float corner[2] = {};
    float rect[6] = {};                      // 0x1678: the other three corners
    uint32_t bufferIndex = 0;                // 0x1694 bit 0: vertex buffer drawn this frame
    uint8_t lastColumn = 0;                  // 0x1698
    uint8_t lastRow = 0;                     // 0x1699
    AglMemBlock blocks[3];                   // 0x16A4 NOTE: contents not decoded

    bool gridBuilt = false;                  // 0x1690
    uint32_t gridIndexCount = 0;             // 0x169C
    uint32_t gridVertexCount = 0;            // 0x16A0

private:
    // Allocates the two vertex buffers (written on alternate frames) and
    // the index buffer of the columns x rows vertex grid, once.
    void BuildGrid();
    // Fills this frame's vertex buffer: the grid spans the warped area;
    // inner vertices sample the frame copy displaced by two sine waves.
    void UpdateGrid();
    // Draws the grid over a copy of the frame.
    void DrawGrid();
};

// Smears the previous frames along the camera motion.
// Smears a ghost image of the objects in the motion trail bucket along their
// screen motion. Each fixed time step the accumulated trail is shifted back
// along the motion and dimmed into the other history buffer, the bucket
// objects are drawn into it when the motion is long enough, and the result
// is smeared along the motion back into the current buffer; every frame the
// current buffer is blended over the view.
class AglMotionTrailEffect : public AglFadingEffect {     // vtable 0x00B24038
public:
    AglMotionTrailEffect();
    // @func 0x0079E6CC AglMotionTrailEffect::~AglMotionTrailEffect
    // @func 0x007A36BC AglMotionTrailEffect::~AglMotionTrailEffect (deleting)
    ~AglMotionTrailEffect() override = default;
    void Apply() override;
    void Init() override;
    void LoadTuning() override;
    // Lays the current history buffer over the view (slot 8, 0x00543C44).
    void Render() override;
    // Fills the trail depth buffer from the eye's depth (slot 9, 0x00543F40).
    virtual void CopyDepth();
    // One time step: 'screenDelta' is the motion in screen units (slot 10,
    // 0x00544120); 'firstStep' is set on the first step of the frame.
    virtual void DrawStep(const float screenDelta[4], bool firstStep);

    float timeStep = 0.016f;       // 0x14 seconds per trail step
    float field_18 = 0.016f;       // shortest step the game may ask for
    float field_1C = 0.1f;         // longest step; older motion is dropped
    float accumulatedTime = 0.0f;  // 0x20 time not yet turned into steps
    float position[4] = {};        // 0x30 world position the trail has reached
    float targetPosition[4] = {};  // 0x40 world position it moves towards
    float tint[4] = { 1.0f, 1.0f, 1.0f, 0.75f };   // 0x60 kept of the trail per step
    float field_70[4] = {};        // composite colour scale over the view
    float field_80 = 0.55f;        // how far the history shifts back per step
    float field_84 = 1.0f;         // length of the smear per step
    float field_88 = 0.000049f;    // squared screen motion below which nothing new is drawn
    AglSurface* depth = nullptr;   // 0x8C eighth resolution depth
    AglSurface* targets[2] = {};   // 0x90 history buffers
    AglTextureImage* images[2] = {};   // 0x98
    uint32_t current = 0;          // 0xA0 history buffer shown
    // The left eye's starting state, replayed for the right eye (0xA4..0xD0).
    bool savedRestart = false;
    float savedPosition[4] = {};
    float savedTarget[4] = {};
    float savedAccumulated = 0.0f;

private:
    // Picks the eye's first history buffer and saves / restores the state
    // the steps start from, so both eyes draw the same trail (0x00543AAC).
    void SelectEyeBuffers();
};

// The post-process work buffers (0x01164038..0x0116407C, 0x011640D0..
// 0x011640D8): a quarter resolution surface holding four stacked buffers,
// an eighth resolution one holding two, their texture images and views, a
// quarter resolution depth buffer and a half resolution colour/depth pair.
struct AglPostProcBuffers {
    AglSurface* quarterSurface = nullptr;      // 0x01164038
    AglSurface* eighthSurface = nullptr;       // 0x0116403C
    AglTextureImage quarterImages[4];          // 0x01164590, 0x01164550, 0x01164510, 0x011644D0
    AglSurface* quarterViews[4] = {};          // 0x01164044.. (pointers at 0x01164040 + 8 * i)
    AglTextureImage eighthImages[2];           // 0x01164490, 0x01164450
    AglSurface* eighthViews[2] = {};           // 0x01164064, 0x0116406C
    AglTextureImage eighthOfQuarterImage;      // 0x01164410
    AglSurface* eighthOfQuarterView = nullptr; // 0x01164074: first quarter buffer at eighth size
    AglSurface* quarterDepth = nullptr;        // 0x01164078
    AglSurface* eighthDepthView = nullptr;     // 0x0116407C
    AglTextureImage halfImage;                 // 0x011643D0 (pointer 0x011640D0)
    AglSurface* halfSurface = nullptr;         // 0x011640D4
    AglSurface* halfDepth = nullptr;           // 0x011640D8
};
AglPostProcBuffers& GetPostProcBuffers();
// Creates the buffers for the current display size.
void CreatePostProcBuffers();
// Start-up of the post-process buffers (once).
void InitPostProcBuffers();
void ShutdownPostProcBuffers();


// Engine-side bases of the effects (Apply is pure in several of them on
// the console; the game derives the final classes, whose destructors are in
// the 0x0079E4xx range).
class AglGodRaysBase : public AglPostProcEffect {        // vtable 0x00B23610
public:
    using AglPostProcEffect::AglPostProcEffect;
    ~AglGodRaysBase() override;

    // Projects the sun sphere (centre, radius in w) to texture space: the
    // centre (x, y in [0, 1], y down) and the projected radius.
    static void ProjectSun(const float sphere[4], float outCenter[4], float* outRadius);
    // Fraction of the sun's screen square inside the visible rectangle (0
    // when the sun is behind the camera or outside the depth range).
    float ComputeSunVisibility() const;
    // Projects the sun, decides whether it is visible and eases the
    // visibility towards its new target.
    void UpdateSunVisibility();

    // 0x14 bit 6: the main view runs the god rays (and its post effects),
    // bit 7: the sun is visible this frame.
    uint8_t flags14 = 0;
    float screenRect[4] = { 0.0f, 0.0f, 1.0f, 1.0f };   // 0x18 x0, y0, x1, y1 the sun may show in
    float sun[4] = { 0.0f, 0.0f, 0.0f, 200.0f };   // 0x30 world position and radius of the sun
    float sunScreen[4] = {};       // 0x40 its projected centre (texture space)
    float sunScreenRadius = 0.0f;  // 0x50
    float visibility = 0.0f;       // 0x54 eased towards targetVisibility
    float targetVisibility = 0.0f; // 0x58
    float scatter[4] = { 0.172f, 0.159f, 0.94f, 0.42f };   // 0x60 scatter pass parameters (w is scaled by the visibility)
    uint8_t color[4] = { 0xFF, 0xFF, 0xFF, 0xFF };   // 0x70 ray colour
    // Written by the game's god ray fade (sly::GodRayFade).
    float strength = 1.0f;         // 0x74 0..1
    // 0x78 bit 6: the light sources were drawn this frame (the rays are
    // scattered on the next one), bit 7: rays have been scattered.
    uint8_t flags78 = 0;
};
class AglBlurBase : public AglPostProcEffect {           // vtable 0x00B23514
public:
    using AglPostProcEffect::AglPostProcEffect;
    ~AglBlurBase() override;

    // Settings written by the game's blur animation (sly::SlyGame).
    uint8_t quality = 4;           // 0x14 1..5 NOTE: blur passes
    float amount = 0.0f;           // 0x18 0..1
};
class AglDofBase : public AglPostProcEffect {            // vtable 0x00B2356C
public:
    using AglPostProcEffect::AglPostProcEffect;
    ~AglDofBase() override;

    // Settings written by the game (level defaults, DoF animations).
    bool nearBlur = false;         // 0x14 picks the "_NB" fragment programs NOTE: name guessed
    float focusDistance = 10.0f;   // 0x18
    float focusRange = 2.0f;       // 0x1C clamped to 0.01..999 by the game
    float intensity = 1.0f;        // 0x20
    // World space direction of the directional variant; the zero vector
    // selects the plain depth blur (nobody in the game is seen setting it).
    float direction[3] = {};       // 0x30
    uint8_t quality = 1;           // 0x40 1..4 NOTE: sample count
    float viewNear = 0.0f;         // 0x44 clip planes of the view being drawn (set by Apply)
    float viewFar = 0.0f;          // 0x48
};
class AglRadialBlurBase : public AglPostProcEffect {     // vtable 0x00B23590
public:
    using AglPostProcEffect::AglPostProcEffect;
    ~AglRadialBlurBase() override;

    // Settings written by the anim script command SetPostProc.
    uint8_t times = 1;             // 0x14 NOTE: number of blur steps
    float uvIncrement = 0.05f;     // 0x18 0..1
    float alphaStart = 0.9f;       // 0x1C 0..1
};
class AglDesaturationBase : public AglPostProcEffect {   // vtable 0x00B2353C
public:
    using AglPostProcEffect::AglPostProcEffect;
    ~AglDesaturationBase() override;
    bool IsActive() const override;

    // Settings written by the game's desaturation fades.
    float amount = 1.0f;           // 0x14 0..1
    float color[3] = { 255.0f, 255.0f, 255.0f };   // 0x20 tint colour, 0..255 per channel
    uint32_t blendModeA = 0;       // 0x30 NOTE: modes 0..15, meanings unknown
    uint32_t blendModeB = 0;       // 0x34
};
// Bloom (vtable 0x00B234E8): copies its settings from another chain's bloom.
class AglBloomBase : public AglPostProcEffect {
public:
    using AglPostProcEffect::AglPostProcEffect;
    ~AglBloomBase() override;
    void Apply() override;
    // Takes over the enable flag and the bloom parameters of `other`.
    virtual void CopyBloomSettings(const AglBloomBase& other);

    float threshold[3] = { 64.0f, 64.0f, 64.0f };   // 0x20 colour threshold, 0..255 per channel
    float intensity = 3.0f;        // 0x30
    uint8_t passes = 4;            // 0x34
};
// Bloom noise (vtable 0x00B235DC): copies its settings from another chain's.
class AglBloomNoiseBase : public AglPostProcEffect {
public:
    using AglPostProcEffect::AglPostProcEffect;
    ~AglBloomNoiseBase() override;
    void Apply() override;
    // Takes over the enable flag and the noise parameters of `other`.
    virtual void CopyNoiseSettings(const AglBloomNoiseBase& other);

    // One scrolling noise layer: values 0/1 scale the texture coordinates,
    // 2/3 scroll speeds (per second of total game time), 4 the rotation in
    // radians, 5 the layer's weight (gps_vIndirectMtxN, gps_vWeights).
    struct Layer {
        float values[6] = {};
    };
    Layer layers[3] = { { { 0.5f, 0.5f, 0.007f, -0.009f, 0.0f, 0.5f } },           // 0x14
                        { { 0.75f, 0.75f, -0.035f, 0.0375f, -0.2f, 0.25f } },
                        { { 1.0f, 1.0f, -0.05f, -0.06f, 0.3f, 0.125f } } };
    uint8_t field_5C[4] = { 127, 102, 51, 229 };   // 0x5C noise colour (gps_vNoiseColorTint)
    float field_60 = 4.0f;         // 0x60 scale of the colour's rgb
    float field_64 = 1.0f;         // 0x64 scale of its alpha (times pulseAmount)
    AglTexture* noiseTexture = nullptr;          // 0x68 texture unit 0
    // Screen mask (gps_vMaskParamsX / Y): x = field_7C / field_80 and
    // y = field_6C / field_70 (both times pulseAmount), z = field_74 /
    // field_78 times the total game time.
    float field_6C = 150.0f;       // 0x6C
    float field_70 = 225.0f;       // 0x70
    float field_74 = 4.0f;         // 0x74
    float field_78 = 4.0f;         // 0x78
    float field_7C = 0.002f;       // 0x7C
    float field_80 = 0.002f;       // 0x80
    AglTexture* noiseTexture2 = nullptr;         // 0x84 texture unit 1
    float field_90 = 64.0f;        // 0x90..0x98 bloom threshold, 0..255 per channel
    float field_94 = 64.0f;        // 0x94
    float field_98 = 64.0f;        // 0x98
    float field_A0 = 3.0f;         // 0xA0 bloom intensity (no bloom when <= 0)
    float pulseAmount = 1.0f;      // 0xA4 ramped by the game's noise pulse
};

// The game's bloom, desaturation and radial blur effects.
class AglBloomEffect : public AglBloomBase {             // vtable 0x00B23F38
public:
    AglBloomEffect() : AglBloomBase("Bloom") {}
    ~AglBloomEffect() override;
    // Blooms the frame into itself (0x0053DF98).
    void Apply() override;
    // Adds the blurred image in quarter buffer 0 to the bound target with
    // intensity / 24 as its weight (console vtable slot 7 of the effect).
    void AddBlurredImage();
};

// One bloom pass: the parts of 'source' brighter than 'threshold' (0..255
// per channel) are down sampled into the quarter buffers, blurred and added
// to 'target' with intensity / 24 as their weight. Used by the bloom effect
// and by the game's glow of its additive emitters.
struct AglBloomPass {
    float threshold[3] = {};                 // 0x00
    float intensity = 0.0f;                  // 0x10
    const AglTextureImage* source = nullptr; // 0x14
    const AglSurface* target = nullptr;      // 0x18
};
// Draws the pass (0x0053D1B0).
void DrawBloomPass(const AglBloomPass& pass);
// Draws the pass unless its intensity is below 0.01 (0x0053DF38).
void ApplyBloomPass(const AglBloomPass& pass);
class AglDesaturationEffect : public AglDesaturationBase {   // vtable 0x00B240B0
public:
    AglDesaturationEffect() : AglDesaturationBase("Desaturation") {}
    ~AglDesaturationEffect() override;
    void Apply() override;
};
class AglRadialBlurEffect : public AglRadialBlurBase {   // vtable 0x00B235BC
public:
    AglRadialBlurEffect() : AglRadialBlurBase("RadialBlur") {}
    ~AglRadialBlurEffect() override;
    void Apply() override;
};

class AglGodRaysEffect : public AglGodRaysBase {
public:
    AglGodRaysEffect() : AglGodRaysBase("GodRays") {}
    // @func 0x0079E6BC AglGodRaysEffect::~AglGodRaysEffect
    // @func 0x007A3678 AglGodRaysEffect::~AglGodRaysEffect (deleting)
    ~AglGodRaysEffect() override = default;
    void Init() override;
    void LoadTuning() override;
    void Apply() override;

    // The passes (console vtable slots 8 to 15, which the game could
    // override; the PC calls them directly).
    void DownsampleDepth();
    void DrawSources(int target);
    void BlurSmall();
    void BeginScatter();
    void CopyBuffer(int source, int target);
    void AddRays();
    void Composite(float intensity);

    // Work buffers taken from the post-process buffers by LoadTuning.
    AglSurface* depth = nullptr;            // 0x84 quarter resolution depth
    AglSurface* targets[3] = {};            // 0x88 quarter buffers 0, 2, 3
    AglTextureImage* images[3] = {};        // 0x94 their texture images
};

// Effects whose set-up only marks them initialised.
class AglBlurEffect : public AglBlurBase {
public:
    AglBlurEffect() : AglBlurBase("Blur") {}
    // @func 0x0079E448 AglBlurEffect::~AglBlurEffect
    // @func 0x007A3568 AglBlurEffect::~AglBlurEffect (deleting)
    ~AglBlurEffect() override = default;
    void Init() override;
    // Draws the blur once it is strong enough to see (0x0053EC58).
    void Apply() override;
    void Render() override;
    // Blends the blurred image over the bound target by 'amount'.
    void Compose(const AglTextureImage* blurred);
};
class AglDofEffect : public AglDofBase {
public:
    AglDofEffect() : AglDofBase("DoF") {}
    // @func 0x0079E488 AglDofEffect::~AglDofEffect
    // @func 0x007A35F0 AglDofEffect::~AglDofEffect (deleting)
    ~AglDofEffect() override = default;
    void Init() override;
    // Takes the clip planes of the view being drawn, then draws (0x00540D1C).
    void Apply() override;
    void Render() override;
    // Blends the blurred frame over the frame by depth.
    void Compose(const AglTextureImage* blurred);
};

class AglBloomNoiseEffect : public AglBloomNoiseBase {
public:
    using AglBloomNoiseBase::AglBloomNoiseBase;
    // @func 0x0079E4B8 AglBloomNoiseEffect::~AglBloomNoiseEffect
    // @func 0x007A3634 AglBloomNoiseEffect::~AglBloomNoiseEffect (deleting)
    ~AglBloomNoiseEffect() override = default;
    void LoadTuning() override;
    // While on: the tuning is read again, then the effect draws (0x00542598).
    void Apply() override;
    // With a bloom intensity the frame's bloom is blurred into quarter
    // buffer 1 first. The noise layers are then drawn into quarter buffer
    // 0 (over the bloom) and the result is blended over the view.
    void Render() override;
    // Picks a new random offset into the noise texture.
    void RandomizeOffset();

    float noiseOffset[2] = {};     // 0x40
};

class AglPostProcChain {
public:
    static constexpr int kEffectCount = 10;

    AglPostProcChain();
    // @func 0x007A1B48 AglPostProcChain::~AglPostProcChain
    // @func 0x007A1CBC AglPostProcChain::~AglPostProcChain (deleting)
    virtual ~AglPostProcChain();

    AglPostProcChain(const AglPostProcChain&) = delete;
    AglPostProcChain& operator=(const AglPostProcChain&) = delete;

    // Brackets the effects of one frame (no state of their own on the console).
    // @func 0x007A1B40 AglPostProcChain::Begin
    virtual void Begin() {}
    // @func 0x007A1B44 AglPostProcChain::End
    virtual void End() {}

    enum EffectIndex {
        kThermalVision = 0, kBloom, kDoF, kBlur, kRadialBlur, kDesaturation,
        kScreenWarp, kGodRays, kMotionTrail, kBloomNoise,
    };

    AglPostProcEffect* effects[kEffectCount] = {};

private:
    AglBloomEffect m_bloom;
    AglDofEffect m_dof;
    AglDesaturationEffect m_desaturation;
    AglBlurEffect m_blur;
    AglRadialBlurEffect m_radialBlur;
    AglScreenWarpEffect m_screenWarp;
    AglGodRaysEffect m_godRays;
    AglMotionTrailEffect m_motionTrail;
    AglBloomNoiseEffect m_bloomNoise{"BloomNoise"};
    AglThermalVisionEffect m_thermalVision;
};

// The chain a render target creates for its view (vtable 0x00B236A8, built
// by InitView): adds nothing to the base chain but its own destructor.
class AglViewPostProcChain final : public AglPostProcChain {
public:
    ~AglViewPostProcChain() override;
};

// Loads the shaders of every post-process pass (start-up).
void InitPostProcShaders();

} // namespace agl

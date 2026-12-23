// openTIT - Agl render targets: a camera, its projection and viewport, and the surface it renders to.
//
// An AglRenderTarget is what the game calls a "view": a camera (view matrix),
// a projection (perspective, orthographic or perspective with an oblique near
// plane), a viewport into a render surface, two fog settings, render
// callbacks and the post-process chain applied after the scene.
//
// The main thread edits a render target while the render thread draws the
// previous frame, so every render target owns a second instance (its
// "render copy"). At the end of each frame the matrices are brought up to
// date and the whole state is copied over (AglRenderTarget::UpdateAll), and
// the render thread only ever reads the copy.
//
// The console object is 0x730 bytes (pool AglRenderTarget). The base class
// (vtable 0x00B236C0) has no stereo settings; the class actually allocated
// (vtable 0x00B240D0) adds them at 0x6F0. They are one class here.
#pragma once

#include "agl/AglResources.h"

#include "ape/math/ApeMatrixOps.h"

#include <cstdint>

namespace agl {

class AglPostProcChain;
class AglTexture;

// Six normalized clip planes (left, right, top, bottom, near, far) of a
// view-projection matrix, plus the same planes transposed in groups of four
// for SIMD box tests (the last group is padded with two dummy planes).
struct alignas(16) AglFrustum {
    ape::Vec4 planes[6];
    ape::Vec4 soa[8];
};

// Extracts the clip planes of a (row-vector) view-projection matrix.
void FrustumFromMatrix(AglFrustum* frustum, const ape::Matrix44& viewProj);

// Where a sphere lies against the planes of a frustum.
enum class AglFrustumSide { Outside, Inside, Crossing };
AglFrustumSide FrustumTestSphere(const AglFrustum& frustum, const ape::Vec4& sphere);
// True unless an oriented box is wholly outside one of the frustum's
// planes. The box has its centre at 'center', the axes of 'axes' (rows
// x, y, z; the translation is not used) and the half sizes 'halfExtents'.
bool FrustumIntersectsBox(const AglFrustum& frustum, const ape::Vec3& center, const float halfExtents[3],
                          const ape::Matrix34& axes);

// Smallest sphere around a slice of a view frustum between zNear and
// zFar (camera looks down -z). 'corners' are opposite corners of the near
// (0, 1) and far (2, 3) rectangles; the result is (0, 0, -centerZ, radius).
// Used to fit shadow map cascades.
void FrustumSliceSphere(float zNear, float zFar, ape::Vec4* sphere, const ape::Vec4 corners[4]);

// Distance fog of one layer (the console keeps two per render target).
struct AglFog {
    bool enable = false;            // 0x00
    uint8_t field_1 = 0;
    uint8_t color[4] = {};          // 0x02: R, G, B and density (0..255)
    float start = 999.0f;           // 0x08
    float end = 1000.0f;            // 0x0C
    float field_10[4] = {};         // 0x10
    // Shader constants derived from the settings above at BeginRender.
    float params0[4] = {};          // 0x20: start, 1 / (end - start), 0, 0
    float params1[4] = {};          // 0x30: start, 1 / (end - start), 0, density
};

// A function called before or after the scene of a render target.
struct AglRenderCallback {
    void (*fn)(void* arg) = nullptr;
    void* arg = nullptr;
    uint32_t pass = 0;              // render pass (AglRenderTarget::pass) the callback was added for
    int8_t priority = 0;            // ascending order
};

struct AglRenderCallbackList {
    static constexpr int kMax = 4;
    AglRenderCallback entries[kMax];
    uint8_t count = 0;

    // Adds a callback, keeping the entries in ascending priority order
    // (after the entries of the same priority).
    void Insert(void (*fn)(void*), void* arg, uint32_t pass, int8_t priority);
    // Calls the callbacks added for the pass of the render target being
    // drawn; the material state cache is invalid afterwards.
    void Run() const;
};

enum AglProjectionType : uint8_t {
    kAglProjection_Ortho       = 0,
    kAglProjection_Perspective = 1,
    kAglProjection_Oblique     = 2,   // perspective with an oblique near plane (reflections)
};

// Five stereo layout values of the main view (0x6F8); NOTE: their meaning
// is not known (defaults 2044, 2046, 16.0, 10.0, 240).
// NOTE: despite the name (kept from the first pass) this is a GPU time
// monitor: field_0/field_4 are the time stamp slots around the measured
// work (0x7FC = the whole frame, whose time the display measures itself),
// field_8/field_C the high and low marks in milliseconds and field_10 the
// number of frames a decision holds.
struct AglStereoLayout {
    int32_t field_0 = 0;
    int32_t field_4 = 0;
    float field_8 = 0.0f;
    float field_C = 0.0f;
    int32_t field_10 = 0;
    int64_t countdown = 0;       // +0x18 frames until the time is checked again
    bool overBudget = false;     // +0x20 the time reached the high mark (until it falls to the low one)
    float frameTimeMs = 0.0f;    // +0x24 GPU time of the last frame
};
void SetStereoLayout(AglStereoLayout& layout, int32_t a, int32_t b, float x, float y, int32_t c);
// Re-evaluates the measured GPU time once the hold time has run out.
void UpdateStereoLayout(AglStereoLayout& layout);

class AglRenderTarget : public AglResource {
public:
    AglRenderTarget();
    ~AglRenderTarget() override;

    static AglRenderTarget* Create();
    static void Destroy(void* object);
    void Release() override;

    // A render target drawing into the back buffer. 'pass' selects the
    // render pass; pass 0 becomes the primary render target. 'mainView'
    // marks the main game view (stereo settings apply to it).
    static AglRenderTarget* CreatePrimary(uint8_t pass, bool mainView);
    // A render target drawing into a render texture.
    static AglRenderTarget* CreateForTexture(AglTexture* texture);

    // Brings every live render target's matrices up to date and copies it
    // to its render copy (end of frame, main thread part).
    static void UpdateAll();

    // --- camera and projection ---
    void SetViewMatrix(const ape::Matrix34& view);
    void SetCameraMatrix(const ape::Matrix34& camera);
    void SetFov(float degrees);
    void SetNear(float zNear);
    void SetFar(float zFar);
    void SetAspect(float aspect);
    void SetProjectionType(AglProjectionType type);
    // Orthographic projection with the near/far planes kept; switches the
    // render target to externally supplied matrices.
    void SetOrthoProjection();
    // Recomputes the projection and the derived matrices if they changed
    // (or always, with 'force').
    void UpdateMatrices(bool force);
    // Zoom factor relative to the default field of view (<= 1).
    float GetZoom() const;

    // --- surface and viewport ---
    void SetTexture(AglTexture* texture);
    // Viewport in pixels of the render surface (clipped to it).
    void SetViewport(const uint16_t rect[4]);
    // Slot 3: the render target's name.
    // @func 0x007A2154 AglRenderTarget::GetName
    virtual const char* GetName() const { return name; }
    // Slot 4. NOTE: empty on the console; its purpose is not known.
    // @func 0x007A2150 AglRenderTarget::Slot4
    virtual void Slot4() {}
    // Binds the render surface and sets the viewport (render thread).
    virtual void ApplyViewport();

    // --- projection of points ---
    // Projects a world position to normalized screen coordinates
    // (0..1, y down) in out[0..1]; out[2], out[3] are clip z and w.
    void WorldToScreen(float out[4], const ape::Vec3& position);
    // The reverse of WorldToScreen: the world position of a point given by its normalized
    // screen coordinates (x, y) and its clip z and w (z, w).
    void ScreenToWorld(float out[3], const ape::Vec4& screen);
    // The same for a point of the near plane.
    void ScreenToWorld(float out[3], float x, float y);

    // --- render callbacks ---
    // Adds a callback before (list 0) or after (list 1) the scene.
    void AddRenderCallback(int list, void (*fn)(void*), void* arg, int8_t priority);

    // --- frame ---
    // Starts drawing this render target on the render thread: it becomes
    // the rendering target, its render copy's matrices, fog constants and
    // view constants are brought up to date, its viewport is bound, and
    // the draw buckets, emitter queues and draw list are reset for the view.
    void BeginRender();
    // Finishes the view: debug primitives, the "before" callbacks of the
    // view's pass, the draw buckets terminated and sorted, the scene drawn
    // (drawScene), the "after" callbacks, then the back buffer is bound
    // again and 'done' (if any) is called with this render target.
    void EndRender(void (*done)(AglRenderTarget* target));
    // Applies the enabled post-process effects (mask of effect indices).
    void RunPostProcess(uint32_t effectMask);
    // Publishes the matrices and fog of this render target to the shader
    // constant block (AglViewConstants).
    void PublishViewConstants();

    // Copies the whole state to the render copy.
    void CopyToRenderCopy();

    // Hook called after the projection matrix was rebuilt (stereo offset).
    virtual void OnProjectionUpdated();

    enum Flags34 : uint8_t {
        kFlag_DefaultCamera = 0x20,   // view matrix is the identity
        kFlag_FullScreen    = 0x40,   // viewport covers the whole display
        kFlag_Dirty         = 0x80,   // projection must be rebuilt
    };

    uint16_t resourceFlags = 0;
    uint32_t id = 0;                         // 0x08
    uint32_t field_C = 0;
    char name[32] = {};                      // 0x10
    uint8_t pass = 0;                        // 0x30: render pass the target belongs to
    uint8_t projectionType = kAglProjection_Perspective;   // 0x31
    uint8_t screenRotation = 0;              // bits 13..15 of word 0x30: quarter turns of the output
    bool flipRotated = false;                // 0x32 bit 4: mirror the rotated projection
    uint8_t lodGroup = 0;                    // 0x33: index of the LOD scale table
    uint8_t flags = kFlag_Dirty;             // 0x34 (Flags34)
    bool mainView = false;                   // 0x34 bit 2: the primary view
    float fov = 0.96f;                       // 0x38, radians (55 degrees)
    float zNear = 1.0f;                      // 0x3C
    float zFar = 100.0f;                     // 0x40
    float field_44 = 1.0f;
    float field_48 = 1.0f;
    float orthoRect[4] = {};                 // 0x50: left, top, right, bottom
    uint16_t viewport[4] = {};               // 0x60: x, y, width, height
    uint16_t scissor[4] = {};                // 0x68
    float aspect = 1.0f;                     // 0x70
    AglFog fog[2];                           // 0x80
    int32_t field_100 = -1;
    AglFrustum frustum;                      // 0x110
    // 0x1F0: the mirror plane (normal, distance) of a planar reflection
    // view, set by the world's reflection pass recorder.
    ape::Vec4 clipPlane{};
    AglRenderSurface* surface = nullptr;     // 0x200: where the scene is drawn
    AglTexture* texture = nullptr;           // 0x204: render texture owning 'surface' (referenced)
    AglRenderCallbackList callbacks[2];      // 0x208: before / after the scene
    AglPostProcChain* postProc = nullptr;    // 0x290
    void (*drawScene)() = nullptr;           // 0x294
    class AglTechnique* techniqueOverride = nullptr; // 0x298: draws every item of this target
    uint32_t frameCount = 0;                 // 0x29C: frames rendered (0: no motion history yet)
    AglRenderTarget* renderCopy = nullptr;   // 0x2A0
    ape::Matrix34 previousView;              // 0x2B0
    ape::Matrix34 view;                      // 0x2F0: world to camera
    ape::Matrix34 camera;                    // 0x330: camera to world
    ape::Matrix44 viewProj;                  // 0x370
    ape::Matrix44 viewProjT;                 // 0x3B0: transposed for vertex constants
    ape::Matrix44 projection;                // 0x3F0
    ape::Matrix44 cameraRotation;            // 0x430: view rotation, translation removed
    ape::Matrix34 yawRotation;               // 0x470: rotation about Y facing the camera (billboards)
    ape::Matrix34 previousCamera;            // 0x4B0
    ape::Matrix44 baseProjection;            // 0x4F0: projection before the screen rotation
    ape::Matrix44 screenMatrix;              // 0x530: view * baseProjection
    uint8_t field_570[0x6F0 - 0x570] = {};

    // Stereo settings of the main view (the derived console class).
    bool stereoEnabled = false;              // 0x6F0 bit 7
    bool customStereo = false;               // 0x6F0 bit 5: use stereoParams instead of the global ones
    bool postAntialias = false;              // 0x6F0 bit 4: the frame gets the MLAA pass after this view

    // @func 0x007868C4 AglRenderTarget::SetPostAntialias
    void SetPostAntialias(bool enable) { postAntialias = enable; }
    AglStereoLayout stereoLayout;            // 0x6F8
    uint64_t field_710 = 0;
    uint8_t field_718 = 0;
    float stereoParams[2] = { 4.0f, 0.01f }; // 0x720: separation and convergence
};

// Shader constants of the render target being drawn (globals 0x010DD780..0x010DDA5C).
struct alignas(16) AglViewConstants {
    ape::Matrix44 projection;                // 0x010DD780
    ape::Matrix44 viewProj;                  // 0x010DD7C0
    ape::Matrix44 viewProjT;                 // 0x010DD800
    ape::Matrix34 view;                      // 0x010DD840
    ape::Matrix34 viewRotationT;             // 0x010DD880: transposed view rotation, row 3 = eye
    ape::Matrix34 previousCamera;            // 0x010DD8C0
    ape::Matrix44 cameraRotation;            // 0x010DD900 (only the xyz lanes are copied)
    ape::Matrix34 yawRotation;               // 0x010DD940 rotation about Y facing the camera
    ape::Vec4 fogColor[2];                   // 0x010DD980
    ape::Vec4 fogParams[2][2];               // 0x010DD9A0
    float zoom = 1.0f;                       // 0x010DD9E4
    uint32_t frame = 0;                      // 0x010DD9E8
    ape::Vec4 ambient[6];                    // 0x010DD9F0: light colors scaled by the global intensity
    ape::Vec4 field_A50 = { 0.0f, 1.0f, 0.0f, 0.0f };
};

const AglViewConstants& GetViewConstants();
// The light limit of the view being drawn (min(maxLights, 63)), as a float.
float GetViewLightLimit();

// The render target the render thread is drawing (0x010DDA74), and its
// render copy, which holds the state being drawn.
AglRenderTarget* GetRenderingTarget();
AglRenderTarget* GetRenderingView();
// The primary render target (0x00F66FC4), or its render copy when called
// from the render thread.
AglRenderTarget* GetCurrentView();
AglRenderTarget* GetPrimaryRenderTarget();
// The back buffer render surface (0x00F66FBC).
AglRenderSurface* GetBackBuffer();
void SetBackBuffer(AglRenderSurface* surface);
// What the draw and cull jobs read about the view being drawn (one record
// per started view, see RecordJobView; 0x80 bytes on the console).
struct AglJobView {
    uint16_t clip[4] = {};          // x, y, width, height of the view's scissor
    float reserved = 0.0f;
    float one = 1.0f;
    ape::Matrix44 viewProjT;        // transposed view-projection
    float screenScale[4] = {};      // clip space -> pixels
    float screenOffset[4] = {};
    uint8_t depthFlags = 0;
};
// The record of the most recently started view (null before the first).
const AglJobView* GetCurrentJobView();
// Switches the double-buffered job view records to the next frame.
void AdvanceJobViewFrame();
// Resets the job view records and sizes the geometry job output ring
// (display set-up).
void InitJobViewContext();
uint8_t* GetJobOutputRing(size_t* size);

// Binds the surface and viewport of the view being drawn.
void ApplyRenderingViewport();
// Starts drawing 'target' (its render copy's BeginRender).
void StartView(AglRenderTarget* target);
// Ends drawing 'target' (its render copy's EndRender) and waits for the
// outline draw jobs of the view.
void FinishView(AglRenderTarget* target, void (*done)(AglRenderTarget* target));

} // namespace agl

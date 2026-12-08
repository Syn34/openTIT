// openTIT - Agl stencil shadows: shared geometry and settings.
#pragma once

#include "agl/AglPrimitives.h"
#include "agl/AglTypes.h"

#include "ape/math/ApeMath.h"

#include <cstdint>
#include <vector>

namespace agl {

struct AglStencilShadowSettings {
    float coneCos = 1.0f;          // 0x010DFA00: cosine of the shadow cone angle
    float intensity = 1.0f;        // 0x010DF9E8: 0..1
    ape::Vec4 circle[8] = {};      // 0x010DFA40: unit circle (radius 0.5) in the xz plane
    AglMemBlock quad;              // 0x010DF8BC: full-screen quad (triangle strip)
    AglVertexDecl quadDecl;        // 0x010DF960
};

AglStencilShadowSettings& GetStencilShadowSettings();

void SetStencilShadowConeAngle(float degrees);
void SetStencilShadowIntensity(float intensity);
// Fills the eight directions of the shadow circle (every 45 degrees).
void BuildStencilShadowCircle();
// Creates the full-screen quad used to darken the stencilled pixels.
void InitStencilShadowQuad();

// A group of stencil shadow casters (0x14 bytes on the console, kept in the
// array 0x010DFA24). NOTE: only the start-up creates one; the field meanings
// are guesses from their initial values and from the release code.
//
// The group's edges live in a chain of blocks. Each block points to its
// edge data (0x8018 bytes on the console), whose tail holds the buffers
// that the release frees.
struct AglStencilShadowEdgeData {
    void* field_8004 = nullptr;    // +0x8004
    void* field_800C = nullptr;    // +0x800C
    void* field_8010 = nullptr;    // +0x8010
    void* field_8014 = nullptr;    // +0x8014
};
struct AglStencilShadowEdges {
    AglStencilShadowEdgeData* data = nullptr;   // +0x00
    uint16_t count = 0;                         // +0x04
    uint8_t field_6 = 0;
    AglStencilShadowEdges* next = nullptr;      // +0x08
};
struct AglStencilShadowGroup {
    int16_t refCount = 1;                     // +0x00
    uint32_t field_4 = 0;
    AglStencilShadowEdges* edges = nullptr;   // +0x08 first block of the chain
    bool active = false;                      // +0x0C (kept in the group list when released)
    float field_10 = 5.0f;                    // +0x10 NOTE: probably an extrusion distance
};
// Drops a reference to 'group'. The last one frees its edge blocks and the
// group, and takes an inactive group out of the group list.
void ReleaseStencilShadowGroup(AglStencilShadowGroup* group);
// Shared geometry plus the default caster group.
void InitStencilShadowSystem();
std::vector<AglStencilShadowGroup*>& GetStencilShadowGroups();

// Renderer settings set together with the shadow settings (0x00F66FC8, 0x00F66FCC).
void SetRenderSettingInt(int32_t value);
void SetRenderSettingFloat(float value);

// An optional object notified by the renderer (0x00F66FD0, enabled by 0x00F66FD4).
class AglRenderHook {
public:
    virtual ~AglRenderHook() = default;
    virtual void OnInstall() {}
    virtual void OnFrame() {}
    // End of the render frame. NOTE: the console hook keeps a list of
    // sub-hooks (count at +0x14) and calls two virtual functions of each
    // (slots 4 and 3) here, after clearing bit 7 of its byte +0x60.
    virtual void OnRenderEnd() {}

    // Sun light of the level (the hook is the level's sun/shadow object;
    // see SunLightSettings in sly/levels/LevelServices.h).
    ape::Vec3 sunDirection{};      // +0x20
    float sunColor[4] = {};        // +0x30
};
// The installed hook, or null.
AglRenderHook* GetRenderHook();
void SetRenderHook(AglRenderHook* hook);
void SetRenderHookEnabled(bool enabled);
bool IsRenderHookEnabled();
void CallRenderHook();
// Render frame end notification of the hook (part of EndRenderFrame).
void EndRenderHookFrame();
// Deletes the installed hook (renderer shutdown). The hook's destructor
// releases its sub-hooks.
void DestroyRenderHook();
// Frees the full-screen quad of the stencil shadows.
void FreeStencilShadowQuad();

// Empty hooks of the game's scene draw (see AglStencilShadow.cpp).
void SceneDrawBeginHook();
void SceneDrawSetupHook();
void SceneDrawOpaqueDoneHook();

// Lays the half resolution stencil shadow buffer over the view being drawn.
void ComposeStencilShadows();
// Start and end of the stencil shadow pass of a view.
void BeginStencilShadowPass();
void EndStencilShadowPass();
// Fills the half resolution depth buffer from the depth of the eye being drawn.
void DownsampleShadowDepth();

// Called by the game's scene draws after the mesh emitters: when the view
// being drawn renders into the back buffer (and is not drawing the resolve
// copy) the back buffer is resolved, its targets bound again with the
// view's viewport, and the cached material blend/depth state is dropped
// (0x00518574).
void ResolveBackBufferAfterEmitters();

// The renderer's HUD scene (drawScene of the HUD 3D view, through the
// game's 0x0048C91C): depth cleared, the UI bucket, the mesh and sprite
// emitters, the game's draw list and the post-primitive bucket (0x0051A918).
void DrawHudScene();

} // namespace agl

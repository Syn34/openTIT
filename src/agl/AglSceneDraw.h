// openTIT - Agl's own scene draws: the buckets of the view being rendered,
// the stencil shadows, the emitters and the late passes.
#pragma once

namespace agl {

// The renderer's full scene draw (the drawScene callback of the shadow map
// target and of the main pass views).
void DrawScene();
// The console's SPU bucket sort (never used on PC: always false / nothing to do).
bool BeginSpuBucketSort();
void StitchSpuSortedBuckets();
// Scene draw of a view of another pass than the main one: the buckets
// without the stencil shadows and emitters, the draw list and the
// post-processing.
void DrawPassScene();
// Default drawScene callback of render targets: DrawScene for main pass
// views, DrawPassScene for the others.
void DrawViewScene();
// The ink outlines of the scene (0x00518610).
void DrawSceneOutlines();

// Level switches of the scene draw (0x010DDAD4..0x010DDAD6), set by the
// game with the level's AI switches and cleared at start-up.
struct AglSceneSwitches {
    bool renderHookEarly = false;   // a: the render hook runs before the blended buckets
    bool outlinesLate = false;      // b: outlines after the translucent and z-translucent buckets
    bool emitterGlow = false;       // c: additive emitters drawn at half resolution with a glow
};
AglSceneSwitches& GetSceneSwitches();
void SetSceneSwitches(bool renderHookEarly, bool outlinesLate, bool emitterGlow);

} // namespace agl

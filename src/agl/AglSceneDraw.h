// openTIT - Agl's own scene draw: the buckets of the view being rendered,
// the stencil shadows, the emitters and the late passes.
#pragma once

namespace agl {

// Draws the scene of the render target being rendered (the drawScene
// callback of the shadow map target and of the game's plain scene views).
void DrawScene();

} // namespace agl

// openTIT - GLSL of the scene's materials: which effect a console program name stands for and
// the shaders that draw it.
#pragma once

#if defined(OPENTIT_HAS_SDL)

#include <string>
#include <string_view>

namespace agl::gpu::gl {

// The #defines of the material a pair of programs draws; false when the
// names are no material. They start with "#define MATERIAL".
bool ChooseMaterial(std::string_view vertex, std::string_view fragment, std::string& defines);

// The stages of every material; the headers of GlShaders.cpp go in front.
extern const char kMaterialLightSource[];
extern const char kMaterialVertexSource[];
extern const char kMaterialFragmentSource[];

} // namespace agl::gpu::gl

#endif

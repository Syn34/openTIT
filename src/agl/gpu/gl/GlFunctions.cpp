// openTIT - The OpenGL 3.3 functions the GL backend uses, looked up at run time.
#if defined(OPENTIT_HAS_SDL)

#include "agl/gpu/gl/GlFunctions.h"

#include "platform/Platform.h"
#include "platform/Window.h"

#include <cstring>
#include <type_traits>

namespace agl::gpu::gl {

Functions g_gl;

bool LoadFunctions()
{
    Functions& gl = g_gl;
    const char* missing = nullptr;
    const auto load = [&missing](auto& function, const char* name) {
        function = reinterpret_cast<std::remove_reference_t<decltype(function)>>(plat::GetGlFunction(name));
        if (!function && !missing)
            missing = name;
    };
#define OPENTIT_LOAD(name, ...) load(gl.name, "gl" #name);
    OPENTIT_GL11_FUNCTIONS(OPENTIT_LOAD)
    OPENTIT_GL33_FUNCTIONS(OPENTIT_LOAD)
#undef OPENTIT_LOAD
    if (missing) {
        plat::Log(plat::LogLevel::Warning, "OpenGL function %s is missing\n", missing);
        return false;
    }

    GLint count = 0;
    gl.GetIntegerv(GL_NUM_EXTENSIONS, &count);
    for (GLint i = 0; i < count; ++i) {
        const auto* extension = reinterpret_cast<const char*>(gl.GetStringi(GL_EXTENSIONS, GLuint(i)));
        if (!extension)
            continue;
        if (std::strcmp(extension, "GL_EXT_texture_compression_s3tc") == 0)
            gl.s3tc = true;
        else if (std::strcmp(extension, "GL_ARB_texture_mirror_clamp_to_edge") == 0)
            gl.mirrorClampToEdge = true;
        else if (std::strcmp(extension, "GL_EXT_texture_filter_anisotropic") == 0)
            gl.GetFloatv(GL_MAX_TEXTURE_MAX_ANISOTROPY_EXT, &gl.maxAnisotropy);
        else if (std::strcmp(extension, "GL_KHR_parallel_shader_compile") == 0 ||
                 std::strcmp(extension, "GL_ARB_parallel_shader_compile") == 0)
            gl.parallelCompile = true;
        else if (std::strcmp(extension, "GL_KHR_debug") == 0)
            gl.DebugMessageCallback =
                reinterpret_cast<PFNGLDEBUGMESSAGECALLBACKPROC>(plat::GetGlFunction("glDebugMessageCallback"));
    }
    return true;
}

} // namespace agl::gpu::gl

#endif

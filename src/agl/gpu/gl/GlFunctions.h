// openTIT - The OpenGL 3.3 functions the GL backend uses, looked up at run time.
#pragma once

#include <SDL_opengl.h>

namespace agl::gpu::gl {

// OpenGL 1.1 functions (declared by the system header).
#define OPENTIT_GL11_FUNCTIONS(X)                                                                   \
    X(BindTexture) X(BlendFunc) X(Clear) X(ClearColor) X(ClearDepth) X(ClearStencil) X(ColorMask)     \
    X(CullFace) X(DeleteTextures) X(DepthFunc) X(DepthMask) X(DepthRange) X(Disable) X(DrawArrays)    \
    X(Enable) X(Finish) X(FrontFace) X(GenTextures) X(GetError) X(GetFloatv) X(GetIntegerv)           \
    X(GetTexImage) X(GetTexLevelParameteriv)                                                          \
    X(GetString) X(LineWidth) X(PixelStorei) X(PolygonOffset) X(ReadBuffer) X(ReadPixels) X(Scissor)  \
    X(StencilFunc) X(StencilMask) X(StencilOp) X(TexImage2D) X(TexParameteri) X(TexSubImage2D)        \
    X(Viewport)

// Later functions: name, pointer type.
#define OPENTIT_GL33_FUNCTIONS(X)                                       \
    X(ActiveTexture, PFNGLACTIVETEXTUREPROC)                            \
    X(AttachShader, PFNGLATTACHSHADERPROC)                              \
    X(BeginQuery, PFNGLBEGINQUERYPROC)                                  \
    X(BindBuffer, PFNGLBINDBUFFERPROC)                                  \
    X(BindBufferBase, PFNGLBINDBUFFERBASEPROC)                          \
    X(BindFramebuffer, PFNGLBINDFRAMEBUFFERPROC)                        \
    X(BindSampler, PFNGLBINDSAMPLERPROC)                                \
    X(BindVertexArray, PFNGLBINDVERTEXARRAYPROC)                        \
    X(BlendColor, PFNGLBLENDCOLORPROC)                                  \
    X(BlendEquationSeparate, PFNGLBLENDEQUATIONSEPARATEPROC)            \
    X(BlendFuncSeparate, PFNGLBLENDFUNCSEPARATEPROC)                    \
    X(BlitFramebuffer, PFNGLBLITFRAMEBUFFERPROC)                        \
    X(BufferData, PFNGLBUFFERDATAPROC)                                  \
    X(BufferSubData, PFNGLBUFFERSUBDATAPROC)                            \
    X(CheckFramebufferStatus, PFNGLCHECKFRAMEBUFFERSTATUSPROC)          \
    X(ClientWaitSync, PFNGLCLIENTWAITSYNCPROC)                          \
    X(CompileShader, PFNGLCOMPILESHADERPROC)                            \
    X(CompressedTexImage2D, PFNGLCOMPRESSEDTEXIMAGE2DPROC)              \
    X(CreateProgram, PFNGLCREATEPROGRAMPROC)                            \
    X(CreateShader, PFNGLCREATESHADERPROC)                              \
    X(DeleteBuffers, PFNGLDELETEBUFFERSPROC)                            \
    X(DeleteFramebuffers, PFNGLDELETEFRAMEBUFFERSPROC)                  \
    X(DeleteProgram, PFNGLDELETEPROGRAMPROC)                            \
    X(DeleteQueries, PFNGLDELETEQUERIESPROC)                            \
    X(DeleteSamplers, PFNGLDELETESAMPLERSPROC)                          \
    X(DeleteShader, PFNGLDELETESHADERPROC)                              \
    X(DeleteSync, PFNGLDELETESYNCPROC)                                  \
    X(DeleteVertexArrays, PFNGLDELETEVERTEXARRAYSPROC)                  \
    X(DisableVertexAttribArray, PFNGLDISABLEVERTEXATTRIBARRAYPROC)      \
    X(DrawBuffers, PFNGLDRAWBUFFERSPROC)                                \
    X(DrawArraysInstanced, PFNGLDRAWARRAYSINSTANCEDPROC)                \
    X(DrawElementsBaseVertex, PFNGLDRAWELEMENTSBASEVERTEXPROC)          \
    X(DrawElementsInstancedBaseVertex, PFNGLDRAWELEMENTSINSTANCEDBASEVERTEXPROC) \
    X(EnableVertexAttribArray, PFNGLENABLEVERTEXATTRIBARRAYPROC)        \
    X(EndQuery, PFNGLENDQUERYPROC)                                      \
    X(FenceSync, PFNGLFENCESYNCPROC)                                    \
    X(FramebufferTexture2D, PFNGLFRAMEBUFFERTEXTURE2DPROC)              \
    X(GenBuffers, PFNGLGENBUFFERSPROC)                                  \
    X(GenFramebuffers, PFNGLGENFRAMEBUFFERSPROC)                        \
    X(GenQueries, PFNGLGENQUERIESPROC)                                  \
    X(GenSamplers, PFNGLGENSAMPLERSPROC)                                \
    X(GenVertexArrays, PFNGLGENVERTEXARRAYSPROC)                        \
    X(GetProgramInfoLog, PFNGLGETPROGRAMINFOLOGPROC)                    \
    X(GetProgramiv, PFNGLGETPROGRAMIVPROC)                              \
    X(GetQueryObjectuiv, PFNGLGETQUERYOBJECTUIVPROC)                    \
    X(GetAttachedShaders, PFNGLGETATTACHEDSHADERSPROC)                  \
    X(GetShaderInfoLog, PFNGLGETSHADERINFOLOGPROC)                      \
    X(GetStringi, PFNGLGETSTRINGIPROC)                                  \
    X(GetUniformBlockIndex, PFNGLGETUNIFORMBLOCKINDEXPROC)              \
    X(GetUniformLocation, PFNGLGETUNIFORMLOCATIONPROC)                  \
    X(LinkProgram, PFNGLLINKPROGRAMPROC)                                \
    X(PrimitiveRestartIndex, PFNGLPRIMITIVERESTARTINDEXPROC)            \
    X(SamplerParameterf, PFNGLSAMPLERPARAMETERFPROC)                    \
    X(SamplerParameterfv, PFNGLSAMPLERPARAMETERFVPROC)                  \
    X(SamplerParameteri, PFNGLSAMPLERPARAMETERIPROC)                    \
    X(ShaderSource, PFNGLSHADERSOURCEPROC)                              \
    X(Uniform1f, PFNGLUNIFORM1FPROC)                                    \
    X(Uniform2f, PFNGLUNIFORM2FPROC)                                    \
    X(Uniform2fv, PFNGLUNIFORM2FVPROC)                                  \
    X(Uniform1i, PFNGLUNIFORM1IPROC)                                    \
    X(Uniform4fv, PFNGLUNIFORM4FVPROC)                                  \
    X(UniformBlockBinding, PFNGLUNIFORMBLOCKBINDINGPROC)                \
    X(UseProgram, PFNGLUSEPROGRAMPROC)                                  \
    X(VertexAttribDivisor, PFNGLVERTEXATTRIBDIVISORPROC)                \
    X(VertexAttribPointer, PFNGLVERTEXATTRIBPOINTERPROC)

struct Functions {
#define OPENTIT_DECLARE(name) decltype(&::gl##name) name = nullptr;
    OPENTIT_GL11_FUNCTIONS(OPENTIT_DECLARE)
#undef OPENTIT_DECLARE
#define OPENTIT_DECLARE(name, type) type name = nullptr;
    OPENTIT_GL33_FUNCTIONS(OPENTIT_DECLARE)
#undef OPENTIT_DECLARE

    // Optional features of the driver.
    bool s3tc = false;               // DXT textures
    bool mirrorClampToEdge = false;  // wrap mode
    float maxAnisotropy = 1.0f;
    PFNGLDEBUGMESSAGECALLBACKPROC DebugMessageCallback = nullptr;   // GL_KHR_debug
    bool parallelCompile = false;    // GL_KHR_parallel_shader_compile: the driver compiles on its own threads
};

// The functions of the current context (valid after LoadFunctions).
extern Functions g_gl;

// Looks everything up in the current context; false when a function is missing.
bool LoadFunctions();

} // namespace agl::gpu::gl

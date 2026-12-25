// openTIT - OpenGL 3.3 GPU backend.
//
// Commands are executed as they come; fixed-function state is collected in a
// shadow and sent before the next draw. GL window coordinates are used as
// the console's (row 0 is the top row of an image), which mirrors the
// picture vertically: the frame is turned over when it is shown, and the
// winding of front faces is swapped.
//
// Work may be submitted by any thread (start-up on the main thread, frames
// on the render thread, the loading screen thread), so the GL context is
// taken for each submission and given back after it.
#include "agl/gpu/gl/GlDevice.h"

#if !defined(OPENTIT_HAS_SDL)

namespace agl::gpu::gl {
std::unique_ptr<Device> CreateGlDevice() { return nullptr; }
bool ShowImage(const uint8_t*, int, int) { return false; }
} // namespace agl::gpu::gl

#else

#include "agl/gpu/gl/GlFunctions.h"
#include "agl/gpu/gl/GlGeometry.h"
#include "agl/gpu/gl/GlShaders.h"
#include "agl/gpu/gl/GlTextures.h"

#include "platform/Platform.h"
#include "platform/Window.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <mutex>
#include <set>
#include <string>
#include <tuple>
#include <vector>

namespace agl::gpu::gl {

namespace {

constexpr int kMaxCallDepth = 8;

template <class... Ts> struct Overloaded : Ts... { using Ts::operator()...; };
template <class... Ts> Overloaded(Ts...) -> Overloaded<Ts...>;

// Fixed-function state as the command lists set it.
struct FixedState {
    bool alphaTest = false;
    CompareFunc alphaFunc = CompareFunc::Always;
    uint32_t alphaRef = 0;
    bool depthBoundsTest = false;
    cmd::DepthBounds depthBounds{ 0.0f, 1.0f };
    bool blend = false;
    cmd::BlendFunc blendFunc{ BlendFactor::One, BlendFactor::Zero, BlendFactor::One, BlendFactor::Zero };
    cmd::BlendEquationCmd blendEquation{ BlendEquation::Add, BlendEquation::Add };
    uint32_t blendColor = 0;
    uint32_t colorMask = kColorMask_All;
    bool depthTest = false;
    CompareFunc depthFunc = CompareFunc::Less;
    bool depthMask = true;
    bool stencilTest = false;
    uint32_t stencilMask = 0xFF;
    cmd::StencilFunc stencilFunc{ CompareFunc::Always, 0, 0xFF };
    cmd::StencilOpCmd stencilOp{ StencilOp::Keep, StencilOp::Keep, StencilOp::Keep };
    uint32_t clipPlanes = 0;   // bit per user clip plane in use
    bool cull = false;
    CullFace cullFace = CullFace::Back;
    FrontFace frontFace = FrontFace::CCW;
    cmd::PolygonOffset polygonOffset{ false, 0.0f, 0.0f };
    float lineWidth = 1.0f;
    bool restartIndexEnable = false;
    uint32_t restartIndex = 0xFFFF;
    Viewport viewport;
    cmd::Scissor scissor{ 0, 0, 4096, 4096 };
};

struct TextureUnit {
    TextureDesc desc;
    SamplerControl control;
    SamplerAddress address;
    SamplerFilter filter;
    uint32_t borderColor = 0;
    GLuint sampler = 0;
    bool samplerDirty = true;
};

struct SurfaceFormatInfo {
    GLenum format;
    uint32_t bytesPerPixel;
};

SurfaceFormatInfo ColorFormat(SurfaceColorFormat format)
{
    switch (format) {
    case SurfaceColorFormat::B8: return { GL_R8, 1 };
    case SurfaceColorFormat::G8B8: return { GL_RG8, 2 };
    case SurfaceColorFormat::X1R5G5B5_Z1R5G5B5:
    case SurfaceColorFormat::X1R5G5B5_O1R5G5B5:
    case SurfaceColorFormat::R5G6B5: return { GL_RGBA8, 2 };   // drawn with more precision
    case SurfaceColorFormat::F_W16Z16Y16X16: return { GL_RGBA16F, 8 };
    case SurfaceColorFormat::F_W32Z32Y32X32: return { GL_RGBA32F, 16 };
    case SurfaceColorFormat::F_X32: return { GL_R32F, 4 };
    default: return { GL_RGBA8, 4 };
    }
}

GLint WrapMode(TextureWrap wrap)
{
    switch (wrap) {
    case TextureWrap::Wrap: return GL_REPEAT;
    case TextureWrap::Mirror: return GL_MIRRORED_REPEAT;
    case TextureWrap::Border: return GL_CLAMP_TO_BORDER;
    case TextureWrap::MirrorOnceClampToEdge:
    case TextureWrap::MirrorOnceBorder:
    case TextureWrap::MirrorOnceClamp:
        return g_gl.mirrorClampToEdge ? GL_MIRROR_CLAMP_TO_EDGE : GL_CLAMP_TO_EDGE;
    default: return GL_CLAMP_TO_EDGE;
    }
}

GLint MinFilter(TextureMinFilter filter)
{
    switch (filter) {
    case TextureMinFilter::Nearest: return GL_NEAREST;
    case TextureMinFilter::NearestMipmapNearest: return GL_NEAREST_MIPMAP_NEAREST;
    case TextureMinFilter::LinearMipmapNearest: return GL_LINEAR_MIPMAP_NEAREST;
    case TextureMinFilter::NearestMipmapLinear: return GL_NEAREST_MIPMAP_LINEAR;
    case TextureMinFilter::LinearMipmapLinear: return GL_LINEAR_MIPMAP_LINEAR;
    default: return GL_LINEAR;
    }
}

// 13-bit signed fixed point with 8 fraction bits.
float LodBias(uint16_t bits)
{
    const int value = (bits & 0x1000) ? int(bits & 0x1FFF) - 0x2000 : int(bits & 0x1FFF);
    return float(value) / 256.0f;
}

void UnpackArgb(uint32_t argb, float rgba[4])
{
    rgba[0] = float((argb >> 16) & 0xFF) / 255.0f;
    rgba[1] = float((argb >> 8) & 0xFF) / 255.0f;
    rgba[2] = float(argb & 0xFF) / 255.0f;
    rgba[3] = float(argb >> 24) / 255.0f;
}

// Current value of a constant kept in a fragment program's microcode: the
// two halves of every big-endian word are exchanged (StoreFragmentConstant).
void ReadFragmentConstant(const uint8_t* slot, float value[4])
{
    for (int i = 0; i < 4; ++i, slot += 4) {
        const uint32_t bits = (uint32_t(slot[2]) << 24) | (uint32_t(slot[3]) << 16) | (uint32_t(slot[0]) << 8) | slot[1];
        std::memcpy(&value[i], &bits, sizeof(bits));
    }
}

class GlDevice final : public Device {
public:
    ~GlDevice() override;
    // Sets the context up; false when it lacks something.
    bool Create();

    const char* GetName() const override { return "OpenGL 3.3"; }
    void Execute(const CommandList& list) override;
    void WaitIdle() override;
    void PrepareProgram(const char* vertex, const char* fragment) override;

    bool SetDisplayBuffer(uint8_t id, const DisplayBuffer& buffer) override;
    void SetFlipMode(FlipMode mode) override { m_flipMode = mode; }
    bool IsFlipDone() const override { return m_flipDone; }
    void ResetFlipStatus() override { m_flipDone = false; }
    uint8_t GetCurrentDisplayBuffer() const override { return m_currentBuffer; }
    bool SmoothNextFlip() override
    {
        m_smoothNextFlip = true;
        return true;
    }
    void SetRenderScale(float scale) override { m_wantedScale = scale > 0.0f ? scale : 1.0f; }
    void SetGamma(float gamma) override { m_gamma = gamma > 0.0f ? gamma : 1.0f; }

    // GL copies everything a draw needs when it is issued, so work counts as
    // completed once it was executed.
    uint32_t GetReference() const override { return m_reference; }
    uint32_t GetLabel(uint8_t index) const override { return m_labels[index]; }
    void SetLabel(uint8_t index, uint32_t value) override { m_labels[index] = value; }
    // NOTE: CPU time at which the stamp was executed, not GPU time.
    uint64_t GetTimeStamp(uint32_t index) const override { return index < kMaxReportSlots ? m_timeStamps[index].load() : 0; }
    // The last value that has arrived from the GPU.
    uint32_t GetReport(uint32_t index) const override { return index < kMaxReportSlots ? m_reports[index].load() : 0; }

    const DeviceStats& GetStats() const override { return m_stats; }
    void ResetStats() override { m_stats = DeviceStats{}; }

private:
    // A z-pass report waiting for its occlusion queries.
    struct PendingReport {
        uint32_t index;
        std::vector<GLuint> queries;
    };

    void Run(const CommandList& list, int depth);
    void RunCommand(const CommandList& list, const Command& command, int depth, bool& stop);
    bool SetState(const Command& command);
    void Warn(const char* what);

    bool BindTargets();
    GLuint GetFramebuffer(const std::array<GLuint, kMaxColorTargets>& colors, GLuint depth);
    GLuint GetFramebuffer(const RenderImage& image);
    void ApplyState();
    void ApplyViewport(const GlProgram& program);
    void ApplyScissor();
    void ApplyTextures(const GlProgram& program);
    void ApplyFragmentConstants(const GlProgram& program);
    void Clear(uint32_t mask);

    const GlProgram* PrepareDraw(uint32_t vertexCount);
    void DrawArrays(PrimitiveType primitive, uint32_t first, uint32_t count, const uint8_t* inlineData);
    static void ApplyRestart(bool restart);
    void DrawIndexed(const cmd::DrawIndexed& draw);
    void DrawInstances(const cmd::DrawInstances& draw, const float* constants);
    void DrawInline(const cmd::DrawInline& draw, const uint8_t* data);
    // A copy of the bound depth image for programs that read it.
    GLuint SnapshotDepth();

    void Copy(const cmd::CopyImage& copy);
    void Scale(const cmd::ScaleImage& scale);
    void ScaleMemory(const cmd::ScaleImage& scale);
    void Blit(const RenderImage& from, const GLint fromRect[4], const RenderImage& to, const GLint toRect[4], bool filter);
    void UploadRows(RenderImage& image, uint32_t x, uint32_t y, const uint8_t* source, uint32_t pitch, uint32_t width,
                    uint32_t height);

    void EndCounting();
    void ResolveReports(bool wait);
    void Present(uint8_t buffer);
    void SaveScreenshot(int width, int height);

    std::mutex m_mutex;
    ShaderLibrary m_shaders;
    TextureCache m_textures;
    GeometryCache m_geometry;
    GLuint m_vertexArray = 0;
    GLuint m_constantBuffer = 0;
    // The frame after the antialiasing pass.
    struct SmoothedFrame {
        GLuint texture = 0;
        GLuint framebuffer = 0;
        uint32_t width = 0;
        uint32_t height = 0;
    };
    GLuint SmoothFrame(const RenderImage& image);
    SmoothedFrame m_smoothed;
    std::atomic<bool> m_smoothNextFlip{ false };
    GLuint m_whiteTexture = 0;

    std::map<std::array<GLuint, kMaxColorTargets + 1>, GLuint> m_framebuffers;
    uint32_t m_framebufferGeneration = 0;

    FixedState m_state;
    bool m_stateDirty = true;
    float m_clearColor[4] = {};
    uint32_t m_clearDepthStencil = 0xFFFFFF00;
    SurfaceDesc m_surface;
    bool m_surfaceSet = false;
    bool m_surfaceDirty = true;
    GLuint m_targetFramebuffer = 0;
    RenderImage m_targetDepth;                // texture 0: none
    RenderImage m_depthCopy;
    bool m_depthCopyStale = true;
    std::array<TextureUnit, kMaxTextureUnits> m_units;
    std::array<VertexStream, kMaxVertexAttributes> m_streams;
    uint32_t m_branchBits = 0;      // switches of the vertex programs
    const ProgramInfo* m_vertexProgram = nullptr;
    const ProgramInfo* m_fragmentProgram = nullptr;
    GpuPtr m_fragmentCode;
    std::array<float, size_t(kMaxVertexConstants) * 4> m_vertexConstants{};
    bool m_vertexConstantsDirty = true;

    bool m_counting = false;                  // z-pass counting is on
    bool m_queryOpen = false;
    std::vector<GLuint> m_queries;            // since the count was cleared
    std::vector<PendingReport> m_pendingReports;
    std::vector<GLuint> m_retiredQueries;     // cleared, but a pending report may still need them
    bool m_drawsEnabled = true;

    std::array<DisplayBuffer, 8> m_displayBuffers{};
    std::array<std::atomic<uint32_t>, kMaxLabels> m_labels{};
    std::array<std::atomic<uint64_t>, kMaxReportSlots> m_timeStamps{};
    std::array<std::atomic<uint32_t>, kMaxReportSlots> m_reports{};
    std::atomic<uint32_t> m_reference{ 0 };
    std::atomic<FlipMode> m_flipMode{ FlipMode::VSync };
    int m_swapInterval = -1;
    std::atomic<bool> m_flipDone{ true };
    std::atomic<uint8_t> m_currentBuffer{ 0 };
    std::atomic<float> m_gamma{ 1.0f };
    std::atomic<float> m_wantedScale{ 1.0f };    // taken over between two frames
    float m_targetScale = 1.0f;                  // RenderImage::scale of the current targets
    DeviceStats m_stats;
    std::set<std::string> m_warnings;
    std::chrono::steady_clock::time_point m_start = std::chrono::steady_clock::now();

    // For developers: with OPENTIT_TRACE=file set, creating "file.go" has the next frame's draws
    // written to the file: programs, state, textures, constants, and a small picture of the
    // target after each draw (file.N.ppm).
    void TraceDraw(const char* kind, const GlProgram* program, PrimitiveType primitive, uint32_t count);
    void TraceTexture(const TextureDesc& desc);
    void TraceFlip();
    std::string m_tracePath;
    std::FILE* m_traceFile = nullptr;
    int m_traceDraw = 0;
    std::set<const void*> m_tracedTextures;

    std::string m_screenshotPath;
    uint32_t m_screenshotFlip = 120;
};

// --- set-up ---------------------------------------------------------------------

namespace {

// What the driver has to say about errors, undefined behaviour and slow paths goes to the log:
// every kind of message once, 30 lines at most. It may call from threads of its own.
void APIENTRY OnDriverMessage(GLenum source, GLenum type, GLuint id, GLenum severity, GLsizei /*length*/,
                              const GLchar* text, const void* /*user*/)
{
    if (type == GL_DEBUG_TYPE_OTHER || type == GL_DEBUG_TYPE_MARKER || type == GL_DEBUG_TYPE_PUSH_GROUP ||
        type == GL_DEBUG_TYPE_POP_GROUP || severity == GL_DEBUG_SEVERITY_NOTIFICATION)
        return;
    constexpr size_t kMostLines = 30;
    static std::mutex mutex;
    static std::set<std::tuple<GLenum, GLenum, GLuint>> seen;
    std::lock_guard<std::mutex> lock(mutex);
    if (seen.size() >= kMostLines || !seen.insert({ source, type, id }).second)
        return;
    const char* const kind = type == GL_DEBUG_TYPE_ERROR                 ? "error"
                             : type == GL_DEBUG_TYPE_UNDEFINED_BEHAVIOR  ? "undefined behaviour"
                             : type == GL_DEBUG_TYPE_PERFORMANCE         ? "slow"
                             : type == GL_DEBUG_TYPE_PORTABILITY         ? "portability"
                                                                         : "deprecated";
    plat::Log(plat::LogLevel::Warning, "gpu(gl): driver, %s %u: %.300s\n", kind, unsigned(id), text ? text : "");
}

} // namespace

bool GlDevice::Create()
{
    if (!LoadFunctions())
        return false;
    const Functions& gl = g_gl;
    plat::Log(plat::LogLevel::Info, "OpenGL %s on %s\n", reinterpret_cast<const char*>(gl.GetString(GL_VERSION)),
              reinterpret_cast<const char*>(gl.GetString(GL_RENDERER)));
    if (gl.DebugMessageCallback) {
        gl.DebugMessageCallback(OnDriverMessage, nullptr);
        gl.Enable(GL_DEBUG_OUTPUT);
    }

    gl.GenVertexArrays(1, &m_vertexArray);
    gl.BindVertexArray(m_vertexArray);
    m_geometry.Create();
    gl.GenBuffers(1, &m_constantBuffer);
    gl.BindBufferBase(GL_UNIFORM_BUFFER, kVertexConstantBinding, m_constantBuffer);

    const uint8_t white[4] = { 0xFF, 0xFF, 0xFF, 0xFF };
    gl.GenTextures(1, &m_whiteTexture);
    gl.BindTexture(GL_TEXTURE_2D, m_whiteTexture);
    gl.TexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 1, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, white);
    for (int unit = 0; unit < kUsedTextureUnits; ++unit)
        gl.GenSamplers(1, &m_units[unit].sampler);

    if (const char* wanted = std::getenv("OPENTIT_TRACE"))
        m_tracePath = wanted;
    if (const char* wanted = std::getenv("OPENTIT_SCREENSHOT")) {
        m_screenshotPath = wanted;
        const size_t comma = m_screenshotPath.rfind(',');
        if (comma != std::string::npos) {
            m_screenshotFlip = uint32_t(std::strtoul(m_screenshotPath.c_str() + comma + 1, nullptr, 10));
            m_screenshotPath.erase(comma);
        }
    }
    m_shaders.WantEffects();
    return gl.GetError() == GL_NO_ERROR;
}

GlDevice::~GlDevice()
{
    std::lock_guard<std::mutex> lock(m_mutex);
    if (plat::AcquireGlContext()) {
        const Functions& gl = g_gl;
        for (const auto& [key, framebuffer] : m_framebuffers)
            gl.DeleteFramebuffers(1, &framebuffer);
        for (PendingReport& report : m_pendingReports)
            gl.DeleteQueries(GLsizei(report.queries.size()), report.queries.data());
        m_textures.Destroy();
        m_shaders.Destroy();
        m_geometry.Destroy();
        if (m_depthCopy.texture)
            gl.DeleteTextures(1, &m_depthCopy.texture);
        if (m_smoothed.texture) {
            gl.DeleteFramebuffers(1, &m_smoothed.framebuffer);
            gl.DeleteTextures(1, &m_smoothed.texture);
        }
        gl.DeleteBuffers(1, &m_constantBuffer);
        gl.DeleteTextures(1, &m_whiteTexture);
        gl.DeleteVertexArrays(1, &m_vertexArray);
        for (int unit = 0; unit < kUsedTextureUnits; ++unit)
            gl.DeleteSamplers(1, &m_units[unit].sampler);
        plat::ReleaseGlContext();
    }
    plat::CloseGameWindow();
}

void GlDevice::Warn(const char* what)
{
    ++m_stats.validationErrors;
    if (m_warnings.insert(what).second)
        plat::Log(plat::LogLevel::Warning, "gpu(gl): %s\n", what);
}

// --- command execution ------------------------------------------------------------

void GlDevice::Execute(const CommandList& list)
{
    std::lock_guard<std::mutex> lock(m_mutex);
    if (!plat::AcquireGlContext()) {
        Warn("the GL context cannot be used on this thread");
        return;
    }
    ++m_stats.listsExecuted;
    ResolveReports(false);
    m_shaders.Advance();
    Run(list, 0);
    if (const GLenum error = g_gl.GetError(); error != GL_NO_ERROR)
        Warn(error == GL_INVALID_ENUM        ? "OpenGL reported an error: invalid enum"
             : error == GL_INVALID_VALUE     ? "OpenGL reported an error: invalid value"
             : error == GL_INVALID_OPERATION ? "OpenGL reported an error: invalid operation"
             : error == GL_OUT_OF_MEMORY     ? "OpenGL reported an error: out of memory"
                                             : "OpenGL reported an error");
    plat::ReleaseGlContext();
}

void GlDevice::PrepareProgram(const char* vertex, const char* fragment)
{
    std::lock_guard<std::mutex> lock(m_mutex);
    m_shaders.Want(vertex, fragment);
}

void GlDevice::WaitIdle()
{
    std::lock_guard<std::mutex> lock(m_mutex);
    if (!plat::AcquireGlContext())
        return;
    g_gl.Finish();
    ResolveReports(true);
    plat::ReleaseGlContext();
}

void GlDevice::Run(const CommandList& list, int depth)
{
    if (depth > kMaxCallDepth) {
        Warn("command list call depth exceeded");
        return;
    }
    bool stop = false;
    for (const Command& command : list.GetCommands()) {
        ++m_stats.commands;
        if (SetState(command)) {
            ++m_stats.stateChanges;
            m_stateDirty = true;
        } else {
            RunCommand(list, command, depth, stop);
        }
        if (stop)
            break;
    }
}

// Fixed-function state only touches the shadow. False for other commands.
bool GlDevice::SetState(const Command& command)
{
    FixedState& s = m_state;
    bool handled = true;
    std::visit(Overloaded{
        [&](const cmd::AlphaTestEnable& c) { s.alphaTest = c.enable; },
        [&](const cmd::AlphaFunc& c) { s.alphaFunc = c.func; s.alphaRef = c.ref; },
        [&](const cmd::BlendEnable& c) { s.blend = c.enable; },
        [&](const cmd::BlendFunc& c) { s.blendFunc = c; },
        [&](const cmd::BlendEquationCmd& c) { s.blendEquation = c; },
        [&](const cmd::BlendColor& c) { s.blendColor = c.argb; },
        [&](const cmd::ColorMaskCmd& c) { s.colorMask = c.mask; },
        [&](const cmd::DepthTestEnable& c) { s.depthTest = c.enable; },
        [&](const cmd::DepthFunc& c) { s.depthFunc = c.func; },
        [&](const cmd::DepthMask& c) { s.depthMask = c.write; },
        [&](const cmd::StencilTestEnable& c) { s.stencilTest = c.enable; },
        [&](const cmd::StencilMask& c) { s.stencilMask = c.mask; },
        [&](const cmd::StencilFunc& c) { s.stencilFunc = c; },
        [&](const cmd::StencilOpCmd& c) { s.stencilOp = c; },
        [&](const cmd::CullFaceEnable& c) { s.cull = c.enable; },
        [&](const cmd::CullFaceCmd& c) { s.cullFace = c.face; },
        [&](const cmd::FrontFaceCmd& c) { s.frontFace = c.face; },
        [&](const cmd::PolygonOffset& c) { s.polygonOffset = c; },
        [&](const cmd::LineWidth& c) { s.lineWidth = c.width; },
        [&](const cmd::RestartIndexEnable& c) { s.restartIndexEnable = c.enable; },
        [&](const cmd::RestartIndex& c) { s.restartIndex = c.index; },
        [&](const cmd::ViewportCmd& c) { s.viewport = c.viewport; },
        [&](const cmd::Scissor& c) { s.scissor = c; },
        [&](const auto&) { handled = false; },
    }, command);
    return handled;
}

void GlDevice::RunCommand(const CommandList& list, const Command& command, int depth, bool& stop)
{
    std::visit(Overloaded{
        // Render targets and clears.
        [&](const cmd::Surface& c) {
            m_surface = c.desc;
            m_surfaceSet = true;
            m_surfaceDirty = true;
        },
        [&](const cmd::ClearColor& c) { UnpackArgb(c.argb, m_clearColor); },
        [&](const cmd::ClearDepthStencil& c) { m_clearDepthStencil = c.value; },
        [&](const cmd::ClearSurface& c) { Clear(c.mask); },
        [&](const cmd::AntiAliasingControl& c) {
            if (c.enable && m_surface.antialias != SurfaceAntialias::Center1)
                Warn("multisampled surfaces are drawn with one sample");
        },
        // Textures.
        [&](const cmd::Texture& c) {
            ++m_stats.textureBinds;
            if (c.unit < kMaxTextureUnits)
                m_units[c.unit].desc = c.desc;
        },
        [&](const cmd::TextureControl& c) {
            if (c.unit >= kMaxTextureUnits)
                return;
            m_units[c.unit].control = c.control;
            m_units[c.unit].samplerDirty = true;
        },
        [&](const cmd::TextureAddress& c) {
            if (c.unit >= kMaxTextureUnits)
                return;
            m_units[c.unit].address = c.address;
            m_units[c.unit].samplerDirty = true;
        },
        [&](const cmd::TextureFilter& c) {
            if (c.unit >= kMaxTextureUnits)
                return;
            m_units[c.unit].filter = c.filter;
            m_units[c.unit].samplerDirty = true;
        },
        [&](const cmd::TextureBorderColor& c) {
            if (c.unit >= kMaxTextureUnits)
                return;
            m_units[c.unit].borderColor = c.argb;
            m_units[c.unit].samplerDirty = true;
        },
        // Programs.
        [&](const cmd::VertexProgram& c) {
            ++m_stats.programBinds;
            m_vertexProgram = c.desc.info;
        },
        [&](const cmd::TransformBranchBits& c) { m_branchBits = c.bits; },
        [&](const cmd::VertexConstants& c) {
            const size_t first = size_t(c.first) * 4;
            if (first + c.count > m_vertexConstants.size()) {
                Warn("vertex constants out of range");
                return;
            }
            std::memcpy(&m_vertexConstants[first], list.GetData(c.dataOffset), c.count * sizeof(float));
            m_vertexConstantsDirty = true;
        },
        [&](const cmd::FragmentProgram& c) {
            ++m_stats.programBinds;
            m_fragmentProgram = c.desc.info;
            m_fragmentCode = c.desc.ucode;
        },
        [&](const cmd::FragmentProgramAddress& c) { m_fragmentCode = c.ucode; },
        // Vertices and draws.
        [&](const cmd::VertexAttribute& c) {
            if (c.index >= kMaxVertexAttributes)
                return;
            if (c.frequency > 1)
                Warn("vertex stream frequencies are ignored");
            m_streams[c.index] = VertexStream{ c.size, c.stride, c.type, c.memory };
        },
        [&](const cmd::InlineVertexFormat& c) {
            if (c.index < kMaxVertexAttributes)
                m_streams[c.index] = VertexStream{ c.size, c.stride, c.type, GpuPtr{} };
        },
        [&](const cmd::DrawArrays& c) { DrawArrays(c.primitive, c.first, c.count, nullptr); },
        [&](const cmd::DrawIndexed& c) { DrawIndexed(c); },
        [&](const cmd::DrawInstances& c) {
            DrawInstances(c, reinterpret_cast<const float*>(list.GetData(c.dataOffset)));
        },
        [&](const cmd::DrawInline& c) { DrawInline(c, list.GetData(c.dataOffset)); },
        // Synchronisation, queries and flow.
        [&](const cmd::Reference& c) { m_reference = c.value; },
        [&](const cmd::WriteLabel& c) { m_labels[c.index] = c.value; },
        [&](const cmd::TimeStamp& c) {
            if (c.index < m_timeStamps.size())
                m_timeStamps[c.index] = uint64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(
                    std::chrono::steady_clock::now() - m_start).count());
        },
        [&](const cmd::ZPassPixelCountEnable& c) {
            if (!c.enable)
                EndCounting();
            m_counting = c.enable;
        },
        [&](const cmd::ClearReport& c) {
            if (c.type != ReportType::ZPassPixelCount)
                return;
            EndCounting();
            m_retiredQueries.insert(m_retiredQueries.end(), m_queries.begin(), m_queries.end());
            m_queries.clear();
        },
        [&](const cmd::GetReport& c) {
            if (c.type != ReportType::ZPassPixelCount || c.index >= m_reports.size())
                return;
            EndCounting();
            m_pendingReports.push_back({ c.index, m_queries });
        },
        [&](const cmd::RenderEnable& c) {
            m_drawsEnabled = true;
            if (c.conditional) {
                ResolveReports(true);
                m_drawsEnabled = GetReport(c.reportIndex) != 0;
            }
        },
        [&](const cmd::Call& c) {
            if (c.target)
                Run(*c.target, depth + 1);
        },
        [&](const cmd::Return&) { stop = true; },
        [&](const cmd::Jump& c) {
            if (c.target)
                Run(*c.target, depth);
            stop = true;
        },
        [&](const cmd::Flip& c) { Present(c.buffer); },
        // Copies.
        [&](const cmd::InlineTransfer& c) {
            if (!c.dst.IsNull())
                std::memcpy(const_cast<void*>(c.dst.data), list.GetData(c.dataOffset), size_t(c.dwordCount) * 4);
        },
        [&](const cmd::CopyImage& c) { Copy(c); },
        [&](const cmd::ScaleImage& c) { Scale(c); },
        [&](const cmd::TransferScaleSurface&) { 
            // Only the console's own tile copies were made of these; CopyImage and ScaleImage took their place.
            Warn("a clipped scaled transfer was left out");
        },
        [&](const cmd::BlendEnableMrt& c) {
            if (c.mask)
                Warn("blending of the extra colour targets follows the first one");
        },
        [&](const cmd::DepthBoundsTestEnable& c) {
            m_state.depthBoundsTest = c.enable;   // core GL has none: the shadow program tests by itself
        },
        [&](const cmd::UserClipPlaneControl& c) {
            // The planes keep what is in front of them, the only way the game uses them.
            m_state.clipPlanes = 0;
            for (int i = 0; i < kMaxUserClipPlanes; ++i)
                if (c.plane[i] != UserClipMode::Disable)
                    m_state.clipPlanes |= 1u << i;
            m_stateDirty = true;
        },
        [&](const cmd::DepthBounds& c) { m_state.depthBounds = c; },
        // Performance hints, cache control, waits on finished work.
        [&](const auto&) {},
    }, command);
}

// --- render targets ----------------------------------------------------------------

GLuint GlDevice::GetFramebuffer(const std::array<GLuint, kMaxColorTargets>& colors, GLuint depth)
{
    const Functions& gl = g_gl;
    if (m_framebufferGeneration != m_textures.Generation()) {
        for (const auto& [key, framebuffer] : m_framebuffers)
            gl.DeleteFramebuffers(1, &framebuffer);
        m_framebuffers.clear();
        m_framebufferGeneration = m_textures.Generation();
        m_surfaceDirty = true;
    }
    std::array<GLuint, kMaxColorTargets + 1> key{};
    std::copy(colors.begin(), colors.end(), key.begin());
    key[kMaxColorTargets] = depth;
    if (const auto it = m_framebuffers.find(key); it != m_framebuffers.end())
        return it->second;

    GLuint framebuffer = 0;
    gl.GenFramebuffers(1, &framebuffer);
    gl.BindFramebuffer(GL_FRAMEBUFFER, framebuffer);
    GLenum buffers[kMaxColorTargets];
    for (int i = 0; i < kMaxColorTargets; ++i) {
        buffers[i] = colors[i] ? GLenum(GL_COLOR_ATTACHMENT0 + i) : GLenum(GL_NONE);
        if (colors[i])
            gl.FramebufferTexture2D(GL_FRAMEBUFFER, GLenum(GL_COLOR_ATTACHMENT0 + i), GL_TEXTURE_2D, colors[i], 0);
    }
    if (depth)
        gl.FramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_TEXTURE_2D, depth, 0);
    gl.DrawBuffers(kMaxColorTargets, buffers);
    gl.ReadBuffer(buffers[0]);
    if (gl.CheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE)
        Warn("incomplete frame buffer");
    m_framebuffers[key] = framebuffer;
    return framebuffer;
}

GLuint GlDevice::GetFramebuffer(const RenderImage& image)
{
    return image.depth ? GetFramebuffer({}, image.texture) : GetFramebuffer({ image.texture }, 0);
}

// Binds the current surface for drawing. False when there is nothing to draw into.
bool GlDevice::BindTargets()
{
    if (!m_surfaceSet)
        return false;
    if (m_surfaceDirty || m_framebufferGeneration != m_textures.Generation()) {
        const SurfaceDesc& s = m_surface;
        const uint32_t width = uint32_t(s.x) + s.width;
        const uint32_t height = uint32_t(s.y) + s.height;
        std::array<GLuint, kMaxColorTargets> colors{};
        const SurfaceFormatInfo info = ColorFormat(s.colorFormat);
        bool any = false;
        m_targetScale = 1.0f;
        for (int i = 0; i < kMaxColorTargets; ++i) {
            if (!(s.colorTargets & (1u << i)) || s.color[i].IsNull())
                continue;
            if (RenderImage* image = m_textures.GetRenderImage(s.color[i].data, false, info.format, info.bytesPerPixel,
                                                              width, height, s.colorPitch[i], s.swizzled)) {
                colors[i] = image->texture;
                m_targetScale = image->scale;
                any = true;
            }
        }
        GLuint depth = 0;
        if (!s.depth.IsNull()) {
            // NOTE: 16-bit depth surfaces get 24 bits as well.
            const uint32_t bytes = s.depthFormat == SurfaceDepthFormat::Z16 ? 2 : 4;
            if (RenderImage* image = m_textures.GetRenderImage(s.depth.data, true, GL_DEPTH24_STENCIL8, bytes, width,
                                                              height, s.depthPitch, s.swizzled)) {
                depth = image->texture;
                m_targetScale = image->scale;
                any = true;
            }
        }
        if (m_targetDepth.texture != depth)
            m_depthCopyStale = true;
        m_targetDepth = depth ? *m_textures.FindExact(s.depth.data) : RenderImage{};
        m_targetFramebuffer = any ? GetFramebuffer(colors, depth) : 0;
        m_surfaceDirty = false;
    }
    if (m_targetFramebuffer == 0)
        return false;
    g_gl.BindFramebuffer(GL_FRAMEBUFFER, m_targetFramebuffer);
    return true;
}

void GlDevice::Clear(uint32_t mask)
{
    ++m_stats.clears;
    if (!BindTargets())
        return;
    const Functions& gl = g_gl;
    gl.Enable(GL_SCISSOR_TEST);
    ApplyScissor();
    GLbitfield bits = 0;
    if (mask & kClear_Color) {
        bits |= GL_COLOR_BUFFER_BIT;
        gl.ColorMask((mask & kClear_R) != 0, (mask & kClear_G) != 0, (mask & kClear_B) != 0, (mask & kClear_A) != 0);
        gl.ClearColor(m_clearColor[0], m_clearColor[1], m_clearColor[2], m_clearColor[3]);
    }
    if (mask & kClear_Depth) {
        bits |= GL_DEPTH_BUFFER_BIT;
        m_depthCopyStale = true;
        gl.DepthMask(GL_TRUE);
        gl.ClearDepth(double(m_clearDepthStencil >> 8) / 16777215.0);
    }
    if (mask & kClear_Stencil) {
        bits |= GL_STENCIL_BUFFER_BIT;
        gl.StencilMask(m_state.stencilMask);
        gl.ClearStencil(GLint(m_clearDepthStencil & 0xFF));
    }
    if (bits)
        gl.Clear(bits);
    m_stateDirty = true;
}

// --- draw state ----------------------------------------------------------------------

void GlDevice::ApplyState()
{
    if (!m_stateDirty)
        return;
    m_stateDirty = false;
    const Functions& gl = g_gl;
    const FixedState& s = m_state;
    const auto toggle = [&gl](GLenum what, bool on) { on ? gl.Enable(what) : gl.Disable(what); };

    toggle(GL_BLEND, s.blend);
    gl.BlendFuncSeparate(GLenum(s.blendFunc.srcColor), GLenum(s.blendFunc.dstColor), GLenum(s.blendFunc.srcAlpha),
                         GLenum(s.blendFunc.dstAlpha));
    gl.BlendEquationSeparate(GLenum(s.blendEquation.color), GLenum(s.blendEquation.alpha));
    float color[4];
    UnpackArgb(s.blendColor, color);
    gl.BlendColor(color[0], color[1], color[2], color[3]);
    gl.ColorMask((s.colorMask & kColorMask_R) != 0, (s.colorMask & kColorMask_G) != 0, (s.colorMask & kColorMask_B) != 0,
                 (s.colorMask & kColorMask_A) != 0);

    toggle(GL_DEPTH_TEST, s.depthTest);
    gl.DepthFunc(GLenum(s.depthFunc));
    gl.DepthMask(s.depthMask);

    toggle(GL_STENCIL_TEST, s.stencilTest);
    gl.StencilMask(s.stencilMask);
    gl.StencilFunc(GLenum(s.stencilFunc.func), s.stencilFunc.ref, s.stencilFunc.mask);
    gl.StencilOp(GLenum(s.stencilOp.fail), GLenum(s.stencilOp.depthFail), GLenum(s.stencilOp.depthPass));

    toggle(GL_CULL_FACE, s.cull);
    gl.CullFace(GLenum(s.cullFace));
    gl.FrontFace(s.frontFace == FrontFace::CW ? GL_CCW : GL_CW);   // the picture is upside down
    toggle(GL_POLYGON_OFFSET_FILL, s.polygonOffset.enable);
    // The units are steps of the surface's own depth format; its image here always has 24 bits.
    const float unitScale = m_surface.depthFormat == SurfaceDepthFormat::Z16 ? 256.0f : 1.0f;
    gl.PolygonOffset(s.polygonOffset.factor, s.polygonOffset.units * unitScale);
    // Core GL only draws thin lines; programs that need wide ones widen them (GlProgram::line).
    gl.LineWidth(1.0f);

    gl.Enable(GL_SCISSOR_TEST);
}

namespace {

// A rectangle of the game's pixels as x, y, width, height in those of the targets. The edges are
// rounded, not the size, so that rectangles side by side stay side by side.
std::array<GLint, 4> ScaledRect(int x, int y, int width, int height, float scale)
{
    const auto edge = [scale](int value) { return GLint(std::lround(float(value) * scale)); };
    return { edge(x), edge(y), edge(x + width) - edge(x), edge(y + height) - edge(y) };
}

} // namespace

void GlDevice::ApplyScissor()
{
    const cmd::Scissor& scissor = m_state.scissor;
    const auto r = ScaledRect(m_surface.x + scissor.x, m_surface.y + scissor.y, scissor.width, scissor.height,
                              m_targetScale);
    g_gl.Scissor(r[0], r[1], r[2], r[3]);
}

// The console maps clip space to pixels with a scale and an offset per axis;
// GL with a rectangle. The rest of the mapping goes to the vertex shader.
void GlDevice::ApplyViewport(const GlProgram& program)
{
    const Functions& gl = g_gl;
    const Viewport& v = m_state.viewport;
    ApplyScissor();
    const float width = v.width ? float(v.width) : 1.0f;
    const float height = v.height ? float(v.height) : 1.0f;
    const auto r = ScaledRect(m_surface.x + v.x, m_surface.y + v.y, int(width), int(height), m_targetScale);
    gl.Viewport(r[0], r[1], std::max(r[2], 1), std::max(r[3], 1));
    gl.DepthRange(0.0, 1.0);
    const float scale[4] = { v.scale[0] * 2.0f / width, v.scale[1] * 2.0f / height, v.scale[2] * 2.0f, 1.0f };
    const float offset[4] = { (v.offset[0] - v.x) * 2.0f / width - 1.0f, (v.offset[1] - v.y) * 2.0f / height - 1.0f,
                              v.offset[2] * 2.0f - 1.0f, 0.0f };
    gl.Uniform4fv(program.clipScale, 1, scale);
    gl.Uniform4fv(program.clipOffset, 1, offset);
    for (int i = 0; i < kMaxUserClipPlanes; ++i) {
        if (program.clipPlanes && (m_state.clipPlanes >> i & 1) != 0)
            gl.Enable(GLenum(GL_CLIP_DISTANCE0 + i));
        else
            gl.Disable(GLenum(GL_CLIP_DISTANCE0 + i));
    }
    if (program.line >= 0) {
        // The widened lines are triangles without a front.
        const float line[4] = { m_state.lineWidth, width, height, 0.0f };
        gl.Uniform4fv(program.line, 1, line);
        gl.Disable(GL_CULL_FACE);
    }
}

GLuint GlDevice::SnapshotDepth()
{
    const Functions& gl = g_gl;
    RenderImage& copy = m_depthCopy;
    const bool fits = copy.texture && copy.width == m_targetDepth.width && copy.height == m_targetDepth.height &&
                      copy.scale == m_targetDepth.scale;
    if (fits && !m_depthCopyStale)
        return copy.texture;
    if (!fits) {
        if (!copy.texture)
            gl.GenTextures(1, &copy.texture);
        copy.depth = true;
        copy.format = m_targetDepth.format;
        copy.width = m_targetDepth.width;
        copy.height = m_targetDepth.height;
        copy.scale = m_targetDepth.scale;
        gl.ActiveTexture(GL_TEXTURE0);
        gl.BindTexture(GL_TEXTURE_2D, copy.texture);
        gl.TexImage2D(GL_TEXTURE_2D, 0, GLint(copy.format), copy.Pixels(int(copy.width)), copy.Pixels(int(copy.height)), 0,
                      GL_DEPTH_STENCIL, GL_UNSIGNED_INT_24_8, nullptr);
        gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, 0);
    }
    const GLint whole[4] = { 0, 0, GLint(copy.width), GLint(copy.height) };
    Blit(m_targetDepth, whole, copy, whole, false);
    m_depthCopyStale = false;
    return copy.texture;
}

void GlDevice::ApplyTextures(const GlProgram& program)
{
    if (program.usedUnits == 0)
        return;
    const Functions& gl = g_gl;
    // Uploads bind their texture to unit 0, so all of them come first.
    GLuint textures[kUsedTextureUnits] = {};
    GLenum targets[kUsedTextureUnits] = {};
    ImagePosition windows[kUsedTextureUnits];
    for (int i = 0; i < kUsedTextureUnits; ++i) {
        if (!(program.usedUnits & (1u << i)) || !m_units[i].control.enable)
            continue;
        textures[i] = m_textures.Resolve(m_units[i].desc, targets[i], windows[i]);
        // GL does not allow reading the image that is drawn into.
        if (textures[i] != 0 && textures[i] == m_targetDepth.texture)
            textures[i] = SnapshotDepth();
    }

    float units[kUsedTextureUnits][4] = {};
    float offsets[kUsedTextureUnits][2] = {};
    int cubeUnit = -1;
    for (int i = 0; i < kUsedTextureUnits; ++i) {
        TextureUnit& unit = m_units[i];
        units[i][0] = units[i][1] = 1.0f;
        if (!(program.usedUnits & (1u << i)))
            continue;
        const bool cube = textures[i] != 0 && targets[i] == GL_TEXTURE_CUBE_MAP;
        if (cube && (program.cubeUnit < 0 || cubeUnit >= 0))
            Warn("a cube texture was bound for a shader that does not expect it");
        else if (cube)
            cubeUnit = i;
        if (cube && cubeUnit == i) {
            gl.ActiveTexture(GLenum(GL_TEXTURE0 + kCubeBindingUnit));
            gl.BindTexture(GL_TEXTURE_CUBE_MAP, textures[i]);
            gl.BindSampler(GLuint(kCubeBindingUnit), unit.sampler);
        }
        const bool flat = textures[i] != 0 && !cube;
        gl.ActiveTexture(GLenum(GL_TEXTURE0 + i));
        gl.BindTexture(GL_TEXTURE_2D, flat ? textures[i] : m_whiteTexture);
        gl.BindSampler(GLuint(i), unit.sampler);
        if ((unit.desc.format & kTexFmt_Unnormalized) && unit.desc.width && unit.desc.height) {
            units[i][0] = 1.0f / float(unit.desc.width);
            units[i][1] = 1.0f / float(unit.desc.height);
        }
        if (const RenderImage* image = windows[i].image) {
            units[i][0] *= float(unit.desc.width) / float(image->width);
            units[i][1] *= float(unit.desc.height) / float(image->height);
            offsets[i][0] = float(windows[i].x) / float(image->width);
            offsets[i][1] = float(windows[i].y) / float(image->height);
        }
        // NOTE: the flag is a bit per component; the shader decodes the three
        // colour components together, after filtering.
        units[i][2] = unit.address.gamma != 0 ? 1.0f : 0.0f;
        units[i][3] = flat ? 1.0f : 0.0f;
        if (!unit.samplerDirty)
            continue;
        unit.samplerDirty = false;
        gl.SamplerParameteri(unit.sampler, GL_TEXTURE_WRAP_S, WrapMode(unit.address.wrapS));
        gl.SamplerParameteri(unit.sampler, GL_TEXTURE_WRAP_T, WrapMode(unit.address.wrapT));
        gl.SamplerParameteri(unit.sampler, GL_TEXTURE_WRAP_R, WrapMode(unit.address.wrapR));
        gl.SamplerParameteri(unit.sampler, GL_TEXTURE_MIN_FILTER, MinFilter(unit.filter.min));
        gl.SamplerParameteri(unit.sampler, GL_TEXTURE_MAG_FILTER,
                             unit.filter.mag == TextureMagFilter::Nearest ? GL_NEAREST : GL_LINEAR);
        gl.SamplerParameterf(unit.sampler, GL_TEXTURE_LOD_BIAS, LodBias(unit.filter.lodBias));
        gl.SamplerParameterf(unit.sampler, GL_TEXTURE_MIN_LOD, float(unit.control.minLod) / 256.0f);
        gl.SamplerParameterf(unit.sampler, GL_TEXTURE_MAX_LOD, float(unit.control.maxLod) / 256.0f);
        float border[4];
        UnpackArgb(unit.borderColor, border);
        gl.SamplerParameterfv(unit.sampler, GL_TEXTURE_BORDER_COLOR, border);
        if (g_gl.maxAnisotropy > 1.0f) {
            static const float kAnisotropy[8] = { 1, 2, 4, 6, 8, 10, 12, 16 };
            gl.SamplerParameterf(unit.sampler, GL_TEXTURE_MAX_ANISOTROPY_EXT,
                                 std::min(kAnisotropy[unit.control.maxAniso & 7], g_gl.maxAnisotropy));
        }
    }
    gl.Uniform4fv(program.units, kUsedTextureUnits, units[0]);
    if (program.unitOffsets >= 0)
        gl.Uniform2fv(program.unitOffsets, kUsedTextureUnits, offsets[0]);
    if (program.cubeUnit >= 0)
        gl.Uniform1i(program.cubeUnit, cubeUnit);
}

void GlDevice::ApplyFragmentConstants(const GlProgram& program)
{
    if (program.branches >= 0)
        g_gl.Uniform1i(program.branches, GLint(m_branchBits));
    if (program.fragmentConstants < 0 || !m_fragmentProgram || m_fragmentCode.IsNull())
        return;
    float values[kMaxFragmentConstants][4] = {};
    const auto* code = static_cast<const uint8_t*>(m_fragmentCode.data);
    for (int slot = 0; slot < kMaxFragmentConstants; ++slot) {
        const uint32_t offset = m_fragmentProgram->constantOffset[slot];
        if (offset != kNoFragmentConstant)
            ReadFragmentConstant(code + offset, values[slot]);
    }
    g_gl.Uniform4fv(program.fragmentConstants, kMaxFragmentConstants, values[0]);
}

// Everything but the vertices. Null when the draw cannot or need not happen.
const GlProgram* GlDevice::PrepareDraw(uint32_t vertexCount)
{
    ++m_stats.drawCalls;
    m_stats.vertices += vertexCount;
    if (!m_drawsEnabled || vertexCount == 0)
        return nullptr;
    const GlProgram* program = m_shaders.Find(m_vertexProgram, m_fragmentProgram);
    if (!program || !BindTargets())
        return nullptr;
    const Functions& gl = g_gl;
    gl.UseProgram(program->id);
    // Resolving a texture may replace render images: targets come after it.
    ApplyTextures(*program);
    if (!BindTargets())
        return nullptr;
    ApplyState();
    if (m_state.depthTest && m_state.depthMask)
        m_depthCopyStale = true;
    ApplyViewport(*program);
    ApplyFragmentConstants(*program);
    const bool alphaTest = m_state.alphaTest;
    gl.Uniform1i(program->alphaFunc, alphaTest ? GLint(m_state.alphaFunc) - GLint(CompareFunc::Never) : 7);
    gl.Uniform1f(program->alphaRef, float(m_state.alphaRef));
    if (program->depthBounds >= 0)
        gl.Uniform2f(program->depthBounds, m_state.depthBoundsTest ? m_state.depthBounds.zMin : 0.0f,
                     m_state.depthBoundsTest ? m_state.depthBounds.zMax : 1.0f);
    if (m_vertexConstantsDirty) {
        m_vertexConstantsDirty = false;
        gl.BindBuffer(GL_UNIFORM_BUFFER, m_constantBuffer);
        gl.BufferData(GL_UNIFORM_BUFFER, sizeof(m_vertexConstants), m_vertexConstants.data(), GL_STREAM_DRAW);
    }
    if (m_counting && !m_queryOpen) {
        GLuint query = 0;
        gl.GenQueries(1, &query);
        gl.BeginQuery(GL_SAMPLES_PASSED, query);
        m_queries.push_back(query);
        m_queryOpen = true;
    }
    return program;
}

// --- draws ----------------------------------------------------------------------------

namespace {

GLenum DrawMode(PrimitiveType primitive)
{
    switch (primitive) {
    case PrimitiveType::Points: return GL_POINTS;
    case PrimitiveType::Lines: return GL_LINES;
    case PrimitiveType::LineLoop: return GL_LINE_LOOP;
    case PrimitiveType::LineStrip: return GL_LINE_STRIP;
    case PrimitiveType::TriangleStrip:
    case PrimitiveType::QuadStrip: return GL_TRIANGLE_STRIP;
    case PrimitiveType::TriangleFan:
    case PrimitiveType::Polygon: return GL_TRIANGLE_FAN;
    default: return GL_TRIANGLES;     // quads are turned into them
    }
}

} // namespace

void GlDevice::TraceDraw(const char* kind, const GlProgram* program, PrimitiveType primitive, uint32_t count)
{
    if (!m_traceFile)
        return;
    std::FILE* const f = m_traceFile;
    const FixedState& s = m_state;
    const int number = m_traceDraw++;
    std::fprintf(f, "#%d %s prim %d count %u  %s | %s%s\n", number, kind, int(primitive), count,
                 m_vertexProgram ? m_vertexProgram->name : "?", m_fragmentProgram ? m_fragmentProgram->name : "?",
                 program ? "" : "  LEFT OUT");
    std::fprintf(f, "   target %p depth %p %ux%u  blend %d %X %X eq %X mask %X  depth %d func %X write %d  stencil %d func %X ref %X mask %X write %X  cull %d %X front %X  alpha %d %X %u\n",
                 m_surface.color[0].data, m_surface.depth.data, m_surface.width, m_surface.height, s.blend,
                 unsigned(s.blendFunc.srcColor), unsigned(s.blendFunc.dstColor), unsigned(s.blendEquation.color), s.colorMask,
                 s.depthTest, unsigned(s.depthFunc), s.depthMask, s.stencilTest,
                 unsigned(s.stencilFunc.func), unsigned(s.stencilFunc.ref), s.stencilFunc.mask, s.stencilMask, s.cull, unsigned(s.cullFace),
                 unsigned(s.frontFace), s.alphaTest, unsigned(s.alphaFunc), s.alphaRef);
    for (int i = 0; i < kUsedTextureUnits; ++i)
        if (m_units[i].control.enable)
            std::fprintf(f, "   unit %d %p %ux%u format %X mips %u gamma %X\n", i, m_units[i].desc.memory.data,
                         m_units[i].desc.width, m_units[i].desc.height, unsigned(m_units[i].desc.format),
                         m_units[i].desc.mipmaps, unsigned(m_units[i].address.gamma));
    for (int i = 0; program && i < kUsedTextureUnits; ++i)
        if (m_units[i].control.enable && (program->usedUnits & (1u << i)))
            TraceTexture(m_units[i].desc);
    for (int i = 0; i < kMaxVertexAttributes; ++i)
        if (m_streams[size_t(i)].size)
            std::fprintf(f, "   attribute %d size %u type %d stride %u\n", i, m_streams[size_t(i)].size,
                         int(m_streams[size_t(i)].type), m_streams[size_t(i)].stride);
    for (int i = 0; i < 48; ++i) {
        const float* v = &m_vertexConstants[size_t(i) * 4];
        if (v[0] != 0 || v[1] != 0 || v[2] != 0 || v[3] != 0)
            std::fprintf(f, "   vc[%d] %g %g %g %g\n", i, v[0], v[1], v[2], v[3]);
    }
    if (m_fragmentProgram && !m_fragmentCode.IsNull()) {
        for (int slot = 0; slot < kMaxFragmentConstants; ++slot) {
            const uint32_t offset = m_fragmentProgram->constantOffset[slot];
            if (offset == kNoFragmentConstant)
                continue;
            float v[4];
            ReadFragmentConstant(static_cast<const uint8_t*>(m_fragmentCode.data) + offset, v);
            std::fprintf(f, "   fc[%d] %g %g %g %g\n", slot, v[0], v[1], v[2], v[3]);
        }
    }
    if (!program || m_targetFramebuffer == 0)
        return;
    const int width = int(m_surface.width * m_targetScale), height = int(m_surface.height * m_targetScale), step = std::max(1, width / 320);
    std::vector<uint8_t> pixels(size_t(width) * size_t(height) * 4);
    g_gl.PixelStorei(GL_PACK_ALIGNMENT, 4);
    if (!m_surface.color[0].IsNull()) {
        g_gl.ReadPixels(0, 0, width, height, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
    } else {
        // Depth only (a shadow map): the depth as grey.
        std::vector<float> depth(size_t(width) * size_t(height));
        g_gl.ReadPixels(0, 0, width, height, GL_DEPTH_COMPONENT, GL_FLOAT, depth.data());
        for (size_t i = 0; i < depth.size(); ++i)
            pixels[i * 4] = pixels[i * 4 + 1] = pixels[i * 4 + 2] = uint8_t(depth[i] * 255.0f);
    }
    const std::string name = m_tracePath + "." + std::to_string(number) + ".ppm";
    if (std::FILE* image = std::fopen(name.c_str(), "wb")) {
        std::fprintf(image, "P6 %d %d 255\n", width / step, height / step);
        for (int y = 0; y + step <= height / step * step; y += step)
            for (int x = 0; x + step <= width / step * step; x += step)
                std::fwrite(&pixels[(size_t(y) * size_t(width) + size_t(x)) * 4], 1, 3, image);
        std::fclose(image);
    }
}

// Each texture a traced draw reads, once: colour left, alpha right (file.tex_ADDRESS.ppm).
void GlDevice::TraceTexture(const TextureDesc& desc)
{
    if (!m_tracedTextures.insert(desc.memory.data).second)
        return;
    GLenum target = 0;
    ImagePosition window;
    const GLuint texture = m_textures.Resolve(desc, target, window);
    if (texture == 0 || target != GL_TEXTURE_2D || window.image)
        return;
    GLint width = 0, height = 0;
    g_gl.ActiveTexture(GL_TEXTURE0);
    g_gl.BindTexture(GL_TEXTURE_2D, texture);
    g_gl.GetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_WIDTH, &width);
    g_gl.GetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_HEIGHT, &height);
    if (width <= 0 || height <= 0)
        return;
    std::vector<uint8_t> pixels(size_t(width) * size_t(height) * 4);
    g_gl.PixelStorei(GL_PACK_ALIGNMENT, 4);
    g_gl.GetTexImage(GL_TEXTURE_2D, 0, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
    char suffix[40];
    std::snprintf(suffix, sizeof(suffix), ".tex_%p.ppm", desc.memory.data);
    if (std::FILE* image = std::fopen((m_tracePath + suffix).c_str(), "wb")) {
        std::fprintf(image, "P6 %d %d 255\n", width * 2, height);
        for (int y = 0; y < height; ++y) {
            const uint8_t* row = &pixels[size_t(y) * size_t(width) * 4];
            for (int x = 0; x < width; ++x)
                std::fwrite(row + size_t(x) * 4, 1, 3, image);
            for (int x = 0; x < width; ++x) {
                const uint8_t grey[3] = { row[size_t(x) * 4 + 3], row[size_t(x) * 4 + 3], row[size_t(x) * 4 + 3] };
                std::fwrite(grey, 1, 3, image);
            }
        }
        std::fclose(image);
    }
}

void GlDevice::TraceFlip()
{
    if (m_traceFile) {
        std::fclose(m_traceFile);
        m_traceFile = nullptr;
    }
    if (!m_tracePath.empty() && std::remove((m_tracePath + ".go").c_str()) == 0) {
        m_traceFile = std::fopen(m_tracePath.c_str(), "w");
        m_traceDraw = 0;
        m_tracedTextures.clear();
    }
}

void GlDevice::DrawArrays(PrimitiveType primitive, uint32_t first, uint32_t count, const uint8_t* inlineData)
{
    const GlProgram* program = PrepareDraw(count);
    struct Trace {
        GlDevice& device;
        const GlProgram* program;
        PrimitiveType primitive;
        uint32_t count;
        ~Trace() { device.TraceDraw("arrays", program, primitive, count); }
    } trace{ *this, program, primitive, count };
    if (!program)
        return;
    const Functions& gl = g_gl;
    gl.Uniform1i(program->attributes, GLint(m_geometry.BindVertices(m_streams, first, count, inlineData)));
    gl.Disable(GL_PRIMITIVE_RESTART);
    if (primitive != PrimitiveType::Quads) {
        gl.DrawArrays(DrawMode(primitive), 0, GLsizei(count));
        return;
    }
    IndexRange indices;
    m_geometry.BindQuadIndices(count, indices);
    gl.DrawElementsBaseVertex(GL_TRIANGLES, GLsizei(indices.count), GL_UNSIGNED_INT,
                              reinterpret_cast<const void*>(indices.offset), 0);
}

void GlDevice::DrawInline(const cmd::DrawInline& draw, const uint8_t* data)
{
    uint32_t stride = 0;
    for (const VertexStream& stream : m_streams)
        if (stream.size != 0)
            stride = std::max<uint32_t>(stride, stream.stride);
    if (stride == 0) {
        Warn("inline vertices without a format");
        return;
    }
    DrawArrays(draw.primitive, 0, draw.dwordCount * 4 / stride, data);
}

void GlDevice::ApplyRestart(bool restart)
{
    if (!restart) {
        g_gl.Disable(GL_PRIMITIVE_RESTART);
        return;
    }
    g_gl.Enable(GL_PRIMITIVE_RESTART);
    g_gl.PrimitiveRestartIndex(GeometryCache::kRestart);
}

void GlDevice::DrawIndexed(const cmd::DrawIndexed& draw)
{
    const GlProgram* program = draw.indices.IsNull() ? nullptr : PrepareDraw(draw.count);
    if (!program)
        return;
    const Functions& gl = g_gl;
    const bool restart = m_state.restartIndexEnable;
    IndexRange indices;
    if (!m_geometry.BindIndices(draw, restart ? &m_state.restartIndex : nullptr, indices))
        return;
    // Only the vertices the indices name are sent.
    const uint32_t attributes = m_geometry.BindVertices(m_streams, indices.lowest, indices.highest - indices.lowest + 1,
                                                        nullptr);
    gl.Uniform1i(program->attributes, GLint(attributes));
    ApplyRestart(restart);
    gl.DrawElementsBaseVertex(DrawMode(draw.primitive), GLsizei(indices.count), GL_UNSIGNED_INT,
                              reinterpret_cast<const void*>(indices.offset), -GLint(indices.lowest));
    TraceDraw("indexed", program, draw.primitive, draw.count);
}

// Rain is thousands of small meshes: one draw for all where the program can take the constants from
// the instances, otherwise one after the other.
void GlDevice::DrawInstances(const cmd::DrawInstances& draw, const float* constants)
{
    constexpr size_t kFloats = cmd::kInstanceConstants * 4;
    const GlProgram* program = m_shaders.Find(m_vertexProgram, m_fragmentProgram);
    if (!program)
        return;
    if (program->instanced < 0 || (draw.primitive == PrimitiveType::Quads && draw.indices.IsNull())) {
        for (uint32_t i = 0; i < draw.instances; ++i) {
            std::memcpy(m_vertexConstants.data(), constants + i * kFloats, kFloats * sizeof(float));
            m_vertexConstantsDirty = true;
            if (draw.indices.IsNull())
                DrawArrays(draw.primitive, 0, draw.count, nullptr);
            else
                DrawIndexed(cmd::DrawIndexed{ draw.primitive, draw.count, draw.indexType, draw.indices });
        }
        return;
    }
    program = PrepareDraw(draw.count * draw.instances);
    if (!program)
        return;
    const Functions& gl = g_gl;
    IndexRange indices;
    uint32_t first = 0, vertices = draw.count;
    const bool restart = m_state.restartIndexEnable && !draw.indices.IsNull();
    if (!draw.indices.IsNull()) {
        if (!m_geometry.BindIndices({ draw.primitive, draw.count, draw.indexType, draw.indices },
                                    restart ? &m_state.restartIndex : nullptr, indices))
            return;
        first = indices.lowest;
        vertices = indices.highest - indices.lowest + 1;
    }
    gl.Uniform1i(program->attributes, GLint(m_geometry.BindVertices(m_streams, first, vertices, nullptr)));
    gl.Uniform1i(program->instanced, 1);
    ApplyRestart(restart);
    m_geometry.BindInstances(constants, draw.instances);
    if (draw.indices.IsNull())
        gl.DrawArraysInstanced(DrawMode(draw.primitive), 0, GLsizei(draw.count), GLsizei(draw.instances));
    else
        gl.DrawElementsInstancedBaseVertex(DrawMode(draw.primitive), GLsizei(indices.count), GL_UNSIGNED_INT,
                                           reinterpret_cast<const void*>(indices.offset), GLsizei(draw.instances),
                                           -GLint(indices.lowest));
    m_geometry.UnbindInstances();
    gl.Uniform1i(program->instanced, 0);
    TraceDraw("instances", program, draw.primitive, draw.count * draw.instances);
}

// --- copies -----------------------------------------------------------------------------

// The rectangles are x, y, width, height in the game's pixels.
void GlDevice::Blit(const RenderImage& from, const GLint fromRect[4], const RenderImage& to, const GLint toRect[4],
                    bool filter)
{
    if (from.depth != to.depth) {
        Warn("copy between a colour and a depth image left out");
        return;
    }
    const Functions& gl = g_gl;
    const GLuint source = GetFramebuffer(from);
    const GLuint target = GetFramebuffer(to);
    gl.BindFramebuffer(GL_READ_FRAMEBUFFER, source);
    gl.BindFramebuffer(GL_DRAW_FRAMEBUFFER, target);
    gl.Disable(GL_SCISSOR_TEST);
    gl.ColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    const GLbitfield bits = from.depth ? GLbitfield(GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT)
                                       : GLbitfield(GL_COLOR_BUFFER_BIT);
    const auto a = ScaledRect(fromRect[0], fromRect[1], fromRect[2], fromRect[3], from.scale);
    const auto b = ScaledRect(toRect[0], toRect[1], toRect[2], toRect[3], to.scale);
    gl.BlitFramebuffer(a[0], a[1], a[0] + a[2], a[1] + a[3], b[0], b[1], b[0] + b[2], b[1] + b[3], bits,
                       (filter || from.scale != to.scale) && !from.depth ? GL_LINEAR : GL_NEAREST);
    m_stateDirty = true;
}

// Pixels of A8R8G8B8 memory into a render image.
void GlDevice::UploadRows(RenderImage& image, uint32_t x, uint32_t y, const uint8_t* source, uint32_t pitch,
                          uint32_t width, uint32_t height)
{
    if (image.depth || image.format != GL_RGBA8 || image.bytesPerPixel != 4) {
        Warn("copy from memory into this kind of render target left out");
        return;
    }
    std::vector<uint8_t> pixels(size_t(width) * height * 4);
    uint8_t* to = pixels.data();
    for (uint32_t row = 0; row < height; ++row) {
        const uint8_t* from = source + size_t(row) * pitch;
        for (uint32_t i = 0; i < width; ++i, from += 4, to += 4) {
            to[0] = from[1];
            to[1] = from[2];
            to[2] = from[3];
            to[3] = from[0];
        }
    }
    const Functions& gl = g_gl;
    gl.ActiveTexture(GL_TEXTURE0);
    gl.PixelStorei(GL_UNPACK_ALIGNMENT, 1);
    if (image.scale == 1.0f) {
        gl.BindTexture(GL_TEXTURE_2D, image.texture);
        gl.TexSubImage2D(GL_TEXTURE_2D, 0, GLint(x), GLint(y), GLsizei(width), GLsizei(height), GL_RGBA,
                         GL_UNSIGNED_BYTE, pixels.data());
        return;
    }
    // Into an image with more (or fewer) pixels by way of one of the memory's size.
    RenderImage plain = image;
    plain.width = width;
    plain.height = height;
    plain.scale = 1.0f;
    gl.GenTextures(1, &plain.texture);
    gl.BindTexture(GL_TEXTURE_2D, plain.texture);
    gl.TexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, GLsizei(width), GLsizei(height), 0, GL_RGBA, GL_UNSIGNED_BYTE,
                  pixels.data());
    gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, 0);
    GLuint buffers[2];
    gl.GenFramebuffers(2, buffers);
    gl.BindFramebuffer(GL_READ_FRAMEBUFFER, buffers[0]);
    gl.FramebufferTexture2D(GL_READ_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, plain.texture, 0);
    gl.BindFramebuffer(GL_DRAW_FRAMEBUFFER, buffers[1]);
    gl.FramebufferTexture2D(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, image.texture, 0);
    gl.Disable(GL_SCISSOR_TEST);
    gl.ColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    const auto into = ScaledRect(int(x), int(y), int(width), int(height), image.scale);
    gl.BlitFramebuffer(0, 0, GLint(width), GLint(height), into[0], into[1], into[0] + into[2], into[1] + into[3],
                       GL_COLOR_BUFFER_BIT, GL_LINEAR);
    gl.DeleteFramebuffers(2, buffers);
    gl.DeleteTextures(1, &plain.texture);
    m_stateDirty = true;
}

void GlDevice::Copy(const cmd::CopyImage& copy)
{
    if (copy.src.IsNull() || copy.dst.IsNull())
        return;
    ImagePosition from = m_textures.FindRenderImage(copy.src.data);
    if (from.image) {
        const RenderImage source = *from.image;
        const ImagePosition inside = m_textures.FindRenderImage(copy.dst.data);
        const uint32_t right = inside.x + copy.dstX + copy.width;
        const uint32_t bottom = inside.y + copy.dstY + copy.height;
        const bool fits = inside.image && !inside.image->provisional && inside.image->width >= right &&
                          inside.image->height >= bottom;
        RenderImage* target = fits ? inside.image
                                   : m_textures.GetCopyTarget(copy.dst.data, source, copy.dstX + uint32_t(copy.width),
                                                              copy.dstY + uint32_t(copy.height), copy.dstPitch);
        if (!target)
            return;
        const GLint fromRect[4] = { GLint(from.x + copy.srcX), GLint(from.y + copy.srcY), copy.width, copy.height };
        const GLint toRect[4] = { GLint((fits ? inside.x : 0) + copy.dstX), GLint((fits ? inside.y : 0) + copy.dstY),
                                  copy.width, copy.height };
        Blit(source, fromRect, *target, toRect, false);
        return;
    }
    const auto* source = static_cast<const uint8_t*>(copy.src.data) + size_t(copy.srcY) * copy.srcPitch +
                         size_t(copy.srcX) * copy.bytesPerPixel;
    if (const ImagePosition to = m_textures.FindRenderImage(copy.dst.data); to.image) {
        if (to.x + copy.dstX + copy.width <= to.image->width && to.y + copy.dstY + copy.height <= to.image->height)
            UploadRows(*to.image, to.x + copy.dstX, to.y + copy.dstY, source, copy.srcPitch, copy.width, copy.height);
        return;
    }
    // Memory to memory.
    auto* target = static_cast<uint8_t*>(const_cast<void*>(copy.dst.data)) + size_t(copy.dstY) * copy.dstPitch +
                   size_t(copy.dstX) * copy.bytesPerPixel;
    for (uint32_t row = 0; row < copy.height; ++row)
        std::memmove(target + size_t(row) * copy.dstPitch, source + size_t(row) * copy.srcPitch,
                     size_t(copy.width) * copy.bytesPerPixel);
}

// A scaled copy between two images in plain memory, taking the nearest pixels.
void GlDevice::ScaleMemory(const cmd::ScaleImage& scale)
{
    if (scale.src.IsNull() || scale.dst.IsNull())
        return;
    const auto* source = static_cast<const uint8_t*>(scale.src.data);
    auto* target = static_cast<uint8_t*>(const_cast<void*>(scale.dst.data));
    for (uint32_t y = 0; y < scale.dstHeight; ++y) {
        const uint8_t* from = source + size_t(y * scale.srcHeight / scale.dstHeight) * scale.srcPitch;
        uint8_t* to = target + size_t(y) * scale.dstPitch;
        for (uint32_t x = 0; x < scale.dstWidth; ++x)
            std::memcpy(to + size_t(x) * scale.bytesPerPixel,
                        from + size_t(x * scale.srcWidth / scale.dstWidth) * scale.bytesPerPixel, scale.bytesPerPixel);
    }
}

void GlDevice::Scale(const cmd::ScaleImage& scale)
{
    const ImagePosition from = m_textures.FindRenderImage(scale.src.data);
    if (!from.image) {
        ScaleMemory(scale);
        return;
    }
    const RenderImage source = *from.image;
    RenderImage* target = m_textures.GetCopyTarget(scale.dst.data, source, scale.dstWidth, scale.dstHeight, scale.dstPitch);
    if (!target)
        return;
    const GLint fromRect[4] = { GLint(from.x), GLint(from.y), scale.srcWidth, scale.srcHeight };
    const GLint toRect[4] = { 0, 0, scale.dstWidth, scale.dstHeight };
    Blit(source, fromRect, *target, toRect, scale.filter);
}

// --- queries ------------------------------------------------------------------------------

void GlDevice::EndCounting()
{
    if (m_queryOpen)
        g_gl.EndQuery(GL_SAMPLES_PASSED);
    m_queryOpen = false;
}

// Publishes the reports whose queries have results, in order; with 'wait'
// all of them.
void GlDevice::ResolveReports(bool wait)
{
    const Functions& gl = g_gl;
    size_t done = 0;
    for (; done < m_pendingReports.size(); ++done) {
        const PendingReport& report = m_pendingReports[done];
        if (!wait && !report.queries.empty()) {
            GLuint available = 0;
            gl.GetQueryObjectuiv(report.queries.back(), GL_QUERY_RESULT_AVAILABLE, &available);
            if (!available)
                break;
        }
        uint32_t pixels = 0;
        for (GLuint query : report.queries) {
            GLuint value = 0;
            gl.GetQueryObjectuiv(query, GL_QUERY_RESULT, &value);
            pixels += value;
        }
        // The game counts its own pixels.
        const float scale = m_textures.RenderScale();
        m_reports[report.index] = uint32_t(float(pixels) / (scale * scale));
    }
    m_pendingReports.erase(m_pendingReports.begin(), m_pendingReports.begin() + ptrdiff_t(done));
    if (m_pendingReports.empty() && !m_retiredQueries.empty()) {
        gl.DeleteQueries(GLsizei(m_retiredQueries.size()), m_retiredQueries.data());
        m_retiredQueries.clear();
    }
}

// --- display --------------------------------------------------------------------------------

bool GlDevice::SetDisplayBuffer(uint8_t id, const DisplayBuffer& buffer)
{
    if (id >= m_displayBuffers.size() || buffer.memory.IsNull() || buffer.width == 0 || buffer.height == 0)
        return false;
    std::lock_guard<std::mutex> lock(m_mutex);
    m_displayBuffers[id] = buffer;
    return true;
}

// Runs the antialiasing pass; the result's texture, or the image's own when that fails.
GLuint GlDevice::SmoothFrame(const RenderImage& image)
{
    const Functions& gl = g_gl;
    const GlProgram* program = m_shaders.GetSmoothProgram();
    if (!program)
        return image.texture;
    SmoothedFrame& out = m_smoothed;
    gl.ActiveTexture(GL_TEXTURE0);
    gl.BindSampler(0, 0);
    const uint32_t width = uint32_t(image.Pixels(int(image.width)));
    const uint32_t height = uint32_t(image.Pixels(int(image.height)));
    if (out.width != width || out.height != height) {
        if (!out.texture) {
            gl.GenTextures(1, &out.texture);
            gl.GenFramebuffers(1, &out.framebuffer);
        }
        out.width = width;
        out.height = height;
        gl.BindTexture(GL_TEXTURE_2D, out.texture);
        gl.TexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, GLsizei(out.width), GLsizei(out.height), 0, GL_RGBA, GL_UNSIGNED_BYTE,
                      nullptr);
        gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        gl.BindFramebuffer(GL_FRAMEBUFFER, out.framebuffer);
        gl.FramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, out.texture, 0);
    }
    gl.BindFramebuffer(GL_FRAMEBUFFER, out.framebuffer);
    gl.Viewport(0, 0, GLsizei(out.width), GLsizei(out.height));
    gl.UseProgram(program->id);
    gl.BindTexture(GL_TEXTURE_2D, image.texture);
    gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);   // no mipmaps
    for (uint32_t i = 0; i < uint32_t(kMaxVertexAttributes); ++i)
        gl.DisableVertexAttribArray(i);
    gl.DrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    gl.BindFramebuffer(GL_FRAMEBUFFER, 0);
    return out.texture;
}

// Shows a display buffer in the window, as large as fits with its aspect.
void GlDevice::Present(uint8_t buffer)
{
    ++m_stats.flips;
    TraceFlip();
    const Functions& gl = g_gl;
    const DisplayBuffer& display = m_displayBuffers[buffer & 7];
    const RenderImage* image = m_textures.FindExact(display.memory.data);
    const GlProgram* program = m_shaders.GetPresentProgram();
    int width = 0, height = 0;
    plat::GetWindowPixelSize(&width, &height);

    gl.BindFramebuffer(GL_FRAMEBUFFER, 0);
    for (GLenum off : { GL_SCISSOR_TEST, GL_BLEND, GL_DEPTH_TEST, GL_STENCIL_TEST, GL_CULL_FACE, GL_CLIP_DISTANCE0, GL_CLIP_DISTANCE1,
                        GL_CLIP_DISTANCE2, GL_CLIP_DISTANCE3, GL_CLIP_DISTANCE4, GL_CLIP_DISTANCE5 })
        gl.Disable(off);
    gl.ColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    gl.ClearColor(0.0f, 0.0f, 0.0f, 1.0f);
    gl.Clear(GL_COLOR_BUFFER_BIT);
    const bool smooth = m_smoothNextFlip.exchange(false);
    const GLuint picture = !image ? 0 : smooth ? SmoothFrame(*image) : image->texture;
    if (!image)
        Warn("flip to a display buffer nothing was drawn into");
    if (image && program && width > 0 && height > 0) {
        const int fitWidth = std::min(width, int(int64_t(height) * display.width / display.height));
        const int fitHeight = std::min(height, int(int64_t(width) * display.height / display.width));
        gl.Viewport((width - fitWidth) / 2, (height - fitHeight) / 2, fitWidth, fitHeight);
        gl.UseProgram(program->id);
        gl.Uniform1f(program->alphaRef, m_gamma);
        gl.ActiveTexture(GL_TEXTURE0);
        gl.BindSampler(0, 0);
        gl.BindTexture(GL_TEXTURE_2D, picture);
        gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        for (uint32_t i = 0; i < uint32_t(kMaxVertexAttributes); ++i)
            gl.DisableVertexAttribArray(i);
        gl.DrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    }
    if (!m_screenshotPath.empty() && m_stats.flips >= m_screenshotFlip)
        SaveScreenshot(width, height);

    const int interval = m_flipMode == FlipMode::VSync ? 1 : 0;
    if (interval != m_swapInterval) {
        m_swapInterval = interval;
        plat::SetSwapInterval(interval);
    }
    if (image) {
        plat::SwapGameWindow();   // otherwise what was shown last stays
        // Drivers like to collect several frames before they show one, and every one of them
        // makes the controls answer later: this frame has to be drawn before the next begins.
        if (GLsync drawn = gl.FenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0)) {
            gl.ClientWaitSync(drawn, GL_SYNC_FLUSH_COMMANDS_BIT, 100000000);   // a tenth of a second at most
            gl.DeleteSync(drawn);
        }
    }
    m_stateDirty = true;
    m_textures.SetRenderScale(m_wantedScale);
    m_textures.NextFrame();
    m_geometry.NextFrame();
    m_currentBuffer = buffer;
    m_flipDone = true;
}

// Writes the window's picture as a 24-bit BMP file, once.
void GlDevice::SaveScreenshot(int width, int height)
{
    const uint32_t rowBytes = (uint32_t(width) * 3 + 3) & ~3u;
    std::vector<uint8_t> pixels(size_t(rowBytes) * uint32_t(height));
    g_gl.PixelStorei(GL_PACK_ALIGNMENT, 4);
    g_gl.ReadBuffer(GL_BACK);
    g_gl.ReadPixels(0, 0, width, height, GL_BGR, GL_UNSIGNED_BYTE, pixels.data());

    uint8_t header[54] = { 'B', 'M' };
    const auto put = [&header](int at, uint32_t value) {
        for (int i = 0; i < 4; ++i)
            header[at + i] = uint8_t(value >> (8 * i));
    };
    put(2, uint32_t(sizeof(header) + pixels.size()));
    put(10, sizeof(header));
    put(14, 40);
    put(18, uint32_t(width));
    put(22, uint32_t(height));
    put(26, 1u | (24u << 16));   // one plane, 24 bits
    put(34, uint32_t(pixels.size()));
    if (std::FILE* file = std::fopen(m_screenshotPath.c_str(), "wb")) {
        std::fwrite(header, 1, sizeof(header), file);
        std::fwrite(pixels.data(), 1, pixels.size(), file);
        std::fclose(file);
        plat::Log(plat::LogLevel::Info, "Screenshot of flip %u: %s (%u draws, %u left out or failed checks so far, %u static vertex and "
                  "index ranges)\n",
                  m_stats.flips, m_screenshotPath.c_str(), m_stats.drawCalls, m_stats.validationErrors,
                  m_geometry.GetStats().staticRanges);
    }
    m_screenshotPath.clear();
}

} // namespace

bool ShowImage(const uint8_t* pixels, int width, int height)
{
    if (!plat::AcquireGlContext())
        return false;
    if (!LoadFunctions()) {
        plat::ReleaseGlContext();
        return false;
    }
    const Functions& gl = g_gl;
    GLuint texture = 0, framebuffer = 0;
    gl.GenTextures(1, &texture);
    gl.BindTexture(GL_TEXTURE_2D, texture);
    gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    gl.PixelStorei(GL_UNPACK_ALIGNMENT, 4);
    gl.TexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE, pixels);
    gl.GenFramebuffers(1, &framebuffer);
    gl.BindFramebuffer(GL_READ_FRAMEBUFFER, framebuffer);
    gl.FramebufferTexture2D(GL_READ_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, texture, 0);
    gl.BindFramebuffer(GL_DRAW_FRAMEBUFFER, 0);
    int windowWidth = 0, windowHeight = 0;
    plat::GetWindowPixelSize(&windowWidth, &windowHeight);
    // GL's first row is the window's bottom one.
    gl.BlitFramebuffer(0, 0, width, height, 0, windowHeight, windowWidth, 0, GL_COLOR_BUFFER_BIT, GL_NEAREST);
    const bool ok = gl.GetError() == GL_NO_ERROR;
    plat::SwapGameWindow();
    gl.BindFramebuffer(GL_READ_FRAMEBUFFER, 0);
    gl.DeleteFramebuffers(1, &framebuffer);
    gl.DeleteTextures(1, &texture);
    plat::ReleaseGlContext();
    return ok;
}

std::unique_ptr<Device> CreateGlDevice()
{
    constexpr int kWindowWidth = 1280;
    constexpr int kWindowHeight = 720;
    if (!plat::OpenGameWindow(plat::kGameWindowTitle, kWindowWidth, kWindowHeight))
        return nullptr;
    auto device = std::make_unique<GlDevice>();
    const bool ready = plat::AcquireGlContext() && device->Create();
    plat::ReleaseGlContext();
    if (!ready) {
        plat::Log(plat::LogLevel::Warning, "The OpenGL device cannot be used: running without graphics\n");
        return nullptr;
    }
    return device;
}

} // namespace agl::gpu::gl

#endif

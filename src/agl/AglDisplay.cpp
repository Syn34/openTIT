// openTIT - Agl display settings and frame command buffer housekeeping.
#include "agl/AglDisplay.h"
#include "agl/AglState.h"
#include "agl/AglVideo.h"

#include "agl/gpu/Device.h"

#include "ape/math/ApeMatrixOps.h"

#include <cmath>
#include <cstdio>

namespace agl {

namespace {

constexpr float kMinGamma = 0.8f;
constexpr float kMaxGamma = 1.2f;

float g_gamma = 1.0f;   // 0x010F0E58

AglDisplaySettings g_display;
AglLightingSettings g_lighting;

AglStereoMode g_stereoMode = kAglStereo_Mono;   // 0x010F0ED8
bool g_stereoEnabled = false;                   // 0x00F671DC
float g_stereoSeparation = 1.0f;                // 0x010F0EC8
float g_stereoConvergence = 0.05f;              // 0x010F0ECC

constexpr float kMinSeparation = 0.1f;
constexpr float kMaxSeparation = 150.0f;
constexpr float kMinConvergence = 0.01f;
constexpr float kMaxConvergence = 0.1f;

float ClampF(float value, float lo, float hi)
{
    if (value < lo)
        return lo;
    return value <= hi ? value : hi;
}

} // namespace

AglDisplaySettings& GetDisplaySettings()
{
    return g_display;
}

bool IsPostProcessEnabled()
{
    return g_display.postProcessEnabled && !(g_display.debugFlags & 0x10);
}

AglLightingSettings& GetLightingSettings()
{
    return g_lighting;
}

AglStereoMode GetStereoMode()
{
    return g_stereoMode;
}

void SetStereoMode(AglStereoMode mode)
{
    g_stereoMode = mode;
}

// @func 0x00536958 AglStereo::SetEnabled
void SetStereoEnabled(bool enable)
{
    g_stereoEnabled = enable && g_display.stereoAvailable;
}

bool IsStereoEnabled()
{
    return g_stereoEnabled;
}

// @func 0x00536998 AglStereo::SetSeparation
void SetStereoSeparation(float separation)
{
    g_stereoSeparation = ClampF(separation, kMinSeparation, kMaxSeparation);
}

// @func 0x005369E8 AglStereo::SetConvergence
void SetStereoConvergence(float convergence)
{
    g_stereoConvergence = ClampF(convergence, kMinConvergence, kMaxConvergence);
}

// @func 0x00536A38 AglStereo::SetParams
void SetStereoParams(float separation, float convergence)
{
    g_stereoSeparation = ClampF(separation, kMinSeparation, kMaxSeparation);
    g_stereoConvergence = ClampF(convergence, kMinConvergence, kMaxConvergence);
}

float GetStereoSeparation()
{
    return g_stereoSeparation;
}

float GetStereoConvergence()
{
    return g_stereoConvergence;
}

// @func 0x00536290 StereoAdjustProjection
// Builds one eye's projection from a mono perspective projection (row
// vectors): the eye is moved sideways in view space and the image is shifted
// back in clip space so objects at the convergence distance keep zero
// parallax. 'separation' scales the view-space shift (it multiplies the
// projection's depth term), 'convergence' (0..1) scales the on-screen shift,
// which is the viewer's eye distance as a fraction of the TV width reported by
// the 3D set-up. Anything that is not a plain perspective projection, or
// parameters out of range, is reported and passed through unchanged.
void StereoAdjustProjection(ape::Matrix44& out, const ape::Matrix44& projection, float separation,
                            float convergence, AglStereoMode mode)
{
    out = projection;
    if (mode != kAglStereo_Left && mode != kAglStereo_Right)
        return;

    const ape::Vec4* m = projection.rows;
    const bool perspective = m[0].y == 0.0f && m[0].z == 0.0f && m[0].w == 0.0f &&
                             m[1].x == 0.0f && m[1].z == 0.0f && m[1].w == 0.0f &&
                             m[2].x == 0.0f && m[2].y == 0.0f &&
                             m[3].x == 0.0f && m[3].y == 0.0f && m[3].w == 0.0f;
    if (!perspective || convergence < 0.0f || convergence > 1.0f || separation < 0.0f) {
        std::printf("StereoAdjustProjection: invalid projection or stereo parameters\n");
        return;
    }

    // 16:9 screen width from the diagonal, in centimetres.
    constexpr float kDiagonalToWidth = 1.14735f;
    constexpr float kCmPerInch = 2.54f;
    const AglVideoOutput& video = GetVideoOutput();
    const float screenWidthCm = video.screenSizeInches / kDiagonalToWidth * kCmPerInch;
    const float screenShift = video.eyeDistanceCm * convergence / screenWidthCm;
    const float viewShift = std::fabs(screenShift * separation * m[2].w / m[0].x);

    // Left eye: view moved by +viewShift, image by -screenShift; right eye
    // the opposite.
    const float sign = mode == kAglStereo_Left ? 1.0f : -1.0f;
    const float clipShift = -sign * screenShift;
    const float eyeShift = sign * viewShift;

    // out = Translate(eyeShift, 0, 0) * projection * ClipShiftX(clipShift)
    for (int row = 0; row < 4; ++row)
        out.rows[row].x = m[row].x + clipShift * m[row].w;
    out.rows[3].x += eyeShift * out.rows[0].x;
    out.rows[3].y += eyeShift * out.rows[0].y;
    out.rows[3].z += eyeShift * out.rows[0].z;
    out.rows[3].w += eyeShift * out.rows[0].w;
}

// @func 0x0052F8A0 AglDisplay::SetGamma
void SetDisplayGamma(float gamma)
{
    float clamped = kMinGamma;
    if (gamma >= kMinGamma)
        clamped = gamma <= kMaxGamma ? gamma : kMaxGamma;
    if (g_gamma == clamped)
        return;
    g_gamma = clamped;
    if (gpu::Device* device = gpu::GetDevice())
        device->SetGamma(clamped);
}

float GetDisplayGamma()
{
    return g_gamma;
}

// @func 0x00537ED0 AglPs3CmndBuf::OnOverflow
bool OnFrameCommandOverflow(gpu::CommandList& list, size_t commandsNeeded)
{
    std::printf("AglPs3CmndBuf: Overflow: [%s], curr:%zu, overflow: %zu commands\n", list.GetName(),
                list.GetCommandCount(), commandsNeeded);
    return true;
}

// @func 0x00537818 AglVertexProgram::OnOverflow
bool OnBlockCommandOverflow(gpu::CommandList& list, size_t commandsNeeded)
{
    return true;
}

// @func 0x00537DD4 ReserveCommandBlock
AglCommandBlock ReserveCommandBlock()
{
    AglCommandBlock block;
    block.commands = std::make_shared<gpu::CommandList>("AglCommandBlock");
    Cmd().Call(*block.commands);
    return block;
}

// @func 0x00537D5C CallCommandBlock
void CallCommandBlock(const AglCommandBlock& block)
{
    if (block.commands)
        Cmd().Call(*block.commands);
}

} // namespace agl

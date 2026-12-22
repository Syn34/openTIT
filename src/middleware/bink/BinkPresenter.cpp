// openTIT - Drawing the frames of a movie.
//
// The console draws a frame as one quad whose fragment program samples the Y, cR, cB and
// alpha planes. Here the planes are turned into one image on the CPU, which the renderer's
// plain "texture times colour" program draws.
#include "middleware/bink/Bink.h"

#include "agl/AglPostProcShaders.h"
#include "agl/AglPrimitives.h"
#include "agl/AglShader.h"
#include "agl/AglState.h"
#include "agl/AglTypes.h"
#include "ape/level/ApeGuiMovie.h"

namespace bink {

namespace {

// The image of the frame shown last. Movies are rarely of different sizes, and only one
// plays at a time.
agl::AglTextureImage g_image;

// Writes the planes as A, R, G, B bytes (the A8R8G8B8 layout of the console's memory).
void ConvertFrame(const FramePlanes& planes, uint32_t width, uint32_t height, uint8_t* out, uint32_t pitch) {
    for (uint32_t y = 0; y < height; ++y) {
        const uint8_t* ly = planes.y->pixels.data() + size_t(y) * planes.y->stride;
        const uint8_t* lu = planes.u->pixels.data() + size_t(y / 2) * planes.u->stride;
        const uint8_t* lv = planes.v->pixels.data() + size_t(y / 2) * planes.v->stride;
        const uint8_t* la = planes.a ? planes.a->pixels.data() + size_t(y) * planes.a->stride : nullptr;
        uint8_t* pixel = out + size_t(y) * pitch;
        for (uint32_t x = 0; x < width; ++x, pixel += 4) {
            pixel[0] = la ? la[x] : 255;
            PixelToRgb(ly[x], lu[x / 2], lv[x / 2], pixel + 1);
        }
    }
}

void PresentFrame(const ape::MovieFrameQuad& quad) {
    const auto* planes = static_cast<const FramePlanes*>(quad.planes);
    if (!planes || !planes->y || !planes->u || !planes->v || quad.frameWidth == 0 || quad.frameHeight == 0)
        return;
    if (g_image.desc.width != quad.frameWidth || g_image.desc.height != quad.frameHeight) {
        if (g_image.mem.data)
            agl::MemBlockFree(&g_image.mem);
        agl::TextureCreate(&g_image, uint16_t(quad.frameWidth), uint16_t(quad.frameHeight), 1, agl::kAglFmt_LinA8R8G8B8,
                           false, nullptr, true);
    }
    if (!g_image.mem.data)
        return;
    const uint32_t pitch = g_image.desc.pitch ? g_image.desc.pitch : quad.frameWidth * 4;
    ConvertFrame(*planes, quad.frameWidth, quad.frameHeight, static_cast<uint8_t*>(g_image.mem.data), pitch);

    agl::gpu::CommandList& cmd = agl::Cmd();
    agl::BindPassPrograms(agl::GetPassShaders().renderTxr);
    agl::SetShaderConstant(0, quad.color);
    cmd.SetBlendEnable(false);
    cmd.SetAlphaTestEnable(false);
    cmd.SetDepthTestEnable(false);
    cmd.SetDepthMask(false);
    cmd.SetStencilTestEnable(false);
    cmd.SetCullFaceEnable(false);
    agl::BindTexture(&g_image, 0, 1);

    struct Vertex {
        float position[3];
        uint8_t color[4];
        float uv[2];
    };
    const float x0 = quad.left, x1 = quad.left + quad.width;
    const float y0 = -quad.top, y1 = -quad.top - quad.height;
    const Vertex vertices[4] = {
        { { x0, y0, 0.0f }, { 255, 255, 255, 255 }, { 0.0f, 0.0f } },
        { { x1, y0, 0.0f }, { 255, 255, 255, 255 }, { 1.0f, 0.0f } },
        { { x0, y1, 0.0f }, { 255, 255, 255, 255 }, { 0.0f, 1.0f } },
        { { x1, y1, 0.0f }, { 255, 255, 255, 255 }, { 1.0f, 1.0f } },
    };
    agl::GetRenderState().vertexLayoutDirty = true;
    agl::DrawInlineVertices(agl::gpu::PrimitiveType::TriangleStrip, 4, vertices, *agl::GetDebugVertexDecl(false));
}

}  // namespace

void InstallMoviePresenter() { ape::SetMovieFramePresenter(&PresentFrame); }

}  // namespace bink

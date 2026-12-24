// openTIT - Images of the GL backend: textures uploaded from memory and the
// render targets that live only on the GPU.
//
// The game identifies every image by its address, as the console did. A
// surface that was drawn into stays a GL texture (its memory is never
// written back); everything else is uploaded from memory when a draw reads
// it, and again when its contents change.
#pragma once

#include "agl/gpu/GpuTypes.h"
#include "agl/gpu/gl/GlFunctions.h"

#include <cstdint>
#include <map>
#include <set>

namespace agl::gpu::gl {

// When contents that may be rewritten at any time are compared again: every
// frame while they are new, small or changing; after having kept still for a
// while only every few frames, or at once when graphics memory was allocated
// or freed (the address may hold something else since).
class ContentWatch {
public:
    bool Due(uint32_t frame, const void* data, size_t bytes) const;
    // The result of a comparison made in 'frame'.
    void Compared(uint32_t frame, bool still);

private:
    uint32_t m_frame = 0;         // of the last comparison
    uint32_t m_generation = 0;    // MemoryGeneration() then
    uint32_t m_still = 0;         // comparisons without a change in a row
};

// A colour or depth surface on the GPU. Row 0 of the GL texture is the top
// row of the console image. Sizes and places are the game's own pixels; the
// GL texture has 'scale' times as many in each direction (the resolution the
// player chose, see TextureCache::SetRenderScale).
struct RenderImage {
    GLuint texture = 0;
    GLenum format = 0;        // sized internal format
    bool depth = false;
    uint32_t width = 0;
    uint32_t height = 0;
    uint32_t pitch = 0;       // of the memory it stands for
    uint32_t bytesPerPixel = 4;
    bool swizzled = false;    // the memory layout (swizzled or linear) it stands for
    // Made by a copy that did not know the image's real size.
    bool provisional = false;
    float scale = 1.0f;

    // A distance or size of the game's in pixels of the GL texture.
    int Pixels(int value) const;
};

// A rectangle's position inside a render image.
struct ImagePosition {
    RenderImage* image = nullptr;
    uint32_t x = 0;
    uint32_t y = 0;
};

class TextureCache {
public:
    // The GL texture for 'desc': the render image at that address, or the
    // uploaded image. 0 when the format is not supported (logged once).
    // 'target' receives its kind (2D or cube map). 'window' receives the
    // render image and the place in it when the texture is only a part of a
    // larger surface (a shadow cascade); otherwise its image is null.
    GLuint Resolve(const TextureDesc& desc, GLenum& target, ImagePosition& window);

    // Render image for a surface at 'memory', made (cleared to zero) when
    // needed. A change of size keeps the overlapping part.
    RenderImage* GetRenderImage(const void* memory, bool depth, GLenum format, uint32_t bytesPerPixel,
                                uint32_t width, uint32_t height, uint32_t pitch, bool swizzled);
    // Render image that contains the address, null for plain memory.
    ImagePosition FindRenderImage(const void* memory);
    RenderImage* FindExact(const void* memory);

    // Destination image of a copy to 'memory' (see RenderImage::provisional).
    RenderImage* GetCopyTarget(const void* memory, const RenderImage& like, uint32_t width, uint32_t height,
                               uint32_t pitch);

    // How many pixels are drawn for each one of the game's, in each direction. The images
    // there are are drawn over in the new size. Square images keep the game's size: they are
    // shadow maps, not pictures of the screen.
    void SetRenderScale(float scale);
    float RenderScale() const { return m_renderScale; }

    // A new frame: contents of uploaded textures are looked at again.
    void NextFrame();
    // Changes when a render image's GL texture was replaced (frame buffer
    // objects made for the old one are stale).
    uint32_t Generation() const { return m_generation; }
    void Destroy();

private:
    struct Upload {
        GLuint texture = 0;
        GLenum target = 0;
        TextureDesc desc;
        uint64_t hash = 0;
        uint32_t checkedFrame = 0;    // the last frame that used it
        ContentWatch watch;
        size_t bytes = 0;
    };

    void Allocate(RenderImage& image);
    void Resize(RenderImage& image, uint32_t width, uint32_t height);
    bool UploadPixels(Upload& upload);
    void ReportOnce(const char* what, uint32_t format);

    std::map<const uint8_t*, RenderImage> m_images;
    std::map<const uint8_t*, Upload> m_uploads;
    std::set<uint32_t> m_reported;
    uint32_t m_frame = 1;
    uint32_t m_generation = 0;
    float m_renderScale = 1.0f;
};

// Contents fingerprint. Large images are sampled: 8 bytes out of every 64.
// NOTE: a change that misses every sample is not noticed.
uint64_t HashBytes(const uint8_t* data, size_t size);
// Byte size of an image with all its levels (and cube faces).
size_t TextureByteSize(const TextureDesc& desc);
// The GL swizzle (r, g, b, a) of a texture format and its component remap.
void TextureSwizzle(const TextureDesc& desc, GLint swizzle[4]);

} // namespace agl::gpu::gl

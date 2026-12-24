// openTIT - Images of the GL backend.
#if defined(OPENTIT_HAS_SDL)

#include "agl/gpu/gl/GlTextures.h"

#include "agl/gpu/Device.h"

#include "platform/Platform.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <vector>

namespace agl::gpu::gl {

namespace {

TextureFormat BaseFormat(const TextureDesc& desc)
{
    return static_cast<TextureFormat>(desc.format & kTexFmt_FormatMask);
}

bool IsLinear(const TextureDesc& desc)
{
    return (desc.format & kTexFmt_Linear) != 0;
}

bool IsBlockCompressed(TextureFormat format)
{
    return format == TextureFormat::DXT1 || format == TextureFormat::DXT3 || format == TextureFormat::DXT5;
}

// Bytes per texel, or per 4x4 block for the compressed formats; 0 for
// formats this backend does not read.
uint32_t ElementBytes(TextureFormat format)
{
    switch (format) {
    case TextureFormat::B8:
        return 1;
    case TextureFormat::A1R5G5B5: case TextureFormat::A4R4G4B4: case TextureFormat::R5G6B5:
    case TextureFormat::R5G5B5A1: case TextureFormat::D1R5G5B5: case TextureFormat::G8B8:
        return 2;
    case TextureFormat::A8R8G8B8: case TextureFormat::D8R8G8B8: case TextureFormat::X32F:
        return 4;
    case TextureFormat::DXT1: case TextureFormat::W16Z16Y16X16F:
        return 8;
    case TextureFormat::DXT3: case TextureFormat::DXT5: case TextureFormat::W32Z32Y32X32F:
        return 16;
    default:
        return 0;
    }
}

struct LevelLayout {
    uint32_t width, height;     // texels
    uint32_t columns, rows;     // elements (texels or blocks)
    uint32_t pitch;             // bytes per row of elements
    size_t offset;
    size_t bytes;
};

LevelLayout GetLevel(const TextureDesc& desc, uint32_t level, size_t offset)
{
    const TextureFormat format = BaseFormat(desc);
    LevelLayout l{};
    l.width = std::max(1u, uint32_t(desc.width) >> level);
    l.height = std::max(1u, uint32_t(desc.height) >> level);
    const uint32_t block = IsBlockCompressed(format) ? 4 : 1;
    l.columns = (l.width + block - 1) / block;
    l.rows = (l.height + block - 1) / block;
    const uint32_t tight = l.columns * ElementBytes(format);
    // Levels of a linear image share the pitch of the first one.
    // NOTE: AglTextureImage::Create gives block compressed images the pitch
    // of a texel row (a quarter of a block row) although their data is tight.
    l.pitch = IsLinear(desc) && desc.pitch > tight ? desc.pitch : tight;
    l.offset = offset;
    l.bytes = size_t(l.pitch) * l.rows;
    return l;
}

uint32_t LevelCount(const TextureDesc& desc)
{
    uint32_t levels = 1;
    for (uint32_t size = std::max(desc.width, desc.height); size > 1; size >>= 1)
        ++levels;
    return std::clamp<uint32_t>(desc.mipmaps, 1, levels);
}

constexpr size_t kCubeFaceAlignment = 128;

size_t FaceBytes(const TextureDesc& desc)
{
    size_t size = 0;
    for (uint32_t level = 0; level < LevelCount(desc); ++level)
        size += GetLevel(desc, level, size).bytes;
    return desc.cubemap ? (size + kCubeFaceAlignment - 1) & ~(kCubeFaceAlignment - 1) : size;
}

uint32_t Log2(uint32_t value)
{
    uint32_t log = 0;
    while (value > 1) {
        value >>= 1;
        ++log;
    }
    return log;
}

// Element index of (x, y) in a swizzled image: the bits of x and y take
// turns until the smaller dimension runs out of them.
uint32_t SwizzledIndex(uint32_t x, uint32_t y, uint32_t logWidth, uint32_t logHeight)
{
    uint32_t index = 0;
    uint32_t bit = 0;
    for (uint32_t i = 0; i < std::max(logWidth, logHeight); ++i) {
        if (i < logWidth)
            index |= ((x >> i) & 1) << bit++;
        if (i < logHeight)
            index |= ((y >> i) & 1) << bit++;
    }
    return index;
}

uint8_t Expand(uint32_t value, uint32_t bits)
{
    return uint8_t(value * 255 / ((1u << bits) - 1));
}

uint32_t Big16(const uint8_t* p) { return (uint32_t(p[0]) << 8) | p[1]; }

// One texel of an integer format as R, G, B, A bytes (before the remap).
void DecodeTexel(TextureFormat format, const uint8_t* p, uint8_t out[4])
{
    const auto set = [out](uint8_t r, uint8_t g, uint8_t b, uint8_t a) {
        out[0] = r; out[1] = g; out[2] = b; out[3] = a;
    };
    switch (format) {
    case TextureFormat::B8:
        set(p[0], p[0], p[0], 0xFF);
        break;
    case TextureFormat::A8R8G8B8:
        set(p[1], p[2], p[3], p[0]);
        break;
    case TextureFormat::D8R8G8B8:
        set(p[1], p[2], p[3], 0xFF);
        break;
    case TextureFormat::G8B8:
        // The two channels fill both pairs.
        set(p[1], p[0], p[1], p[0]);
        break;
    case TextureFormat::A1R5G5B5:
    case TextureFormat::D1R5G5B5: {
        const uint32_t v = Big16(p);
        const bool opaque = format == TextureFormat::D1R5G5B5 || (v & 0x8000);
        set(Expand((v >> 10) & 31, 5), Expand((v >> 5) & 31, 5), Expand(v & 31, 5), opaque ? 0xFF : 0);
        break;
    }
    case TextureFormat::A4R4G4B4: {
        const uint32_t v = Big16(p);
        set(Expand((v >> 8) & 15, 4), Expand((v >> 4) & 15, 4), Expand(v & 15, 4), Expand(v >> 12, 4));
        break;
    }
    case TextureFormat::R5G6B5: {
        const uint32_t v = Big16(p);
        set(Expand(v >> 11, 5), Expand((v >> 5) & 63, 6), Expand(v & 31, 5), 0xFF);
        break;
    }
    case TextureFormat::R5G5B5A1: {
        const uint32_t v = Big16(p);
        set(Expand(v >> 11, 5), Expand((v >> 6) & 31, 5), Expand((v >> 1) & 31, 5), (v & 1) ? 0xFF : 0);
        break;
    }
    default:
        set(0xFF, 0, 0xFF, 0xFF);
        break;
    }
}

struct GlFormat {
    GLenum internal;
    GLenum layout;
    GLenum type;
    uint32_t componentBytes;    // of the big-endian components of float formats, 0 = decoded to bytes
};

GlFormat UploadFormat(TextureFormat format)
{
    switch (format) {
    case TextureFormat::W16Z16Y16X16F: return { GL_RGBA16F, GL_RGBA, GL_HALF_FLOAT, 2 };
    case TextureFormat::W32Z32Y32X32F: return { GL_RGBA32F, GL_RGBA, GL_FLOAT, 4 };
    case TextureFormat::X32F: return { GL_R32F, GL_RED, GL_FLOAT, 4 };
    default: return { GL_RGBA8, GL_RGBA, GL_UNSIGNED_BYTE, 0 };
    }
}

// Unpacks one level into tightly packed rows of the upload format.
std::vector<uint8_t> UnpackLevel(const TextureDesc& desc, const LevelLayout& level, const uint8_t* source)
{
    const TextureFormat format = BaseFormat(desc);
    const GlFormat target = UploadFormat(format);
    const uint32_t bytes = ElementBytes(format);
    const uint32_t outBytes = target.componentBytes ? bytes : 4;
    const uint32_t logWidth = Log2(level.width);
    const uint32_t logHeight = Log2(level.height);
    const bool linear = IsLinear(desc);
    std::vector<uint8_t> out(size_t(level.width) * level.height * outBytes);
    uint8_t* to = out.data();
    for (uint32_t y = 0; y < level.height; ++y) {
        for (uint32_t x = 0; x < level.width; ++x, to += outBytes) {
            const uint8_t* from = source + level.offset;
            from += linear ? size_t(y) * level.pitch + size_t(x) * bytes
                           : size_t(SwizzledIndex(x, y, logWidth, logHeight)) * bytes;
            if (target.componentBytes == 0) {
                DecodeTexel(format, from, to);
                continue;
            }
            for (uint32_t c = 0; c < bytes; c += target.componentBytes)
                for (uint32_t b = 0; b < target.componentBytes; ++b)
                    to[c + b] = from[c + target.componentBytes - 1 - b];
        }
    }
    return out;
}

// Uploads all levels of an image (or of one face of a cube) at 'source'.
void UploadFace(const TextureDesc& desc, GLenum target, const uint8_t* source)
{
    const Functions& gl = g_gl;
    const TextureFormat format = BaseFormat(desc);
    size_t offset = 0;
    for (uint32_t i = 0; i < LevelCount(desc); ++i) {
        const LevelLayout level = GetLevel(desc, i, offset);
        offset += level.bytes;
        if (!IsBlockCompressed(format)) {
            const std::vector<uint8_t> pixels = UnpackLevel(desc, level, source);
            const GlFormat upload = UploadFormat(format);
            gl.TexImage2D(target, GLint(i), GLint(upload.internal), GLsizei(level.width), GLsizei(level.height), 0,
                          upload.layout, upload.type, pixels.data());
            continue;
        }
        const GLenum internal = format == TextureFormat::DXT1 ? GL_COMPRESSED_RGBA_S3TC_DXT1_EXT
                              : format == TextureFormat::DXT3 ? GL_COMPRESSED_RGBA_S3TC_DXT3_EXT
                                                              : GL_COMPRESSED_RGBA_S3TC_DXT5_EXT;
        const uint32_t rowBytes = level.columns * ElementBytes(format);
        std::vector<uint8_t> packed(size_t(rowBytes) * level.rows);
        for (uint32_t row = 0; row < level.rows; ++row)
            std::memcpy(packed.data() + size_t(row) * rowBytes, source + level.offset + size_t(row) * level.pitch,
                        rowBytes);
        gl.CompressedTexImage2D(target, GLint(i), internal, GLsizei(level.width), GLsizei(level.height), 0,
                                GLsizei(packed.size()), packed.data());
    }
}

bool SameImage(const TextureDesc& a, const TextureDesc& b)
{
    return a.format == b.format && a.width == b.width && a.height == b.height && a.pitch == b.pitch &&
           a.mipmaps == b.mipmaps && a.cubemap == b.cubemap && a.dimension == b.dimension && a.remap == b.remap;
}

} // namespace

bool ContentWatch::Due(uint32_t frame, const void* data, size_t bytes) const
{
    constexpr size_t kSmall = 512;
    constexpr uint32_t kStillEnough = 8;
    if (m_frame == 0 || bytes <= kSmall || m_still < kStillEnough || m_generation != MemoryGeneration())
        return true;
    // Every 4 to 11 frames, by the address, so that not all come together.
    return frame - m_frame >= 4 + uint32_t((reinterpret_cast<uintptr_t>(data) >> 7) & 7);
}

void ContentWatch::Compared(uint32_t frame, bool still)
{
    m_frame = frame;
    m_generation = MemoryGeneration();
    m_still = still ? m_still + 1 : 0;
}

uint64_t HashBytes(const uint8_t* data, size_t size)
{
    constexpr size_t kFullHashLimit = 256 * 1024;
    const size_t step = size <= kFullHashLimit ? 8 : 64;
    uint64_t hash = 0xCBF29CE484222325ull ^ size;
    for (size_t at = 0; at + 8 <= size; at += step) {
        uint64_t word;
        std::memcpy(&word, data + at, 8);
        hash = (hash ^ word) * 0x9E3779B97F4A7C15ull;
        hash ^= hash >> 32;
    }
    return hash;
}

size_t TextureByteSize(const TextureDesc& desc)
{
    return FaceBytes(desc) * (desc.cubemap ? 6 : 1);
}

void TextureSwizzle(const TextureDesc& desc, GLint swizzle[4])
{
    // The remap word holds, for A, R, G, B in turn, a source component (two
    // bits each from bit 0) and what to do with it (two bits each from bit
    // 8: zero, one, or the source).
    static const GLint kSource[4] = { GL_ALPHA, GL_RED, GL_GREEN, GL_BLUE };
    static const int kOutput[4] = { 3, 0, 1, 2 };
    for (int c = 0; c < 4; ++c) {
        const uint32_t mode = (desc.remap >> (8 + 2 * c)) & 3;
        const uint32_t source = (desc.remap >> (2 * c)) & 3;
        swizzle[kOutput[c]] = mode == 0 ? GL_ZERO : mode == 1 ? GL_ONE : kSource[source];
    }
}

void TextureCache::ReportOnce(const char* what, uint32_t format)
{
    if (m_reported.insert(format).second)
        plat::Log(plat::LogLevel::Warning, "gpu(gl): %s (texture format 0x%02X)\n", what, format);
}

bool TextureCache::UploadPixels(Upload& upload)
{
    const Functions& gl = g_gl;
    const TextureDesc& desc = upload.desc;
    const TextureFormat format = BaseFormat(desc);
    if (ElementBytes(format) == 0 || desc.dimension == TextureDimension::Tex3D) {
        ReportOnce("unsupported texture left unbound", desc.format);
        return false;
    }
    if (IsBlockCompressed(format) && !gl.s3tc) {
        ReportOnce("the driver has no DXT textures", desc.format);
        return false;
    }

    const GLenum target = desc.cubemap ? GL_TEXTURE_CUBE_MAP : GL_TEXTURE_2D;
    if (upload.texture && upload.target != target) {
        gl.DeleteTextures(1, &upload.texture);
        upload.texture = 0;
    }
    if (!upload.texture)
        gl.GenTextures(1, &upload.texture);
    upload.target = target;
    gl.ActiveTexture(GL_TEXTURE0);
    gl.BindTexture(target, upload.texture);
    gl.PixelStorei(GL_UNPACK_ALIGNMENT, 1);
    const auto* source = static_cast<const uint8_t*>(desc.memory.data);
    const uint32_t levels = LevelCount(desc);
    // The faces of a cube follow each other in GL's order (+X, -X, +Y, ..).
    for (uint32_t face = 0; face < (desc.cubemap ? 6u : 1u); ++face)
        UploadFace(desc, desc.cubemap ? GLenum(GL_TEXTURE_CUBE_MAP_POSITIVE_X + face) : target,
                   source + face * FaceBytes(desc));
    gl.TexParameteri(target, GL_TEXTURE_BASE_LEVEL, 0);
    gl.TexParameteri(target, GL_TEXTURE_MAX_LEVEL, GLint(levels - 1));
    GLint swizzle[4];
    TextureSwizzle(desc, swizzle);
    gl.TexParameteri(target, GL_TEXTURE_SWIZZLE_R, swizzle[0]);
    gl.TexParameteri(target, GL_TEXTURE_SWIZZLE_G, swizzle[1]);
    gl.TexParameteri(target, GL_TEXTURE_SWIZZLE_B, swizzle[2]);
    gl.TexParameteri(target, GL_TEXTURE_SWIZZLE_A, swizzle[3]);
    return true;
}

GLuint TextureCache::Resolve(const TextureDesc& desc, GLenum& target, ImagePosition& window)
{
    target = GL_TEXTURE_2D;
    window = {};
    if (desc.memory.IsNull() || desc.width == 0 || desc.height == 0)
        return 0;
    const auto* memory = static_cast<const uint8_t*>(desc.memory.data);

    // An image the GPU drew. A texture of another shape at the same address
    // means the memory was given to something else since.
    if (const auto it = m_images.find(memory); it != m_images.end()) {
        RenderImage& image = it->second;
        if (image.swizzled ? !IsLinear(desc) : IsLinear(desc) && desc.pitch == image.pitch) {
            if (image.width != desc.width || image.height != desc.height) {
                if (image.provisional)
                    Resize(image, desc.width, desc.height);
                else if (desc.width <= image.width && desc.height <= image.height)
                    window = { &image, 0, 0 };
                else
                    ReportOnce("render target read with another size", desc.format | 0x200u);
                image.provisional = false;
            }
            if (image.format == GL_RGBA8) {
                // The "D8" formats read their fourth byte as one.
                g_gl.ActiveTexture(GL_TEXTURE0);
                g_gl.BindTexture(GL_TEXTURE_2D, image.texture);
                g_gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_SWIZZLE_A,
                                   BaseFormat(desc) == TextureFormat::D8R8G8B8 ? GL_ONE : GL_ALPHA);
            }
            return image.texture;
        }
        g_gl.DeleteTextures(1, &image.texture);
        m_images.erase(it);
        ++m_generation;
    }
    // A part of a surface that does not start at its first pixel.
    if (IsLinear(desc)) {
        const ImagePosition part = FindRenderImage(memory);
        if (part.image && !part.image->swizzled && part.image->pitch == desc.pitch &&
            part.x + desc.width <= part.image->width && part.y + desc.height <= part.image->height) {
            window = part;
            return part.image->texture;
        }
    }

    Upload& upload = m_uploads[memory];
    const bool same = upload.checkedFrame != 0 && SameImage(upload.desc, desc);
    if (same && upload.checkedFrame == m_frame) {
        target = upload.target;
        return upload.texture;
    }
    if (same && !upload.watch.Due(m_frame, memory, upload.bytes)) {
        upload.checkedFrame = m_frame;
        target = upload.target;
        return upload.texture;
    }
    const size_t bytes = same ? upload.bytes : TextureByteSize(desc);
    const uint64_t hash = HashBytes(memory, bytes);
    const bool changed = !same || hash != upload.hash;
    upload.watch.Compared(m_frame, !changed);
    upload.desc = desc;
    upload.bytes = bytes;
    upload.hash = hash;
    upload.checkedFrame = m_frame;
    if (changed && !UploadPixels(upload)) {
        if (upload.texture)
            g_gl.DeleteTextures(1, &upload.texture);
        upload.texture = 0;
    }
    target = upload.target;
    return upload.texture;
}

int RenderImage::Pixels(int value) const
{
    return int(std::lround(float(value) * scale));
}

void TextureCache::Allocate(RenderImage& image)
{
    const Functions& gl = g_gl;
    image.scale = image.width == image.height ? 1.0f : m_renderScale;
    const int width = std::max(1, image.Pixels(int(image.width)));
    const int height = std::max(1, image.Pixels(int(image.height)));
    gl.GenTextures(1, &image.texture);
    gl.ActiveTexture(GL_TEXTURE0);
    gl.BindTexture(GL_TEXTURE_2D, image.texture);
    GLenum layout = GL_RGBA;
    GLenum type = GL_UNSIGNED_BYTE;
    if (image.depth) {
        layout = GL_DEPTH_STENCIL;
        type = GL_UNSIGNED_INT_24_8;
    }
    // Start out black (depth 0), not with whatever the driver has there.
    const std::vector<uint8_t> zero(size_t(width) * size_t(height) * 4, 0);
    gl.PixelStorei(GL_UNPACK_ALIGNMENT, 1);
    gl.TexImage2D(GL_TEXTURE_2D, 0, GLint(image.format), width, height, 0, layout, type, zero.data());
    gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, 0);
    if (image.depth || image.format == GL_R8 || image.format == GL_R32F) {
        // One channel: every component reads it.
        gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_SWIZZLE_G, GL_RED);
        gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_SWIZZLE_B, GL_RED);
        gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_SWIZZLE_A, GL_ONE);
    }
    ++m_generation;
}

void TextureCache::Resize(RenderImage& image, uint32_t width, uint32_t height)
{
    const Functions& gl = g_gl;
    const RenderImage old = image;
    image.width = width;
    image.height = height;
    Allocate(image);

    GLuint buffers[2];
    gl.GenFramebuffers(2, buffers);
    const GLenum attachment = image.depth ? GL_DEPTH_STENCIL_ATTACHMENT : GL_COLOR_ATTACHMENT0;
    gl.BindFramebuffer(GL_READ_FRAMEBUFFER, buffers[0]);
    gl.FramebufferTexture2D(GL_READ_FRAMEBUFFER, attachment, GL_TEXTURE_2D, old.texture, 0);
    gl.BindFramebuffer(GL_DRAW_FRAMEBUFFER, buffers[1]);
    gl.FramebufferTexture2D(GL_DRAW_FRAMEBUFFER, attachment, GL_TEXTURE_2D, image.texture, 0);
    gl.Disable(GL_SCISSOR_TEST);
    const GLint w = GLint(std::min(width, old.width));
    const GLint h = GLint(std::min(height, old.height));
    gl.BlitFramebuffer(0, 0, old.Pixels(w), old.Pixels(h), 0, 0, image.Pixels(w), image.Pixels(h),
                       image.depth ? GLbitfield(GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT) : GLbitfield(GL_COLOR_BUFFER_BIT),
                       old.scale != image.scale && !image.depth ? GL_LINEAR : GL_NEAREST);
    gl.DeleteFramebuffers(2, buffers);
    gl.DeleteTextures(1, &old.texture);
}

RenderImage* TextureCache::GetRenderImage(const void* memory, bool depth, GLenum format, uint32_t bytesPerPixel,
                                          uint32_t width, uint32_t height, uint32_t pitch, bool swizzled)
{
    if (!memory || width == 0 || height == 0)
        return nullptr;
    RenderImage& image = m_images[static_cast<const uint8_t*>(memory)];
    if (image.texture && (image.depth != depth || image.format != format)) {
        g_gl.DeleteTextures(1, &image.texture);
        image = RenderImage{};
    }
    image.pitch = pitch;
    image.swizzled = swizzled;
    image.bytesPerPixel = bytesPerPixel;
    image.provisional = false;
    if (!image.texture) {
        image.depth = depth;
        image.format = format;
        image.width = width;
        image.height = height;
        Allocate(image);
    } else if (image.width != width || image.height != height) {
        Resize(image, width, height);
    }
    return &image;
}

RenderImage* TextureCache::FindExact(const void* memory)
{
    const auto it = m_images.find(static_cast<const uint8_t*>(memory));
    return it != m_images.end() ? &it->second : nullptr;
}

ImagePosition TextureCache::FindRenderImage(const void* memory)
{
    const auto* address = static_cast<const uint8_t*>(memory);
    auto it = m_images.upper_bound(address);
    if (it == m_images.begin())
        return {};
    --it;
    RenderImage& image = it->second;
    const size_t offset = size_t(address - it->first);
    if (image.pitch == 0 || offset >= size_t(image.pitch) * image.height)
        return {};
    return { &image, uint32_t(offset % image.pitch) / image.bytesPerPixel, uint32_t(offset / image.pitch) };
}

RenderImage* TextureCache::GetCopyTarget(const void* memory, const RenderImage& like, uint32_t width, uint32_t height,
                                         uint32_t pitch)
{
    RenderImage* existing = FindExact(memory);
    if (existing && existing->depth == like.depth && existing->width >= width && existing->height >= height)
        return existing;
    // The size becomes known when the image is drawn into or read.
    const uint32_t knownWidth = existing ? std::max(existing->width, width) : width;
    const uint32_t knownHeight = existing ? std::max(existing->height, height) : height;
    RenderImage* image = GetRenderImage(memory, like.depth, like.format, like.bytesPerPixel, knownWidth, knownHeight, pitch,
                                        false);
    if (image)
        image->provisional = true;
    return image;
}

void TextureCache::SetRenderScale(float scale)
{
    if (scale == m_renderScale)
        return;
    m_renderScale = scale;
    for (auto& [memory, image] : m_images)
        if (image.texture)
            Resize(image, image.width, image.height);
}

void TextureCache::NextFrame()
{
    // Images nothing has read for a while are dropped; their memory may be
    // gone. They are uploaded again if they come back.
    constexpr uint32_t kUnusedFrames = 600;
    constexpr uint32_t kSweepInterval = 64;
    ++m_frame;
    if (m_frame % kSweepInterval != 0)
        return;
    for (auto it = m_uploads.begin(); it != m_uploads.end();) {
        if (m_frame - it->second.checkedFrame <= kUnusedFrames) {
            ++it;
            continue;
        }
        if (it->second.texture)
            g_gl.DeleteTextures(1, &it->second.texture);
        it = m_uploads.erase(it);
    }
}

void TextureCache::Destroy()
{
    for (auto& [memory, image] : m_images)
        g_gl.DeleteTextures(1, &image.texture);
    for (auto& [memory, upload] : m_uploads)
        if (upload.texture)
            g_gl.DeleteTextures(1, &upload.texture);
    m_images.clear();
    m_uploads.clear();
}

} // namespace agl::gpu::gl

#endif

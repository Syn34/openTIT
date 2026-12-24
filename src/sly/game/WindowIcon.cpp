// openTIT - See WindowIcon.h.
#include "sly/game/WindowIcon.h"

#include "agl/AglTexture.h"
#include "agl/gpu/GpuTypes.h"
#include "ape/core/ApeString.h"
#include "ape/level/ApeGui.h"
#include "platform/Platform.h"
#include "platform/Window.h"

#include <algorithm>
#include <cstdint>
#include <vector>

namespace sly {
namespace {

struct Pixel {
    uint8_t r = 0, g = 0, b = 0, a = 0;
};

// Colours of a DXT block: two in 5:6:5 bits (low byte first) and two (or one and black)
// between them, picked by two bits per pixel.
void DecodeColors(const uint8_t* block, bool mayBeTransparent, Pixel (&out)[16])
{
    const uint32_t c0 = block[0] | block[1] << 8, c1 = block[2] | block[3] << 8;
    auto expand = [](uint32_t c) {
        const uint32_t r = c >> 11, g = c >> 5 & 63, b = c & 31;
        return Pixel{uint8_t(r << 3 | r >> 2), uint8_t(g << 2 | g >> 4), uint8_t(b << 3 | b >> 2), 255};
    };
    Pixel palette[4] = {expand(c0), expand(c1)};
    auto mix = [](Pixel a, Pixel b, int wa, int wb) {
        const int sum = wa + wb;
        return Pixel{uint8_t((a.r * wa + b.r * wb) / sum), uint8_t((a.g * wa + b.g * wb) / sum),
                     uint8_t((a.b * wa + b.b * wb) / sum), 255};
    };
    if (c0 > c1 || !mayBeTransparent) {
        palette[2] = mix(palette[0], palette[1], 2, 1);
        palette[3] = mix(palette[0], palette[1], 1, 2);
    } else {
        palette[2] = mix(palette[0], palette[1], 1, 1);
        palette[3] = Pixel{};
    }
    for (int i = 0; i < 16; ++i)
        out[i] = palette[block[4 + i / 4] >> (i % 4 * 2) & 3];
}

// Opacity of a DXT5 block: two values and the steps between them, picked by three bits per pixel.
void DecodeOpacity(const uint8_t* block, Pixel (&out)[16])
{
    const int a0 = block[0], a1 = block[1];
    int steps[8] = {a0, a1};
    for (int i = 1; i < 7; ++i) {
        if (a0 > a1)
            steps[1 + i] = ((7 - i) * a0 + i * a1) / 7;
        else
            steps[1 + i] = i < 5 ? ((5 - i) * a0 + i * a1) / 5 : i == 5 ? 0 : 255;
    }
    uint64_t bits = 0;
    for (int i = 0; i < 6; ++i)
        bits |= uint64_t(block[2 + i]) << (8 * i);
    for (int i = 0; i < 16; ++i)
        out[i].a = uint8_t(steps[bits >> (3 * i) & 7]);
}

// The largest image of a compressed texture; empty for the formats the icon does not use.
std::vector<Pixel> DecodeImage(const agl::gpu::TextureDesc& desc)
{
    using agl::gpu::TextureFormat;
    const auto format = TextureFormat(desc.format & agl::gpu::kTexFmt_FormatMask);
    const int width = desc.width, height = desc.height;
    std::vector<Pixel> image;
    if (!desc.memory.data || width < 4 || height < 4)
        return image;
    if (format != TextureFormat::DXT1 && format != TextureFormat::DXT3 && format != TextureFormat::DXT5)
        return image;
    image.resize(size_t(width) * height);
    const auto* block = static_cast<const uint8_t*>(desc.memory.data);
    for (int top = 0; top < height; top += 4) {
        for (int left = 0; left < width; left += 4) {
            Pixel pixels[16];
            if (format == TextureFormat::DXT1) {
                DecodeColors(block, true, pixels);
                block += 8;
            } else {
                DecodeColors(block + 8, false, pixels);
                if (format == TextureFormat::DXT5) {
                    DecodeOpacity(block, pixels);
                } else {
                    for (int i = 0; i < 16; ++i)
                        pixels[i].a = uint8_t((block[i / 2] >> (i % 2 * 4) & 15) * 17);
                }
                block += 16;
            }
            for (int i = 0; i < 16; ++i)
                if (top + i / 4 < height && left + i % 4 < width)
                    image[size_t(top + i / 4) * width + left + i % 4] = pixels[i];
        }
    }
    return image;
}

} // namespace

void ShowMaskAsWindowIcon()
{
    if (!plat::HasGameWindow())
        return;
    auto* resource = static_cast<ape::ApeGuiTexture*>(ape::ApeGuiResource::FindByName(ape::NameHash("SlyMask")));
    if (!resource || !resource->texture)
        return;
    const agl::gpu::TextureDesc& desc = resource->texture->image.desc;
    const std::vector<Pixel> image = DecodeImage(desc);
    const int width = desc.width, height = desc.height;

    // The part with the mask, in the middle of a square.
    int left = width, right = -1, top = height, bottom = -1;
    for (int y = 0; y < height && !image.empty(); ++y) {
        for (int x = 0; x < width; ++x) {
            if (image[size_t(y) * width + x].a < 16)
                continue;
            left = std::min(left, x);
            right = std::max(right, x);
            top = std::min(top, y);
            bottom = std::max(bottom, y);
        }
    }
    if (right < left) {
        plat::Log(plat::LogLevel::Warning, "No picture for the window (mask texture format %X)\n", desc.format);
        return;
    }
    const int size = std::max(right - left, bottom - top) + 1;
    const int atX = left - (size - (right - left + 1)) / 2, atY = top - (size - (bottom - top + 1)) / 2;
    std::vector<Pixel> icon(size_t(size) * size);
    for (int y = 0; y < size; ++y)
        for (int x = 0; x < size; ++x)
            if (atX + x >= 0 && atX + x < width && atY + y >= 0 && atY + y < height)
                icon[size_t(y) * size + x] = image[size_t(atY + y) * width + atX + x];
    plat::SetWindowIcon(&icon[0].r, size, size);
}

} // namespace sly

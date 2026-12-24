// openTIT - Surface properties of a level spline (see SplineSurface.h).
#include "sly/physics/SplineSurface.h"
#include "ape/core/ApeString.h"

#include "ape/world/ApeBase.h"
#include "ape/world/ApeTags.h"

#include <cstddef>

namespace sly {
namespace physics {

// @func 0x0074B6D8 sly::physics::SplineSurface::SplineSurface
SplineSurface::SplineSurface() = default;

namespace {

using ape::world::ApeTagBlock;

constexpr uint32_t kTagSet_Spline = ape::NameHash("Spline");
constexpr uint32_t kTagSet_Legacy = ape::NameHash("SplineDyn");

struct FlagProperty {
    uint32_t key;
    uint16_t mask;
};

// The full set stores its flags as bytes, the legacy set as words.
const FlagProperty kFullFlags[] = {
    {ape::NameHash("NoJump"), SplineSurface::kFlag_89962D6F}, {0xA8EA59B1u, SplineSurface::kFlag_A8EA59B1},
    {0xA8EA59B2u, SplineSurface::kFlag_A8EA59B2}, {ape::NameHash("AutoAttach"), SplineSurface::kFlag_1DFF78B4},
    {0x29FAC943u, SplineSurface::kFlag_29FAC943}, {ape::NameHash("Ballistic"), SplineSurface::kFlag_D4069C65},
    {ape::NameHash("NoRespawn"), SplineSurface::kFlag_NoRespawn}, {0x00011A6Bu, SplineSurface::kFlag_00011A6B},
    {ape::NameHash("oneWay"), SplineSurface::kFlag_8B3AAEC9}, {ape::NameHash("RayCast"), SplineSurface::kFlag_65AF9A49},
    {0x9B828ACAu, SplineSurface::kFlag_9B828ACA},
};
const FlagProperty kLegacyFlags[] = {
    {ape::NameHash("NoJump"), SplineSurface::kFlag_89962D6F}, {ape::NameHash("Ballistic"), SplineSurface::kFlag_D4069C65},
    {ape::NameHash("NoRespawn"), SplineSurface::kFlag_NoRespawn}, {ape::NameHash("RayCast"), SplineSurface::kFlag_65AF9A49},
};

// The two leading bytes are stored as words in both sets; the low byte counts.
uint8_t ReadByteOfWord(const ApeTagBlock* tags, int set, uint32_t key, uint8_t fallback)
{
    uint32_t value;
    return ape::world::ReadTagUInt(tags, set, key, &value) ? uint8_t(value) : fallback;
}

} // namespace

// @func 0x004A1440 ReadSplineSurface
bool ReadSplineSurface(const ape::world::ApeBase* spline, SplineSurface* out)
{
    const ApeTagBlock* tags = spline ? spline->GetTags() : nullptr;
    if (!tags)
        return false;

    const int fullSet = ape::world::FindTagSet(tags, kTagSet_Spline);
    const int set = fullSet >= 0 ? fullSet : ape::world::FindTagSet(tags, kTagSet_Legacy);
    if (set < 0)
        return false;
    const bool full = fullSet >= 0;

    out->type = ReadByteOfWord(tags, set, ape::NameHash("Type"), 0xFF);
    out->field_01 = ReadByteOfWord(tags, set, ape::NameHash("Surface"), 0);

    const FlagProperty* flags = full ? kFullFlags : kLegacyFlags;
    const size_t flagCount = full ? sizeof(kFullFlags) / sizeof(kFullFlags[0])
                                  : sizeof(kLegacyFlags) / sizeof(kLegacyFlags[0]);
    for (size_t i = 0; i < flagCount; ++i) {
        bool on;
        if (full) {
            uint8_t value = 0;
            ape::world::ReadTagByte(tags, set, flags[i].key, &value);
            on = (value & 1) != 0;
        } else {
            uint32_t value = 0;
            ape::world::ReadTagUInt(tags, set, flags[i].key, &value);
            on = (value & 1) != 0;
        }
        out->flags = uint16_t(on ? (out->flags | flags[i].mask) : (out->flags & ~flags[i].mask));
    }

    if (full) {
        ape::world::ReadTagFloat(tags, set, ape::NameHash("JumpHeight"), &out->value_04);
        ape::world::ReadTagFloat(tags, set, 0xA981483Bu, &out->value_08);
        ape::world::ReadTagUInt(tags, set, 0xD20A263Du, &out->value_0C);
    }
    return true;
}

} // namespace physics
} // namespace sly

// openTIT - Spline kinds: what a level spline is used for (rail, rope,
// zipline, camera path...).
//
// A spline's kind comes from the "type" property of its "spline" tag set
// when the level gives one, otherwise from the second word of its name
// ("Spline_Rail_03" is a rail).
#include "sly/game/SplineKinds.h"

#include "ape/memory/ApeTFreeList.h"
#include "ape/world/ApeDef.h"
#include "ape/world/ApeInstances.h"
#include "ape/world/ApeObj.h"
#include "ape/world/ApeTags.h"
#include "sly/game/GameStateHooks.h"
#include "ape/core/ApeString.h"

#include <cstring>

namespace sly {

namespace {

constexpr uint32_t kTagSet_Spline = ape::NameHash("spline");
constexpr uint32_t kTag_Type = ape::NameHash("type");

// Name hashes of the kinds, by kind number (0x00AEB630). Kind 0 is the
// empty word (a name without one).
const uint32_t kKindNameHashes[kSplineKindCount] = {
    0x00000000u,   // (none)
    ape::NameHash("Path"),  // path
    ape::NameHash("Rail"),  // Rail
    ape::NameHash("Point"),  // point
    ape::NameHash("Pole"),  // Pole
    ape::NameHash("Chain"),  // Chain
    ape::NameHash("Rope"),  // Rope
    ape::NameHash("Zipline"),  // Zipline
    ape::NameHash("Swing"),  // Swing
    ape::NameHash("Hang"),  // Hang
    ape::NameHash("Grind"),  // Grind
    ape::NameHash("Spring"),  // Spring
    ape::NameHash("Sidle"),  // Sidle
    ape::NameHash("Track"),  // Track
    ape::NameHash("Vehicle"),  // Vehicle
    ape::NameHash("Stealth"),  // Stealth
    ape::NameHash("Crawl"),  // Crawl
    ape::NameHash("WallClimb"),  // WallClimb
    ape::NameHash("CameraPos"),  // CameraPos
    ape::NameHash("CameraTgt"),  // CameraTgt
};

// The tag set's "type" values are the editor's enumeration, in another
// order than the kinds (0x00AEB576). NOTE: the length of the console table
// is not known; the last entry may be padding.
const uint8_t kKindOfTypeValue[] = {
    0x00, 0x01, 0x02, 0x03, 0x04, 0x07, 0x08, 0x09, 0x0A, 0x0B, 0x0C,
    0x00, 0x10, 0x12, 0x13, 0x05, 0x06, 0x0D, 0x0E, 0x0F, 0x11, 0x00,
};

const ape::world::ApeTagData* FindTagSet(const ape::world::ApeObj& object, uint32_t id)
{
    const ape::world::ApeTagBlock* tags = object.GetTags();
    if (!tags)
        return nullptr;
    for (int i = 0; i < ape::world::ApeTagBlock::kMaxEntries && tags->entries[i]; ++i) {
        if (tags->entries[i]->id == id)
            return tags->entries[i];
    }
    return nullptr;
}

} // namespace

// @func 0x004A1244 SplineKindOf
int SplineKindOf(const ape::world::ApeObj& spline)
{
    // Only the first table is the one looked at when the tag set is found
    // (the console stops at the first "spline" set).
    if (const ape::world::ApeTagData* tags = FindTagSet(spline, kTagSet_Spline)) {
        int32_t type;
        if (ape::world::ReadTag(tags, kTag_Type, type)) {
            if (type >= 0 && size_t(type) < sizeof(kKindOfTypeValue))
                return kKindOfTypeValue[type];
            return 0;
        }
    }

    // The word between the first and the second underscore of the name.
    char word[32];
    size_t length = 0;
    if (const char* name = spline.GetName()) {
        if (const char* underscore = std::strchr(name, '_')) {
            for (const char* c = underscore + 1; *c && *c != '_' && length < sizeof(word) - 1; ++c)
                word[length++] = *c;
        }
    }
    word[length] = '\0';

    const uint32_t hash = ape::HashNameNoCase(word);
    for (int kind = 0; kind < kSplineKindCount; ++kind) {
        if (kKindNameHashes[kind] == hash)
            return kind;
    }
    return -1;
}

// @func 0x004A22D8 CreateTaggedSplineInstance
ape::world::ApeSplineInstance* CreateTaggedSplineInstance(ape::world::ApeDef* def, ape::world::ApeTagData* tags)
{
    ape::world::ApeSplineInstance* spline = ape::world::CreateSplineInstance(def);
    spline->SetName(def->GetName(), true);
    if (!spline->GetTags()) {
        auto* block = new ape::world::ApeTagBlock();
        spline->SetTags(block);
        block->Release();   // the spline holds the only reference now
    }
    spline->GetTags()->Add(tags);
    spline->SetKind(uint8_t(SplineKindOf(*spline)));
    return spline;
}

// Part of SlyGame::EnterMainState (0x0047C8A0).
void ClassifySplineInstances()
{
    ape::ApeTListAllocator<ape::world::ApeSplineInstance>::GetAllocator().ForEach(
        [](ape::world::ApeSplineInstance* spline) { spline->SetKind(uint8_t(SplineKindOf(*spline))); });
}

} // namespace sly

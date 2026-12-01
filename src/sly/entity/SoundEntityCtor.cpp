// openTIT - Sound emitters: construction from sound instance tags and the
// "Sound_" point spawner (0x000D3BB4, 0x000D3EF0; see SoundEntity.h).
#include "sly/entity/SoundEntity.h"

#include "ape/core/ApeString.h"
#include "ape/memory/ApeTFreeList.h"
#include "ape/world/ApeInstances.h"
#include "ape/world/ApeObj.h"
#include "ape/world/ApeTags.h"

#include <cstring>

namespace sly {
namespace entity {

namespace {
constexpr uint32_t kTagSet_Sound = 0x04B6D0EFu;
constexpr uint32_t kTag_Name = 0x0024728Bu;
constexpr uint32_t kTag_Volume = 0x4D421650u;
constexpr uint32_t kTag_TwoD = 0xC33D2173u;
constexpr uint32_t kTag_AutoPlay = 0x1EF59619u;
constexpr uint32_t kObjType_SoundInstance = 0x0C;   // NOTE: object type 12 carries the sound tags

// Value of `key` in a packed tag table (keys sorted ascending), or null.
const uint8_t* FindTagValue(const ape::world::ApeTagData* table, uint32_t key)
{
    for (uint16_t i = 0; i < table->count; ++i) {
        if (table->keys[i] == key)
            return table->values + table->valueOffsets[i];
        if (table->keys[i] > key)
            break;
    }
    return nullptr;
}

const ape::world::ApeTagData* FindTagSet(const ape::world::ApeObj* object, uint32_t id)
{
    const ape::world::ApeTagBlock* tags = object->GetTags();
    if (!tags)
        return nullptr;
    for (int i = 0; i < ape::world::ApeTagBlock::kMaxEntries && tags->entries[i]; ++i) {
        if (tags->entries[i]->id == id)
            return tags->entries[i];
    }
    return nullptr;
}
} // namespace

// @func 0x000D3BB4 SoundEntity::SoundEntity
SoundEntity::SoundEntity(const SoundEntityInstanceDesc& desc)
    : Entity(desc), soundName(desc.soundName), volume(desc.volume)
{
    nonPositional = false;
    autoPlay = true;
    if (object && object->GetType() == kObjType_SoundInstance) {
        if (const ape::world::ApeTagData* tags = FindTagSet(object, kTagSet_Sound)) {
            if (const uint8_t* name = FindTagValue(tags, kTag_Name)) {
                if (name[0] != '\0')
                    soundName = ape::HashNameNoCase(reinterpret_cast<const char*>(name));
            }
            if (const uint8_t* value = FindTagValue(tags, kTag_Volume))
                std::memcpy(&volume, value, sizeof volume);
            if (const uint8_t* value = FindTagValue(tags, kTag_TwoD))
                nonPositional = *value != 0;
            if (const uint8_t* value = FindTagValue(tags, kTag_AutoPlay))
                autoPlay = (*value & 1) != 0;
        }
    }
    if (soundName)
        sound = audio::CreateSoundName(soundName, 0);
}

// @func 0x000D3EF0 SpawnSoundEntities
void SpawnSoundEntities()
{
    static const char kPrefix[] = "Sound_";
    ape::ApeTListAllocator<ape::world::ApePointInstance>::GetAllocator().ForEach(
        [](ape::world::ApePointInstance* point) {
            const char* name = point->GetName();
            if (std::strncmp(name, kPrefix, sizeof kPrefix - 1) != 0)
                return;
            SoundEntityInstanceDesc desc(-1.0f, -1.0f, 1, 0, name, nullptr, point, "",
                                         ape::world::kWorldIdentity, ape::world::kWorldUnitScale, false, false,
                                         true, true, false, true, true, false, 0, 0xFF, 0);
            desc.typeBits[2] |= 1u << (SoundEntity::kTypeBit - 64);
            desc.soundName = 0;
            desc.volume = -1.0f;
            auto* emitter = new SoundEntity(desc);
            emitter->OnSpawn();
        });
}

} // namespace entity
} // namespace sly

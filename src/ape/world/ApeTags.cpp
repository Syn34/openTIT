// openTIT - Tag blocks: packed parameter tables attached to world objects.
#include "ape/world/ApeTags.h"

#include "ape/memory/ApeMem.h"
#include "ape/memory/ApeMemStack.h"
#include "ape/sys/ApeIff.h"
#include "ape/world/ApeBase.h"

#include <cstring>
#include <memory>
#include <vector>

namespace ape::world {

namespace {

constexpr uint32_t kTag2Chunk = iff::MakeId('T', 'A', 'G', '2');
constexpr uint32_t kTaggChunk = iff::MakeId('T', 'A', 'G', 'G');

// Shared cache of tables (0x01164DE8): groups of (key, table) pairs, both
// levels kept as arrays. NOTE: the code that fills it is not ported; only
// its creation and release are.
struct TagCacheGroup {
    uint32_t key = 0;
    std::vector<std::pair<uint32_t, ApeTagData*>> tables;
};
std::unique_ptr<std::vector<std::pair<uint32_t, TagCacheGroup*>>> s_tagCache;

} // namespace

// @func 0x00558480 ApeTagData::Init
void ApeTagData::Init(const ApeTagHeader& header, const void* packed, uint32_t packedSize)
{
    field_04 = header.field_04;
    count = header.count;
    id = header.id;
    data = nullptr;
    if (packedSize != 0) {
        data = static_cast<uint8_t*>(SysAlloc(16, packedSize, 0, 0));
        std::memcpy(data, packed, packedSize);
    }
    keys = reinterpret_cast<const uint32_t*>(data + header.keysOffset);
    valueOffsets = reinterpret_cast<const uint16_t*>(data + header.valueOffsetsOffset);
    values = data + header.valuesOffset;
    size = packedSize;
}

// @func 0x00557C80 ApeTagData::Release
void ApeTagData::Release()
{
    if (--refCount < 1) {
        SysFree(data, 0, 0);
        delete this;
    }
}

namespace {

// Bytes (and alignment) of a value of each tag type (0x00F88714).
uint32_t TagValueSize(uint32_t type)
{
    static const uint8_t kSizes[4] = {4, 4, 4, 0};
    return type < 4 ? kSizes[type] : 0;
}

uint32_t AlignUp(uint32_t value, uint32_t alignment)
{
    return alignment ? (value + alignment - 1) & ~(alignment - 1) : value;
}

} // namespace

// @func 0x00557CFC CreateTagData
ApeTagData* CreateTagData(uint32_t field04, uint32_t id, uint32_t count, const ApeTagParam* params)
{
    auto* table = new ApeTagData();
    table->field_04 = field04;
    table->id = id;
    table->count = uint16_t(count);

    // Value offsets, each value aligned to its size.
    std::vector<uint16_t> offsets(count);
    uint32_t valuesSize = 0;
    for (uint32_t i = 0; i < count; ++i) {
        const uint32_t size = TagValueSize(params[i].type);
        valuesSize = AlignUp(valuesSize, size);
        offsets[i] = uint16_t(valuesSize);
        valuesSize += size;
    }
    // Packed layout: keys, value offsets, values (each part 4-byte aligned).
    const uint32_t offsetsAt = AlignUp(count * 4, 4);
    const uint32_t valuesAt = offsetsAt + AlignUp(count * 2, 4);
    table->size = valuesAt + (AlignUp(valuesSize, 4) & 0xFFFF);
    if (table->size == 0)
        return table;

    table->data = static_cast<uint8_t*>(SysAlloc(16, table->size, 0, 0));
    auto* keys = reinterpret_cast<uint32_t*>(table->data);
    auto* valueOffsets = reinterpret_cast<uint16_t*>(table->data + offsetsAt);
    uint8_t* values = table->data + valuesAt;
    for (uint32_t i = 0; i < count; ++i) {
        keys[i] = params[i].key;
        valueOffsets[i] = offsets[i];
        std::memcpy(values + offsets[i], &params[i].value, TagValueSize(params[i].type));
    }
    table->keys = keys;
    table->valueOffsets = valueOffsets;
    table->values = values;
    return table;
}

void AssignTagData(ApeTagData*& slot, ApeTagData* value)
{
    if (slot == value)
        return;
    ApeTagData* old = slot;
    slot = value;
    if (value)
        value->AddRef();
    if (old)
        old->Release();
}

void ApeTagBlock::Release()
{
    if (--refCount >= 1)
        return;
    for (int i = kMaxEntries - 1; i >= 0; --i)
        if (entries[i])
            entries[i]->Release();
    delete this;
}

void ApeTagBlock::Add(ApeTagData* tagData)
{
    // NOTE: the console does not check the capacity; a fifth table would
    // overwrite the count. Extra tables are dropped here.
    if (count >= kMaxEntries)
        return;
    AssignTagData(entries[count++], tagData);
}

void AssignTagBlock(ApeTagBlock*& slot, ApeTagBlock* value)
{
    if (slot == value)
        return;
    ApeTagBlock* old = slot;
    slot = value;
    if (value)
        value->AddRef();
    if (old)
        old->Release();
}

// A version byte, the table header, then the packed table filling the rest of
// the chunk. The table is appended to the object's tag block (created on
// first use).
// @func 0x00564428 Tag2ChunkHandler
int Tag2ChunkHandler(iff::IffReader* reader, void* arg)
{
    auto* object = static_cast<ApeBase*>(arg);

    uint8_t version = 0;
    reader->Read(&version, 1);
    ApeTagHeader header;
    reader->Read(&header.id, 4);
    reader->Read(&header.field_04, 4);
    reader->Read(&header.count, 2);
    reader->Read(&header.keysOffset, 2);
    reader->Read(&header.valueOffsetsOffset, 2);
    reader->Read(&header.valuesOffset, 2);
    reader->Read(&header.field_10, 2);
    reader->Read(&header.field_12, 2);
    reader->Read(&header.field_14, 4);
    reader->Read(&header.field_18, 4);

    const uint32_t packedSize = reader->GetChunkRemaining();
    ApeMemStack* stack = GetMemStack();
    void* packed = stack->Alloc(packedSize);
    reader->Read(packed, packedSize);

    auto* tagData = new ApeTagData();
    tagData->Init(header, packed, packedSize);

    if (!object->GetTags()) {
        auto* block = new ApeTagBlock();
        object->SetTags(block);
        block->Release();   // the object holds the only reference now
    }
    object->GetTags()->Add(tagData);
    tagData->Release();

    stack->Free(packed);
    return 1;
}

// NOTE: 'ATAG' (0x00563808, older packed form built through 0x00563368)
// is not ported yet; it is left unregistered.
// @func 0x00559310 InitTagSystem
bool InitTagSystem()
{
    iff::RegisterChunkHandler(kTag2Chunk, Tag2ChunkHandler, 0, nullptr, 0);
    iff::RegisterChunkHandler(kTaggChunk, iff::TaggChunkHandler, 0, nullptr, 0);
    s_tagCache = std::make_unique<std::vector<std::pair<uint32_t, TagCacheGroup*>>>();
    s_tagCache->reserve(32);
    return true;
}

// Releases the tables of every cache group (last first) and the groups.
// @func 0x00564C64 ReleaseCachedTags
void ReleaseCachedTags()
{
    if (!s_tagCache)
        return;
    while (!s_tagCache->empty()) {
        TagCacheGroup* group = s_tagCache->back().second;
        while (!group->tables.empty()) {
            group->tables.back().second->Release();
            group->tables.pop_back();
        }
        delete group;
        s_tagCache->pop_back();
    }
}

namespace {

// Value of 'key' in table 'set' (keys ascending), or null.
const uint8_t* FindTagValue(const ApeTagBlock* tags, int set, uint32_t key)
{
    if (set < 0)
        return nullptr;
    const ApeTagData& table = *tags->entries[set];
    for (uint16_t i = 0; i < table.count; ++i) {
        if (table.keys[i] == key)
            return table.values + table.valueOffsets[i];
        if (key < table.keys[i])
            break;
    }
    return nullptr;
}

template <size_t N>
bool CopyTagValue(const ApeTagBlock* tags, int set, uint32_t key, void* out)
{
    const uint8_t* value = FindTagValue(tags, set, key);
    if (!value)
        return false;
    std::memcpy(out, value, N);
    return true;
}

} // namespace

// @func 0x00799C90 ReadTagFloat
bool ReadTagFloat(const ApeTagBlock* tags, int set, uint32_t key, float* out)
{
    return CopyTagValue<sizeof(float)>(tags, set, key, out);
}

// @func 0x00799D2C ReadTagColor
bool ReadTagColor(const ApeTagBlock* tags, int set, uint32_t key, uint8_t out[4])
{
    return CopyTagValue<4>(tags, set, key, out);
}

// @func 0x00799DE0 ReadTagByte
bool ReadTagByte(const ApeTagBlock* tags, int set, uint32_t key, uint8_t* out)
{
    return CopyTagValue<1>(tags, set, key, out);
}

// @func 0x00799E74 ReadTagUInt
bool ReadTagUInt(const ApeTagBlock* tags, int set, uint32_t key, uint32_t* out)
{
    return CopyTagValue<sizeof(uint32_t)>(tags, set, key, out);
}

int FindTagSet(const ApeTagBlock* tags, uint32_t id)
{
    if (!tags)
        return -1;
    for (int i = 0; i < ApeTagBlock::kMaxEntries && tags->entries[i]; ++i) {
        if (tags->entries[i]->id == id)
            return i;
    }
    return -1;
}

} // namespace ape::world

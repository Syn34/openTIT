// openTIT - Tag blocks: packed parameter tables attached to world objects.
#include "ape/world/ApeTags.h"

#include "ape/memory/ApeMem.h"
#include "ape/memory/ApeMemStack.h"
#include "ape/sys/ApeIff.h"
#include "ape/world/ApeBase.h"
#include "platform/Platform.h"

#include <algorithm>
#include <cstring>
#include <memory>
#include <vector>

namespace ape::world {

namespace {

constexpr uint32_t kTag2Chunk = iff::MakeId('T', 'A', 'G', '2');
constexpr uint32_t kTaggChunk = iff::MakeId('T', 'A', 'G', 'G');
constexpr uint32_t kAtagChunk = iff::MakeId('A', 'T', 'A', 'G');

// Shared cache of tables (0x01164DE8): groups of (key, table) pairs, both
// levels kept as arrays. NOTE: nothing in the game fills it; it is only
// created and released.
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

namespace {

uint16_t Swapped16(uint16_t v)
{
    return uint16_t((v >> 8) | (v << 8));
}

uint32_t Swapped32(uint32_t v)
{
    return (v >> 24) | ((v >> 8) & 0xFF00u) | ((v << 8) & 0xFF0000u) | (v << 24);
}

void SwapWords(uint8_t* at, uint32_t bytes)
{
    for (uint32_t i = 0; i + 4 <= bytes; i += 4) {
        uint32_t word;
        std::memcpy(&word, at + i, 4);
        word = Swapped32(word);
        std::memcpy(at + i, &word, 4);
    }
}

// Checks that the parts of a packed table lie inside its `size` bytes and brings the keys
// and value offsets to the host's byte order. (The console uses the table as it is stored,
// in its own order.) The values stay as they are, see ApeTagData::bigEndianValues. An
// inconsistent table is emptied.
void PreparePackedTable(ApeTagHeader& header, uint8_t* packed, uint32_t size, bool swap)
{
    const uint32_t count = header.count;
    if (header.keysOffset + count * 4 > size || header.valueOffsetsOffset + count * 2 > size ||
        header.valuesOffset > size) {
        plat::Log(plat::LogLevel::Warning, "TAG2 chunk: damaged tag table %08x dropped (%u entries, %u bytes)\n",
                  (unsigned)header.id, (unsigned)count, (unsigned)size);
        header.count = header.keysOffset = header.valueOffsetsOffset = header.valuesOffset = 0;
        return;
    }
    if (swap) {
        SwapWords(packed + header.keysOffset, count * 4);
    }
    uint32_t usable = count;
    for (uint32_t i = 0; i < count; ++i) {
        uint16_t offset;
        std::memcpy(&offset, packed + header.valueOffsetsOffset + i * 2, 2);
        if (swap) {
            offset = Swapped16(offset);
            std::memcpy(packed + header.valueOffsetsOffset + i * 2, &offset, 2);
        }
        if (header.valuesOffset + offset >= size)
            usable = std::min(usable, i);
    }
    header.count = uint16_t(usable);
}

} // namespace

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
    reader->ReadU32(&header.id);
    reader->ReadU32(&header.field_04);
    reader->ReadU16(&header.count);
    reader->ReadU16(&header.keysOffset);
    reader->ReadU16(&header.valueOffsetsOffset);
    reader->ReadU16(&header.valuesOffset);
    reader->ReadU16(&header.field_10);
    reader->ReadU16(&header.field_12);
    reader->ReadU32(&header.field_14);
    reader->ReadU32(&header.field_18);

    const uint32_t packedSize = reader->GetChunkRemaining();
    ApeMemStack* stack = GetMemStack();
    void* packed = stack->Alloc(packedSize);
    std::memset(packed, 0, packedSize);
    reader->Read(packed, packedSize);
    PreparePackedTable(header, static_cast<uint8_t*>(packed), packedSize,
                       (reader->flags & iff::kIffReader_SwapArrays) != 0);

    auto* tagData = new ApeTagData();
    tagData->Init(header, packed, packedSize);
    tagData->bigEndianValues = (reader->flags & iff::kIffReader_SwapArrays) != 0;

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

namespace {

// The older 'ATAG' chunk holds several tables in one directory form
// (words in the byte order of the file's platform):
//   [table count] [per table: id, offset of the table]
//   table: [entry count] [per entry: key, offset of the value, type]
// and the values of each table after its entries, running up to the next
// table's first value (the last table's up to the end of the chunk).
class AtagChunk {
public:
    AtagChunk(std::vector<uint8_t> bytes, bool bigEndian) : m_bytes(std::move(bytes)), m_bigEndian(bigEndian) {}

    bool BigEndian() const { return m_bigEndian; }
    uint32_t TableCount() const { return std::min<uint32_t>(Word(0), uint32_t(m_bytes.size() / 8)); }
    uint32_t TableId(uint32_t table) const { return Word(4 + table * 8); }
    uint32_t EntryCount(uint32_t table) const { return Word(TableOffset(table)); }
    uint32_t Key(uint32_t table, uint32_t entry) const { return Word(EntryAt(table, entry)); }
    uint32_t ValueOffset(uint32_t table, uint32_t entry) const { return Word(EntryAt(table, entry) + 4); }

    // The value bytes of a table.
    // @func 0x007A4874 AtagChunk::Values
    const uint8_t* Values(uint32_t table, uint32_t& size) const
    {
        size = 0;
        if (EntryCount(table) == 0)
            return nullptr;
        const uint32_t first = ValueOffset(table, 0);
        const uint32_t end = table + 1 == TableCount() ? uint32_t(m_bytes.size()) : ValueOffset(table + 1, 0);
        if (first > end || end > m_bytes.size())
            return nullptr;   // damaged
        size = end - first;
        return m_bytes.data() + first;
    }

private:
    uint32_t TableOffset(uint32_t table) const { return Word(8 + table * 8); }
    uint32_t EntryAt(uint32_t table, uint32_t entry) const { return TableOffset(table) + 4 + entry * 12; }
    uint32_t Word(uint32_t at) const
    {
        if (at + 4 > m_bytes.size() || at + 4 < at)
            return 0;
        if (m_bigEndian)
            return (uint32_t(m_bytes[at]) << 24) | (uint32_t(m_bytes[at + 1]) << 16) |
                   (uint32_t(m_bytes[at + 2]) << 8) | uint32_t(m_bytes[at + 3]);
        return uint32_t(m_bytes[at]) | (uint32_t(m_bytes[at + 1]) << 8) | (uint32_t(m_bytes[at + 2]) << 16) |
               (uint32_t(m_bytes[at + 3]) << 24);
    }

    std::vector<uint8_t> m_bytes;
    bool m_bigEndian;
};

// Packs one table of an 'ATAG' chunk the way TAG2 tables are stored: keys,
// value offsets (relative to the table's first value), values, each part
// 4-byte aligned; the packed bytes are taken from the memory stack.
// @func 0x00563368 PackAtagTable
void PackAtagTable(const AtagChunk& chunk, uint32_t table, ApeTagHeader& header, uint32_t& packedSize,
                   void*& packed)
{
    uint32_t valuesSize = 0;
    const uint8_t* values = chunk.Values(table, valuesSize);
    // The console packs through fixed buffers of 256 entries.
    const uint32_t count = values ? std::min<uint32_t>(chunk.EntryCount(table), 256) : 0;
    std::vector<uint32_t> keys(count);
    std::vector<uint16_t> offsets(count);
    const uint32_t firstValue = count ? chunk.ValueOffset(table, 0) : 0;
    for (uint32_t i = 0; i < count; ++i) {
        keys[i] = chunk.Key(table, i);
        offsets[i] = uint16_t(chunk.ValueOffset(table, i) - firstValue);
    }

    const uint32_t keysSize = (count * 4 + 3) & ~3u;
    const uint32_t offsetsSize = (count * 2 + 3) & ~3u;
    header = ApeTagHeader{};
    header.id = chunk.TableId(table);
    header.field_04 = 0;
    header.count = uint16_t(count);
    header.keysOffset = 0;
    header.valueOffsetsOffset = uint16_t(keysSize);
    header.valuesOffset = uint16_t(keysSize + offsetsSize);
    packedSize = keysSize + offsetsSize + valuesSize;
    packed = nullptr;
    if (packedSize == 0)
        return;
    auto* bytes = static_cast<uint8_t*>(GetMemStack()->Alloc(packedSize));
    std::memset(bytes, 0, keysSize + offsetsSize);
    std::memcpy(bytes + header.keysOffset, keys.data(), count * 4);
    std::memcpy(bytes + header.valueOffsetsOffset, offsets.data(), count * 2);
    if (valuesSize)
        std::memcpy(bytes + header.valuesOffset, values, valuesSize);
    PreparePackedTable(header, bytes, packedSize, false);
    packed = bytes;
}

} // namespace

// Every table of the chunk, last first, is packed and appended to the
// object's tag block (created on first use).
// @func 0x00563808 AtagChunkHandler
int AtagChunkHandler(iff::IffReader* reader, void* arg)
{
    auto* object = static_cast<ApeBase*>(arg);
    std::vector<uint8_t> bytes(reader->GetChunkRemaining());
    reader->Read(bytes.data(), uint32_t(bytes.size()));
    const AtagChunk chunk(std::move(bytes), (reader->flags & iff::kIffReader_SwapArrays) != 0);

    for (uint32_t table = chunk.TableCount(); table-- > 0;) {
        ApeTagHeader header;
        uint32_t packedSize = 0;
        void* packed = nullptr;
        PackAtagTable(chunk, table, header, packedSize, packed);
        auto* tagData = new ApeTagData();
        tagData->Init(header, packed, packedSize);
        tagData->bigEndianValues = chunk.BigEndian();
        if (packed)
            GetMemStack()->Free(packed);
        if (!object->GetTags()) {
            auto* block = new ApeTagBlock();
            object->SetTags(block);
            block->Release();
        }
        object->GetTags()->Add(tagData);
        tagData->Release();
    }
    return 1;
}

// @func 0x00559310 InitTagSystem
bool InitTagSystem()
{
    iff::RegisterChunkHandler(kAtagChunk, AtagChunkHandler, 0, nullptr, 0);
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

const uint8_t* FindTagValue(const ApeTagData* table, uint32_t key)
{
    if (!table)
        return nullptr;
    for (uint16_t i = 0; i < table->count; ++i) {
        if (table->keys[i] == key)
            return table->values + table->valueOffsets[i];
        if (table->keys[i] > key)
            break;
    }
    return nullptr;
}

bool ReadTag(const ApeTagData* table, uint32_t key, uint32_t& out)
{
    const uint8_t* value = FindTagValue(table, key);
    if (!value || value + sizeof(out) > table->data + table->size)
        return false;
    std::memcpy(&out, value, sizeof(out));
    if (table->bigEndianValues)
        out = Swapped32(out);
    return true;
}

bool ReadTag(const ApeTagData* table, uint32_t key, int32_t& out)
{
    uint32_t word;
    if (!ReadTag(table, key, word))
        return false;
    out = int32_t(word);
    return true;
}

bool ReadTag(const ApeTagData* table, uint32_t key, float& out)
{
    uint32_t word;
    if (!ReadTag(table, key, word))
        return false;
    std::memcpy(&out, &word, sizeof(out));
    return true;
}

bool ReadTag(const ApeTagData* table, uint32_t key, uint8_t& out)
{
    const uint8_t* value = FindTagValue(table, key);
    if (!value)
        return false;
    out = *value;
    return true;
}

namespace {

const ApeTagData* TableOf(const ApeTagBlock* tags, int set)
{
    return tags && set >= 0 ? tags->entries[set] : nullptr;
}

} // namespace

// @func 0x00799C90 ReadTagFloat
bool ReadTagFloat(const ApeTagBlock* tags, int set, uint32_t key, float* out)
{
    return ReadTag(TableOf(tags, set), key, *out);
}

// @func 0x00799D2C ReadTagColor
bool ReadTagColor(const ApeTagBlock* tags, int set, uint32_t key, uint8_t out[4])
{
    const ApeTagData* table = TableOf(tags, set);
    const uint8_t* value = FindTagValue(table, key);
    if (!value || value + 4 > table->data + table->size)
        return false;
    std::memcpy(out, value, 4);
    return true;
}

// @func 0x00799DE0 ReadTagByte
bool ReadTagByte(const ApeTagBlock* tags, int set, uint32_t key, uint8_t* out)
{
    return ReadTag(TableOf(tags, set), key, *out);
}

// @func 0x00799E74 ReadTagUInt
bool ReadTagUInt(const ApeTagBlock* tags, int set, uint32_t key, uint32_t* out)
{
    return ReadTag(TableOf(tags, set), key, *out);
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

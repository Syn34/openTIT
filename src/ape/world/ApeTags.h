// openTIT - Tag blocks: packed parameter tables attached to world objects.
//
// Level files can attach parameters ("tags") to a definition or instance
// with "TAG2" chunks (and the older "ATAG" form). Each chunk becomes one
// ApeTagData: a reference counted, packed key/value table. Up to four of
// them are collected in the object's ApeTagBlock; objects created as copies
// share the block.
//
// Packed layout of a table (offsets from the start of the data block):
//   keys     u32[count]   name hashes of the parameters
//   offsets  u16[count]   offset of every value inside the value area
//   values   ...          the parameter values themselves: words, floats,
//                         RGBA colours, single bytes and strings, packed
// PC: only the keys and offsets are brought to the host's byte order when a
// table is loaded. The values keep the file's order, because their types are
// known only to the code that reads them; the readers below convert words.
#pragma once

#include <cstdint>

namespace ape::iff {
struct IffReader;
}

namespace ape::world {

class ApeBase;

// Header of a packed table as stored in a TAG2 chunk.
struct ApeTagHeader {
    uint32_t id = 0;            // NOTE: tag set id (a name hash in ATAG data)
    uint32_t field_04 = 0;      // NOTE: always 0 in ATAG data
    uint16_t count = 0;         // number of parameters
    uint16_t keysOffset = 0;
    uint16_t valueOffsetsOffset = 0;
    uint16_t valuesOffset = 0;
    uint16_t field_10 = 0;      // NOTE: read from the chunk, not used
    uint16_t field_12 = 0;
    uint32_t field_14 = 0;
    uint32_t field_18 = 0;
};

struct ApeTagData {
    int16_t refCount = 1;
    uint32_t field_04 = 0;                  // header field_04
    uint32_t id = 0;                        // header id
    uint16_t count = 0;
    const uint32_t* keys = nullptr;
    const uint16_t* valueOffsets = nullptr;
    const uint8_t* values = nullptr;
    uint8_t* data = nullptr;                // owned copy of the packed table
    uint32_t size = 0;
    bool bigEndianValues = false;           // PC: words in `values` are big-endian

    // Takes the header and a copy of `size` bytes of packed data.
    void Init(const ApeTagHeader& header, const void* packed, uint32_t packedSize);

    void AddRef() { ++refCount; }
    // Drops a reference; frees the table and the object at zero.
    void Release();
};

// Replaces a counted tag data reference.
void AssignTagData(ApeTagData*& slot, ApeTagData* value);

// One parameter of a table built at run time (12 bytes on the console).
struct ApeTagParam {
    uint32_t key = 0;     // name hash
    uint32_t value = 0;   // the value's bytes
    uint32_t type = 0;    // value type: 0..2 four-byte values, 3 no value
};
// A new packed table (one reference) holding `params` in the given order
// (lookups expect ascending keys). `field04` and `id` fill the header
// fields of the same names.
ApeTagData* CreateTagData(uint32_t field04, uint32_t id, uint32_t count, const ApeTagParam* params);

struct ApeTagBlock {
    static constexpr int kMaxEntries = 4;

    int16_t refCount = 1;
    ApeTagData* entries[kMaxEntries] = {};
    uint8_t count = 0;

    void AddRef() { ++refCount; }
    // Drops a reference; at zero releases every table and frees the block.
    void Release();
    // Appends a table (taking a reference).
    void Add(ApeTagData* data);
};

// Replaces a counted tag block reference.
void AssignTagBlock(ApeTagBlock*& slot, ApeTagBlock* value);

// Chunk handler for "TAG2": `arg` is the object (ApeBase) being loaded.
int Tag2ChunkHandler(iff::IffReader* reader, void* arg);
// Handler of the older 'ATAG' chunks (several tables in one chunk).
int AtagChunkHandler(iff::IffReader* reader, void* arg);

// Typed reads of parameter 'key' from table 'set' of a block (set < 0:
// none). Each returns true and fills 'out' when the key is present.
bool ReadTagFloat(const ApeTagBlock* tags, int set, uint32_t key, float* out);
bool ReadTagColor(const ApeTagBlock* tags, int set, uint32_t key, uint8_t out[4]);
bool ReadTagByte(const ApeTagBlock* tags, int set, uint32_t key, uint8_t* out);
bool ReadTagUInt(const ApeTagBlock* tags, int set, uint32_t key, uint32_t* out);
// The value bytes of parameter 'key' of one table (keys ascending), or null
// (also without a table). Bytes, colours and strings can be used as they
// are; words and floats go through ReadTag.
const uint8_t* FindTagValue(const ApeTagData* table, uint32_t key);
// Reads a word, float or byte parameter of one table; false (and 'out'
// unchanged) without the parameter.
bool ReadTag(const ApeTagData* table, uint32_t key, uint32_t& out);
bool ReadTag(const ApeTagData* table, uint32_t key, int32_t& out);
bool ReadTag(const ApeTagData* table, uint32_t key, float& out);
bool ReadTag(const ApeTagData* table, uint32_t key, uint8_t& out);
// Index of the table with set id 'id' in the block, -1 without one.
int FindTagSet(const ApeTagBlock* tags, uint32_t id);

// Registers the tag chunk handlers and creates the shared tag table cache.
bool InitTagSystem();
// Releases every table held by the shared cache.
void ReleaseCachedTags();

} // namespace ape::world

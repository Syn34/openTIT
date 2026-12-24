// More small Sony audio (989snd / MultiStream) helpers: list walks, atomic flag words,
// state resets and a few library globals (round 6).
// NOTE: original names are not in the binary; structs are named by role and only declare
// the members these helpers touch (unknown fields keep their original offset).
#pragma once

#include <atomic>
#include <cstdint>

namespace snd::hand { struct SoundInstance; }
namespace snd::r13 { struct Stream; }
namespace snd::midi { struct MidiClock; }

namespace snd::small2 {

// Library globals.
uint32_t GetFrameCount();  // frames the mixer has finished (brb::Proc::frame_54)
void ResetPairF8DB38();       // clears the two words at 0x00F8DB38 / 0x00F8DB3C
                              // (buss preset table loaded flag and preset count)

// Buss presets (snd_bfg): named presets of a type whose handler applies the data.
struct BussPreset {
    const void* data_0;   // null when the preset has no data on this platform
    uint32_t nameHash_4;  // Crc32OfString(name)
    const char* name_8;
    uint32_t type_C;
};
struct BussPresetType {
    uint32_t typeId_0;
    const char* name_4;   // record name of the preset's BRB data group
    uint32_t nameHash_8;  // Crc32OfString(name_4), set by snd_bfgInitialize
    int32_t (*apply_C)(const void* data, uint32_t arg, const char* name);
};
extern BussPreset g_bussPresets[];         // NOTE: 0x011D60A0, g_pairF8DB38[1] entries
extern BussPresetType g_bussPresetTypes[4]; // NOTE: 0x00F8DAE0
// Applies the preset called `name`; 0 when no presets are loaded, the name is unknown,
// the preset has no data (logged) or its type has no handler.
int32_t ApplyBussPreset(const char* name, uint32_t arg);
// Public API (snd_bfgApplyBussPreset): logs an invalid parameter for a null name.
int32_t SndBfgApplyBussPreset(const char* name, uint32_t arg);
// snd_bfgInitialize: indexes the presets of a version-3 "BussPresets" BXL2 block (at most
// 256 "Preset" groups with a "Name" and a "BRB" data group typed by its record name). 1 on
// success, 0 for invalid or wrong-version data.
int32_t BfgInitialize(const uint8_t* data, uint32_t size);
// Buss preset handler that configures the headset master chain from a record tree.
int32_t ApplyHeadsetMasterPreset(const void* data, uint32_t arg, const char* name);
bool IsReadyAndNotBusy();     // byte 0x011D88F0 set and byte 0x011D88F1 clear
void SetReadyFlags(bool ready, bool busy);

// The stream whose MIDI player Wait For Sync Event grains follow (0x00F8EBDC).
midi::MidiClock* GetContextSub1EE8();  // its MIDI player, or null
void SetContext(r13::Stream* stream);
// Forgets the current context when it is `ctx` (a stream being released).
void ClearContextIf(const void* ctx);

// Floating-point environment (PPU FPSCR layout for the exception mask bits).
constexpr uint32_t kFpInvalid = 0x20000000, kFpOverflow = 0x10000000, kFpUnderflow = 0x08000000,
                   kFpDivByZero = 0x04000000, kFpInexact = 0x02000000;
int ReadFpStatus(uint32_t* out);
int WriteFpStatus(const uint32_t* env);
int RaiseFpExceptions(uint32_t mask);
int SleepMicroseconds(uint32_t usec);

// Plain-old-data blocks that are reset by clearing every byte.
struct StateBlockAE0 {
    uint8_t bytes[0xAE0];
    void Clear();
};
// Parent chain of sound instances (SoundInstance::parent_228). An instance whose handle
// type is 5 ends the chain.
constexpr uint32_t kChainKindTerminator = 5;
// The terminator itself, or the last instance when there is none.
hand::SoundInstance* FindTerminatorOrTail(hand::SoundInstance* first);
// The last instance before the terminator (the outermost owner), or null.
hand::SoundInstance* FindLastBeforeTerminator(hand::SoundInstance* first);

struct StreamRequest {
    int32_t field_28, field_2C, field_34, field_38;
};
struct StreamRequestOwner {
    StreamRequest* request_20;
    void Configure(int32_t mode, int32_t, int32_t param);
};


// Atomic state word at +0x20 whose low two bits hold a state (0 or 1 here).
struct AtomicState20 {
    std::atomic<uint32_t> word_20{0};
    void SetActive(bool active);
    bool AcquireBusy();
};

struct Timeout4C {
    int32_t start_4C;    // -1 when unarmed
    uint32_t limit_58;
    uint32_t now_5C;
    bool Expired() const;
};

struct AtomicFlags10 {
    std::atomic<uint64_t>* flags_10;
    void Acknowledge();
    int MarkChannel(const uint32_t* header);
    int MarkChannels(int32_t channelMask);  // -1 marks every channel
};

struct StreamBlock {
    uint32_t field_54, field_238, allocated_240;
    uint8_t byte_245;
    void Release();
};
extern uint32_t g_releasedBlockCount;  // NOTE: counter in the stream allocator globals

struct FlagEntryTable {
    struct Entry {  // 12 bytes
        uint32_t field_0, field_4;
        uint8_t flagA_8, flagB_9, pad[2];
    };
    uint32_t field_0;
    uint32_t field_4, field_8, field_C, field_10;
    Entry entries_14[16];
    void Reset();
    void Init(uint32_t owner);  // clears everything, then stores owner in field_0
    int ClearFlagA(int index);
    int ClearFlagB(int index);
};

struct PairLookup {
    struct Pair {
        uint32_t a, b;
    };
    struct Row {  // 8-byte stride, pair at +0x18 from the table base
        Pair pair;
    };
    struct Inner {
        int32_t index_248;
    };
    struct Owner {
        Inner* sub_18;
    };
    Row* table_10;
    Owner* owner_18;
    void Fetch(uint32_t out[2]) const;
};

struct SharedCounter {
    std::atomic<int32_t> pending_4;
};
struct RefRequest {
    SharedCounter* shared_20;
    uint32_t result_28, extra_30, done_34;
    void Complete(uint32_t result, uint32_t, uint32_t extra);
};

struct Cursor64 {
    uint64_t value_0, value_8, value_10, value_18;
    uint32_t active_C;  // NOTE: overlaps value_8 in the original layout
    int Reset();
};

// Per-output channel blocks (4 x 0x230 bytes in the library globals).
constexpr uint32_t kChannelBlockCount = 4;
struct ChannelBlock {
    uint8_t bytes[0x230];
};
int GetChannelBlock(uint32_t index, ChannelBlock** out);

struct QueueState {
    uint32_t field_0 = 0, field_4 = 0, field_8 = 0, field_C = 0, field_10 = 0, field_14 = 0;
    uint64_t field_18 = 0, field_20 = 0;
    uint32_t field_30 = 0, field_34 = 0, field_38 = 0, field_3C = 0;
    int Reset();
};

// 64 hardware channel reservation bits.
bool IsChannelFree(int channel);
void SetChannelReserved(int channel, bool reserved);

struct ChildOwner {
    struct Child {
        uint32_t header_0;  // kind in bits 24..28
        Child* next_230;
    };
    Child* first_22C;
    bool HasKind4Child() const;
};

// Tagged chunk stream: {tag, size-including-header}, terminated by tag 0.
struct Chunk {
    uint32_t tag;
    uint32_t size;
};
const Chunk* FindChunk(const Chunk* first, uint32_t tag);

constexpr int kFreeStackCount = 8;  // NOTE: count inferred, not verified
struct FreeStack {
    uint32_t* items;
    uint32_t count;
    uint32_t capacity;
};
FreeStack& GetFreeStack(int pool);
uint32_t PopFree(int pool);  // 0 when empty

bool IsSupportedFormat(uint8_t format);  // 1, 2, 4 or 6

struct CommandQueue {
    struct Command {  // 128-byte slots
        uint64_t param0, param1;
        uint32_t serial, a, b;
        uint8_t pad[128 - 28];
    };
    Command* blocks_40[4];
    uint32_t index_58, serial_5C, block_60;
    uint8_t dirty_70;
    void Write(uint32_t a, uint32_t b, uint64_t p0, uint64_t p1);
};

struct TriQuad {
    struct Quad {
        uint32_t a, b, c, tag;
    } quads[3];
    void Init();
};

// The file keeps the console's byte order (the high byte first).
struct RecordHeader {
    uint8_t type, sub;
    uint8_t length_2[2];

    uint32_t Length() const { return uint32_t(length_2[0]) << 8 | length_2[1]; }
    // The word behind the header: the name of a group, the value of a record.
    uint32_t Word(uint32_t index = 0) const {
        const uint8_t* p = reinterpret_cast<const uint8_t*>(this) + 4 + index * 4;
        return uint32_t(p[0]) << 24 | uint32_t(p[1]) << 16 | uint32_t(p[2]) << 8 | p[3];
    }
};
static_assert(sizeof(RecordHeader) == 4, "file layout");
const RecordHeader* FindRecordType1(const uint8_t* block);
// Records nest: type 1 opens a group, type 2 closes it, type 0xA ends the block. Returns the
// record following `record` (skipping its group if it opens one), or null at the end of the
// enclosing group or block.
const RecordHeader* NextSiblingRecord(const RecordHeader* record);
// Returns `data` if it is a well-formed "BXL2" block of `size` bytes (magic first, end
// record last), else null.
const uint8_t* ValidateBxl2Block(const uint8_t* data, uint32_t size);
// Standard CRC-32 (reflected, polynomial 0xEDB88320) of `length` bytes, continuing from
// `crc` (0 to start). A null buffer gives 0.
uint32_t Crc32(const uint8_t* data, uint32_t length, uint32_t crc);
uint32_t Crc32OfString(const char* text);  // CRC-32 of the characters (no terminator)
// The next sibling of `record` that opens a group (type 1), or null.
const RecordHeader* NextSiblingGroup(const RecordHeader* record);
// First direct child of `group` with the given type (null when `group` does not open a
// non-empty group). Children start 8 bytes into an opening record.
const RecordHeader* FirstChildGroup(const RecordHeader* group);  // type 1
const RecordHeader* FirstChildType3(const RecordHeader* group);
const RecordHeader* FirstChildType4(const RecordHeader* group);

struct BitSet {
    uint32_t count_0, words_4, field_8;
    uint32_t bits_C[1];  // NOTE: inline, sized by the caller's allocation
    int Init(uint32_t bitCount);
};

int32_t Expand11BitSigned(int32_t v);

// Cosine of angle * 2pi / 2048 in Q15 (angle 0..2047).
int32_t FixedCos(int32_t unused, int32_t angle);

uint16_t* R250State();
uint16_t R250Next();

extern uint32_t g_voiceBitCount;
struct VoiceBitmap {
    uint32_t bits_14[8];
    bool Any() const;
};

}  // namespace snd::small2

// Small Sony audio (989snd / MultiStream) helpers, round 7: FNV-1 name hashing, the
// claimable slot ring used for packet hand-off, intrusive list insertion, a triangle LFO
// and a few record initialisers / format mappings.
// NOTE: original names are not in the binary; structs are named by role and only declare
// the members these helpers touch (unknown fields keep their original offset).
#pragma once

#include <cstdint>

namespace snd::small3 {

// 32-bit FNV-1 hash (multiply by 16777619, then xor each byte), continuing from `seed`.
uint32_t HashNameFnv1(const char* name, uint32_t seed);

// Ring of 12-byte slots in which the producer and the consumer each "claim" a slot before
// using it. Positions are free-running counters; indices wrap at `capacity`.
struct ClaimRing {
    struct Slot {
        uint32_t field_0;
        uint32_t field_4;
        uint8_t writeClaimed;
        uint8_t readClaimed;
        uint8_t pad[2];
    };
    uint32_t capacity;
    uint32_t writeIndex;
    uint32_t writeCount;
    uint32_t readIndex;
    uint32_t readCount;
    Slot slots[1];  // NOTE: `capacity` entries inline in the original

    int32_t Pending() const { return static_cast<int32_t>(writeCount - readCount); }
    int32_t TryClaimWrite();  // claimed slot (the write index), or -1 when full or the slot is busy
    int32_t TryClaimRead();   // claimed slot (the read index), or -1 when empty or the slot is busy
    uint32_t CountWriteClaimedPending() const;
    uint32_t CountReadClaimedFree() const;
    int32_t FirstReadyFromRead() const;          // written but not yet read, or -1
    int32_t NextReadyAfter(int32_t index) const;  // same search starting past `index`
};

// Intrusive doubly linked list {head, tail, count}; nodes are {prev, next}.
struct ListNode {
    ListNode* prev;
    ListNode* next;
};
struct NodeList {
    ListNode* head;
    ListNode* tail;
    int32_t count;
    void InsertBefore(ListNode* node, ListNode* pos);
    void InsertAfter(ListNode* node, ListNode* pos);
    void Remove(ListNode* node);
    // Whether `node` is linked into this list (its chain of predecessors starts at head).
    bool Contains(const ListNode* node) const;
};

// Triangle wave over a 2048-step phase, amplitude +-32767 (0 at phase 0).
int32_t TriangleLfo(void* unused, int32_t phase);

// Maps a codec type and channel count to the stream decoder format id, -1 if unsupported.
int32_t StreamFormatFor(uint8_t codec, int32_t channels);

// Reverb/voice parameter block defaults.
struct ParamBlock {
    int32_t volume;  // 100
    int32_t field_4;
    int8_t priority;  // -1
    uint8_t enabled;  // 1
    uint8_t pad[2];
    int32_t pan;    // 0x80 (centre)
    int32_t range;  // 0x20
    int32_t words_14[8];
    void SetDefaults();
};

// Copies a voice's live settings into the public status record.
struct VoiceSettings {
    uint32_t field_0[2];
    float f8;
    uint32_t wC;
    float f10;
    uint32_t w14;
    float f18;
    float f1C;
    float f20;
    uint32_t w24;
    uint32_t handle_28;
    float f2C;
    uint32_t w30;
};
struct VoiceStatus {
    float f0;
    uint32_t w4;
    float f8;
    uint32_t wC;
    float f10;
    float f14;
    float f18;
    uint32_t w1C;
    uint8_t active;
    uint8_t pad[3];
    float f24;
    uint32_t w28;
};
void CopyVoiceStatus(const VoiceSettings& in, VoiceStatus& out);

// Small table of up to eight registered handlers, looked up by the id in their first word.
struct IdRecord {
    int32_t id;
};
IdRecord* FindRegisteredId(int32_t id);
void SetRegisteredId(int slot, IdRecord* record);

// Fixed-rate conversion setup: rates and their reciprocals, plus the shared filter table.
struct RateSetup {
    uint32_t inRate;
    float invInRate;
    uint32_t outRate;
    float invOutRate;
    float ratio;  // inRate / outRate
    uint32_t inBytes;
    uint32_t field_18;
    const void* table_1C;
    int32_t Init(uint32_t in, uint32_t out);
};

// Fixed pool of equal-size blocks with a 32-bit occupancy mask.
struct BitmapPool {
    uint8_t* base;     // 0x00F8E950
    uint32_t mask;     // 0x011D8AFC
    uint32_t stride;   // 0x011D8B00
    uint32_t count;    // 0x011D8B04
    uint32_t allocs;   // statistics counter (0x00F8E9B4)
    void* Allocate();  // null when all blocks are in use
};
BitmapPool& SoundBlockPool();

// Stream position bookkeeping restarted for a new pass.
struct StreamPass {
    uint8_t header[0x58];
    int32_t passCount_58;
    int32_t restartCount_5C;
    uint8_t body[8];
    int32_t position_68;
    uint8_t body2[4];
    uint8_t ended_70;
    void Restart();
};

// Clock-driven tick generator: microseconds per tick and per period.
struct TickClock {
    int32_t active;
    uint8_t pad[0x10];
    uint32_t frequency_14;
    double periodUsec_18;
    double tickUsec_20;
    int64_t elapsed_28;
    uint32_t ticks_30;
    uint32_t ticksPerPeriod_34;
    uint32_t user_38;
    uint32_t callback_3C;
    int32_t Init(uint32_t callback, uint32_t user, uint32_t ticksPerPeriod, uint32_t ticks,
                 uint32_t frequency);
};

// Maps a 0..127 controller value through a response curve (1: ease-out, 2: square,
// otherwise linear) to 0..1.
float ControllerCurve(int8_t value, int8_t curve);

// Fast base-2 logarithm (exponent plus a polynomial in the mantissa).
float FastLog2(float x);

// 0x28-byte stream-open parameter block; the caller stores the size first as a version check.
struct OpenParams {
    int32_t size;     // must be 0x28
    int32_t field_4;  // 0x65
    int32_t field_8;  // -1
    int32_t field_C;
    int32_t bufferSize;  // 0x800
    int32_t field_14[2];
    int32_t field_1C;  // 8
    int32_t field_20[2];
};
int32_t InitOpenParams(OpenParams* p);  // 0 or -7 (bad argument)

// Copies a voice's settings into the public record; 2^32 marks an unset value.
struct VoiceParams {
    uint32_t field_0[2];
    float f8;
    uint32_t wC;
    float f10;
    uint32_t w14;
    float level_18;
    float limit_1C;
    uint32_t w20;
    float f24;
    uint32_t w28;
};
void CopyVoiceStatusChecked(const VoiceParams& in, VoiceStatus& out);

// Remembers a 4-byte format tag and a word on first use; afterwards reports whether a
// new description matches the remembered one.
struct FormatDescriptor {
    uint8_t header[0x14];
    uint8_t tag[4];
    uint8_t field_18[0x40];
    int32_t word_58;
};
struct FormatCache {
    uint8_t header[0x580];
    int32_t word_580;
    uint8_t pad_584;
    uint8_t tag_585[4];  // first byte 0 = nothing remembered yet
    bool MatchOrAdopt(const FormatDescriptor& d);
};

}  // namespace snd::small3

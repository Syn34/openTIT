// Assorted 989snd / MultiStream / brbVoice helpers ported in round 16: module block
// reservation, buffered stream reader, async file reads, pool sizes and math.
#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>

#include "middleware/audio/SndFile.h"
#include "middleware/audio/SndModules.h"

namespace snd::r16 {

// ---- brbVoice module blocks ---------------------------------------------------------------
// Reserves the whole parameter block of a host (busy field = 32, "all slots") once no
// writer holds a slot, and returns the start of its module data in *out. Always 0.
int32_t ReserveAllModuleParams(mod::ModuleHost* host, void** out);
// Hands a parameter block back to the mixer: every slot not set in `unchangedMask` is
// flagged as changed, the update mode is set (2 = keep running, 1 = restart; a restart
// also clears block word +0xC and bumps the generation at +0x10) and the busy field and
// mode bits are cleared. NOTE: mode semantics inferred from the bit usage.
int32_t CommitModuleParams(mod::ModuleHost* host, bool keepRunning, uint32_t unchangedMask);
// Consumes the pending bits of a module state word. When the "has data" bit 0x20 is set,
// keeps the busy field, the changed-slot bits and bit 0x40, re-arms bit 0x20 when the
// block is idle (bit 0 clear) and `keepArmed` is false, and keeps bit 0 (clearing it in the
// returned value unless `keepActive`). Without bit 0x20 only the busy field survives.
// Returns the previous word.
uint64_t ConsumeModuleState(std::atomic<uint64_t>* word, bool keepArmed, bool keepActive);

// Wires a module host to its voice and blocks. When `ownerFlag` is non-zero the params
// block keeps `owner2` at +8 and the states block `ownerFlag` at +0x1C. If the layout has
// slots, the host's instance pair (layout +0x248) is written into the params prefix as
// {value, layout word +0x24C}.
struct ParamBlockHeader {
    uint8_t pad_0[8];
    uint32_t owner_8;
    uint32_t magic_C;  // 0x49742400
};
struct StateBlockHeader {
    uint32_t pad_0;
    uint32_t user_4;
    StateBlockHeader* self_8;
    uint32_t field_C;
    uint8_t pad_10[0xC];
    uint32_t ownerFlag_1C;
};
struct HostLayoutExtra {           // members of the voice layout used here
    uint32_t slotInfo_220;         // top byte: number of slots
    int32_t instanceIndex_248;
    uint32_t instanceValue_24C;
};
struct HostVoice {
    HostLayoutExtra* layout_18;
};
struct HostRecord {
    ParamBlockHeader* params_10;
    StateBlockHeader* states_14;
    HostVoice* voice_18;
    uint32_t field_1C;
};
int32_t InitModuleHost(HostRecord* host, HostVoice* voice, ParamBlockHeader* params, StateBlockHeader* states,
                       uint32_t value, uint32_t owner2, uint32_t ownerFlag, uint32_t user);

// Size of the work area of a voice pool: `count` voices of the layout, each with its
// params and states blocks, `extraPerVoice` bytes and `slots * wordsPerSlot` words, plus
// the allocation bitmap and per-voice bookkeeping (48 bytes); 128-byte aligned.
uint32_t ComputeVoicePoolSize(const mod::ModuleLayout* layout, uint32_t count, uint32_t slots,
                              uint32_t wordsPerSlot, uint32_t unused, uint32_t extraPerVoice);

// ---- tick source --------------------------------------------------------------------------
// Feeds elapsed ticks to a consumer callback (which reports how many it used per call)
// until `target` is reached, keeping the overshoot, then fires the optional tick callback.
struct TickSource {
    using Consume = uint32_t (*)(uint32_t ticks, void* user);
    using Notify = void (*)(int32_t);
    Consume consume_3C = nullptr;
    Notify notify_40 = nullptr;
    void* user_50 = nullptr;
    uint32_t carry_60 = 0;
    void Advance(uint32_t target);
};

// ---- buffered stream reader (MultiStream) -------------------------------------------------
// Reads through the game's SndFileInterface; seeks inside the current buffer only move the
// cursor.
struct StreamReader {
    int64_t position_0 = 0;        // file position of the buffer start
    const file::FileInterface* fi_8 = nullptr;
    int32_t fd_C = -1;
    uint32_t field_10 = 0;
    uint32_t field_14 = 0;
    int32_t buffered_18 = 0;
    int32_t offset_1C = 0;
    int32_t Init(const file::FileInterface* fi, int32_t fd, uint32_t a, uint32_t b, void* ctx);
    int32_t Seek(int64_t offset, int32_t whence, void* ctx);  // whence 0 set, 1 current
};

// ---- async reads --------------------------------------------------------------------------
// Request block laid out like the PS3 CellFsAio record plus completion fields; the owner
// counts requests in flight.
struct AioOwner {
    int32_t fd_0;
    std::atomic<int32_t> pending_4;
};
struct AioRequest {
    int32_t fd_0;
    uint64_t offset_8;
    void* buffer_10;
    uint64_t size_18;
    AioOwner* owner_20;
    int32_t error_28;
    int32_t id_2C;
    uint32_t bytesRead_30;
    uint32_t done_34;
};
// Starts reading `size` bytes at `offset` into `buffer`. The host completes the read
// immediately (the original queued it with the cellFs async reader). 0 or -1.
int32_t StartAsyncRead(AioOwner* owner, AioRequest* req, void* buffer, uint64_t offset, uint64_t size);

// ---- stream buffer relocation ---------------------------------------------------------------
// After a block of stream memory [start, start+size) moved by `delta` bytes, fixes the
// buffer pointers of every active stream channel that point into it.
struct StreamChannelBuffers {
    const uint32_t* status_6A8 = nullptr;  // bit 31 of the first word: channel active
    uint8_t* readPtr_1EDC = nullptr;
    uint8_t* writePtr_1EE0 = nullptr;
    uint8_t* field_1EE4 = nullptr;         // NOTE: moved by 64 * delta in the original
};
extern StreamChannelBuffers* g_streamChannels;  // NOTE: 0x00F8E94C (0x1F58-byte records)
extern int32_t g_streamChannelCount;            // NOTE: 0x011D8AF8
void RelocateStreamBuffers(const uint8_t* start, uint32_t size, std::ptrdiff_t delta);

// ---- output speaker gains ------------------------------------------------------------------
// Gain of output channel `channel` for a sound routed with `routing`: routings that do not
// apply to that channel fall back to the default routing 13; 0xFF selects the current
// routing. The gain table is picked by the routing's speaker layout (NOTE: 0x011DAB80).
struct RoutingEntry {  // 32 bytes at +0x820
    uint32_t field_0;
    uint32_t layout_4;  // >= 2: index + 2 of a 160-byte gain table
    uint32_t field_8;
    uint32_t kind_C;    // < 14 for routable entries
    uint8_t pad_10[0x10];
};
struct OutputRouting {
    uint32_t currentRouting_0;
    const float* gainTables_4;  // 40 floats per layout
    uint8_t pad_8[0x820 - 8];
    RoutingEntry routings_820[256];
};
extern OutputRouting g_outputRouting;
float GetChannelGain(uint32_t channel, uint32_t routing);

// ---- sample registry ----------------------------------------------------------------------
// Loaded sample blocks keyed by id: the key table, three per-slot attribute arrays and up
// to 32 allocations owned through the game's allocator interface.
struct Allocator {
    virtual void Alloc() = 0;  // NOTE: slot 0 unused here
    virtual void Free(void* ptr, uint32_t tag, uint32_t a, uint32_t b) = 0;
};
struct RegistryAllocation {
    void* ptr_0;
    uint32_t pad_4;
    uint64_t size_8;
    uint8_t owned_10;
};
struct SampleRegistry {
    uint8_t keys_0[0x40C];  // small2::SlotPairTable followed by bookkeeping
    RegistryAllocation allocations_990[32];
    uint32_t attrA_C90[128];
    uint32_t attrB_E90[128];
    uint32_t attrC_1090[128];
    Allocator* allocator_1290;
};
extern bool g_sampleRegistryReady;  // NOTE: 0x00F8EDE0
// Frees every owned allocation and clears the key table.
void ShutdownSampleRegistry(SampleRegistry* reg);
// Attributes of the slot keyed by *key: 0, -1 when unknown, -8 before init.
int32_t LookupSample(SampleRegistry* reg, const uint32_t* key, uint32_t* attrA, uint32_t* attrB, uint32_t* attrC);

// ---- voice pools --------------------------------------------------------------------------
struct PoolVoice {  // 0x30 bytes
    uint8_t pad_0[0x10];
    uint8_t* params_10;
    uint32_t pad_14;
    mod::ModuleVoice* voice_18;
    uint8_t pad_1C[0x14];
};
struct VoicePool {
    mod::ModuleLayout* layout_18;
    PoolVoice* voices_90;
    uint32_t count_98;
};
// Clears from every voice of `pool` the instance links that point at voices of `other`.
void UnlinkPoolVoices(VoicePool* pool, const VoicePool* other);

// ---- math -------------------------------------------------------------------------------------
float ACos(float x);

}  // namespace snd::r16

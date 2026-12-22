// Assorted 989snd / MultiStream / brbVoice helpers ported in round 16: module block
// reservation, buffered stream reader, async file reads, pool sizes and math.
#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>

#include "middleware/audio/MsRing.h"
#include "middleware/audio/SndBrb.h"
#include "middleware/audio/SndFile.h"
#include "middleware/audio/SndModules.h"
#include "middleware/audio/SndSmall2.h"
#include "middleware/audio/SndSmall3.h"
#include "middleware/audio/SndRound13.h"

namespace snd::valloc { struct HwVoice; }
namespace snd::hand { struct SoundInstance; }
namespace snd::mix { struct VoiceDsp; }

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

// Header words of a voice's params block (magic at +0xC) and states block.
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
};
struct PoolVoice;
// Wires a voice slot (module host) to its owning unit and its blocks: params magic, states
// self link, the voice's `index` (states +4), its input bus and its extra (work) area.
// A voice that takes input (class kind not 0) gets its input port pair in the params
// prefix, {linkId, input format}; ConnectPort copies it to the voices that feed it.
// NOTE: on the console the pair's first word is the input bus's address; the port uses a
// number unique to the voice and finds the bus through ModuleHost::links_20. Always 0.
int32_t InitModuleHost(PoolVoice* host, mod::ModuleVoice* voice, uint8_t* params, uint8_t* states,
                       uint32_t linkId, void* inputBus, void* extra, uint32_t extraBytes, uint32_t index);

// Size of the work area of a voice pool: `count` voices of the layout, each with its
// params and states blocks, `extraPerVoice` bytes and `slots * wordsPerSlot` words, plus
// the allocation bitmap and per-voice bookkeeping (48 bytes); 128-byte aligned.
uint32_t ComputeVoicePoolSize(const mod::ModuleLayout* layout, uint32_t count, uint32_t slots,
                              uint32_t wordsPerSlot, uint32_t unused, uint32_t extraPerVoice);

// ---- buffered stream reader (MultiStream) -------------------------------------------------
// Reads through the game's SndFileInterface; seeks inside the current buffer only move the
// cursor.
struct StreamReader {
    int64_t position_0 = 0;        // file position of the buffer start
    const file::FileInterface* fi_8 = nullptr;
    int32_t fd_C = -1;
    uint8_t* buffer_10 = nullptr;
    uint32_t bufferSize_14 = 0;
    int32_t buffered_18 = 0;
    int32_t offset_1C = 0;
    int32_t Init(const file::FileInterface* fi, int32_t fd, uint8_t* buffer, uint32_t bufferSize, int32_t ctx);
    int32_t Seek(int64_t offset, int32_t whence, int32_t ctx);  // whence 0 set, 1 current
    // Reads `bytes` through the buffer; requests larger than half the buffer go straight to
    // the file. *outRead gets the count delivered (short at end of file); returns the file
    // interface's error code, or 0.
    int32_t Read(void* dst, uint32_t bytes, uint32_t* outRead, int32_t deadlineMs, int8_t priority, int32_t ctx);
};

// ---- async file writes ----------------------------------------------------------------------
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
    uint32_t bytesDone_30;
    uint32_t done_34;
};
// Starts writing `size` bytes from `buffer` at file offset `offset` (brbCapture's file
// output). The host completes the write immediately (the original queued it with the cellFs
// async writer). 0 or -1.
int32_t StartAsyncWrite(AioOwner* owner, AioRequest* req, const void* buffer, uint64_t size, uint64_t offset);

// ---- stream buffer relocation ---------------------------------------------------------------
// After a block of stream memory [start, start+size) moved by `delta` bytes, fixes the
// buffer pointers of every active stream channel that point into it.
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
    virtual void* Alloc(uint32_t bytes, uint32_t tag, uint32_t a, uint32_t b) = 0;
    virtual void Free(void* ptr, uint32_t tag, uint32_t a, uint32_t b) = 0;
};
struct RegistryAllocation {
    void* ptr_0;
    uint32_t pad_4;
    uint64_t guid_8;  // GUID of the pack the allocation belongs to
    uint8_t owned_10;
};
// One registered plugin pack (an SPU module image holding plugin classes), keyed by the
// image's GUID and reference counted by RegisterPluginPack.
struct PluginPackSlot {
    const uint32_t* image_0;
    uint32_t bytes_4;
    int32_t refs_8;
    char name_C[0x20];
};
// brbPluginRegistry: the plugin-class registry, the packs the classes came from and, per
// class slot, the pack image, its size and the class's local-store offset.
struct SampleRegistry {
    brb::PluginRegistry classes_0;
    PluginPackSlot packs_40C[32];
    RegistryAllocation allocations_990[32];
    const uint32_t* packImage_C90[128];
    uint32_t packBytes_E90[128];
    uint32_t classOffset_1090[128];  // class descriptor offset in its pack + 0x4000
    Allocator* allocator_1290;

    // Clears the registry, binds it to the allocator and processing settings and marks the
    // plugin system ready. Always 0.
    int32_t Init(Allocator* allocator, const brb::ProcConfig* proc, uint32_t field408);
};
extern bool g_sampleRegistryReady;  // NOTE: 0x00F8EDE0
// Frees every owned allocation and clears the key table.
void ShutdownSampleRegistry(SampleRegistry* reg);
// Adds a reference to the pack (registering it in a free slot first). false when the
// image is no valid SPU module or no slot is free.
bool RegisterPackModule(PluginPackSlot (&packs)[32], const uint32_t* image, const char* name,
                        uint32_t bytes);
// brbPluginRegistry::RegisterPluginPackFromMem: registers the pack and every plugin class
// in it (each found after a "BRBPLUG" tag). A pack already registered only gains a
// reference. 0, -1 or the failing class's error (classes registered so far are released).
int32_t RegisterPluginPack(SampleRegistry* reg, const uint32_t* image, uint32_t bytes, const char* name);
// brbPluginRegistry::UnregisterPluginPack: drops one reference to the pack; the last one
// also frees the pack's owned allocations and releases its plugin classes. 0, -7 when the
// pack is not registered, -8 before init.
int32_t UnregisterPluginPack(SampleRegistry* reg, const uint32_t* image);
// The session's plugin registry (brb library globals + 0x280).
extern SampleRegistry g_pluginRegistry;
// brb_RegisterPluginPack / brb_UnregisterPluginPack: the same on the session's registry.
int32_t SessionRegisterPluginPack(const uint32_t* image, uint32_t bytes, const char* name);
int32_t SessionUnregisterPluginPack(const uint32_t* image);
// Attributes of the class slot with this SID: pack image, pack bytes and class offset.
// 0, -1 when unknown, -8 before init.
int32_t LookupSample(SampleRegistry* reg, const uint32_t* key, const uint32_t** packImage, uint32_t* packBytes,
                     uint32_t* classOffset);

// ---- voice pools --------------------------------------------------------------------------
// Fault report a voice's DSP job leaves for the PPU (flags are set by the SPU side).
struct VoiceFaultStatus {
    enum : uint32_t { kBadParameter = 0x20, kOutOfScratchpad = 0x40, kOutOfWorkarea = 0x80, kDeadlineMiss = 0x100 };
    std::atomic<uint32_t> flags_0;
    int32_t voiceIndex_4;
    uint32_t pad_8[2];
    uint32_t module_10;  // module index << 24 | version << 16 | GUID
    uint32_t pad_14;
    uint32_t value_18;   // atom index, allocation size or time base ticks missed
};
struct PoolVoice {  // 0x30 bytes in the original
    uint8_t pad_0[0x10];
    uint8_t* params_10;
    VoiceFaultStatus* faults_14;  // start of the states block
    mod::ModuleVoice* voice_18;
    uint32_t field_1C;
    mod::ModuleHost* links_20[8] = {};  // voices its output ports feed (the slot is a mod::ModuleHost)
    // Port: the original keeps these 32-bit addresses in the voice's params block.
    float* inputBus = nullptr;  // one block of interleaved samples (null for synth voices)
    void* extra = nullptr;         // work area
    uint32_t extraBytes = 0;
    mix::VoiceDsp* dsp = nullptr;  // the mixer's state of the voice (SndMixer.cpp)
    // Port: the caller's handle AllocVoice handed this voice to (cleared when stolen;
    // NOTE: field_1C in the original).
    PoolVoice** owner = nullptr;
};
struct BrbSource;
using VoicePool = BrbSource;  // a rack unit's voice pool is the rack unit itself
// Logs and clears each fault the voice's DSP job reported (bad parameter, scratchpad or
// work area exhausted, output deadline missed).
void ReportVoiceFaults(VoicePool* pool, PoolVoice* voice);
// Clears from every voice of `pool` the instance links that point at voices of `other`.
void UnlinkPoolVoices(VoicePool* pool, const VoicePool* other);

// ---- brb session ----------------------------------------------------------------------------
extern valloc::HwVoice* g_sessionVoices[2];  // NOTE: 0x00F8EC7C / 0x00F8EC80
extern std::atomic<bool> g_sessionProcessing;              // NOTE: 0x011D8D70
// brb_StopSession: stops the session's output voices and waits up to 200 ms for the
// mixer to finish its current pass. Always 0.
int32_t StopSession();

// Breaks the link of `host`'s link slot `slot` (>= 1): clears the link pair in the params
// prefix and forgets the linked host, holding the channel block's busy bit when both hosts
// share an output channel.
void UnlinkInstance(mod::ModuleHost* host, uint32_t slot);

// brbVoice::ConnectPort: routes output port `slot` (1..4) of `host` into the input port of
// `target` (1 / 2 select the session voices). The target must be a DSP voice (non-zero
// stage) on the same or a later stage rack, with a valid input format the source format
// can feed (see r13::PositionAtOrAfter). Returns 0, or -11 after logging the reason.
int32_t ConnectPort(mod::ModuleHost* host, uint32_t slot, uintptr_t target);

// Clears every link slot (1..4) of a host, see UnlinkInstance.
void UnlinkAllInstances(mod::ModuleHost* host);

// ---- sampler voice modules (snd_synth_interface.cpp) ---------------------------------------
struct SamplerVoice {
    uint8_t pad_0[0x6C];
    mod::ModuleHost* host_6C;
    mod::ModuleHost* filterHost_70;  // NOTE: when set, the voice's filters live here
};
// One filter stage request: type, then three type-specific values. Type 9 ("attenuation
// pair") is converted to a type 4 band filter: values = low-end gain, high-end gain.
struct FilterParams {
    int32_t type_0;
    float value_4;
    float value_8;
    float value_C;
};
// Band filter matching a pair of attenuations (linear gains, at most 0 dB, at least -32 dB):
// its centre frequency (Hz) and width (octaves, 0.05 .. 14.55).
void BandFilterFromGains(float lowGain, float highGain, float* centerHz, float* octaves);
// Sets filter stage `index` (0..4) of a voice; converts a type 9 request in place.
void SetVoiceFilter(SamplerVoice* voice, uint32_t index, FilterParams* params);
// iSampler::kMID_PITCH: playback rate in Hz, stored relative to 48 kHz and clamped to +-16.
void SetSamplerPitch(SamplerVoice* voice, float rateHz);
// Envelope request of a sampler voice: attack, decay, sustain and release segments with
// their times (seconds) and curve selectors (0 linear, 1 and 2 the two exponential bends).
struct SamplerEnvelope {
    float attackTime_0;
    int32_t attackCurve_4;
    float decayTime_8;
    int32_t decayCurve_C;
    float sustainLevel_10;
    float sustainTarget_14;
    float sustainTime_18;
    int32_t sustainCurve_1C;
    bool sustainHolds_20;  // the sustain segment holds (kind 2) instead of running on (kind 3)
    uint8_t pad_21[3];
    float releaseTime_24;
    int32_t releaseCurve_28;
};
// Effect records attached to a sound (a list of {type, size} headed records ending with
// type 0) and the per-instance overrides that replace them.
struct VoiceEffectRecord {
    int32_t type_0;   // 1 filter, 2 distortion, 5 aux sends
    uint32_t size_4;  // bytes to the next record
};
struct VoiceFilterRecord : VoiceEffectRecord {
    uint16_t pad_8;
    uint16_t index_A;  // filter slot 0..4
    float value_C, value_10, value_14;
    int32_t type_18;
};
struct VoiceDistortionRecord : VoiceEffectRecord {
    int32_t mode_8;
    float a_C, b_10;
};
struct VoiceSendRecord : VoiceEffectRecord {
    float level_8[3];
    int32_t dest_14[3];  // -1 keeps the voice's current send
};
struct VoiceEffectOverrides {
    uint32_t mask_0;              // bit n: filter n overridden, bit 4: distortion
    FilterParams filters_4[4];
    float distortionA_44, distortionB_48;
    int32_t distortionMode_4C;
    uint8_t pad_50[0x6C - 0x50];
    FilterParams filter4_6C;      // mask bit 8
};
// Applies a sound's effect records to a voice (filters, distortion, aux sends), taking
// overridden values from `overrides` when given.
void ApplyVoiceEffects(SamplerVoice* voice, const VoiceEffectOverrides* overrides, const VoiceEffectRecord* records);

// Writes the voice's envelope module (iSampler::kMID_ENVELOPE) from the request.
void SetSamplerEnvelope(SamplerVoice* voice, const SamplerEnvelope& env);

// Panning of a synth voice: per channel azimuth pair in degrees (0..359), taken from a
// source whose second angle falls back to the first when its top bit is set.
struct PanSource {
    uint8_t pad_0[0x84];
    uint32_t angleA_84[3];
    uint32_t angleB_90[3];
};
struct PanVoice {
    float distance_0;        // own pan slot: distance and spread
    float spread_4;
    uint8_t pad_8[0x18];
    uint32_t flags_20;
    uint32_t param_24;   // forced to 0 when flags bit 31 is set
    uint8_t pad_28[4];
    uint32_t channels_2C;
    uint32_t angleA_30[3];   // azimuth (pan position code) per channel
    uint32_t angleB_3C[3];   // elevation in degrees per channel
    float distance_48[3];    // NOTE: per channel; written as the third pan value
    float spread_54[3];      // NOTE: per channel; fourth pan value
    uint8_t pad_60[0x68 - 0x60];
    uint8_t mode_68;         // 4: the fourth value repeats the third
    uint8_t pad_69;
    uint8_t dirty_6A;
    uint8_t pad_6B;
    mod::ModuleHost* host_6C;
    mod::ModuleHost* hostOverride_70;  // used instead of host_6C when set
};
void SetVoicePan(PanVoice* voice, uint32_t flags, uint32_t param, const PanSource* source);
// Default pan values of the output mixer's channel slots 1..3 (slot 0 comes from the
// caller). NOTE: 0x011D8950 / 60 / 70 / 80.
struct PanDefaults {
    float angle[4], elevation[4], distance[4], spread[4];
};
extern PanDefaults g_panDefaults;
// Writes the output mixer pan module (iSampler::kMID_OUTMIXER_PAN): slot 0 from the four
// given values, then one slot per voice channel from the voice's pan state.
void WriteOutMixerPan(PanVoice* voice, float distance0, float spread0, float angle0, float elevation0);
// The synth's voice contexts (0x74 bytes each; NOTE: 0x00F8E91C / count 0x00F8E914, created
// by the synth init).
extern PanVoice* g_synthContexts;
extern uint32_t g_synthContextCount;
// Synth tick with output upkeep: applies the LR1 instances' pending pause / resume, runs
// voice::SynthTick, then re-sends the output pan of every context whose pan changed and
// that is playing or whose level word is below 0.2. Returns `ticks`.
int32_t SynthTickWithOutputs(uint32_t ticks);
// snd_SynthSetSpeakerMode: 0..2 stereo-type modes (2 also routes voices through the
// surround bit 0x10), 3 and 4 the two surround layouts; `customAnglesDeg` (8 speaker
// azimuths, optional) overrides the layout. Re-sends every voice's and LR1 instance's
// output mixer setup and the master pan. Returns the mode now in effect.
int32_t SynthSetSpeakerMode(int32_t mode, const uint32_t* customAnglesDeg);
extern int32_t g_speakerMode;  // NOTE: 0x011D8860

// ---- LR1 effect instances (snd_synth_interface.cpp) -----------------------------------------
// The synth's 8 LR1 slots share r13::g_voiceHandles; the port keeps each slot's module
// host beside it (the original used the host pointer itself as the handle).
extern mod::ModuleHost* g_lr1Hosts[8];
struct Lr1Settings {
    uint32_t mode;
    float values[12];
};
// Copies the 13 global settings words into the instance's parameter block.
void SetLr1Settings(uint32_t handle, const Lr1Settings* settings);
// Sets the LR1 effect's filter stage (type 9 requests become a band filter).
void SetLr1Filter(uint32_t handle, const FilterParams* params);
void SetLr1FilterApi(uint32_t handle, const FilterParams* params);  // public forwarder
// Sets one of the 4 taps: level and spread (both >= 0), azimuth and elevation in degrees
// (0..360; the azimuth is stored mirrored, 2pi - a), and the tap flags (bit 0 / bit 1).
void SetLr1Tap(uint32_t handle, float level, uint32_t tap, uint32_t, uint32_t, uint32_t azimuthDeg,
               uint32_t elevationDeg, uint32_t, uint32_t flags, float spread);
extern bool g_lr1GlobalFlag;
// Bus voices an LR1 instance can be attached to (NOTE: 0x00F8E920).
extern mod::ModuleHost* g_lr1BusHosts[16];
// Detaches an LR1 instance from the bus it feeds: stops both voices and drops their links.
void SynthLr1Detach(uint32_t handle);
void SynthLr1DetachApi(uint32_t handle);  // public forwarder
// snd_SynthLR1Destroy: detaches the LR1 instance and destroys its rack unit. Asynchronous
// destroys (needs the voice-handle release callback) free the handle once the mixer let go.
void SynthLr1Destroy(uint32_t handle, bool synchronous);
// snd_SynthLR1Create: creates an LR1 reverb rack unit in a free slot, inserts it last in its
// rack, takes its voice and loads the default settings and taps (four diagonal taps when
// `surround`). The instance handle, or 0 when no slot is free or the unit cannot be made.
uint32_t SynthLr1Create(bool surround);
uint32_t SynthLr1CreateApi(bool surround);  // public forwarder
extern uint32_t g_synthInitFlags;  // NOTE: 0x011D8868
void SynthLr1DestroyApi(uint32_t handle, bool synchronous);  // public forwarder
// LR1 rack units by slot (NOTE: the original keeps them in the voice-handle entry, +4).
extern BrbSource* g_lr1Units[8];
// Synth shutdown: stops the session, destroys every LR1 instance and rack unit, forgets the
// bus/master hosts and unregisters the synth's plugin packs.
void SynthShutdown();
// Plugin pack images the synth registered (mp3 sampler surround, aux/master, synth
// submix, mp3); null when not registered. NOTE: the original uses the embedded images.
extern const uint32_t* g_synthPluginPacks[4];
// Attaches an LR1 instance to bus voice `bus` (0..7, one instance per bus): the bus feeds
// the LR1 at full level and the LR1 feeds the master voice.
void SynthLr1Insert(uint32_t handle, uint32_t bus);
void SynthLr1InsertApi(uint32_t handle, uint32_t bus);  // public forwarder
// Routes an LR1 instance's output to output bus `output`, or to the master voice for -1.
void SynthLr1SetOutput(uint32_t handle, int32_t output);
extern int32_t g_outputBusCount;
void ApiSynthLr1SetOutput(uint32_t handle, int32_t output);  // snd_SynthLR1SetOutput (api.cpp)
// Public API forms (snd_SynthLR1*): validated forwarders, and a single-tap variant for tap 0.
void SynthLr1SetSettings(uint32_t handle, const Lr1Settings* settings);
void SynthLr1SetTap(uint32_t handle, float level, uint32_t tap, uint32_t a, uint32_t b, uint32_t azimuthDeg,
                    uint32_t elevationDeg, uint32_t c, uint32_t flags, float spread);
// snd_SynthLR1SetTap (api.cpp): checks level and spread lie in 0..1, azimuth < 360 and
// elevation <= 360, then sets tap 0.
void ApiSynthLr1SetTap(uint32_t handle, float level, uint32_t, uint32_t a, uint32_t azimuthDeg,
                       uint32_t elevationDeg, uint32_t c, uint32_t flags, float spread);
void SynthLr1SetFirstTap(uint32_t handle, float level, uint32_t, uint32_t a, uint32_t azimuthDeg,
                         uint32_t elevationDeg, uint32_t c, uint32_t flags, float spread);  // NOTE: 0x011D8864, mirrored into bit 4 of the tap flags

// ---- lock-free bitmap allocator ------------------------------------------------------------
// Header of a bitmap sized by small::BitmapAllocSize: total bits, word count, scan cursor,
// then the bit words.
struct AtomicBitmap {
    uint32_t bitCount_0;
    uint32_t wordCount_4;
    uint32_t cursor_8;
    std::atomic<uint32_t> words_C[1];  // wordCount_4 words follow
    // Claims a free bit, scanning once round from the word of the last claim; the bit index,
    // or 0xFFFFFFFF when every bit is taken.
    uint32_t Claim();
};

// ---- brb sources and output channels -----------------------------------------------------
// A rack unit (brb voice) of an output rack: linked in the rack's list, indexed by its
// 64-bit SID/name key (the top byte of the first word is the rack index), driven by ticks
// through a consumer callback.
struct BrbSource {
    using Consume = uint32_t (*)(uint32_t ticks, void* user);
    using Notify = void (*)(int32_t);
    small3::ListNode node_0;
    uint8_t pad_8[8];
    uint32_t keyHi_10, keyLo_14;
    const mod::ModuleLayout* layout_18;
    char name_1C[0x20];
    Consume consume_3C;
    Notify notify_40;
    void (*onRemoved_44)(void* arg);
    void* onRemovedArg_48;
    small2::Timeout4C timeout_4C;  // idle timeout (start, limit and current time)
    void* user_50;
    uint32_t field_54 = 0;
    uint32_t carry_60;   // ticks consumed past the last target
    uint32_t field_64;
    uint64_t field_68 = 0;
    uint32_t field_70 = 0;
    uint32_t tag_74 = 0;             // creator's value (InitRackUnit argument)
    uint32_t field_78 = 0;
    uint32_t extraBytes_7C = 0;      // per-voice extra area size
    std::atomic<uint32_t> state_80;  // bit 1: stop requested, bit 2: stopping
    uint32_t field_84 = 0;
    uint64_t field_88 = 0;
    PoolVoice* voices_90 = nullptr;  // the unit's voices (0x30-byte slots)
    uint8_t* voiceBytes_94 = nullptr;  // one byte per voice
    uint32_t count_98 = 0;           // BitSet over the voices (count, words, field_A0, bits)
    uint32_t words_9C = 0;
    uint32_t field_A0 = 0;
    uint32_t inUse_A4[8] = {};       // bitmap of voices in use
    // NOTE: in the original the unit's first 0x3C bytes are the mod::ModuleVoice its voice
    // slots point at (keyHi_10 = channel_10, layout_18, name_1C); the port keeps a copy.
    mod::ModuleVoice moduleVoice;
    // Port: the job-setup view of the unit (class, SID, prepared CPU job) for brb::Proc.
    brb::PluginInstance plugin{};
    // brb voice pool init: carves `memory` (ComputeVoicePoolSize bytes) into the voice
    // bitmap, per-voice bytes, params/states blocks, slot words, extra areas and the voice
    // slots, wires every slot to this unit and resets the unit: key = class SID + FNV-1
    // hash of `name`, idle timeout `timeout`. Returns 0.
    int32_t Init(void* memory, const mod::ModuleLayout* layout, uint32_t count, uint32_t slots,
                 uint32_t wordsPerSlot, uint32_t timeout, uint32_t tag, const char* name, uint32_t extraBytes);
    // Feeds ticks to the consumer until `target` is reached, keeping the overshoot, then
    // fires the optional notify callback.
    void Advance(uint32_t target);
};

// Output rack of the brb session (4 in the library globals, see brb::Rack): its sources in a list
// plus a key-sorted index, guarded by the busy bit (bit 1) of the word at +0x20.
struct BrbChannel {
    small3::NodeList list_0;
    uint8_t muted_1C = 0;
    std::atomic<uint32_t> lock_20{0};
    struct Entry {
        uint32_t keyHi, keyLo;
        BrbSource* source;
    } entries_30[32];
    // Inserts the source in key order (the list insert bumps the count): 1, or 0 when a
    // source with the same key is already present.
    int32_t InsertSorted(BrbSource* source);
    // Indexes the source and links it before (`after` != 1) or after `anchor`; with no
    // anchor it goes to the front (`after` == 1) or the back. 0 when the key is taken.
    int32_t Add(BrbSource* source, BrbSource* anchor, int32_t after);
    // Unindexes and unlinks the source, frees it through `allocator` and runs its removal
    // callback.
    void Remove(BrbSource* source, struct Allocator* allocator);
    // Port: held by the mixer while it runs the rack's units, so that none is added or
    // freed under it.
    void Lock();
    void Unlock();
    // Advances every source to `target` ticks.
    void AdvanceSources(uint32_t target);
};
// NOTE: in the original these share storage with small2::ChannelBlock (0x230 bytes each).
extern BrbChannel g_brbChannels[4];

// Ticks every unmuted rack while the session runs (flags bits 0 and 1) and has its output voice.
void TickRacks(uint32_t ticks);
// Unit housekeeping: units with a stop request whose idle timeout expired are removed,
// the others get their timeout clock set to `now`.
void ReapRackUnits(BrbChannel* rack, uint32_t now, struct Allocator* allocator);
// brb_InsertRackUnit: adds a unit to its rack next to `anchor` (same rack). 0 or -1.
int32_t InsertRackUnit(BrbSource* unit, BrbSource* anchor, int32_t after);
// brb_RemoveRackUnit: stops the unit's voices, unlinks other units' voices from it and takes
// it out of its rack; with `wait`, first gives the mixer up to the unit's timeout to let the
// voices finish. `onRemoved(arg)` runs once it is gone. 0, or -1 when the unit is not in
// its rack.
int32_t RemoveRackUnit(BrbSource* unit, bool wait, void (*onRemoved)(void*), void* arg);

// ---- per-channel parameter inheritance -------------------------------------------------------
// One channel's volume (flag 0x4), azimuth (0x8; bit 31 = leave unchanged) and elevation
// (0x10) taken from a parameter block and combined with the parent's values: volumes
// multiply (clamped to at most 1), angles add modulo 360.
struct ChannelParamSource {
    uint32_t flags_0;
    float volume_4[16];
    uint32_t azimuth_44[16];
    uint32_t elevation_84[16];
};
// Writes channel `channel` of `source` into a stream channel's sound instance (volume
// baseVolume_11C, azimuth userData_130, elevation elevation_140), relative to `parent`.
void ApplyChannelParams(hand::SoundInstance* target, const ChannelParamSource* source, int32_t channel,
                        const hand::SoundInstance* parent);

// ---- math -------------------------------------------------------------------------------------
float ACos(float x);
float PowF(float x, float y);
float SqrtF(float x);
float FModF(float x, float y);

}  // namespace snd::r16

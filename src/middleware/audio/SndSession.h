// The Boomrang (brb) session: the library's one global block (0x011D8D00 on the PS3) that
// ties together the SPU job workload (brbProc), the output driver, the plugin registry,
// the four output racks, the speaker layout, the profiler, the rate converter and the
// capture unit. brb_Initialize fills it, brb_Shutdown tears it down.
//
// Several parts are their own globals in the port (other code reaches them directly);
// the session refers to those instead of owning a second copy:
//   +0x0280 plugin registry   -> r16::g_pluginRegistry
//   +0x1580 output racks      -> r16::g_brbChannels
//   +0x1E80 speaker layout    -> spk::GlobalSpeakers()
//   +0x2A80 capture unit      -> capture::g_capture
//   +0x2B4C session flags     -> r13::g_brbReportFlags
#pragma once

#include <cstdint>

#include "middleware/audio/SndBrb.h"
#include "middleware/audio/SndCapture.h"
#include "middleware/audio/SndDriver.h"
#include "middleware/audio/SndLog.h"
#include "middleware/audio/SndProfile.h"
#include "middleware/audio/SndRound16.h"
#include "middleware/audio/SndSmall3.h"
#include "middleware/audio/SndSpeakers.h"

namespace snd::brb {

// Session flags (r13::g_brbReportFlags).
enum SessionFlags : uint32_t {
    kSessionInitialized = 0x01,
    kSessionRunning = 0x02,
    kSessionQuiet = 0x04,          // no banners / reports
    kSessionFlag8 = 0x08,          // NOTE: init flag bit 1; purpose unknown
    kSessionExternalOutput = 0x10, // the client renders the output itself (no driver threads)
};

constexpr uint32_t kSessionRackCount = 4;
constexpr uint32_t kSessionAllocTag = 0x0FFF0147;

// brb_Initialize parameters (0x80 bytes).
struct InitParams {
    driver::DriverSettings driver;        // +0x00
    uint32_t field_20, field_24, field_28, field_2C;
    r16::Allocator* allocator_30;
    const char* pluginPath_34;            // SPU plugin directory; null = the built-in default
    mod::LogListener logListener_38;      // null = the TTY report handler (r13::BrbReport)
    int32_t logLevel_3C;
    int32_t logLevel2_40;                 // NOTE: stored, not read by the ported code
    int32_t captureSeconds_44;            // 0 = no capture
    uint32_t captureRouting_48;
    float captureA_4C, captureB_50;
    uint32_t captureBlocks_54;
    uint32_t captureFramesPerBlock_58;
    uint32_t field_5C, field_60;
    uint32_t flags_64;                    // InitFlags
    ProcSettings proc_68;                 // +0x68
};
enum InitFlags : uint32_t {
    kInitQuiet = 0x001,
    kInitFlag2 = 0x002,                   // -> kSessionFlag8
    kInitNoDeadline = 0x004,              // NOTE: field_2B50 = -1 instead of 10 s
    kInitExternalOutput = 0x100,          // the client drives the output (no driver threads)
    // bits 3..8 also become capture flags 0x02..0x40
};

// DriverSettings::flags_1C bit: also create the "Output Secondary" unit (second ring).
constexpr uint32_t kDriverSecondaryOutput = 0x10;

struct Session {
    Proc proc;                               // +0x0000 brbProc
    // +0x0180 brbDriver. The port's driver object plus the values the session reads from
    // the original's driver block.
    driver::Driver driver;
    uint32_t sampleRate_194 = 0;
    uint32_t maxSpeakers_1B8 = 0;            // speakers the driver feeds
    uint32_t outputChannels_1BC = 0;         // sample words per frame of the driver output
    uint64_t maskA_1C0 = 0xFFFFFFFFull;      // NOTE: all-ones 32-bit masks
    uint64_t maskB_1C8 = 0xFFFFFFFFull;
    int32_t field_1E0 = -1, field_1E4 = -1;
    void* externalBuffer_1E8 = nullptr;      // output blocks when the client renders (flag 0x10)
    uint32_t field_1EC = 0, field_1F0 = 0, field_1F4 = 0;
    uint32_t blockFrames_1F8 = 0;            // frames per output block
    uint32_t field_1FC = 0;
    uint32_t blockCount_200 = 0;             // output blocks in the ring
    double blockPeriodUs_208 = 0.0;
    uint8_t flag_21C = 0;
    uint32_t running_1E40 = 0;               // racks set up
    prof::ProfileOwner profile_2980{};       // +0x2980
    small3::RateSetup rate_2A00{};           // +0x2A00
    r16::Allocator* allocator_2B30 = nullptr;
    // +0x2B34: the report listeners are mod::g_logListeners.
    r16::BrbSource* outputUnit_2B44 = nullptr;  // the "Output Primary" unit
    r16::BrbSource* secondaryUnit_2B48 = nullptr;  // the "Output Secondary" unit
    uint32_t field_2B50 = 0;                 // 10000000, or -1 with init flag bit 2
    // The built-in "core_plugins" pack (0x00EFC080, 0x5DB0 bytes on the PS3) the session
    // registers at init. NOTE: the port has no image of it; null unless supplied.
    const uint32_t* corePluginPack = nullptr;
    int32_t logLevel2_2B94 = 0;
    char pluginPath_2B98[0x100] = {};
    brb::Rack rackNames_[kSessionRackCount] = {};  // names of the four racks (brbRack header view)
    ProcVoiceConfig procVoices_{};            // the proc's view of the ring size (driver +0x80)
    prof::ModuleCounterList busCounters_[4]{};  // port: empty per-bus module counter lists

    r16::SampleRegistry& Registry() { return r16::g_pluginRegistry; }
    r16::BrbChannel& RackAt(uint32_t i) { return r16::g_brbChannels[i]; }
    spk::Speakers& Speakers() { return spk::GlobalSpeakers(); }
    capture::Capture& Capture() { return capture::g_capture; }
    uint32_t& Flags() { return r13::g_brbReportFlags; }

    // Static initializer of the library globals: every part back to its empty state.
    void Reset();
};
using BrbGlobals = Session;
extern Session g_brb;

// brb_Initialize: sets the session up from `params`: report handler and levels, the output
// driver (or the client's output buffer), speakers, rate converter, plugin registry, the
// four racks, the job processor, capture, the built-in plugins and the output rack units;
// then starts the driver. 0, or the failing step's negative error.
int32_t Initialize(InitParams* params);

// brb_StartSession: points the output voices at the output buffers, starts them and waits
// (up to field_2B50 microseconds) until the mixer has started the primary one; with an
// external output the first block is rendered here. 0, or -1 on time-out / no output voice.
int32_t StartSession();
// The driver's render callback (see ProcessBlock in SndSession.cpp).
void ProcessBlock(float* block, float* secondary, uint32_t channels, uint64_t streamTimeUs, void* user,
                  uint32_t driverFlags, uint64_t playTime);

// brb_Shutdown: stops the session (if it runs), stops the driver, removes every rack
// unit, drops the built-in plugin pack, shuts the capture unit, racks, job workload,
// profiler and plugin registry down, closes the output and clears the flags.
void Shutdown();

// brb_CreateRackUnit: creates a rack unit of the registered plugin class `*sid` with
// `polyphony` voices (rounded up to the class's voices per packet), sets its tick consumer
// / notify / user and prepares its job. `workAreaSize` overrides the class default.
// 0; -1 for an unknown SID or when the system polyphony would be exceeded, -6 out of memory.
int32_t CreateRackUnit(const uint32_t* sid, uint32_t polyphony, uint32_t tag, r16::BrbSource::Consume consume,
                       r16::BrbSource::Notify notify, void* user, r16::BrbSource** out, const char* name,
                       uint32_t workAreaSize);

}  // namespace snd::brb

namespace snd::synth {
// snd_SynthInit configuration (part of the snd_StartSoundSystem settings).
struct SynthConfig {
    uint32_t field_0;               // -> brb InitParams field_14
    wws::SpursHost* spurs_4;
    int8_t spu_8;                   // preferred SPU, -1 = any
    int8_t priority_9;
    uint8_t pad_A[2];
    uint32_t voicesPerType_C[5];    // synth voice contexts per data type (the last counts twice in jobs)
    uint32_t outputBuses_20;        // -> r16::g_outputBusCount
    int32_t captureSeconds_24;
    uint32_t field_28;
    const char* pluginPath_2C;
    uint32_t outputFlags_30;        // bit 31: init flag 4; low nibble: forced channel count
};
// snd_SynthInit: starts brb with the synth's settings, picks the speaker mode from the
// output's channel count, creates the context-pool mutex and the synth lock, sizes the free
// context pools and allocates the voice contexts. true on success.
bool SynthInit(uint32_t flags, const SynthConfig* config);

// The synth library's shutdown tail: frees the voice contexts and the free-context pools,
// destroys the synth mutex, shuts brb down and drops the synth lock.
void ShutdownSynthLibrary();
// snd_StartSoundSystem settings (SndSystemParams).
struct SoundSystemConfig {
    uint32_t flags_0;               // 2: mute brb reports, 4: carry on after errors, 8: trap on errors
    int32_t speakerMode_4;          // SndSetSpeakerMode mode; 6 = keep the synth's choice
    int32_t maxActiveLfos_8;
    float lfoRate_C;                // the rates below are in 240 Hz ticks per unit (<= 0: off)
    float duckerRate_10;
    float groupMixerRate_14;
    float stealAge_18;              // seconds a playing voice is protected from stealing
    ExternalAllocFunc alloc_1C;     // required
    ExternalFreeFunc free_20;       // required
    r13::VoiceHandleReleaseFn voiceRelease_24;
    SynthConfig synth_28;           // +0x28 (its voice counts are +0x34)
    uint32_t bankSlots_5C;          // loaded bank table capacity
    uint32_t voiceCount_60;         // voice allocator polyphony
    uint32_t gmxMaxActive_64;
    const void* gmxFile_68;         // (const void*)-1 = built-in blank snapshots
    const uint8_t* bfgData_6C;
    uint32_t bfgSize_70;
};
// snd_StartSoundSystem: takes the memory hooks and rates, resets pitch and tick state,
// allocates the bank table, starts the synth (SynthInit), the group mixer, the BFG presets,
// the voice allocator, block sounds and effect pools and the synth's rack units, then sets
// the speaker mode and full group volumes. 0, -1 when already running, -4 on failure.
int32_t StartSoundSystem(const SoundSystemConfig* config);
// snd_StopSoundSystem: unloads every bank, shuts the synth down, silences the groups,
// closes the group mixer and the voice table and frees the bank table. 0, or -2 when the
// sound system was not started.
int32_t StopSoundSystem();
}  // namespace snd::synth

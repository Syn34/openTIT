// Boomrang (brb) racks and plugin classes: the containers that hold a voice's DSP units.
#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>

#include "middleware/audio/SndRound13.h"
#include "middleware/audio/SndProfile.h"
#include "middleware/audio/WwsJob.h"

namespace snd::r16 { struct Allocator; struct SampleRegistry; }

namespace snd::brb {

struct Rack {
    uint32_t field_0;
    uint32_t field_4;
    uint32_t field_8;
    char name_C[16];  // at most 15 characters
};

// Clears the rack and names it. Names longer than 15 characters are reported and cut
// (NOTE: the original cuts the caller's string in place). Always returns 0.
int32_t InitRack(Rack* rack, char* name);

struct PluginClass {
    uint8_t pad_0[8];
    char name_8[0x20];
    uint32_t paramOffsets_28[32];  // [31] = end of the params block (same layout as mod::ModuleLayout)
    uint32_t stateOffsets_A8[32];  // [31] = end of the states block
    uint32_t paramIds_128[31];     // 0 = padding slot; top byte = slot index
    uint32_t stateIds_1A4[31];
    uint32_t sid_220;              // class id; the top byte is the class kind (0 = synth, >= 4 invalid)
    uint32_t field_224;
    uint32_t procA_228;            // SPU entry points (must be set)
    uint32_t procB_22C;
    uint32_t voicesPerJob_230;     // voices per packet: 1, 2 or 4
    uint32_t paramModuleCount_234;
    uint32_t stateModuleCount_238;
    uint8_t pad_23C[8];
    uint32_t busPortCount_244;     // 1..5
    struct BusPort {
        int32_t id;                // -1 = unused
        uint32_t format;           // input: top byte channel layout (< 5), bits 16..23 sample
                                   // format (< 0x16 or 0xFF), low 16 bits rate (<= 48000)
    } ports_248[5];
    uint32_t defaultWorkAreaSize_270;
    uint8_t pad_274[0xC];
    uint32_t version_280;          // kPluginVersion
};
static_assert(offsetof(PluginClass, version_280) == 0x280, "PluginClass layout");
constexpr uint32_t kPluginVersion = 0x10022;

// Registry of plugin classes (brbPluginRegBase): class pointers and their SIDs.
// Settings brbProc::Initialize reads.
struct ProcSettings {
    wws::SpursHost* spurs_0;
    uint32_t jobsPerFrame_4;    // expected jobs per voice and frame (15% headroom is added)
    int32_t spu_8;              // SPU the workload prefers (clamped to 5), -1 = any
    uint32_t priority_C;        // SPURS priority, clamped to 1..15
    uint32_t field_10;
    uint32_t flags_14;          // bit 1: print plugin memory maps, bit 2: only on failure
};
struct ProcVoiceConfig {
    uint8_t pad_0[0x80];
    uint32_t voiceCount_80;
};

// brbProc: the double-buffered SPURS job workload that runs the plugin racks.
struct Proc {
    wws::JobEntry* jobEntries_0;     // both job lists' entries
    int32_t spu_4;
    r16::Allocator* allocator_8;
    r16::SampleRegistry* registry_C; // plugin classes of the session
    uint32_t field_10;
    const ProcVoiceConfig* voices_14;
    uint32_t field_18;
    uint32_t field_1C;
    prof::ProfileOwner* profile_20;  // profiling state (also DMA'd to the SPUs as 128 bytes)
    wws::AuditManager* audits_24;    // null = the profiler's
    void (*frameDone_28)(uint32_t list);  // without profiling: told which list finished
    // One-shot callback run at the end of a frame once `oneShotDelay_34` frames have passed.
    void (*oneShot_2C)(void* arg);
    void* oneShotArg_30;
    uint32_t oneShotDelay_34;
    prof::ModuleCounterList* buses_38;  // 4 buses
    uint8_t* procContext_3C;         // 256 bytes per voice: two 128-byte halves
    uint8_t* procContextA_40;
    uint8_t* procContextB_44;
    struct DmaEntry {
        uint32_t bytes;
        uint32_t address;            // NOTE: PS3 effective address
    }* dmaList_48;                   // code, globals, ... user data
    uint32_t jobCapacity_4C;
    uint32_t field_50;
    uint32_t frame_54;
    uint32_t field_58, field_5C;
    uint32_t currentList_60;
    uint32_t pad_64;
    uint32_t frameArg_68;
    uint32_t debugFlags_6C;          // bit 1: print memory maps, bit 2: only on failure
    uint8_t pad_70[0x10];
    alignas(128) wws::JobSharedBlock shared_80;
    wws::JobManager manager_100;
    wws::JobList lists_124[2];
    void* rackUnits_14C;             // 8 bytes per job slot when profiling
    uint32_t jobsPerVoice_150;
    uint32_t field_154;
    uint8_t* userData_158;           // 1 kB

    // brbProc::Initialize. 0, or -6 when an allocation fails.
    int32_t Initialize(ProcSettings& settings, r16::Allocator* allocator, prof::ModuleCounterList* buses,
                       r16::SampleRegistry* registry, uint32_t codeAddress, const ProcVoiceConfig* voices,
                       uint32_t globalsAddress, prof::ProfileOwner* profile);
    void Shutdown();
    // Starts a frame on whichever job list is free, flips every module's state ring.
    void BeginFrame(uint32_t arg);
    // Finishes the frame: waits for the previous job list, runs the frame callbacks, hands
    // the current list to the job manager and (profiling) books the frame's `elapsed` time.
    void EndFrame(uint32_t elapsed);
    // brbProc::PrepareRackUnit. The original packed an SPU job descriptor (DMA list of the
    // plugin's code module, its param/state blocks and scratch) into `buffer`, replicated
    // for every voice packet. The port runs plugins on the CPU: the buffer holds a RackJob
    // that RunRackUnit hands to the class's native proc. 0, or -1 when the class SID is not
    // registered in the session (or the buffer cannot hold the job).
    int32_t PrepareRackUnit(struct PluginInstance* unit, void* buffer, uint32_t bytes);
};

// A plugin instance in a rack (built by brbPluginInstance setup, 0x70ECC8 - not ported):
// only the fields the job setup reads are modelled.
struct RackJob;
struct PluginInstance {
    uint8_t pad_0[0x10];
    uint32_t sid_10;               // class SID
    uint32_t nameHash_14;          // FNV-1 of the instance name
    const PluginClass* class_18;
    uint8_t pad_1C[0x68];
    RackJob* job_84;               // prepared job, null until PrepareRackUnit
};

// CPU replacement for the SPU job descriptor: everything a plugin proc needs for one frame.
struct RackJob {
    PluginInstance* unit;
    const PluginClass* cls;
    const uint32_t* packImage;     // the plugin pack the class was registered from
    uint32_t packBytes;
    uint32_t classOffset;
    uint32_t voicesPerJob;         // voices processed per call (PluginClass::voicesPerJob_230)
    uint32_t packets;              // proc calls per frame
    uint8_t* scratch;              // the rest of the job buffer, for the proc's own use
    uint32_t scratchBytes;
    // Port: the bus buffers the SPU job DMA'd in and out. Slot 0 is the input bus (unused by
    // synths), slots 1..4 the output buses, in PluginClass::ports_248 order. Interleaved
    // float samples; a null buffer is an unconnected port. Filled by the rack before
    // RunRackUnit.
    struct Bus {
        float* samples = nullptr;
        uint32_t channels = 0;
        uint32_t frames = 0;
    } buses[5];
};
// Native implementation of a plugin class's DSP proc (stands in for the SPU entry points
// procA/procB). `frame` is the brbProc frame counter.
using NativeRackProc = void (*)(RackJob& job, uint32_t packet, uint32_t frame);
// Binds a native proc to a class SID (replaces an earlier binding). False when the table is full.
bool RegisterNativeRackProc(uint32_t sid, NativeRackProc proc);
// Runs the unit's prepared job on the calling thread, once per voice packet. False when the
// unit has no job or its class has no native proc (the unit then produces nothing).
bool RunRackUnit(PluginInstance* unit, uint32_t frame);
using ProcConfig = Proc;

struct PluginRegistry {
    int32_t count_0;
    const ProcConfig* proc_4;
    const PluginClass* classes_8[128];
    uint32_t sids_208[128];
    uint32_t field_408;

    void Clear();
    // Clears the registry and binds it to the processing settings. Always 0.
    int32_t Init(const ProcConfig* proc, uint32_t field408);
    void Release(int slot);
    int Find(uint32_t sid) const;  // slot of the SID, -1 when absent
};
// brbPluginRegBase::RegisterPluginClass: stores the class in a free slot (or finds an
// identical registration) and reports the slot in *outSlot. 0, or -1 when the registry is
// full or the SID is taken by a different class.
int32_t RegisterPluginClass(PluginRegistry* reg, const PluginClass* cls, int32_t* outSlot);

constexpr uint32_t kMaxWorkAreaSize = 0xA00000;

// brbProcBase::CheckPluginClass: validates a plugin class descriptor (version, SID, entry
// points, buss ports and input format, voices per packet, the params/states module tables).
// Logs the first problem and returns -1; 0 when the class is usable.
int32_t CheckPluginClass(const PluginClass* cls);
// brbProc::CheckPluginClassProcFootprint: whether the class's code (from its plugin pack
// image), double-buffered params and states and the procedure's fixed blocks fit in the
// 232 kB SPU local-store budget with at least 2 kB of scratch. 0, or -6 (with the memory map
// printed). The map is also printed when proc asks for it.
int32_t CheckPluginClassProcFootprint(const ProcConfig* proc, const PluginClass* cls,
                                      const uint32_t* packImage, uint32_t packBytes);

// Work area size for a rack unit of this class: the requested override (rounded up to
// 128 bytes) when it lies between the class default and kMaxWorkAreaSize, otherwise the
// rounded class default (a bad override is logged).
uint32_t ResolveWorkAreaSize(const PluginClass* plugin, const char* rackUnitName, uint32_t requested);


// Boomrang library globals (one block at 0x011D8D00, built by its TU static initializer).
// Only the parts the initializer touches are named; the rest keep their offsets.
struct UnitSlot {               // 0x2C bytes, 32 of them at +0x68C
    uint32_t field_0, field_4, field_8;
    uint8_t inUse_C;
    uint8_t pad_D[0x2C - 0xD];
};
struct RackSlot {               // 0x230 bytes, 4 of them at +0x1580
    uint32_t field_0, field_4, field_8;
    uint8_t pad_C[0x1C - 0xC];
    uint8_t active_1C;
    uint8_t pad_1D[3];
    uint32_t refCount_20;       // starts at 1
    uint32_t field_24, field_28, field_2C;
    uint8_t pad_30[0x230 - 0x30];
};
struct BrbGlobals {
    r13::DecodeState decode;                   // +0x000
    uint64_t maskA_1C0 = 0xFFFFFFFFull;        // NOTE: all-ones 32-bit masks
    uint64_t maskB_1C8 = 0xFFFFFFFFull;
    int32_t field_1E0 = -1, field_1E4 = -1;
    uint32_t field_1E8 = 0, field_1EC = 0, field_1F0 = 0, field_1F4 = 0;
    uint8_t flag_21C = 0;
    uint32_t field_280 = 0, field_284 = 0;
    UnitSlot units_68C[32] = {};
    uint32_t field_1510 = 0, field_1514 = 0;
    RackSlot racks_1580[4] = {};
    uint32_t field_1E40 = 0;
    uint32_t field_2980 = 0, field_2984 = 0, field_2988 = 0;
    uint32_t field_2A88 = 0, field_2ADC = 0;
    std::atomic<uint32_t> signals_2AE8[8] = {};  // 8-byte records; the original stores word +4 with a barrier
    r16::Allocator* allocator_2B30 = nullptr;  // allocator rack units are freed through
    uint32_t field_2B34 = 0, field_2B38 = 0, field_2B3C = 0;
    uint32_t field_2B40 = 0, field_2B44 = 0, field_2B48 = 0;
    // +0x2B4C is r13::g_brbReportFlags, kept as its own global.
    void Reset();
};
extern BrbGlobals g_brb;

}  // namespace snd::brb

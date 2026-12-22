// The Boomrang session block and its life cycle (see SndSession.h).
#include "middleware/audio/SndSession.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <new>
#include <vector>

#include "middleware/audio/SndApi.h"
#include "middleware/audio/SndGlobals.h"
#include "middleware/audio/SndHandles.h"
#include "middleware/audio/SndDucker.h"
#include "middleware/audio/SndLfo.h"
#include "middleware/audio/SndGrains.h"
#include "middleware/audio/SndBank.h"
#include "middleware/audio/SndLog.h"
#include "middleware/audio/SndModules.h"
#include "middleware/audio/SndMixer.h"
#include "middleware/audio/SndNativePlugins.h"
#include "middleware/audio/SndRound13.h"
#include "middleware/audio/SndSmall2.h"
#include "middleware/audio/SndThreads.h"
#include "middleware/audio/SndValloc.h"
#include "middleware/audio/SndVoices.h"

namespace snd::brb {

Session g_brb;
namespace {
const bool g_brbInit = (g_brb.Reset(), true);

void Banner(const char* line) {
    mod::BrbLog(3, "----------------------------------------");
    mod::BrbLog(3, line);
    mod::BrbLog(3, "----------------------------------------\n");
}
}  // namespace

// @func 0x0070D74C Session::Reset
void Session::Reset() {
    proc.Reset();
    maskA_1C0 = maskB_1C8 = 0xFFFFFFFFull;
    field_1E0 = field_1E4 = -1;
    externalBuffer_1E8 = nullptr;
    field_1EC = field_1F0 = field_1F4 = 0;
    flag_21C = 0;

    r16::SampleRegistry& registry = Registry();
    registry.classes_0.count_0 = 0;
    registry.classes_0.proc_4 = nullptr;
    for (r16::PluginPackSlot& pack : registry.packs_40C) {
        pack.image_0 = nullptr;
        pack.bytes_4 = 0;
        pack.refs_8 = 0;
        pack.name_C[0] = '\0';
    }
    registry.allocator_1290 = nullptr;

    for (uint32_t i = 0; i < kSessionRackCount; ++i) {
        r16::BrbChannel& rack = RackAt(i);
        rack.list_0 = small3::NodeList{nullptr, nullptr, 0};
        rack.muted_1C = 0;
        rack.lock_20.store(1, std::memory_order_relaxed);  // NOTE: the original starts the word at 1
    }
    running_1E40 = 0;
    profile_2980.eventBase_0 = profile_2980.timeBase_4 = profile_2980.ticksPerSecond_8 = 0;

    capture::Capture& cap = Capture();
    cap.buffer_8 = nullptr;
    cap.host_5C = nullptr;
    for (r16::AioOwner& file : cap.files_68) file.pending_4.store(0, std::memory_order_release);

    allocator_2B30 = nullptr;
    outputUnit_2B44 = nullptr;
    Flags() = 0;
    secondaryUnit_2B48 = nullptr;
    for (mod::LogListener& l : mod::g_logListeners) l = nullptr;
}

namespace {
constexpr const char* kDefaultPluginPath = "/app_home/audio_sys/boomrang/bin/ps3spu/gnu";
constexpr uint32_t kPrimaryOutputSid = kSidOutputPrimary;
constexpr uint32_t kSecondaryOutputSid = kSidOutputSecondary;
constexpr uint8_t kOutputVoicePriority = 100;

uint32_t g_frameBlocks = 0;  // NOTE: 0x00F8EC4C, blocks rendered in the current frame

// Rack units whose stop request timed out are left alone by the frame.
bool IsExpiring(const r16::BrbSource& unit) {
    return (unit.state_80.load(std::memory_order_acquire) & 2) &&
           unit.timeout_4C.now_5C > static_cast<uint32_t>(unit.timeout_4C.start_4C);
}

// Creates one of the internal output units, adds it to the mastering rack and takes its
// voice into the session's output voice slot. 0 or negative.
int32_t CreateOutputUnit(Session& s, uint32_t sid, const char* name, r16::BrbSource** unit, int voiceSlot,
                         const char* createError, const char* voiceError) {
    if (CreateRackUnit(&sid, 1, 0, nullptr, nullptr, nullptr, unit, name, 0) < 0) {
        mod::BrbLog(1, createError);
        return -1;
    }
    r16::BrbChannel& rack = s.RackAt((*unit)->keyHi_10 >> 24);
    if (rack.list_0.count == 32) {
        mod::BrbLog(1, "brb_InsertRackUnit(): Maximum number of rack units (%d) exceeded!", 32);
        return -1;
    }
    if (rack.Add(*unit, nullptr, 0) == 0) {
        mod::BrbLog(1, "brb_InsertRackUnit(): %s ('%s') This SID/name combination has already been used! Rack units "
                       "of the same type (SID) within the same rack MUST have unique names.",
                    (*unit)->layout_18->name_8, (*unit)->moduleVoice.name_1C);
        return -1;
    }
    r16::PoolVoice* voice = nullptr;
    if (valloc::AllocRackVoice(*unit, kOutputVoicePriority, &voice, false) < 0) {
        mod::BrbLog(0, voiceError);
        return -1;
    }
    r16::g_sessionVoices[voiceSlot] = reinterpret_cast<valloc::HwVoice*>(voice);  // a pool voice is a hw voice
    return 0;
}
}  // namespace

// Runs one rack unit for the current block.
// NOTE: the original fills an SPU job per packet of sounding voices here (buffer-set load
// commands for the unit's voice state, DMA list of the voice blocks, the unit's module
// state) and appends it to the frame's job list; the port's mixer renders the unit's voices
// on the driver thread, so no job is left to describe.
// @func 0x00714CC0 RunRackUnitJob
void RunRackUnitJob(r16::BrbSource* unit, const mix::Block& block) { mix::RenderUnit(*unit, block); }

// The driver's render callback: one output block of the session's frame. The first block
// of a driver wake-up begins a processor frame, the last one ends it.
// @func 0x0070C334 brbCore::ProcessBlock
void ProcessBlock(float* block, float* secondary, uint32_t channels, uint64_t streamTimeUs, void* user,
                  uint32_t driverFlags, uint64_t playTime) {
    (void)secondary;
    (void)streamTimeUs;
    (void)playTime;
    Session& s = *static_cast<Session*>(user);
    std::fill(block, block + size_t(s.blockFrames_1F8) * channels, 0.0f);
    const uint32_t flags = s.Flags();
    if (!(flags & kSessionInitialized) || !r16::g_sessionVoices[0] || !(flags & kSessionRunning)) return;
    if (driverFlags & driver::kFirstBlock) {
        g_frameBlocks = 0;
        s.proc.BeginFrame(driverFlags);
    }
    // NOTE: the original queues the block's commands for the SPU kernel here.
    r16::g_sessionProcessing = true;
    const mix::Block mixBlock{s.blockFrames_1F8, block, channels};

    for (uint32_t i = 0; i < kSessionRackCount; ++i) {
        r16::BrbChannel& rack = s.RackAt(i);
        r16::ReapRackUnits(&rack, s.proc.clock_5C, s.allocator_2B30);
        rack.Lock();
        auto unitOf = [](small3::ListNode* n) { return reinterpret_cast<r16::BrbSource*>(n); };  // node_0 is first
        if (!(flags & kSessionFlag8)) {
            for (small3::ListNode* n = rack.list_0.head; n; n = n->next) {
                r16::BrbSource* unit = unitOf(n);
                if (IsExpiring(*unit)) continue;
                for (uint32_t v = 0; v < unit->count_98; ++v) {
                    const uint32_t faults = unit->voices_90[v].faults_14->flags_0.load(std::memory_order_acquire);
                    if (faults & 0x1E0) r16::ReportVoiceFaults(unit, &unit->voices_90[v]);
                }
            }
        }
        // Units run in rack order. NOTE: filter-graph racks (byte +0x1C) are run in list
        // order instead of their built processing order.
        for (small3::ListNode* n = rack.list_0.head; n; n = n->next) {
            r16::BrbSource* unit = unitOf(n);
            if (!IsExpiring(*unit)) RunRackUnitJob(unit, mixBlock);
        }
        rack.Unlock();
    }

    // End of the block: the processing context restarts and the session clock ticks.
    s.proc.frameArg_68 = 0;
    r16::g_sessionProcessing = false;
    ++s.proc.field_58;
    ++s.proc.clock_5C;
    s.Capture().Process();
    ++g_frameBlocks;
    if (driverFlags & driver::kLastBlock) s.proc.EndFrame(g_frameBlocks);
}

// @func 0x0070B730 brb_Initialize
int32_t Initialize(InitParams* p) {
    Session& s = g_brb;
    uint32_t& flags = s.Flags();
    if (p->flags_64 & kInitQuiet) flags |= kSessionQuiet;
    if (p->flags_64 & kInitFlag2) flags |= kSessionFlag8;
    if (p->flags_64 & kInitExternalOutput) flags |= kSessionExternalOutput;
    s.field_2B50 = (p->flags_64 & kInitNoDeadline) ? 0xFFFFFFFFu : 10000000u;

    // Report handler and levels.
    mod::g_logLevel = p->logLevel_3C;
    s.logLevel2_2B94 = p->logLevel2_40;
    const mod::LogListener listener = p->logListener_38 ? p->logListener_38 : &r13::BrbReport;
    for (mod::LogListener& slot : mod::g_logListeners) {
        if (!slot) {
            slot = listener;
            break;
        }
    }
    mod::BrbLog(3, p->logListener_38 ? "brb_Initialize(): custom report handler installed...\n"
                                     : "brb_Initialize(): No report handler provided, installing default (TTY) "
                                       "report handler...\n");
    if (!(flags & kSessionQuiet)) {
        mod::BrbLog(3, "================================================================");
        mod::BrbLog(3, " BoomRangBuss (c)2007-2008 Sony Computer Entertainment America");
        mod::BrbLog(3, " Version: %d.%d.%d", 1, 0, 0x22);
        mod::BrbLog(3, " Built %s at %s", "Mar 28 2012", "11:39:27");
        mod::BrbLog(3, "================================================================\n");
    }

    // Output: the driver, or a buffer the client renders out of itself.
    int32_t rc = 0;
    if (!(flags & kSessionExternalOutput)) {
        rc = s.driver.Initialize(p->driver);
        if (rc < 0) {
            mod::BrbLog(1, "brb_Initialize(): DRIVER  ERROR!");
            return rc;
        }
        s.maxSpeakers_1B8 = p->driver.channels_0;
        s.outputChannels_1BC = 8;
        s.sampleRate_194 = p->driver.sampleRate_10;
        s.blockFrames_1F8 = s.driver.blockSamples;
        s.field_1FC = s.driver.leadBlocks;
        s.blockCount_200 = s.driver.ringBlocks;
        s.blockPeriodUs_208 = s.driver.blockPeriodUs;
    } else {
        const driver::DriverSettings& d = p->driver;
        s.externalBuffer_1E8 =
            p->allocator_30->Alloc(d.blockFrames_C * d.channels_0 * 4 * d.latencyBlocks_8, kSessionAllocTag, 0, 0);
        if (!s.externalBuffer_1E8) {
            mod::BrbLog(1, "brbDriver::Initialize(): OUT OF MEM for ring buffer!");
            mod::BrbLog(1, "brb_Initialize(): DRIVER  ERROR!");
            return -5;
        }
        s.maxSpeakers_1B8 = s.outputChannels_1BC = d.channels_0;
        s.sampleRate_194 = d.sampleRate_10;
        s.blockFrames_1F8 = d.blockFrames_C;
        s.blockCount_200 = d.latencyBlocks_8;
        s.field_1FC = d.latencyBlocks_8 < 1 ? 1 : d.latencyBlocks_8 - 1;
        s.blockPeriodUs_208 = static_cast<double>(static_cast<float>(d.blockFrames_C) * 1e6f /
                                                  static_cast<float>(d.sampleRate_10));
    }
    s.procVoices_.voiceCount_80 = s.blockCount_200;

    rc = spk::InitSpeakers(&s.Speakers(), s.maxSpeakers_1B8, 0);
    if (rc < 0) {
        mod::BrbLog(1, "brb_Initialize(): SPEAKER INITIALIZATION ERROR!");
        return rc;
    }
    rc = s.rate_2A00.Init(s.blockFrames_1F8, s.sampleRate_194);
    if (rc < 0) {
        mod::BrbLog(1, "brb_Initialize(): BUSS MANAGER ERROR!");
        return rc;
    }
    if (p->pluginPath_34) {
        std::snprintf(s.pluginPath_2B98, sizeof s.pluginPath_2B98, "%s", p->pluginPath_34);
        if (std::strlen(p->pluginPath_34) >= sizeof s.pluginPath_2B98) {
            mod::BrbLog(0, "path %s is too long!\n", s.pluginPath_2B98);
            mod::BrbLog(1, "brb_Initialize(): PLUGIN PATH INITIALIZATION ERROR!");
            return -1;
        }
    } else {
        std::snprintf(s.pluginPath_2B98, sizeof s.pluginPath_2B98, "%s/release", kDefaultPluginPath);
    }
    // NOTE: the registry's third argument is the plugin path's PS3 address.
    rc = s.Registry().Init(p->allocator_30, &s.proc, 0);
    if (rc < 0) {
        mod::BrbLog(1, "brb_Initialize(): PLUGIN REGISTRY INITIALIZATION ERROR!");
        return rc;
    }
    // NOTE: the audit profiler (StartProfiling) needs the SPU audit buffers; not started.

    static const char* const kRackNames[kSessionRackCount] = {"SYNTHESIS Rack", "SUBMIXING Rack", "AUXILIARY Rack",
                                                              "MASTERING Rack"};
    for (uint32_t i = 0; i < kSessionRackCount; ++i) {
        char name[16];
        std::snprintf(name, sizeof name, "%s", kRackNames[i]);
        InitRack(&s.rackNames_[i], name);
    }
    s.running_1E40 = 1;
    // NOTE: the code / globals arguments are SPU DMA addresses (speaker block, rate setup).
    rc = s.proc.Initialize(p->proc_68, p->allocator_30, s.busCounters_, &s.Registry(), 0, &s.procVoices_, 0,
                           &s.profile_2980);
    if (rc < 0) {
        mod::BrbLog(1, "brb_Initialize(): PROCESSOR INITIALIZATION ERROR!");
        return rc;
    }
    s.allocator_2B30 = p->allocator_30;
    flags |= kSessionInitialized;

    // Capture flags: init bits 3..8 shifted down, bit 0 when a capture length is given.
    const uint32_t captureFlags = ((p->flags_64 >> 2) & 0x7E) | (p->captureSeconds_44 != 0 ? 1u : 0u);
    rc = s.Capture().Initialize(&r16::g_outputRouting, p->captureRouting_48, p->captureBlocks_54,
                                p->captureFramesPerBlock_58, s.blockFrames_1F8, captureFlags, p->captureA_4C,
                                p->captureB_50, p->captureSeconds_44, p->allocator_30);
    if (rc < 0) {
        mod::BrbLog(1, "brb_Initialize(): CAPTURE INITIALIZATION ERROR!");
        return rc;
    }

    // The plugin classes. NOTE: the console registers the output classes here (the library's
    // "core_plugins" pack) and the synth's four packs in SynthCreateRackUnits; the port has
    // all of them in one table.
    rc = RegisterNativePlugins(&s.Registry());
    if (rc < 0) {
        mod::BrbLog(1, "brb_Initialize(): Failed to register internal output plugin!");
        return rc;
    }

    // brbCore::InitOutput: the internal output units and their voices.
    rc = CreateOutputUnit(s, kPrimaryOutputSid, "Output Primary", &s.outputUnit_2B44, 0,
                          "brbCore::InitOutput(): Failed to create rack unit for internal primary output plugin!",
                          "brbCore::InitOutput(): PRIMARY OUTPUT VOICE ALLOC FAILED!");
    if (rc >= 0 && (p->driver.flags_1C & kDriverSecondaryOutput))
        rc = CreateOutputUnit(
            s, kSecondaryOutputSid, "Output Secondary", &s.secondaryUnit_2B48, 1,
            "brbCore::InitOutput(): Failed to create rack unit for internal secondary output plugin!",
            "brbCore::InitOutput(): SECONDARY OUTPUT VOICE ALLOC FAILED!");
    if (rc < 0) {
        mod::BrbLog(1, "brb_Initialize(): Failed to initialize the output!");
        return rc;
    }
    s.proc.field_1C = 0;  // NOTE: the original stores the primary output voice's PS3 address

    if (flags & kSessionExternalOutput) {
        // NOTE: the original configures the client's command stream here (StreamDesc).
        rc = 0;
    } else {
        // The client thread ticks the racks (and through their consumers the synth) once per block.
        rc = s.driver.Start(&ProcessBlock, &s, [](uint32_t frames, void*) { r16::TickRacks(frames); }, &s);
        if (rc < 0) {
            mod::BrbLog(1, "brb_Initialize(): Failed to kick start the driver!");
            return rc;
        }
    }
    if (!(flags & kSessionQuiet)) Banner("\t\tbrb_Initialize(): OK");
    return rc;
}

namespace {
// Output voice parameters: which output, its buffer and size, and the channel count.
struct OutputVoiceParams {
    uint32_t secondary;
    uint32_t field_4;
    uint32_t buffer;     // NOTE: PS3 address of the output buffer
    uint32_t bytes;
    uint32_t channels;
};
bool StartOutputVoice(valloc::HwVoice* voice, const OutputVoiceParams& values) {
    auto* host = reinterpret_cast<mod::ModuleHost*>(voice);  // a hw voice is a module host
    void* data = nullptr;
    r16::ReserveAllModuleParams(host, &data);
    if (!data) return false;
    *static_cast<OutputVoiceParams*>(data) = values;
    r16::CommitModuleParams(host, false, 0);
    valloc::HwVoiceRequestStart(voice);
    return true;
}
}  // namespace

// @func 0x0070C940 brb_StartSession
int32_t StartSession() {
    Session& s = g_brb;
    uint32_t& flags = s.Flags();
    if (flags & kSessionRunning) {
        mod::BrbLog(2, "brb_StartSession(): SESSION ALREADY STARTED!");
        return 0;
    }
    flags |= kSessionRunning;
    valloc::HwVoice* primary = r16::g_sessionVoices[0];
    if (!primary) return -1;
    const uint32_t blockBytes = s.blockFrames_1F8 * s.blockCount_200;
    if (!StartOutputVoice(primary, {0, 0, 0, blockBytes * s.outputChannels_1BC * 4, s.maxSpeakers_1B8})) return -1;
    if (valloc::HwVoice* secondary = r16::g_sessionVoices[1])
        if (!StartOutputVoice(secondary, {1, 0, 0, blockBytes * 8, 2})) return -1;

    if (flags & kSessionExternalOutput) {
        // Render the first block so the output voice gets going.
        std::vector<float> block(size_t(s.blockFrames_1F8) * s.outputChannels_1BC);
        ProcessBlock(block.data(), nullptr, s.outputChannels_1BC, 0, &s, driver::kFirstBlock | driver::kLastBlock, 0);
        for (uint32_t i = 0; i < kSessionRackCount; ++i)
            if (!s.RackAt(i).muted_1C) s.RackAt(i).AdvanceSources(s.blockFrames_1F8);
    }
    for (uint32_t waitedUs = 0; !valloc::HwVoiceStarted(primary); waitedUs += 10000) {
        if (waitedUs > s.field_2B50) {
            mod::BrbLog(0, "brb_StartSession(): s_pPrimaryOutput %d sec wait TIME-OUT!\n", s.field_2B50 / 1000000);
            return -1;
        }
        small2::SleepMicroseconds(10000);
    }
    if (!(flags & kSessionQuiet)) Banner("\t\tbrb_StartSession(): OK");
    return 0;
}

// @func 0x0070D01C brb_Shutdown
void Shutdown() {
    Session& s = g_brb;
    uint32_t& flags = s.Flags();
    if (flags & kSessionInitialized) {
        r16::StopSession();
        const bool external = (flags & kSessionExternalOutput) != 0;
        if (!external) s.driver.Stop();
        s.proc.field_1C = 0;  // the session's output voice

        for (uint32_t i = 0; i < kSessionRackCount; ++i) {
            r16::BrbChannel& rack = s.RackAt(i);
            small3::ListNode* node = rack.list_0.head;
            while (node) {
                small3::ListNode* next = node->next;
                rack.Remove(reinterpret_cast<r16::BrbSource*>(node), s.allocator_2B30);  // node_0 is first
                node = next;
            }
        }
        s.Capture().Shutdown();
        for (uint32_t i = 0; i < kSessionRackCount; ++i) s.RackAt(i).list_0 = small3::NodeList{nullptr, nullptr, 0};
        s.running_1E40 = 0;
        s.proc.Shutdown();
        prof::StopProfiling(&s.profile_2980, s.allocator_2B30);
        s.rate_2A00 = small3::RateSetup{};
        r16::ShutdownSampleRegistry(&s.Registry());
        s.Speakers() = spk::Speakers{};

        if (!external) {
            s.driver.Shutdown();
        } else if (s.externalBuffer_1E8) {
            s.allocator_2B30->Free(s.externalBuffer_1E8, kSessionAllocTag, 0, 0);
            s.externalBuffer_1E8 = nullptr;
        }
    }
    if (!(flags & kSessionQuiet)) Banner("\t\tbrb_Shutdown(): OK");
    for (mod::LogListener& l : mod::g_logListeners) l = nullptr;
    flags = 0;
}

// @func 0x0070B378 brb_CreateRackUnit
int32_t CreateRackUnit(const uint32_t* sid, uint32_t polyphony, uint32_t tag, r16::BrbSource::Consume consume,
                       r16::BrbSource::Notify notify, void* user, r16::BrbSource** out, const char* name,
                       uint32_t workAreaSize) {
    Session& s = g_brb;
    PluginRegistry& classes = s.Registry().classes_0;
    const PluginClass* cls = nullptr;
    const int slot = classes.Find(*sid);
    if (slot == -1)
        mod::BrbLog(1, "brbPluginRegBase::GetPluginClassFromSID(): SID 0x%X was not registered in session.", *sid);
    else
        cls = classes.classes_8[slot];
    if (!cls) {
        mod::BrbLog(1, "brb_CreateRackUnit(): SID 0x%X was not registered in session!", *sid);
        return -1;
    }

    // Voices run in packets: round the polyphony up to whole packets.
    const uint32_t perPacket = cls->voicesPerJob_230;
    if (polyphony < perPacket)
        mod::BrbLog(2,
                    "brb_CreateRackUnit(): Requested polyphony (%d) for rack unit '%s' (%s) is less than is possible "
                    "(%d).\nYou may be wasting CPU!",
                    polyphony, name, cls->name_8, perPacket);
    else
        polyphony = (polyphony + perPacket - 1) & ~(perPacket - 1);

    // Synth classes have no output bus; the others get as many sample words per frame as
    // their first port's channel map has channels (0xFF = the driver's output).
    uint32_t channels = 0;
    if ((cls->sid_220 >> 24) != 0) {
        const uint32_t map = (cls->ports_248[0].format >> 16) & 0xFF;
        channels = map == 0xFF ? s.outputChannels_1BC : s.Speakers().channelMaps_820[map].channelCount_0;
    }

    const uint32_t voices = s.proc.rackVoices_154 + polyphony;
    if (voices > s.proc.jobsPerVoice_150) {
        mod::BrbLog(1,
                    "brb_CreateRackUnit(): Requested polyphony (%d) for rack unit '%s' (%s) exceeds the maximum system "
                    "polyphony of %d!",
                    polyphony, name, cls->name_8, s.proc.jobsPerVoice_150);
        return -1;
    }
    s.proc.rackVoices_154 = voices;

    // NOTE: the class descriptor is read through the module and decode views of the same block.
    const auto* layout = reinterpret_cast<const mod::ModuleLayout*>(cls);
    const uint32_t workArea = ResolveWorkAreaSize(cls, name, workAreaSize);
    const uint32_t poolBytes =
        r16::ComputeVoicePoolSize(layout, polyphony, s.blockFrames_1F8, channels, s.blockCount_200, workArea);
    const uint32_t jobBytes = r13::DecodeBufferBytes(reinterpret_cast<const r13::DecodeLayout*>(cls), polyphony,
                                                     s.blockCount_200, (tag & 2) != 0);
    // Port: the unit object is bigger than the original's 0xA8-byte header, so it gets its own
    // room in front of the pool (BrbSource::Init lays the pool out from `pool`).
    const uint32_t headerBytes = (sizeof(r16::BrbSource) + 0x7F) & ~0x7Fu;
    void* memory = s.allocator_2B30->Alloc(headerBytes + poolBytes + jobBytes, kSessionAllocTag, 0, 0);
    if (!memory) {
        s.proc.rackVoices_154 -= polyphony;
        mod::BrbLog(1, "brb_CreateRackUnit(): OUT OF MEM for SID 0x%X!", *sid);
        return -6;
    }
    std::memset(memory, 0, headerBytes + poolBytes + jobBytes);
    auto* unit = new (memory) r16::BrbSource();
    uint8_t* pool = static_cast<uint8_t*>(memory) + headerBytes;
    unit->Init(pool, layout, polyphony, s.blockFrames_1F8, channels, s.blockCount_200, tag, name, workArea);
    unit->consume_3C = consume;
    unit->notify_40 = notify;
    unit->user_50 = user;
    unit->field_54 = 0;
    unit->carry_60 = 0;

    unit->plugin.sid_10 = unit->keyHi_10;
    unit->plugin.nameHash_14 = unit->keyLo_14;
    unit->plugin.class_18 = cls;
    s.proc.PrepareRackUnit(&unit->plugin, pool + poolBytes, jobBytes);
    *out = unit;
    return 0;
}

}  // namespace snd::brb

namespace snd::synth {

namespace {
// NOTE: 0x00F8DAD4: -1 while the sound system is stopped.
int32_t g_soundSystemState = -1;
// NOTE: 0x011AEF4D, cleared by snd_StartSoundSystem; when clear, stopping silences every group.
uint8_t g_keepGroupVolumes = 0;
}  // namespace

namespace {
// The synth's brb allocator (0x011D885C): aligned blocks from the external allocator hooks.
// NOTE: the original passes a memory category (0x011D8858) the port's hooks do not take.
class SynthAllocator : public r16::Allocator {
public:
    void* Alloc(uint32_t bytes, uint32_t tag, uint32_t, uint32_t) override {
        // The tag's low 5 bits give the alignment power (at least 8 bytes).
        const uint32_t align = std::min<uint32_t>(std::max<uint32_t>(1u << (tag & 31), 8u), 0x1000);
        auto* raw = static_cast<uint8_t*>(g_externalAlloc(bytes + align + sizeof(void*)));
        if (!raw) return nullptr;
        uintptr_t p = reinterpret_cast<uintptr_t>(raw + sizeof(void*));
        p = (p + align - 1) & ~uintptr_t(align - 1);
        reinterpret_cast<void**>(p)[-1] = raw;
        return reinterpret_cast<void*>(p);
    }
    void Free(void* ptr, uint32_t, uint32_t, uint32_t) override {
        if (ptr) g_externalFree(static_cast<void**>(ptr)[-1]);
    }
};
SynthAllocator g_synthAllocator;

uint32_t g_voicesPerType[5] = {};    // NOTE: 0x00F8E900..0x00F8E910
constexpr uint8_t kContextIdle = 0xF0;  // NOTE: context byte +0x69 after allocation
}  // namespace

// @func 0x006ED9B0 snd_SynthInit
bool SynthInit(uint32_t flags, const SynthConfig* cfg) {
    brb::InitParams params{};
    params.driver.channels_0 = (flags & 0x800) ? 6 : 8;
    params.driver.forcedChannels_4 = static_cast<int32_t>(cfg->outputFlags_30 & 0xF);
    params.driver.latencyBlocks_8 = 8;
    params.driver.blockFrames_C = 0x100;
    params.driver.sampleRate_10 = 48000;
    params.driver.field_14 = cfg->field_0;
    params.driver.field_18 = 0x5000;
    uint32_t outputFlags = 0;
    if (flags & 0x002) outputFlags |= driver::kOutputQuiet;
    if (flags & 0x080) outputFlags |= brb::kDriverSecondaryOutput;
    if (flags & 0x100) outputFlags |= driver::kOutputNoDts;
    if (flags & 0x200) outputFlags |= driver::kOutputNoAc3;
    params.driver.flags_1C = outputFlags;
    params.allocator_30 = &g_synthAllocator;
    params.pluginPath_34 = cfg->pluginPath_2C;
    params.logListener_38 = &r13::SndBrbReport;
    params.logLevel_3C = 3;
    params.logLevel2_40 = 0;
    params.captureSeconds_44 = cfg->captureSeconds_24;
    params.captureRouting_48 = 0xD;
    params.captureBlocks_54 = 3;
    params.captureFramesPerBlock_58 = 0x20;
    params.flags_64 = ((flags & 2) ? 3u : 0u) | ((cfg->outputFlags_30 & 0x80000000u) ? brb::kInitNoDeadline : 0u);
    brb::ProcSettings& proc = params.proc_68;
    proc.spurs_0 = cfg->spurs_4;
    const uint32_t* v = cfg->voicesPerType_C;
    std::copy(v, v + 5, g_voicesPerType);
    proc.jobsPerFrame_4 = v[0] + v[1] + v[2] + v[3] + 2 * v[4] + cfg->outputBuses_20 + 0x12;
    proc.spu_8 = cfg->spu_8;
    proc.priority_C = static_cast<uint32_t>(cfg->priority_9);
    proc.field_10 = 0x10000;
    proc.flags_14 = 1 | ((flags & 2) ? 4u : 2u);
    // NOTE: the console also checks the SPURS instance's SPU count against spu_8 (warning).

    r16::g_synthInitFlags = flags;
    r16::g_outputBusCount = static_cast<int32_t>(cfg->outputBuses_20);
    if (brb::Initialize(&params) < 0) return false;

    const uint32_t channels = GetStreamChannelCount();
    int32_t mode;
    switch (channels) {
        case 8: mode = 4; break;
        case 6: mode = 3; break;
        case 2: mode = 0; break;
        default:
            ErrorPrintf("snd_SynthInit(): %s(%d) : Unexpected max channel count (%d) from driver!\n",
                        "src\\common\\boomrang\\snd_synth_interface.cpp", channels);
            return false;
    }
    r16::g_speakerMode = mode;
    api::g_apiSpeakerMode = mode;

    valloc::g_contextPoolMutex = MutexCreate("libMp3");
    if (valloc::g_contextPoolMutex == -1) return false;
    for (r13::VoiceHandleEntry& e : r13::g_voiceHandles) e = r13::VoiceHandleEntry{0, 0, -1, 0};
    SynthLockCreate();

    uint32_t total = 0;
    for (int t = 0; t < 5; ++t) total += v[t];
    r16::g_synthContextCount = total;
    if (total == 0) {
        ErrorPrintf("snd_SynthInit(): %s(%d) : Attempted to initialize synthesizer with no voices of any type!\n",
                    "src\\common\\boomrang\\snd_synth_interface.cpp", 0);
        return false;
    }
    if (!valloc::CreateVoiceContextPools(v)) return false;
    r16::g_synthContexts = static_cast<r16::PanVoice*>(g_externalAlloc(total * sizeof(r16::PanVoice)));
    if (!r16::g_synthContexts) return false;
    for (uint32_t i = 0; i < total; ++i) {
        new (&r16::g_synthContexts[i]) r16::PanVoice{};
        r16::g_synthContexts[i].pad_69 = kContextIdle;
    }
    return true;
}

// @func 0x006EFBF0 ShutdownSynthLibrary
void ShutdownSynthLibrary() {
    if (r16::g_synthContexts) {
        snd::g_externalFree(r16::g_synthContexts);
        r16::g_synthContexts = nullptr;
    }
    valloc::FreeVoiceContextPools();
    snd::MutexDestroy(valloc::g_contextPoolMutex);
    brb::Shutdown();
    snd::SynthLockDestroy();
}

namespace {

void ReportFailure(const char* what, int32_t rc) {
    if (rc != 0) std::printf("%s failed (returned %i)\n", what, rc);
}

// Creates one of the synth's rack units and puts it first or last in its rack.
r16::BrbSource* AddRackUnit(uint32_t sid, uint32_t voices, const char* name, bool first,
                            r16::BrbSource::Consume tick = nullptr) {
    r16::BrbSource* unit = nullptr;
    ReportFailure(name, brb::CreateRackUnit(&sid, voices, 0, tick, nullptr, nullptr, &unit, name, 0));
    if (unit) ReportFailure(name, r16::InsertRackUnit(unit, nullptr, first ? 1 : 0));
    return unit;
}

// Takes a voice of the unit for good (it can not be stolen); null, with a report, if it has
// none left.
mod::ModuleHost* TakeVoice(r16::BrbSource* unit) {
    r16::PoolVoice* voice = nullptr;
    ReportFailure("AllocVoice( brbVoice::MaxPriority )", valloc::AllocRackVoice(unit, 100, &voice, true));
    return reinterpret_cast<mod::ModuleHost*>(voice);  // a pool voice is a module host
}

// Writes the parameters of a bus voice (floats and words, as listed) and keys it on.
struct ParamWriter {
    uint8_t* base;
    void Float(uint32_t offset, std::initializer_list<float> values) {
        for (float v : values) {
            std::memcpy(base + offset, &v, 4);
            offset += 4;
        }
    }
    void Word(uint32_t offset, std::initializer_list<uint32_t> values) {
        for (uint32_t v : values) {
            std::memcpy(base + offset, &v, 4);
            offset += 4;
        }
    }
    // Four equaliser bands, off.
    void FlatEq(uint32_t offset) {
        for (int band = 0; band < 4; ++band, offset += 0x10) {
            Word(offset, {0});
            Float(offset + 4, {1.0f, 300.0f, 2.0f});
        }
    }
};
template <typename Fill>
void StartBusVoice(mod::ModuleHost* voice, const char* name, Fill fill) {
    void* params = nullptr;
    ReportFailure(name, r16::ReserveAllModuleParams(voice, &params));
    if (!params) return;
    const mod::ModuleLayout* layout = voice->voice_18->layout_18;
    std::memset(params, 0, layout->paramOffsets_28[31]);
    ParamWriter writer{static_cast<uint8_t*>(params)};
    fill(writer);
    ReportFailure(name, r16::CommitModuleParams(voice, false, 0));
}

constexpr float kAllAround = 6.2831855f;  // pan spread over every speaker

// The rack slots of s_rackUnits (valloc::g_rackUnits).
enum RackUnitIndex {
    kSamplerAdpcm, kSamplerPcm16, kSamplerMp3Mono, kSamplerMp3Stereo, kSamplerMp3Surround,
    kSubmixMp3Surround, kAuxBusses, kPremasterSubmix, kMasteringSecondary, kMasteringPrimary,
};

}  // namespace

// Builds the synth's signal chain. From the end: the master voice (into the primary
// output), an optional headset master, the premaster submixes (one per output bus), the aux
// buses the reverbs hang on, then one sampler unit per voice data type, whose voices are
// handed to the synth's voice contexts. Then the session starts. False when it does not.
// @func 0x006EE120 SynthCreateRackUnits
bool SynthCreateRackUnits() {
    r16::BrbSource** const units = valloc::g_rackUnits;
    // The port registers the plugin packs with the session (see brb::Initialize).
    const uint32_t speakers = GetStreamChannelCount();
    const uint32_t lfeChannels = speakers > 2 ? 1 : 0;
    const uint32_t mainChannels = speakers - lfeChannels;
    const uint32_t flags = r16::g_synthInitFlags;
    constexpr uint32_t kInitLfeNone = 0x40, kInitLfeOnly = 0x20, kInitHeadset = 0x80;

    units[kMasteringPrimary] = AddRackUnit(brb::kSidMasterStandard, 1, "Master Speakers", true);
    if (!units[kMasteringPrimary]) return false;  // NOTE: the console goes on and crashes
    mod::g_masterHost = TakeVoice(units[kMasteringPrimary]);
    ReportFailure("s_masterVoicePrimary->ConnectPort", r16::ConnectPort(mod::g_masterHost, 1, 1));
    StartBusVoice(mod::g_masterHost, "s_masterVoicePrimary", [&](ParamWriter& p) {
        p.Float(0x00, {120.0f});
        p.Word(0x04, {8});
        p.Float(0x08, {1.0f});
        p.Word(0x0C, {(flags & kInitLfeNone) ? 3u : (flags & kInitLfeOnly) ? 1u : 0u});
        p.Float(0x10, {1.0f});
        p.FlatEq(0x14);
        p.Float(0x64, {0.0f, 1.0f, 0.0f, 0.0f, 0.0f, -100.0f});   // compressors, switched off
        p.Float(0x7C, {0.0f, 1.0f, 0.0f, 0.0f, 0.0f, -100.0f});
        p.Word(0x94, {1, 1});                                    // limiter on, at -0.2 dB
        p.Float(0x9C, {0.0f, -0.2f, 0.0f, 0.0f, -0.2f, 0.0f});
        p.Word(0xC4, {mainChannels, lfeChannels, 1});
        p.Float(0xD0, {0.0f, kAllAround, 1.0f, 1.0f});
        p.Word(0xE0, {1});
    });

    if (flags & kInitHeadset) {
        units[kMasteringSecondary] = AddRackUnit(brb::kSidMasterHeadset, 1, "Master Headset", true);
        if (units[kMasteringSecondary]) {
            mod::g_headsetHost = TakeVoice(units[kMasteringSecondary]);
            ReportFailure("s_masterVoiceSecondary->ConnectPort", r16::ConnectPort(mod::g_headsetHost, 1, 2));
            StartBusVoice(mod::g_headsetHost, "s_masterVoiceSecondary", [](ParamWriter& p) {
                p.Word(0x00, {1, 1});
                p.Float(0x08, {0.0f, -0.2f, 0.0f, 1.0f, 1.0f});
            });
        }
    }

    // Premaster submixes, one per output bus.
    if (r16::g_outputBusCount > 0) {
        r16::g_outputBusCount = std::min(r16::g_outputBusCount, 16);
        r16::g_brbChannels[3].muted_1C = 1;
        units[kPremasterSubmix] = AddRackUnit(brb::kSidPremasterGroupSubmix, static_cast<uint32_t>(r16::g_outputBusCount),
                                              "Premaster Submixes", true);
        for (int32_t bus = 0; units[kPremasterSubmix] && bus < r16::g_outputBusCount; ++bus) {
            mod::ModuleHost* voice = mod::g_busHosts[bus] = TakeVoice(units[kPremasterSubmix]);
            if (!voice) break;
            ReportFailure("s_premasterVoices[j]->ConnectPort", r16::ConnectPort(voice, 1, reinterpret_cast<uintptr_t>(mod::g_masterHost)));
            if (mod::g_headsetHost)
                ReportFailure("s_premasterVoices[j]->ConnectPort", r16::ConnectPort(voice, 3, reinterpret_cast<uintptr_t>(mod::g_headsetHost)));
            StartBusVoice(voice, "s_premasterVoices[j]", [&](ParamWriter& p) {
                p.Float(0x00, {1.0f});
                p.FlatEq(0x04);
                p.Float(0x54, {-20.0f, 10.0f, 0.0f, 1000.0f, 0.0f, -100.0f});  // compressors, switched off
                p.Float(0x6C, {-20.0f, 10.0f, 0.0f, 1000.0f, 0.0f, -100.0f});
                p.Word(0x94, {mainChannels, lfeChannels, 1});
                p.Float(0xA0, {0.0f, kAllAround, 1.0f, 1.0f});
                p.Word(0xB4, {1, 0xFF});
            });
        }
    }

    constexpr uint32_t kMaxLr1Instances = 8;
    units[kAuxBusses] = AddRackUnit(brb::kSidAuxSinkMono, kMaxLr1Instances, "Aux Busses", false);
    r16::g_brbChannels[2].muted_1C = 1;
    for (uint32_t i = 0; units[kAuxBusses] && i < kMaxLr1Instances; ++i) r16::g_lr1BusHosts[i] = TakeVoice(units[kAuxBusses]);

    // Samplers. The first unit created also ticks the synth.
    struct Sampler {
        int32_t type;
        uint32_t sid;
        const char* name;
    };
    static constexpr Sampler kSamplers[] = {
        {kSamplerMp3Surround, brb::kSidMp3SamplerSurround, "MP3 Surround Sampler"},
        {kSamplerMp3Stereo, brb::kSidMp3SamplerFatStereo, "MP3 Stereo Sampler"},
        {kSamplerMp3Mono, brb::kSidMp3SamplerFatMono, "MP3 Mono Sampler"},
        {kSamplerPcm16, brb::kSidSamplerFatMono, "PCMI16 Sampler"},
        {kSamplerAdpcm, brb::kSidSamplerFatMono, "ADPCM Sampler"},
    };
    static_assert(sizeof(r16::PanVoice) == sizeof(valloc::SynthVoiceContext), "two views of a voice context");
    auto* contexts = reinterpret_cast<valloc::SynthVoiceContext*>(r16::g_synthContexts);
    uint32_t next = 0;
    bool tickRegistered = false;
    auto tick = [](uint32_t ticks, void*) { return static_cast<uint32_t>(r16::SynthTickWithOutputs(ticks)); };
    for (const Sampler& sampler : kSamplers) {
        const uint32_t count = g_voicesPerType[sampler.type];
        if (count == 0) continue;
        if (sampler.type == kSamplerMp3Surround) {
            // Surround voices play through a submix voice of their own.
            units[kSubmixMp3Surround] = AddRackUnit(brb::kSidSubmixFat, count, "MP3 Surround Submix", false);
            for (uint32_t i = 0; units[kSubmixMp3Surround] && i < count; ++i)
                contexts[next + i].secondary_70 = reinterpret_cast<valloc::HwVoice*>(TakeVoice(units[kSubmixMp3Surround]));
        }
        r16::BrbSource* unit = units[sampler.type] =
            AddRackUnit(sampler.sid, count, sampler.name, false, tickRegistered ? nullptr : +tick);
        tickRegistered = true;
        for (uint32_t i = 0; unit && i < count; ++i, ++next) {
            valloc::SynthVoiceContext& context = contexts[next];
            context.primary_6C = reinterpret_cast<valloc::HwVoice*>(TakeVoice(unit));
            if (context.secondary_70)
                ReportFailure("GetSynthVoice()->ConnectPort",
                              r16::ConnectPort(reinterpret_cast<mod::ModuleHost*>(context.primary_6C), 1,
                                               reinterpret_cast<uintptr_t>(context.secondary_70)));
            context.pool_68 = static_cast<uint8_t>(sampler.type);
            valloc::AddFreeVoiceContext(&context);
        }
    }
    return brb::StartSession() > -1;
}

namespace {
// Rate in 240 Hz ticks: 0 when not positive, else clamped to 1..240 when `clamp`.
uint32_t RateTicks(float rate, bool clamp) {
    if (rate <= 0.0f) return 0;
    const auto ticks = static_cast<uint32_t>(rate * 240.0f);
    if (!clamp) return ticks;
    return ticks < 1 ? 1 : (ticks > 240 ? 240 : ticks);
}
}  // namespace

// @func 0x006D4808 snd_StartSoundSystem
int32_t StartSoundSystem(const SoundSystemConfig* cfg) {
    constexpr const char* kApiFile = "src/common/api.cpp";
    if (!cfg || !cfg->synth_28.spurs_4) {
        ErrorPrintf("%s(%d) : Invalid parameter.\n", kApiFile, 0x1A0);
        return -4;  // NOTE: the original traps here when flag 8 asked for it
    }
    if (g_soundSystemState != -1) return -1;
    g_keepGroupVolumes = 0;
    if (!cfg->alloc_1C || !cfg->free_20) {
        ErrorPrintf("%s(%d) : External memory functions are required for this platform.\n", kApiFile, 0x1BC);
        return -1;
    }
    g_externalAlloc = cfg->alloc_1C;
    g_externalFree = cfg->free_20;

    // Tick, pitch and fast-forward state back to rest.
    grain::g_grainFastForwardBudget = 0;
    grain::g_grainFastForward = 0;
    voice::g_pendingSynthTicks = 0;
    valloc::g_masterPitch = 1.0f;
    valloc::g_masterPitchFlags = 0;
    for (int g = 0; g < 32; ++g) {
        valloc::g_groupPitch[g] = 1.0f;
        valloc::g_groupPitchFlags[g] = 0;
    }
    SetTick(0);

    r13::g_brbMuted = (cfg->flags_0 & 2) ? 1 : 0;
    // NOTE: flags 4 / 8 (carry on after errors, trap on errors) are console debugging aids.
    lfo::g_maxActiveLfos = cfg->maxActiveLfos_8;
    valloc::g_minStealAgeTicks = RateTicks(cfg->stealAge_18, false);
    g_loadedBankSlots = cfg->bankSlots_5C;
    g_loadedBankTable = static_cast<void**>(g_externalAlloc(g_loadedBankSlots * sizeof(void*)));
    if (g_loadedBankTable) std::memset(g_loadedBankTable, 0, g_loadedBankSlots * sizeof(void*));
    lfo::g_lfoTickScale = static_cast<int32_t>(RateTicks(cfg->lfoRate_C, true));
    duck::g_duckerTickDivisor = RateTicks(cfg->duckerRate_10, true);
    voice::SetGmxTickDivisor(RateTicks(cfg->groupMixerRate_14, true));
    r13::g_voiceHandleRelease = cfg->voiceRelease_24;

    if (!SynthInit(cfg->flags_0, &cfg->synth_28)) return -4;
    InitExternalMemory();
    const bool builtinGmx = cfg->gmxFile_68 == reinterpret_cast<const void*>(intptr_t(-1));
    voice::InitGroupMixer(cfg->gmxFile_68, cfg->gmxMaxActive_64, builtinGmx ? 1u : 0u);
    if (cfg->bfgData_6C && cfg->bfgSize_70) small2::BfgInitialize(cfg->bfgData_6C, cfg->bfgSize_70);
    // The allocator reads the per-type voice counts and the polyphony out of the same block.
    valloc::VoiceAllocatorConfig allocatorConfig{};
    for (int t = 0; t < 5; ++t) allocatorConfig.perTypeVoices_34[t] = static_cast<int32_t>(cfg->synth_28.voicesPerType_C[t]);
    allocatorConfig.voiceCount_60 = cfg->voiceCount_60;
    if (!valloc::InitVoiceAllocator(allocatorConfig)) return -4;
    hand::InitBlockSounds();
    api::ResetEffectPoolD();
    api::ResetEffectPoolA();
    api::ResetEffectPoolB();
    api::ResetEffectPoolC();
    if (!SynthCreateRackUnits()) {
        voice::ShutdownGroupMixer();
        voice::FreeVoiceTable();
        return -4;
    }
    g_soundSystemState = 1;

    if (cfg->speakerMode_4 == 6)
        r16::SynthSetSpeakerMode(api::g_apiSpeakerMode, nullptr);
    else
        api::SndSetSpeakerMode(cfg->speakerMode_4, nullptr);
    if (!g_keepGroupVolumes) {
        for (int32_t g = 0; g < 31; ++g) voice::SetGroupVolume(g, 1.0f);
        voice::SetGroupVolume(32, 1.0f);
    }
    ErrorPrintf("SCREAM Version %d.%d.%d ", 7, 0, 0x75);
    ErrorPrintf("Built on %s at %s\n", "May 16 2012", "14:14:29");
    return 0;
}

// @func 0x006D4E90 snd_StopSoundSystem
int32_t StopSoundSystem() {
    if (g_soundSystemState == -1) return -2;
    api::SndUnloadAllBanks();
    r16::SynthShutdown();
    if (!g_keepGroupVolumes) voice::SetGroupVolume(32, 0.0f);
    // (an empty library hook, 0x006E35AC, is called here with 0.0f)
    g_soundSystemState = -1;
    voice::ShutdownGroupMixer();
    small2::ResetPairF8DB38();
    ShutdownSynthLibrary();
    voice::FreeVoiceTable();
    if (snd::g_loadedBankTable) {
        snd::g_externalFree(snd::g_loadedBankTable);
        snd::g_loadedBankTable = nullptr;
    }
    return 0;
}

}  // namespace snd::synth

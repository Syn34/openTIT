// Boomrang racks and plugin classes.
#include "middleware/audio/SndBrb.h"
#include "middleware/audio/SndRackProcs.h"

#include <cstring>
#include <new>

#include "middleware/audio/SndModules.h"
#include "middleware/audio/SndRound16.h"
#include "middleware/audio/WwsJob.h"

#include <cstdio>

namespace snd::brb {

namespace {
constexpr uint32_t AlignTo128(uint32_t n) { return (n + 0x7F) & ~0x7Fu; }
}  // namespace

// @func 0x0070DBC8 InitRack
int32_t InitRack(Rack* rack, char* name) {
    rack->field_0 = rack->field_4 = rack->field_8 = 0;
    if (!name) {
        rack->name_C[0] = '\0';
        return 0;
    }
    if (std::strlen(name) > 15) {
        mod::BrbLog(3, "brbRack::SetName( %s ): Rack name too long! (max len: %d).", name, 15);
        name[15] = '\0';
    }
    std::strcpy(rack->name_C, name);
    return 0;
}

// @func 0x0070F210 ResolveWorkAreaSize
uint32_t ResolveWorkAreaSize(const PluginClass* plugin, const char* rackUnitName, uint32_t requested) {
    const uint32_t defaultSize = AlignTo128(plugin->defaultWorkAreaSize_270);
    if (defaultSize == 0 || requested == 0) return defaultSize;
    if (requested < defaultSize || requested > kMaxWorkAreaSize) {
        mod::BrbLog(1,
                        "\tRackUnit:   %s \n\tPluginClass:   %s \n\treason:   BAD WORK AREA SIZE "
                        "OVERRIDE! %d (min %d, max %d)\n",
                        rackUnitName, plugin->name_8, requested, defaultSize, kMaxWorkAreaSize);
        return defaultSize;
    }
    return AlignTo128(requested);
}

// @func 0x00715688 RegisterPluginClass
int32_t RegisterPluginClass(PluginRegistry* reg, const PluginClass* cls, int32_t* outSlot) {
    if (reg->count_0 == 128) {
        mod::BrbLog(1, "brbPluginRegBase::RegisterPluginClass(): Plugin registry full!");
        return -1;
    }
    if (reg->count_0 != 0) {
        for (int i = 0; i < 128; ++i) {
            if (reg->sids_208[i] != cls->sid_220) continue;
            const PluginClass* existing = reg->classes_8[i];
            if (std::memcmp(existing, cls, sizeof(PluginClass)) != 0) {
                mod::BrbLog(1, "brbPluginRegBase::RegisterPluginClass( %s ): ALREADY REGISTERED AS '%s'!", cls->name_8,
                            existing->name_8);
                return -1;
            }
            mod::BrbLog(2, "brbPluginRegBase::RegisterPluginClass( %s ): ALREADY REGISTERED!", cls->name_8);
            if (outSlot) {
                *outSlot = i;
                return 0;
            }
            break;  // no slot to report: register again in a free slot
        }
    }
    // FindFreeSlot: an empty slot, or one whose SID kind byte is below 4.
    int slot = -1;
    for (int i = 0; i < 128; ++i) {
        if (reg->sids_208[i] == 0 || (reg->sids_208[i] >> 24) >= 4) {
            slot = i;
            break;
        }
    }
    if (slot < 0) {
        mod::BrbLog(2, "brbPluginRegBase::FindFreeSlot(): No available slots!");
        return -1;  // NOTE: the original goes on to write slot -1
    }
    reg->classes_8[slot] = cls;
    reg->sids_208[slot] = cls->sid_220;
    ++reg->count_0;
    *outSlot = slot;
    return 0;
}

// Static initializer of the brb globals: resets the decoder state and every unit and rack
// slot, and clears the pending signals and report flags.
// @func 0x0070D74C BrbGlobals::Reset
void BrbGlobals::Reset() {
    decode.Reset();
    maskA_1C0 = maskB_1C8 = 0xFFFFFFFFull;
    field_1E0 = field_1E4 = -1;
    field_1E8 = field_1EC = field_1F0 = field_1F4 = 0;
    flag_21C = 0;
    field_280 = field_284 = 0;
    for (UnitSlot& u : units_68C) {
        u.field_0 = u.field_4 = u.field_8 = 0;
        u.inUse_C = 0;
    }
    field_1510 = field_1514 = 0;
    for (RackSlot& r : racks_1580) {
        r.field_0 = r.field_4 = r.field_8 = 0;
        r.active_1C = 0;
        r.refCount_20 = 1;
        r.field_24 = r.field_28 = r.field_2C = 0;
    }
    field_1E40 = 0;
    field_2980 = field_2984 = field_2988 = 0;
    field_2A88 = field_2ADC = 0;
    for (auto& sig : signals_2AE8) sig.store(0, std::memory_order_release);
    allocator_2B30 = nullptr;
    field_2B34 = field_2B38 = field_2B3C = 0;
    field_2B40 = field_2B44 = field_2B48 = 0;
    r13::g_brbReportFlags = 0;
}

BrbGlobals g_brb;
namespace {
const bool g_brbInit = (g_brb.Reset(), true);
}  // namespace

}  // namespace snd::brb

namespace snd::brb {

namespace {
constexpr const char* kCheckHeader = "****  brbProcBase::CheckPluginClass( %s ) ****\n\n";
constexpr uint32_t kMaxModuleOffset = 0x19000;
constexpr int kModuleSlots = 31;

template <typename... Args>
int32_t ClassError(const PluginClass* cls, const char* what, Args... args) {
    char format[256];
    std::snprintf(format, sizeof format, "%s%s", kCheckHeader, what);
    mod::BrbLog(1, format, cls->name_8, args...);
    return -1;
}

// Checks one module table (params or states): every used slot carries its own index in the
// id's top byte and a real offset below the total, every padding slot an offset between the
// last module and the total, and the counts add up to 31.
int32_t CheckModuleTable(const PluginClass* cls, const uint32_t* ids, const uint32_t* offsets,
                         uint32_t expectedModules, bool states) {
    const char* kind = states ? "STATES" : "PARAMS";
    const uint32_t total = offsets[kModuleSlots];
    uint32_t modules = 0, paddings = 0, lastOffset = 0;
    for (int i = 0; i < kModuleSlots; ++i) {
        const uint32_t offset = offsets[i];
        if (ids[i] == 0) {
            ++paddings;
            if (total != 0 && (offset < lastOffset || offset > total))
                return states ? ClassError(cls, "INVALID PADDING FOR MODULE STATES OFFSET FOR UNUSED SLOT INDEX %d", i)
                              : ClassError(cls, "INVALID PADDING FOR MODULE PARAMS OFFSET FOR UNUSED SLOT INDEX %d", i);
            continue;
        }
        ++modules;
        const uint32_t index = ids[i] >> 24;
        if (index != static_cast<uint32_t>(i))
            return states ? ClassError(cls, "STATES MODULE ID INDEX (%d) DOES NOT MATCH THE SLOT INDEX (%d)!", index, i)
                          : ClassError(cls, "PARAM MODULE ID INDEX (%d) DOES NOT MATCH THE SLOT INDEX (%d)!", index, i);
        lastOffset = offset;
        if (offset == total)
            return states ? ClassError(cls, "EXPECTED VALID STATES OFFSET FOR MODULE INDEX %d, BUT FOUND PADDING!", i)
                          : ClassError(cls, "EXPECTED VALID PARAMS OFFSET FOR MODULE INDEX %d, BUT FOUND PADDING!", i);
        const bool misaligned = states && (offset & 0xF) != 0;  // state blocks are 16-byte aligned
        if (misaligned || offset > kMaxModuleOffset)
            return states ? ClassError(cls, "BAD STATES OFFSET FOR MODULE INDEX %d!", i)
                          : ClassError(cls, "BAD PARAMS OFFSET FOR MODULE INDEX %d!", i);
    }
    if (modules != expectedModules) {
        char what[64];
        std::snprintf(what, sizeof what, "%s MODULE COUNT %%d SHOULD BE %%d!", kind);
        return ClassError(cls, what, expectedModules, modules);
    }
    if (paddings != kModuleSlots - modules) {
        char what[64];
        std::snprintf(what, sizeof what, "%s MODULE PADDING COUNT %%d SHOULD BE %%d!", kind);
        return ClassError(cls, what, paddings, kModuleSlots - modules);
    }
    if (lastOffset != 0 && total <= lastOffset)
        return states ? ClassError(cls, "BAD STATES TOTAL SIZE!\nMISSING 1 OR MORE STATES PADDINGS IN PLUGIN CLASS")
                      : ClassError(cls, "BAD PARAMS TOTAL SIZE!\nMISSING 1 OR MORE PARAMS PADDINGS IN PLUGIN CLASS");
    return 0;
}

bool IsValidInputFormat(uint32_t format) {
    const uint32_t layout = format >> 24;
    const uint32_t sampleFormat = (format >> 16) & 0xFF;
    const uint32_t rate = format & 0xFFFF;
    return layout < 5 && (sampleFormat < 0x16 || sampleFormat == 0xFF) && rate <= 48000;
}
}  // namespace

// @func 0x007158B0 CheckPluginClass
int32_t CheckPluginClass(const PluginClass* cls) {
    if (cls->version_280 != kPluginVersion)
        return ClassError(cls, "BRB VERSION MISMATCH (0x%0X SHOULD BE 0x%0X)!", cls->version_280, kPluginVersion);
    const uint32_t kind = cls->sid_220 >> 24;
    if (cls->sid_220 == 0 || kind >= 4) return ClassError(cls, "INVALID SID!");
    if (cls->procA_228 == 0 || cls->procB_22C == 0) return ClassError(cls, "INVALID PROC ADDRESS!");

    const uint32_t ports = cls->busPortCount_244;
    if (ports < 1 || ports > 5)
        return ClassError(cls, "BAD NUMBER OF BUSS PORTS %d (MIN %d, MAX %d)", ports, 1, 5);
    uint32_t validPorts = 0;
    for (const PluginClass::BusPort& port : cls->ports_248)
        if (port.id != -1) ++validPorts;
    if (ports != validPorts)
        return ClassError(cls, "NUM PORTS (%d) DOES NOT MATCH NUMBER OF VALID PORTS IN PORT MAP (%d)", ports, validPorts);

    const uint32_t workArea = AlignTo128(cls->defaultWorkAreaSize_270);
    if (workArea > 0x100000)
        return ClassError(cls, "BAD WORK AREA SIZE %d (MIN %d, MAX %d)", workArea, 0, 0x100000);
    // Effect plugins (kind != 0) consume an input buss whose format must be usable.
    if (kind != 0 && !IsValidInputFormat(cls->ports_248[0].format))
        return ClassError(cls, "INVALID INPUT BUSS FORMAT FOR A NON SYNTH PLUGIN!");

    const uint32_t voices = cls->voicesPerJob_230;
    if (voices < 1 || voices > 4)
        return ClassError(cls, "TOO MANY VOICES PER PACKET %d (BRB_MAX %d)", voices, 4);
    if ((voices & (voices - 1)) != 0)
        return ClassError(cls, "NUM VOICES PER PACKET %d MUST BE A POWER OF 2", voices);
    if (cls->paramOffsets_28[kModuleSlots] == 0)
        return ClassError(cls, "FOUND TOTAL PARAMS SIZE == 0!\nHOW DO YOU PLAN ON CONTROLLING THIS PLUGIN?");
    if (cls->stateOffsets_A8[kModuleSlots] == 0)
        return ClassError(cls, "FOUND TOTAL STATES SIZE == 0!\nTHIS PLUGIN DOESN'T DO ANYTHING?");

    if (CheckModuleTable(cls, cls->paramIds_128, cls->paramOffsets_28, cls->paramModuleCount_234, false) != 0)
        return -1;
    return CheckModuleTable(cls, cls->stateIds_1A4, cls->stateOffsets_A8, cls->stateModuleCount_238, true);
}

// @func 0x007151C4 CheckPluginClassProcFootprint
int32_t CheckPluginClassProcFootprint(const ProcConfig* proc, const PluginClass* cls,
                                      const uint32_t* packImage, uint32_t packBytes) {
    // The pack is registered as an SPU module only for the duration of the check.
    wws::SpuModuleRef module{};
    wws::RegisterSpuModule(&module, packImage, packBytes, cls->name_8);

    constexpr uint32_t kLocalStoreKB = 232;  // budget for one procedure
    constexpr uint32_t kFixedKB = 5;         // ProcCtx (1 kB) and globals (4 kB)
    constexpr uint32_t kMinScratchBytes = 0x800;
    auto kilobytes = [](uint32_t bytes) { return (bytes + 0x3FF) >> 10; };

    // Each voice carries its port pairs in front of its params; both blocks are 128-byte
    // aligned with their headers and double buffered.
    const uint32_t portBytes = (cls->busPortCount_244 | 1) * 8;
    const uint32_t paramsBytes =
        cls->voicesPerJob_230 * AlignTo128(cls->paramOffsets_28[kModuleSlots] + portBytes + 0x18);
    const uint32_t statesBytes =
        cls->voicesPerJob_230 * AlignTo128(cls->stateOffsets_A8[kModuleSlots] + portBytes + 0x28);
    // NOTE: words 5 and 6 of the module image header are its text and data sizes.
    const uint32_t codeKB = kilobytes(module.image[5] + module.image[6]);
    const uint32_t paramsKB = 2 * kilobytes(paramsBytes);
    const uint32_t statesKB = 2 * kilobytes(statesBytes);
    const uint32_t usedKB = codeKB + paramsKB + statesKB + kFixedKB;

    int32_t result = -6;
    uint32_t scratchKB = 0;
    if (usedKB > kLocalStoreKB) {
        mod::BrbLog(1,
                    "****  brbProc::CheckPluginClassProcFootprint( %s ) ****\nOUT OF MEM FOR SCRATCH-PAD AND "
                    "BUSS-CACHE!\nTry reducing code size, states size, params size or numVoicesPerJob ...\n",
                    cls->name_8);
    } else {
        scratchKB = kLocalStoreKB - usedKB;
        if ((scratchKB << 10) > kMinScratchBytes) {
            result = 0;
        } else {
            mod::BrbLog(1,
                        "****  brbProc::CheckPluginClassProcFootprint( %s ) ****\nscratch-pad size (%d bytes) "
                        "should be at least %d bytes!\nTry reducing bussCacheSize or numVoicesPerJob if "
                        "possible...\nOr try reducing the driver's granularity (numSampsPerFrame)...\n",
                        cls->name_8, scratchKB << 10, kMinScratchBytes);
        }
    }

    const uint32_t flags = proc->debugFlags_6C;
    const bool printMap = result == -6 || ((flags & 2) != 0 && (flags & 4) == 0);
    if (printMap) {
        const char* rule = "**********************************************************************************************";
        mod::BrbLog(3, rule);
        mod::BrbLog(3, "brbProc Mem Map for Plugin Class:\t<<< %s >>>", cls->name_8);
        uint32_t address = 0x4000;  // code is loaded after the kernel's first 16 kB
        mod::BrbLog(3, "\tCode:\t\t%6d kB\t@\t0x%x", codeKB, address);
        address += codeKB << 10;
        mod::BrbLog(3, "\tParams:\t\t%6d kB\t@\t0x%x", paramsKB, address);
        address += paramsKB << 10;
        mod::BrbLog(3, "\tStates:\t\t%6d kB\t@\t0x%x", statesKB, address);
        address += statesKB << 10;
        mod::BrbLog(3, "\tScratch:\t%6d kB\t@\t0x%x", scratchKB, address);
        address += scratchKB << 10;
        mod::BrbLog(3, "\tProcCtx:\t%6d kB\t@\t0x%x", 1, address);
        mod::BrbLog(3, "\tGlobals:\t%6d kB\t@\t0x%x", 4, address + 0x400);
        mod::BrbLog(3, "%s\n", rule);
    }
    wws::UnregisterSpuModule(&module);
    return result;
}

}  // namespace snd::brb

namespace snd::brb {

// @func 0x007155FC PluginRegistry::Clear
void PluginRegistry::Clear() { *this = PluginRegistry{}; }

// @func 0x007155A0 PluginRegistry::Init
int32_t PluginRegistry::Init(const ProcConfig* proc, uint32_t field408) {
    Clear();
    proc_4 = proc;
    field_408 = field408;
    return 0;
}

// @func 0x0071587C PluginRegistry::Release
void PluginRegistry::Release(int slot) {
    classes_8[slot] = nullptr;
    sids_208[slot] = 0;
    --count_0;
}

// @func 0x00715628 PluginRegistry::Find
int PluginRegistry::Find(uint32_t sid) const {
    if (count_0 == 0) return -1;
    for (int i = 0; i < 128; ++i)
        if (sids_208[i] == sid) return i;
    return -1;
}

}  // namespace snd::brb

namespace snd::brb {

namespace {
constexpr uint32_t kProcAllocTag = 0x0FFF0147;
constexpr float kJobHeadroom = 1.15f;
constexpr uint32_t kProcContextBytes = 0x100;  // per voice, two halves
constexpr uint32_t kUserDataBytes = 0x400;
constexpr int kDmaEntries = 4;

template <typename T>
T* ProcAlloc(r16::Allocator* allocator, uint32_t bytes) {
    return static_cast<T*>(allocator->Alloc(bytes, kProcAllocTag, 0, 0));
}
template <typename T>
void ProcFree(r16::Allocator* allocator, T*& block) {
    if (!block) return;
    allocator->Free(block, kProcAllocTag, 0, 0);
    block = nullptr;
}
}  // namespace

// @func 0x00713CF8 Proc::Initialize
int32_t Proc::Initialize(ProcSettings& settings, r16::Allocator* allocator, prof::ModuleCounterList* buses,
                         r16::SampleRegistry* registry, uint32_t codeAddress, const ProcVoiceConfig* voices,
                         uint32_t globalsAddress, prof::ProfileOwner* profile) {
    RegisterBuiltInRackProcs();  // port: CPU stand-ins for the embedded SPU plugin procs
    const uint32_t voiceCount = voices->voiceCount_80;
    const uint32_t expectedJobs = static_cast<uint32_t>(static_cast<float>(settings.jobsPerFrame_4) * kJobHeadroom);
    jobsPerVoice_150 = expectedJobs + 2;
    // Two job lists, each with an entry per expected job plus two per voice, in 1 kB units.
    const uint32_t listBytes = ((voiceCount * expectedJobs + voiceCount * 2) * sizeof(wws::JobEntry) + 0x3FF) & ~0x3FFu;
    jobEntries_0 = ProcAlloc<wws::JobEntry>(allocator, listBytes * 2);
    if (!jobEntries_0) {
        mod::BrbLog(1, "brbProc::Initialize(): JOB LIST ALLOC ERROR!");
        return -6;
    }
    if (prof::g_traceEnabled) {
        rackUnits_14C = ProcAlloc<void>(allocator, voiceCount * jobsPerVoice_150 * 8);
        if (!rackUnits_14C) {
            mod::BrbLog(1, "brbProc::Initialize(): RACK UNIT/JOB LIST ALLOC ERROR!");
            return -6;
        }
    }

    // SPURS priorities per SPU: one SPU (or all of them) at the requested priority.
    uint8_t priorities[8] = {};
    settings.priority_C = settings.priority_C < 1 ? 1 : (settings.priority_C > 15 ? 15 : settings.priority_C);
    const uint8_t priority = static_cast<uint8_t>(settings.priority_C);
    if (settings.spu_8 == -1) {
        for (uint8_t& p : priorities) p = priority;
    } else {
        if (settings.spu_8 > 5) settings.spu_8 = 5;
        priorities[settings.spu_8] = priority;
    }

    manager_100.Init(&shared_80, "BrBDblBufWrkld");
    lists_124[0].Init(jobEntries_0, listBytes);
    lists_124[1].Init(jobEntries_0 + listBytes / sizeof(wws::JobEntry), listBytes);
    manager_100.AddJobList(0, &lists_124[0]);
    manager_100.AddJobList(1, &lists_124[1]);
    manager_100.CreateWorkload(settings.spurs_0, priorities, 1, 0x10,
                               audits_24 ? audits_24 : &prof::g_profiler.audits_48);

    procContext_3C = ProcAlloc<uint8_t>(allocator, voiceCount * kProcContextBytes);
    if (!procContext_3C) {
        mod::BrbLog(1, "brbProc::Initialize(): PROC CTX DATA ALLOC ERROR!");
        return -6;
    }
    userData_158 = ProcAlloc<uint8_t>(allocator, kUserDataBytes);
    if (!userData_158) {
        mod::BrbLog(1, "brbProc::Initialize(): USER DATA ALLOC ERROR!");
        return -6;
    }
    dmaList_48 = ProcAlloc<DmaEntry>(allocator, 0x80);
    if (!dmaList_48) {
        mod::BrbLog(1, "brbProc::Initialize(): GLOBAL DMA LIST ALLOC ERROR!");
        return -6;
    }
    // The list the SPU kernel loads first: code, two 128-byte blocks and the user data.
    const DmaEntry entries[kDmaEntries] = {
        {0xB00, codeAddress},
        {0x80, globalsAddress},
        {0x80, static_cast<uint32_t>(reinterpret_cast<uintptr_t>(profile))},  // NOTE: PS3 address
        {kUserDataBytes, static_cast<uint32_t>(reinterpret_cast<uintptr_t>(userData_158))},  // NOTE: PS3 address
    };
    for (int i = 0; i < kDmaEntries; ++i) dmaList_48[i] = entries[i];

    spu_4 = settings.spu_8;
    allocator_8 = allocator;
    buses_38 = buses;
    registry_C = registry;
    field_10 = codeAddress;
    voices_14 = voices;
    profile_20 = profile;
    field_18 = globalsAddress;
    jobCapacity_4C = jobsPerVoice_150 * voiceCount;
    procContextA_40 = procContext_3C;
    procContextB_44 = procContext_3C + voiceCount * (kProcContextBytes / 2);
    field_154 = 0;
    field_50 = frame_54 = field_58 = field_5C = currentList_60 = 0;
    frameArg_68 = 0;
    oneShot_2C = nullptr;
    oneShotArg_30 = nullptr;
    debugFlags_6C = settings.flags_14 & 6;
    return 0;
}

// @func 0x00714248 Proc::Shutdown
void Proc::Shutdown() {
    manager_100.Shutdown();
    manager_100.RemoveJobList(0, &lists_124[0]);
    manager_100.RemoveJobList(1, &lists_124[1]);
    lists_124[0].Release();
    lists_124[1].Release();
    manager_100.Destroy();
    if (allocator_8) {
        ProcFree(allocator_8, dmaList_48);
        ProcFree(allocator_8, userData_158);
        ProcFree(allocator_8, procContext_3C);
        ProcFree(allocator_8, rackUnits_14C);
        ProcFree(allocator_8, jobEntries_0);
        allocator_8 = nullptr;
    }
    spu_4 = -1;
    registry_C = nullptr;
    field_10 = 0;
    voices_14 = nullptr;
    field_18 = field_1C = 0;
    profile_20 = nullptr;
    audits_24 = nullptr;
    frameDone_28 = nullptr;
    procContextA_40 = procContextB_44 = nullptr;
    rackUnits_14C = nullptr;
    jobCapacity_4C = field_50 = frame_54 = field_58 = field_5C = currentList_60 = 0;
    frameArg_68 = 0;
    debugFlags_6C = 0;
}

// @func 0x0071451C Proc::BeginFrame
void Proc::BeginFrame(uint32_t arg) {
    // Use the list of this frame's parity, or the other one while that is still running.
    uint32_t list = frame_54 & 1;
    if (!manager_100.IsJobListDone(list)) list ^= 1;
    lists_124[list].Reset();
    manager_100.ResetListCursors(list);
    frameArg_68 = arg;
    currentList_60 = list;
    field_50 = field_58 = 0;
    for (int bus = 0; bus < 4; ++bus)
        for (prof::ModuleCounter* m = buses_38[bus].first_0; m; m = m->next_4) m->stats_84->Flip();
}

// @func 0x00714648 Proc::EndFrame
void Proc::EndFrame(uint32_t elapsed) {
    const uint32_t previous = currentList_60 ^ 1;
    while (!manager_100.IsJobListDone(previous)) small2::SleepMicroseconds(1000);

    if (prof::g_traceEnabled)
        prof::g_profiler.audits_48.SetActiveSet(currentList_60);
    else if (audits_24)
        audits_24->SetActiveSet(currentList_60);

    if (oneShot_2C) {
        if (oneShotDelay_34 != 0) {
            --oneShotDelay_34;
        } else {
            auto* callback = oneShot_2C;
            void* arg = oneShotArg_30;
            oneShot_2C = nullptr;
            oneShotArg_30 = nullptr;
            // NOTE: also clears word +0x20 of the finished list's processing context.
            uint8_t* context = previous == 0 ? procContextA_40 : procContextB_44;
            std::memset(context + 0x20, 0, sizeof(uint32_t));
            callback(arg);
        }
    }

    --shared_80.field_C;
    shared_80.activeList_8 = static_cast<int32_t>(currentList_60);
    manager_100.SetReadyCount(1);

    if (prof::g_traceEnabled)
        prof::ProfileFrame(profile_20, previous, elapsed);
    else if (frameDone_28)
        frameDone_28(previous);
    ++frame_54;
}

}  // namespace snd::brb

namespace snd::brb {

namespace {
struct NativeProcBinding {
    uint32_t sid;
    NativeRackProc proc;
};
NativeProcBinding g_nativeProcs[128];
int g_nativeProcCount = 0;

NativeRackProc FindNativeProc(uint32_t sid) {
    for (int i = 0; i < g_nativeProcCount; ++i)
        if (g_nativeProcs[i].sid == sid) return g_nativeProcs[i].proc;
    return nullptr;
}
}  // namespace

bool RegisterNativeRackProc(uint32_t sid, NativeRackProc proc) {
    for (int i = 0; i < g_nativeProcCount; ++i) {
        if (g_nativeProcs[i].sid == sid) {
            g_nativeProcs[i].proc = proc;
            return true;
        }
    }
    if (g_nativeProcCount == static_cast<int>(sizeof(g_nativeProcs) / sizeof(g_nativeProcs[0]))) return false;
    g_nativeProcs[g_nativeProcCount++] = {sid, proc};
    return true;
}

// @func 0x007148C8 Proc::PrepareRackUnit
int32_t Proc::PrepareRackUnit(PluginInstance* unit, void* buffer, uint32_t bytes) {
    const PluginClass* cls = unit->class_18;
    const uint32_t key = unit->sid_10;
    const uint32_t* packImage = nullptr;
    uint32_t packBytes = 0, classOffset = 0;
    if (r16::LookupSample(registry_C, &key, &packImage, &packBytes, &classOffset) < 0) {
        mod::BrbLog(1, "brbProc::PrepareRackUnit(): SID 0x%X was not found in session!", key);
        return -1;
    }
    if (bytes < sizeof(RackJob)) return -1;  // port: the SPU layout never needed this check

    auto* job = new (buffer) RackJob{};
    job->unit = unit;
    job->cls = cls;
    job->packImage = packImage;
    job->packBytes = packBytes;
    job->classOffset = classOffset;
    // A class handles 1, 2 or 4 voices per packet; the original reserved one descriptor per
    // packet in the buffer, the CPU job just loops.
    job->voicesPerJob = cls->voicesPerJob_230 > 1 ? cls->voicesPerJob_230 : 1;
    job->packets = 1;
    const uint32_t jobBytes = (sizeof(RackJob) + 15) & ~15u;
    job->scratch = bytes > jobBytes ? static_cast<uint8_t*>(buffer) + jobBytes : nullptr;
    job->scratchBytes = bytes > jobBytes ? bytes - jobBytes : 0;
    unit->job_84 = job;
    return 0;
}

bool RunRackUnit(PluginInstance* unit, uint32_t frame) {
    RackJob* job = unit->job_84;
    if (!job) return false;
    const NativeRackProc proc = FindNativeProc(unit->sid_10);
    if (!proc) return false;
    for (uint32_t packet = 0; packet < job->packets; ++packet) proc(*job, packet, frame);
    return true;
}

}  // namespace snd::brb

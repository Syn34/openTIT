#include "WwsJob.h"

#include <atomic>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <thread>

namespace snd::wws {

namespace {

// The port has no SPURS instance: workloads never run, so every wait finishes at once.
WorkloadInfo QueryWorkload(SpursHost* /*spurs*/, int32_t /*workloadId*/) {
    return WorkloadInfo{false, false};
}

// SPU policy module image and its size rounded up to 128 bytes.
// NOTE: the image lives in the PS3 executable (0x00F02100, 0x2FD0 bytes); the port has no
// SPU code to load, so it is only an identifying pointer.
const uint8_t kPolicyModuleImage[16] = {};

// @func 0x0071A1F4 PolicyModuleImage
const uint8_t* PolicyModuleImage() { return kPolicyModuleImage; }
// @func 0x0071A200 PolicyModuleSize
uint32_t PolicyModuleSize() { return (0x2FD0 + 0x7F) & ~0x7Fu; }

void SpinWait() { std::this_thread::yield(); }

constexpr int kSpuCursorCount = 6;
constexpr uint16_t kCursorIdle = 0xFFFF;

// Index of the list's terminating entry (first entry with valid == 0).
uint32_t ListEnd(const JobSharedBlock* shared, int index) {
    uint32_t entry = shared->cursors_40[index].next_0;
    while (shared->entries_30[index][entry].valid != 0) ++entry;
    return entry;
}

// Lowest position any consumer of the list has reached.
uint32_t SlowestCursor(const JobListCursors& cursors) {
    uint32_t slowest = cursors.grabbed_2;
    for (int i = 0; i < kSpuCursorCount; ++i)
        if (cursors.spuCursor_4[i] < slowest) slowest = cursors.spuCursor_4[i];
    return slowest;
}

// Is the policy module still inside the workload while working on `index`?
bool WorkloadStillOnList(const JobManager* manager, int index, bool blocking) {
    if (manager->shared_0->activeList_8 != index) return false;
    while (manager->spurs_4 != nullptr) {
        WorkloadInfo info = QueryWorkload(manager->spurs_4, manager->workloadId_8);
        if (info.hasContention) {
            if (!blocking) return true;
            SpinWait();
            continue;
        }
        info = QueryWorkload(manager->spurs_4, manager->workloadId_8);
        if (!info.isRunning || !blocking) return info.isRunning;
        SpinWait();
    }
    return false;
}

struct SpuModuleSlot {
    const uint32_t* image;
    std::atomic<int32_t> refs;
    char name[32];
};

// 0x011DCAB8: 32 registered SPU job modules.
SpuModuleSlot g_spuModules[32];

} // namespace

// GUID that the SPU module carries in the immediates of its first four instructions.
uint64_t ModuleGuid(const uint32_t* image) {
    uint32_t hi = ((image[0] << 7) & 0xFFFF0000u) | ((image[1] >> 9) & 0xFFFFu);
    uint32_t lo = ((image[2] << 7) & 0xFFFF0000u) | ((image[3] >> 9) & 0xFFFFu);
    return (uint64_t(hi) << 32) | lo;
}

// @func 0x00719D58 Log
void Log(const char* fmt, ...) {
    va_list args;
    va_start(args, fmt);
    std::vprintf(fmt, args);
    va_end(args);
}

// ---- job lists ---------------------------------------------------------------------------

// @func 0x00719C04 JobList::Init
void JobList::Init(JobEntry* buffer, uint32_t bytes) {
    entries_0 = buffer;
    capacity_4 = bytes / sizeof(JobEntry);
    writeIndex_8 = 0;
    manager_C = nullptr;
    index_10 = -1;
    std::memset(buffer, 0, (bytes / 128) * 128);
}

// @func 0x00719BCC JobList::Reset
void JobList::Reset() {
    writeIndex_8 = 0;
    std::memset(entries_0, 0, (capacity_4 * sizeof(JobEntry) / 128) * 128);
}

// @func 0x00719C58 JobList::Release
void JobList::Release() { entries_0 = nullptr; }

// @func 0x00719C64 JobList::AddJob
uint32_t JobList::AddJob(uint32_t descriptor, uint32_t size) {
    std::atomic_thread_fence(std::memory_order_release);
    entries_0[writeIndex_8] = JobEntry{uint16_t((size & 0xFFF) | (kJobEntryJob << 12)), 1,
                                       descriptor};
    std::atomic_thread_fence(std::memory_order_release);
    return ++writeIndex_8;
}

// @func 0x00719CD0 JobList::AddCommand
uint32_t JobList::AddCommand(uint32_t descriptor, uint32_t size) {
    std::atomic_thread_fence(std::memory_order_release);
    entries_0[writeIndex_8] = JobEntry{uint16_t((size & 0xFFF) | (kJobEntryCommand << 12)), 1,
                                       descriptor};
    std::atomic_thread_fence(std::memory_order_release);
    return ++writeIndex_8;
}

// @func 0x00719D38 JobList::AttachTo
void JobList::AttachTo(JobManager* manager, int32_t index) {
    manager_C = manager;
    index_10 = index;
}

// @func 0x00719D44 JobList::Detach
void JobList::Detach() {
    manager_C = nullptr;
    index_10 = -1;
}

// ---- job manager -------------------------------------------------------------------------

// @func 0x00719268 JobManager::ResetListCursors
void JobManager::ResetListCursors(int index) {
    JobListCursors& cursors = shared_0->cursors_40[index];
    std::atomic_thread_fence(std::memory_order_release);
    for (uint16_t& cursor : cursors.spuCursor_4) cursor = kCursorIdle;
    std::atomic_thread_fence(std::memory_order_release);
    cursors.next_0 = 0;
    cursors.grabbed_2 = 0;
    std::atomic_thread_fence(std::memory_order_release);
}

// @func 0x007192B8 JobManager::Init
void JobManager::Init(JobSharedBlock* shared, const char* name) {
    shared_0 = shared;
    std::memset(shared, 0, sizeof(JobSharedBlock));
    shared->policyModule_0 = PolicyModuleImage();
    shared->policyModuleSize_4 = PolicyModuleSize();
    shared->activeList_8 = 0;
    shared->field_C = 0;
    for (int i = 0; i < 4; ++i) {
        ResetListCursors(i);
        shared->listState_24[i] = 0;
        shared->lastEntry_28[i] = 0;
    }
    std::strncpy(name_14, name ? name : "no name", sizeof(name_14));
}

// @func 0x0071941C JobManager::Destroy
void JobManager::Destroy() {
    shared_0 = nullptr;
    maxContention_C = -1;
}

// @func 0x007199E4 JobManager::CreateWorkload
void JobManager::CreateWorkload(SpursHost* spurs, const uint8_t* /*priorities*/,
                                int32_t maxContention, int32_t priorityTableSize,
                                AuditManager* audits) {
    if (priorityTableSize != 16) {
        // The original asserts (jobarraycontainer.cpp line 0xF0) and traps here.
        Log("Application thinks baseAddr is 0x%X, Library thinks it's 0x%X\n",
            priorityTableSize, 16);
        Log("Assertion failed at %s(%d): %s\n", "jobarraycontainer.cpp", 0xF0, "");
    }
    // The original adds a SPURS workload (policy module + shared block, with the audit
    // buffer address in the upper half of the argument) named after the manager, asks for an
    // idle SPU and installs the exception handler when one is registered. Without SPURS the
    // port only records the parameters.
    spurs_4 = spurs;
    maxContention_C = maxContention;
    workloadId_8 = 0;
    if (audits != nullptr) audits->AttachManager(this);
}

// @func 0x00719948 JobManager::Shutdown
void JobManager::Shutdown() {
    // cellSpursShutdownWorkload / WaitForWorkloadShutdown / RemoveWorkload (retried while
    // busy) in the original.
    spurs_4 = nullptr;
    workloadId_8 = -1;
    maxContention_C = -1;
}

// @func 0x00719430 JobManager::AddJobList
void JobManager::AddJobList(int index, JobList* list) {
    ResetListCursors(index);
    shared_0->listState_24[index] = 0;
    shared_0->lastEntry_28[index] = uint16_t(list->capacity_4 - 1);
    shared_0->entries_30[index] = list->entries_0;
    list->AttachTo(this, index);
}

// @func 0x007194F4 JobManager::WaitForJobList
void JobManager::WaitForJobList(int index) {
    if (spurs_4 == nullptr) {
        // PC: there are no SPU consumers, so nothing would ever advance the cursors. The
        // job payloads are SPU programs with no PPU equivalent; retire every queued entry
        // at once so the caller can reuse the list instead of spinning forever.
        JobListCursors& cursors = shared_0->cursors_40[index];
        uint32_t end = ListEnd(shared_0, index);
        cursors.next_0 = uint16_t(end);
        cursors.grabbed_2 = uint16_t(end);
        std::atomic_thread_fence(std::memory_order_release);
        return;
    }
    // Wait until every consumer has moved past the end of the list, and the end did not move
    // meanwhile.
    for (;;) {
        uint32_t end = ListEnd(shared_0, index);
        while (end > SlowestCursor(shared_0->cursors_40[index])) SpinWait();
        std::atomic_thread_fence(std::memory_order_acquire);
        if (ListEnd(shared_0, index) == end) break;
    }
    std::atomic_thread_fence(std::memory_order_acquire);
    WorkloadStillOnList(this, index, true);
}

// @func 0x007197A8 JobManager::IsJobListDone
bool JobManager::IsJobListDone(int index) {
    uint32_t end = ListEnd(shared_0, index);
    if (end > SlowestCursor(shared_0->cursors_40[index])) return false;
    if (ListEnd(shared_0, index) != end) return false;
    std::atomic_thread_fence(std::memory_order_acquire);
    return !WorkloadStillOnList(this, index, false);
}

// @func 0x0071969C JobManager::RemoveJobList
void JobManager::RemoveJobList(int index, JobList* list) {
    WaitForJobList(index);
    list->Detach();
    shared_0->entries_30[index] = nullptr;
    shared_0->lastEntry_28[index] = 0;
    shared_0->listState_24[index] = 0;
    ResetListCursors(index);
}

// SetReadyCount (0x00719774) has no job on the PC, see docs/not_needed_on_pc.tsv.
void JobManager::SetReadyCount(uint32_t /*count*/) {
    // cellSpursReadyCountStore(spurs, workload, count): nothing to wake in the port.
}

// ---- audits --------------------------------------------------------------------------

// @func 0x00718BFC AuditManager::Init
void AuditManager::Init() {
    buffer_0 = nullptr;
    areaBytes_4 = 0;
    spurs_8 = nullptr;
    tableCount_18C = 0;
    spuCount_190 = -1;
    setCount_194 = -1;
    freeIds_198 = 0x1FFF;
    for (int i = 0; i < 6; ++i) {
        spuEnabled_19C[i] = 0;
        spuState_1BC[i] = 0;
    }
    for (JobManager*& manager : managers_DD8) manager = nullptr;
    // The job manager's own events occupy ids 0..0xA5.
    tables_C[tableCount_18C++] = AuditTextTable{0, kJobAuditCount, "WwsJob_", kJobAuditNames};
}

// Two constructor entry points that only run Init.
// @func 0x00718D6C AuditManagerConstruct
void AuditManagerConstruct(AuditManager* audits) { audits->Init(); }
// @func 0x00718E88 AuditManagerConstructDefault
void AuditManagerConstructDefault(AuditManager* audits) { audits->Init(); }

// @func 0x00718DC0 AuditManager::InitBuffers
void AuditManager::InitBuffers(AuditBuffer* buffer, uint32_t bytes, int32_t spuCount,
                               int32_t setCount) {
    spuCount_190 = spuCount;
    setCount_194 = setCount;
    uint32_t areaBytes = 0;
    if (buffer != nullptr)
        areaBytes = ((bytes - 0x100) / uint32_t(spuCount * setCount)) & ~0x7Fu;
    buffer_0 = buffer;
    areaBytes_4 = 0;
    if (buffer == nullptr) return;
    buffer->areaBytes_30 = areaBytes;
    buffer->enabled_0 = 0;
    buffer->mode_10 = 0;
    buffer->activeArea_20 = 0;
    for (int32_t i = 0; i < spuCount * setCount; ++i) buffer->headers_40[i].count = 0;
}

// @func 0x00718D8C AuditManager::SetActiveSet
void AuditManager::SetActiveSet(uint32_t set) { buffer_0->activeArea_20 = set * spuCount_190; }

// @func 0x00718DA0 AuditManager::SetMode
void AuditManager::SetMode(uint8_t mode) { buffer_0->mode_10 = mode; }

// @func 0x00718DB0 AuditManager::SetEnabled
void AuditManager::SetEnabled(uint8_t enabled) { buffer_0->enabled_0 = enabled; }

// Hands out `count` audit ids from the top of the id space; returns the first one.
// @func 0x007191D0 AuditManager::AllocateIds
uint16_t AuditManager::AllocateIds(uint32_t count) {
    freeIds_198 -= count;
    return uint16_t(freeIds_198);
}

// Marks every area of `set` as empty once the SPUs are done writing it.
// @func 0x007191E4 AuditManager::ClearSet
void AuditManager::ClearSet(uint32_t set) {
    for (int32_t spu = 0; spu < spuCount_190; ++spu) {
        volatile int32_t& count = buffer_0->headers_40[set * spuCount_190 + spu].count;
        while (count == -1) SpinWait();
        count = 0;
    }
}

// @func 0x00719238 AuditManager::AttachManager
void AuditManager::AttachManager(JobManager* manager) {
    managers_DD8[manager->workloadId_8] = manager;
    if (spurs_8 == nullptr) spurs_8 = manager->spurs_4;
}

// @func 0x00718EA8 AuditManager::PrintArea
void AuditManager::PrintArea(uint32_t set, uint32_t spu, uint32_t maxRecords,
                             const AuditCallback* callback, bool verbose, void* user) {
    uint32_t area = set * spuCount_190 + spu;
    volatile int32_t& header = buffer_0->headers_40[area].count;
    while (header == -1) SpinWait();
    int32_t remaining = header;

    const uint8_t* begin = reinterpret_cast<const uint8_t*>(buffer_0) + 0x100 +
                           areaBytes_4 * area;
    const uint8_t* end = begin + (areaBytes_4 & ~7u);
    if (maxRecords == 0) return;
    if (remaining == 0) {
        if (verbose) Log("No audits to print for SPU%d\n", spu);
        return;
    }
    if (verbose)
        Log("Printing Audits buffer for SPU%d (baseTime=0x%08X):\n", spu,
            *reinterpret_cast<const uint32_t*>(begin));

    const uint8_t* at = begin;
    uint32_t printed = 0;
    while (at < end && remaining != 0) {
        const AuditRecord* record = reinterpret_cast<const AuditRecord*>(at);
        uint32_t numData = record->idAndCount >> 13;
        uint32_t id = record->idAndCount & 0x1FFF;
        bool inlineCount = true;
        if (numData == 7) {
            inlineCount = false;
            numData = record->extendedCount;
        }
        const uint8_t* next = at + 8 + numData * 8;
        if (next > end) {
            if (verbose) Log("***NOTE: SPU%d Audit buffer overflowed.  Data lost.\n", spu);
            break;
        }
        if (id != 0)
            (*callback)(this, spu, id, record->time, inlineCount, record->extendedCount,
                        numData, reinterpret_cast<const uint64_t*>(at + 8), user);
        at = next;
        ++printed;
        remaining -= int32_t(numData) + 1;
        if (printed >= maxRecords) return;
    }
    if (at == end && verbose)
        Log("***NOTE: SPU%d Audit buffer filled.  Data may have been lost.\n", spu);
}

// @func 0x007190F8 AuditManager::PrintSet
void AuditManager::PrintSet(uint32_t set, const AuditCallback* callback, bool verbose,
                            void* user) {
    if (verbose) Log("Processing audit buffer (0x%X)\n", unsigned(uintptr_t(buffer_0)));
    for (int32_t spu = 0; spu < spuCount_190; ++spu)
        PrintArea(set, uint32_t(spu), 0xFFFFFFFFu, callback, verbose, user);
}

// ---- SPU module registry -------------------------------------------------------------

// Checks the module header: GUID-carrying `ila` instructions, 0xC0DEC0DE magic, a supported
// header version and 16-byte aligned sections.
// @func 0x00719F68 IsValidSpuModule
bool IsValidSpuModule(const SpuModuleRef& module) {
    const uint32_t* image = module.image;
    if (image == nullptr || module.bytes <= 0x30) return false;
    if (image[8] != 0xC0DEC0DEu) return false;
    static const uint32_t kOpcodes[4] = {0x42000002, 0x42000082, 0x42000102, 0x42000182};
    constexpr uint32_t kImmediateBits = 0x01FFFE00;   // bits 7..22 (big-endian numbering)
    bool anyGuidBits = false;
    for (int i = 0; i < 4; ++i) {
        if ((image[i] & ~kImmediateBits) != kOpcodes[i]) return false;
        if (image[i] & kImmediateBits) anyGuidBits = true;
    }
    if (!anyGuidBits) return false;
    uint32_t version = image[11] & 0x7FFFFFFF;
    if (version < 4 || version > 5) return false;
    return (image[5] & 0xF) == 0 && (image[6] & 0xF) == 0;
}

// Empty registry hook kept by the original next to the module functions.
// NOTE: called before module registration by the audio job setup; purpose unknown (a
// compiled-out lock or debug hook).
// @func 0x00719F64 SpuModuleRegistryHook
void SpuModuleRegistryHook() {}

// @func 0x0071A080 RegisterSpuModule
void RegisterSpuModule(SpuModuleRef* module, const uint32_t* image, uint32_t bytes,
                       const char* name) {
    module->image = image;
    module->bytes = bytes;
    IsValidSpuModule(*module);   // only asserted in debug builds
    for (SpuModuleSlot& slot : g_spuModules)
        if (slot.image == image) {
            slot.refs.fetch_add(1);
            return;
        }
    for (SpuModuleSlot& slot : g_spuModules)
        if (slot.image == nullptr) {
            slot.refs = 1;
            slot.image = image;
            std::strncpy(slot.name, name ? name : "No name", sizeof(slot.name));
            return;
        }
}

// @func 0x0071A180 UnregisterSpuModule
void UnregisterSpuModule(const SpuModuleRef* module) {
    if (module->image == nullptr) return;
    for (SpuModuleSlot& slot : g_spuModules)
        if (slot.image == module->image) {
            if (slot.refs.fetch_sub(1) == 1) slot.image = nullptr;
            return;
        }
}

// @func 0x00719DB0 FindSpuModuleName
bool FindSpuModuleName(uint64_t guid, char* name, size_t nameBytes) {
    for (SpuModuleSlot& slot : g_spuModules)
        if (slot.image != nullptr && ModuleGuid(slot.image) == guid) {
            std::strncpy(name, slot.name, nameBytes);
            return true;
        }
    name[0] = '\0';
    return false;
}

// @func 0x00719E7C GetSpuModuleInfo
bool GetSpuModuleInfo(uint32_t index, uint64_t* guid, char* name, size_t nameBytes,
                      const uint32_t** image) {
    if (index >= 32 || g_spuModules[index].image == nullptr) {
        *image = nullptr;
        *guid = 0;
        name[0] = '\0';
        return false;
    }
    const SpuModuleSlot& slot = g_spuModules[index];
    *image = slot.image;
    *guid = ModuleGuid(slot.image);
    std::strncpy(name, slot.name, nameBytes);
    return true;
}

// ---- SPU exception report ------------------------------------------------------------

namespace {

const char* SpuExceptionName(uint32_t cause) {
    struct Cause { uint32_t bit; const char* name; };
    static const Cause kCauses[] = {
        {0x800, "SYS_SPU_EXCEPTION_UNKNOWN_SIGNAL"}, {0x400, "SYS_SPU_EXCEPTION_HALT"},
        {0x200, "SYS_SPU_EXCEPTION_STOP_BREAK"},     {0x100, "SYS_SPU_EXCEPTION_STOP_CALL"},
        {0x020, "SYS_SPU_EXCEPTION_MFC_STORAGE"},    {0x010, "SYS_SPU_EXCEPTION_MFC_SEGMENT"},
        {0x008, "SYS_SPU_EXCEPTION_MFC_FIR"},        {0x004, "SYS_SPU_EXCEPTION_SPU_ERROR"},
        {0x002, "SYS_SPU_EXCEPTION_DMA_COMMAND"},    {0x001, "SYS_SPU_EXCEPTION_DMA_ALIGNMENT"},
    };
    if (cause == 0) return "SYS_SPU_EXCEPTION_NO_VALUE";
    for (const Cause& c : kCauses)
        if (cause & c.bit) return c.name;
    return nullptr;
}

} // namespace

// @func 0x0071A214 ReportSpuException
// The original is the SPURS exception handler installed by CreateWorkload: it dumps the
// faulting SPU's local store around $NPC, the policy-module / job-module headers, the SPURS
// info, every job list of the manager (cursors and disassembled job headers) and the
// registered SPU modules. The port never runs SPU code, so there is no local store to read;
// this version reports the fault and the PPU-visible job manager state in the same layout.
void ReportSpuException(SpursHost* /*spurs*/, const SpuExceptionInfo& info,
                        JobManager* manager) {
    Log("Start of WwsJobExceptionHandlerCallback()\n");
    uint32_t npc = info.npc & ~1u;
    if (info.npc & 1)
        Log("$NPC = 0x%X [Interrupts Enabled]\n", npc);
    else
        Log("$NPC = 0x%X\n", npc);

    if (const char* name = SpuExceptionName(info.cause)) {
        Log("%s:\n", name);
        if (info.cause & 0x010) Log("MFC_DAR ?= 0x%016llX\n", (unsigned long long)info.option);
        if (info.cause & 0xF00)
            Log("SPU_Status ?= 0x%08X_%08X\n", uint32_t(info.option >> 32), uint32_t(info.option));
    } else {
        Log("unknown cause(%d), option=0%16llX\n", info.cause, (unsigned long long)info.option);
    }

    if (manager != nullptr && manager->shared_0 != nullptr) {
        const JobSharedBlock* shared = manager->shared_0;
        Log("JobArrayContainer.m_name                           = \"%s\"\n", manager->name_14);
        for (int list = 0; list < 4; ++list) {
            const JobListCursors& cursors = shared->cursors_40[list];
            Log("JobArray[%d].m_numJobsTaken                         = %d\n", list, cursors.grabbed_2);
            Log("JobArray[%d].m_numJobsInArrayHint                   = %d\n", list,
                shared->lastEntry_28[list] + 1);
            const JobEntry* entries = shared->entries_30[list];
            if (entries == nullptr) continue;
            Log("All JobHeaders in JobArray[%d]:\n", list);
            for (uint32_t i = 0; i <= shared->lastEntry_28[list] && entries[i].valid != 0; ++i)
                Log("JobArray[%d].m_jobHeader[%d]                         = 0x%08X_%08X\n", list,
                    i, uint32_t(entries[i].header) << 16 | entries[i].valid,
                    entries[i].descriptor);
        }
    }

    Log("All known SPU modules:\n");
    for (uint32_t i = 0; i < 32; ++i) {
        uint64_t guid = 0;
        char name[32];
        const uint32_t* image = nullptr;
        if (GetSpuModuleInfo(i, &guid, name, sizeof(name), &image))
            Log("GUID[0x%08X_%08X] = EA[0x%08X] \"%s\"\n", uint32_t(guid >> 32), uint32_t(guid),
                uint32_t(reinterpret_cast<uintptr_t>(image)), name);
    }
    Log("End of WwsJobExceptionHandlerCallback()\n");
}

} // namespace snd::wws

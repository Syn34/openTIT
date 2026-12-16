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

// SPU policy module image and its size rounded up to 128 bytes (0x0071A1F4 / 0x0071A200).
// NOTE: the image lives in the PS3 executable (0x00F02100, 0x2FD0 bytes); the port has no
// SPU code to load, so it is only an identifying pointer.
const uint8_t kPolicyModuleImage[16] = {};
constexpr uint32_t kPolicyModuleBytes = (0x2FD0 + 0x7F) & ~0x7Fu;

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

// GUID that the SPU module carries in the immediates of its first four instructions.
uint64_t ModuleGuid(const uint32_t* image) {
    uint32_t hi = ((image[0] << 7) & 0xFFFF0000u) | ((image[1] >> 9) & 0xFFFFu);
    uint32_t lo = ((image[2] << 7) & 0xFFFF0000u) | ((image[3] >> 9) & 0xFFFFu);
    return (uint64_t(hi) << 32) | lo;
}

} // namespace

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
    shared->policyModule_0 = kPolicyModuleImage;
    shared->policyModuleSize_4 = kPolicyModuleBytes;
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

// @func 0x00719774 JobManager::SetReadyCount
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

} // namespace snd::wws

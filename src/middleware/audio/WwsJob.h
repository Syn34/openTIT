// PPU side of the WWS job manager that the Sony audio library uses to run its mixing jobs
// as a SPURS workload: the job manager / job list objects, the SPU audit buffers and the
// registry of SPU job modules.
//
// The port has no SPUs: the structures shared with the SPU policy module are kept so the
// audio code can fill and drain them the same way, and the SPURS calls go through the small
// SpursHost shim below (which reports "no workload running").
#pragma once

#include <cstddef>
#include <cstdint>

namespace snd::wws {

// ---- SPURS host shim -------------------------------------------------------------------

// Stand-in for the cellSpurs instance the workload is added to.
struct SpursHost;

struct WorkloadInfo {
    bool hasContention;   // byte 0x23 of CellSpursWorkloadInfo: SPUs still inside the workload
    bool isRunning;       // byte 0x20: workload state != idle
};

// ---- job lists ---------------------------------------------------------------------------

enum JobEntryType : uint16_t { kJobEntryJob = 0, kJobEntryCommand = 1 };

// One 8-byte job list entry: header (bits 0-11 descriptor size, 12-15 type), a "valid"
// marker (0 terminates the list) and the descriptor's 32-bit address.
struct JobEntry {
    uint16_t header;
    uint16_t valid;
    uint32_t descriptor;   // NOTE: PS3 effective address of the job descriptor
};

// Consumption cursors of one job list inside the shared block (0x10 bytes).
struct JobListCursors {
    uint16_t next_0;           // first entry of the list
    uint16_t grabbed_2;        // entries handed out by the policy module
    uint16_t spuCursor_4[6];   // per-SPU progress; 0xFFFF = SPU idle
};

// Block shared with the SPU policy module (0x80 bytes, 128-byte aligned).
struct JobSharedBlock {
    const void* policyModule_0;
    uint32_t policyModuleSize_4;
    int32_t activeList_8;           // list the policy module is working on
    uint32_t field_C;
    uint8_t pad_10[0x14];
    uint8_t listState_24[4];
    uint16_t lastEntry_28[4];       // entry count - 1
    JobEntry* entries_30[4];
    JobListCursors cursors_40[4];
};

struct JobManager;

struct JobList {
    JobEntry* entries_0;
    uint32_t capacity_4;
    uint32_t writeIndex_8;
    JobManager* manager_C;
    int32_t index_10;

    void Init(JobEntry* buffer, uint32_t bytes);
    void Reset();
    void Release();
    uint32_t AddJob(uint32_t descriptor, uint32_t size);
    uint32_t AddCommand(uint32_t descriptor, uint32_t size);
    void AttachTo(JobManager* manager, int32_t index);
    void Detach();
};

struct JobManager {
    JobSharedBlock* shared_0;
    SpursHost* spurs_4;
    int32_t workloadId_8;
    int32_t maxContention_C;
    uint32_t auditsEnabled_10;
    char name_14[16];

    void Init(JobSharedBlock* shared, const char* name);
    void Destroy();
    void CreateWorkload(SpursHost* spurs, const uint8_t* priorities, int32_t maxContention,
                        int32_t priorityTableSize, struct AuditManager* audits);
    void Shutdown();
    void ResetListCursors(int index);
    void AddJobList(int index, JobList* list);
    void WaitForJobList(int index);
    bool IsJobListDone(int index);
    void RemoveJobList(int index, JobList* list);
    void SetReadyCount(uint32_t count);
};

// ---- audits --------------------------------------------------------------------------

constexpr int kJobAuditCount = 0xA6;
extern const char* const kJobAuditNames[kJobAuditCount];

// Header of one per-SPU audit area (16 bytes); count -1 = being written by the SPU.
struct AuditAreaHeader {
    int32_t count;
    uint32_t pad[3];
};

// Audit memory block handed to the SPUs: control words, area headers, then the areas.
struct AuditBuffer {
    uint32_t enabled_0;
    uint32_t pad_4[3];
    uint32_t mode_10;
    uint32_t pad_14[3];
    uint32_t activeArea_20;
    uint32_t pad_24[3];
    uint32_t areaBytes_30;
    uint32_t pad_34[3];
    AuditAreaHeader headers_40[12];
    // areas start at +0x100
};

// One record: 32-bit time, then id (low 13 bits) and inline data count (top 3 bits, 7 =
// count in `extendedCount`), then the data words.
struct AuditRecord {
    uint32_t time;
    uint16_t idAndCount;
    uint16_t extendedCount;
};

struct AuditTextTable {
    uint16_t firstId;
    uint16_t count;
    const char* prefix;
    const char* const* names;
};

using AuditCallback = void (*)(struct AuditManager* audits, uint32_t spu, uint32_t id,
                               uint32_t time, bool inlineCount, uint16_t extendedCount,
                               uint32_t numData, const uint64_t* data, void* user);

struct AuditManager {
    AuditBuffer* buffer_0;
    uint32_t areaBytes_4;
    SpursHost* spurs_8;
    AuditTextTable tables_C[32];
    uint32_t tableCount_18C;
    int32_t spuCount_190;
    int32_t setCount_194;
    uint32_t freeIds_198;
    uint8_t spuEnabled_19C[6];
    uint8_t pad_1A2[0x1A];
    uint32_t spuState_1BC[6];
    uint8_t pad_1D4[0xC04];
    JobManager* managers_DD8[32];   // by workload id

    void Init();
    void InitBuffers(AuditBuffer* buffer, uint32_t bytes, int32_t spuCount, int32_t setCount);
    void SetActiveSet(uint32_t set);
    void SetMode(uint8_t mode);
    void SetEnabled(uint8_t enabled);
    uint16_t AllocateIds(uint32_t count);
    void ClearSet(uint32_t set);
    void AttachManager(JobManager* manager);
    void PrintArea(uint32_t set, uint32_t spu, uint32_t maxRecords, const AuditCallback* callback,
                   bool verbose, void* user);
    void PrintSet(uint32_t set, const AuditCallback* callback, bool verbose, void* user);
};

void AuditManagerConstruct(AuditManager* audits);
void AuditManagerConstructDefault(AuditManager* audits);

// ---- SPU module registry -------------------------------------------------------------

struct SpuModuleRef {
    const uint32_t* image;
    uint32_t bytes;
};

// GUID that an SPU module image carries in the immediates of its first four instructions.
uint64_t ModuleGuid(const uint32_t* image);
bool IsValidSpuModule(const SpuModuleRef& module);
void RegisterSpuModule(SpuModuleRef* module, const uint32_t* image, uint32_t bytes,
                       const char* name);
void UnregisterSpuModule(const SpuModuleRef* module);
bool FindSpuModuleName(uint64_t guid, char* name, size_t nameBytes);
bool GetSpuModuleInfo(uint32_t index, uint64_t* guid, char* name, size_t nameBytes,
                      const uint32_t** image);
void SpuModuleRegistryHook();

// ---- SPU exception report ------------------------------------------------------------

// CellSpursExceptionInfo: faulting SPU thread, next program counter (bit 0 = interrupts
// enabled), SYS_SPU_EXCEPTION_* cause bits and the cause-specific option word.
struct SpuExceptionInfo {
    uint32_t spuThread;
    uint32_t npc;
    uint32_t cause;
    uint64_t option;
};

void ReportSpuException(SpursHost* spurs, const SpuExceptionInfo& info, JobManager* manager);

// printf used for every job-manager message (0x00719D58).
void Log(const char* fmt, ...);

} // namespace snd::wws

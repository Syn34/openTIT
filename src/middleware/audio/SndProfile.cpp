// See SndProfile.h.
#include "middleware/audio/SndProfile.h"

#include <cstdio>
#include <cstring>
#include <string>

#include "middleware/audio/SndModules.h"
#include "middleware/audio/SndRound16.h"


namespace snd::prof {

bool g_traceEnabled = false;
Profiler g_profiler;

namespace {
constexpr int kMaxTraceFiles = 16;
constexpr int kMaxColumns = 32;

struct TraceFile {
    char tag[8];
    uint32_t lineLimit;
    uint32_t linesWritten;
    std::FILE* file;
};
struct TraceState {
    TraceFile files[kMaxTraceFiles] = {};
    int count = 0;
    int current = 0;
    int columns = 0;
    std::string header;  // column names of the line being built
    std::string line;    // values of the line being built
};
TraceState g_trace;

std::string TagString(const char (&name)[8]) { return std::string(name, strnlen(name, 8)); }

void AddColumn(const TraceRecord& record, const char* valueText) {
    g_trace.header += TagString(record.name) + ",";
    g_trace.line += valueText;
    ++g_trace.columns;
}

void BeginTrace(const TraceRecord& record) {
    int found = -1;
    for (int i = 0; i < g_trace.count; ++i)
        if (std::memcmp(g_trace.files[i].tag, record.name, 8) == 0) found = i;
    if (found >= 0) {
        g_trace.current = found;
    } else if (g_trace.count < kMaxTraceFiles) {
        TraceFile& file = g_trace.files[g_trace.count];
        std::memcpy(file.tag, record.name, 8);
        file.lineLimit = record.lineLimit;
        file.linesWritten = 0;
        const std::string path = "/app_home/" + TagString(record.name) + ".csv";  // NOTE: PS3 host path
        file.file = std::fopen(path.c_str(), "w");
        if (file.file)
            std::printf("Dumping %d lines to '%s'\n", static_cast<int>(file.lineLimit), path.c_str());
        else
            std::printf("Unable to open audit trace file (%s) for writing!\n", path.c_str());
        g_trace.current = g_trace.count++;
    }
    g_trace.columns = 0;
    g_trace.header.clear();
    g_trace.line.clear();
}

void EndLine() {
    TraceFile& file = g_trace.files[g_trace.current];
    if (!file.file || file.linesWritten >= file.lineLimit) return;
    if (file.linesWritten == 0) std::fprintf(file.file, "%s\n", g_trace.header.c_str());
    std::fprintf(file.file, "%s\n", g_trace.line.c_str());
    if (++file.linesWritten == file.lineLimit) {
        std::printf("File trace finished! (%d lines)\n", static_cast<int>(file.linesWritten));
        std::fclose(file.file);
        file.file = nullptr;
    }
}
}  // namespace

// @func 0x007112EC TraceEvent
bool TraceEvent(TraceKind kind, int16_t value, const TraceRecord& record) {
    if (!g_traceEnabled) return false;
    char text[32];
    bool known = true;
    switch (kind) {
        case TraceKind::Begin: BeginTrace(record); break;
        case TraceKind::EndLine: EndLine(); break;
        case TraceKind::Print: std::printf("%s\n", TagString(record.name).c_str()); break;
        case TraceKind::Int:
            std::snprintf(text, sizeof text, "%d,", record.intValue);
            AddColumn(record, text);
            break;
        case TraceKind::SignedInt:
            std::snprintf(text, sizeof text, "%+d,", record.intValue);
            AddColumn(record, text);
            break;
        case TraceKind::Float:
            std::snprintf(text, sizeof text, "%+f,", static_cast<double>(record.floatValue));
            AddColumn(record, text);
            break;
        case TraceKind::Short:
            std::snprintf(text, sizeof text, "%+d,", static_cast<int>(value));
            AddColumn(record, text);
            break;
        default: known = false; break;
    }
    if (g_trace.columns > kMaxColumns)
        std::printf("Warning: Did you forget to use BRB_MULTI_TRACE_END()?!?!\n");
    return known;
}

// Static initializer of the profiler block.
// @func 0x00711BC0 Profiler::Init
void Profiler::Init() {
    wws::AuditManagerConstruct(&audits_48);
    current_40 = nullptr;
    lastTime_28 = 0;
    // NOTE: 3.2 GHz core clock over the PS3 time base; kept as a ratio of the two.
    cyclesPerTick_3C = static_cast<uint32_t>(3200000000ull / 79800000ull);
    stage_0 = savedStage_4 = 0;
    for (uint64_t& ticks : stageTicks_8) ticks = 0;
    field_2C = field_30 = field_34 = 0;
    modulesEntered_38 = 0;
}

void Profiler::Charge(uint32_t time) {
    const uint64_t delta = static_cast<uint32_t>(time - lastTime_28);
    stageTicks_8[stage_0] += delta;
    if (stage_0 == 3 && current_40) current_40->ticks_68 += delta;
    lastTime_28 = time;
}

// @func 0x00711900 Profiler::Event
bool Profiler::Event(uint16_t op, uint32_t time, uint16_t arg, const TraceRecord& record,
                     const ProfileContext& context) {
    if (!g_traceEnabled) return false;
    switch (op) {
        case 3:   // remember the stage, then enter stage 2
            savedStage_4 = stage_0;
            [[fallthrough]];
        case 1: case 8: case 12: case 14: case 16:
            Charge(time);
            stage_0 = 2;
            return true;
        case 2: case 11: case 13: case 15:
            Charge(time);
            stage_0 = 1;
            return true;
        case 4: {  // back to the remembered stage (module time is not charged here)
            const uint64_t delta = static_cast<uint32_t>(time - lastTime_28);
            stageTicks_8[stage_0] += delta;
            lastTime_28 = time;
            stage_0 = savedStage_4;
            savedStage_4 = 0;
            return true;
        }
        case 7:   // enter module `arg`
            Charge(time);
            stage_0 = 3;
            current_40 = context.owner->table_18->counters_14C[arg * 2 + context.slot];
            ++modulesEntered_38;
            return true;
        default:
            return TraceEvent(static_cast<TraceKind>(op - context.owner->eventBase_0),
                              static_cast<int16_t>(arg), record);
    }
}

float g_totalLoadPercent = 0.0f;

namespace {
constexpr uint32_t kMinAuditBytes = 0x10000;
constexpr uint32_t kAllocTag = 0x0FFF0147;
constexpr float kCoreHz = 3.2e9f;
constexpr int kBusCount = 4;

wws::AuditBuffer* g_auditBuffer = nullptr;  // NOTE: 0x00F8EC88
uint32_t g_elapsedTicks = 0;           // NOTE: 0x00F8EC8C
bool g_autoReport = false;             // NOTE: 0x011DC8B0

// Audit records are replayed into Profiler::Event.
void ProfileAuditCallback(wws::AuditManager*, uint32_t, uint32_t id, uint32_t time, bool,
                          uint16_t extended, uint32_t, const uint64_t* data, void* user) {
    TraceRecord record{};
    if (data) std::memcpy(&record, data, sizeof record);
    g_profiler.Event(static_cast<uint16_t>(id), time, extended, record,
                     *static_cast<const ProfileContext*>(user));
}
const wws::AuditCallback g_profileCallback = ProfileAuditCallback;
}  // namespace

// @func 0x00710DD8 StartProfiling
int32_t StartProfiling(ProfileOwner* owner, snd::r16::Allocator* allocator, uint32_t bufferBytes,
                       uint32_t timeBase, uint32_t ticksPerSecond, ModuleCounterList* buses,
                       uint32_t field14, const ModuleCounterTable* table, bool autoReport,
                       uint8_t spuCount) {
    if (bufferBytes == 0) return 0;
    if (bufferBytes < kMinAuditBytes) {
        snd::mod::BrbLog(3, "brbAudits::Initialize(): Rounding requested auditBufferSize (%d bytes) to %d bytes!\n",
               bufferBytes, kMinAuditBytes);
        bufferBytes = kMinAuditBytes;
    }
    owner->buses_10 = buses;
    owner->field_14 = field14;
    owner->table_18 = table;
    owner->timeBase_4 = timeBase;
    owner->ticksPerSecond_8 = ticksPerSecond;
    owner->reportTicks_C = ticksPerSecond / timeBase;
    g_autoReport = autoReport;

    g_auditBuffer = static_cast<wws::AuditBuffer*>(allocator->Alloc(bufferBytes, kAllocTag, 0, 0));
    if (!g_auditBuffer) return -6;
    std::memset(g_auditBuffer, 0, bufferBytes);

    wws::AuditManager& audits = g_profiler.audits_48;
    audits.InitBuffers(g_auditBuffer, bufferBytes, spuCount, 2);
    audits.SetEnabled(autoReport);
    audits.SetMode(1);
    owner->eventBase_0 = audits.AllocateIds(7);
    audits.SetActiveSet(0);
    g_traceEnabled = true;
    return 0;
}

// @func 0x00710FCC StopProfiling
void StopProfiling(ProfileOwner* owner, snd::r16::Allocator* allocator) {
    if (!g_traceEnabled) return;
    wws::AuditManager& audits = g_profiler.audits_48;
    audits.SetEnabled(0);
    audits.SetMode(0);
    audits.ClearSet(0);
    audits.ClearSet(1);
    wws::AuditManagerConstructDefault(&audits);
    allocator->Free(g_auditBuffer, kAllocTag, 0, 0);
    g_auditBuffer = nullptr;
    owner->buses_10 = nullptr;
    g_traceEnabled = false;
}

// @func 0x007110D8 ProfileFrame
void ProfileFrame(ProfileOwner* owner, uint32_t set, uint32_t elapsed) {
    if (!g_traceEnabled) return;
    const ProfileContext context{owner, set};
    wws::AuditManager& audits = g_profiler.audits_48;
    audits.PrintSet(set, &g_profileCallback, false, const_cast<ProfileContext*>(&context));
    audits.ClearSet(set);

    g_elapsedTicks += elapsed;
    if (!g_autoReport || g_elapsedTicks < owner->reportTicks_C) return;

    // Length of the report period in core cycles.
    const float periodCycles = static_cast<float>(g_elapsedTicks) *
        (static_cast<float>(owner->timeBase_4) / static_cast<float>(owner->ticksPerSecond_8));
    g_profiler.stage_0 = g_profiler.savedStage_4 = 0;
    for (uint64_t& ticks : g_profiler.stageTicks_8) ticks = 0;
    g_profiler.field_2C = g_profiler.field_30 = g_profiler.field_34 = 0;
    g_profiler.modulesEntered_38 = 0;

    float total = 0.0f;
    for (int bus = 0; bus < kBusCount; ++bus) {
        for (ModuleCounter* m = owner->buses_10[bus].first_0; m; m = m->next_4) {
            const uint64_t cycles = m->ticks_68 * g_profiler.cyclesPerTick_3C;
            m->ticks_68 = 0;
            const float share = static_cast<float>(cycles) / periodCycles;
            m->loadPercent_70 = share * 100.0f / kCoreHz;
            total += share;
            m->stats_84->count_10 = 0;
        }
    }
    g_elapsedTicks = 0;
    g_totalLoadPercent = total * 100.0f / kCoreHz;
}

namespace {
const bool g_profilerInit = (g_profiler.Init(), true);
}

}  // namespace snd::prof

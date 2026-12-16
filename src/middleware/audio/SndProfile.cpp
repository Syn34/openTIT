// See SndProfile.h.
#include "middleware/audio/SndProfile.h"

#include <cstdio>
#include <cstring>
#include <string>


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

namespace {
const bool g_profilerInit = (g_profiler.Init(), true);
}

}  // namespace snd::prof

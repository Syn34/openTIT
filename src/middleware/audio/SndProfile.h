// Boomrang CPU profiler and CSV trace ("BRB_MULTI_TRACE").
//
// The profiler splits the mixer's time into stages (0 idle, 1 and 2 driver work, 3 inside
// a DSP module) and charges every elapsed interval to the stage that was active, and to
// the module's own counter while in stage 3. Events it does not handle are passed on to
// the trace writer, which builds one CSV line per frame from named columns and dumps a
// fixed number of lines to /app_home/<tag>.csv.
#pragma once

#include <cstdint>

#include "middleware/audio/WwsJob.h"

namespace snd::r16 { struct Allocator; }

namespace snd::prof {

// One trace event's payload. NOTE: the original packs these into 16 bytes (name at +0
// for Short/Print/Begin, value at +4 and name at +8 for Float/SignedInt/Int, line limit
// at +0xC for Begin).
struct TraceRecord {
    char name[8];           // column name, or the file tag for Begin
    int32_t intValue;
    float floatValue;
    uint32_t lineLimit;     // Begin: lines to write before the file is closed
};

enum class TraceKind : uint16_t {
    Short = 0,       // "%+d" of the event's 16-bit value
    Float = 1,       // "%+f"
    SignedInt = 2,   // "%+d"
    Int = 3,         // "%d"
    Print = 4,       // print the name to the console
    EndLine = 5,     // write the current line (and the header before the first one)
    Begin = 6,       // select (or open) the trace file named by the record
};

// Handles one trace event. false for an unknown kind or when tracing is off.
bool TraceEvent(TraceKind kind, int16_t value, const TraceRecord& record);
extern bool g_traceEnabled;  // NOTE: 0x011DBA08

// Per-module time counter.
// Per-module state ring: two halves of bytes_0 / 2 the module writes alternately.
struct ModuleCounterStats {
    uint32_t bytes_0;
    uint32_t field_4;
    uint8_t* cursor_8;
    uint32_t count_C;
    uint32_t count_10;
    alignas(128) uint8_t data_80[1];

    // Moves the cursor to the other half and empties it.
    void Flip() {
        count_C = 0;
        cursor_8 += bytes_0 / 2;
        if (cursor_8 >= data_80 + bytes_0) cursor_8 = data_80;
    }
};
struct ModuleCounter {
    uint8_t pad_0[4];
    ModuleCounter* next_4;
    uint8_t pad_8[0x60];
    uint64_t ticks_68;
    float loadPercent_70;           // share of the core over the last report period
    uint8_t pad_74[0x10];
    ModuleCounterStats* stats_84;
};
// One bus of the mixer: the module counters chained from its head.
struct ModuleCounterList {
    ModuleCounter* first_0;
    uint8_t pad_4[0x22C];
};
struct ModuleCounterTable {
    uint8_t pad_0[0x14C];
    ModuleCounter* const* counters_14C;  // two slots per module
};
struct ProfileOwner {
    uint32_t eventBase_0;                // first event id of this owner's trace events
    uint32_t timeBase_4;                 // time-base ticks per `ticksPerSecond_8`
    uint32_t ticksPerSecond_8;
    uint32_t reportTicks_C;              // report period (ticksPerSecond_8 / timeBase_4)
    ModuleCounterList* buses_10;         // 4 buses
    uint32_t field_14;
    const ModuleCounterTable* table_18;
};
struct ProfileContext {
    const ProfileOwner* owner;
    uint32_t slot;
};

enum class ProfileOp : uint16_t {
    EnterDriverA = 1, EnterDriverB = 2, PushDriverA = 3, PopStage = 4,
    EnterModule = 7, EnterDriverA2 = 8,
    // 11..16 alternate between EnterDriverB (odd) and EnterDriverA (even).
};

struct Profiler {
    uint32_t stage_0 = 0;
    uint32_t savedStage_4 = 0;
    uint64_t stageTicks_8[4] = {};
    uint32_t lastTime_28 = 0;
    uint32_t field_2C = 0, field_30 = 0, field_34 = 0;
    uint32_t modulesEntered_38 = 0;
    uint32_t cyclesPerTick_3C = 0;
    ModuleCounter* current_40 = nullptr;
    wws::AuditManager audits_48;

    void Init();
    // Charges time since the last event to the active stage and applies the event.
    // Events it does not know are forwarded to TraceEvent (rebased to the owner's ids).
    bool Event(uint16_t op, uint32_t time, uint16_t arg, const TraceRecord& record,
               const ProfileContext& context);

private:
    void Charge(uint32_t time);
};
extern Profiler g_profiler;  // NOTE: 0x011DBA10
extern float g_totalLoadPercent;  // NOTE: 0x011DC8B4

// Starts profiling for `owner`: allocates the audit buffer (at least 64 KB) through
// `allocator`, sets up the audit manager and enables tracing. 0 or -6 when out of memory.
int32_t StartProfiling(ProfileOwner* owner, snd::r16::Allocator* allocator, uint32_t bufferBytes,
                       uint32_t timeBase, uint32_t ticksPerSecond, ModuleCounterList* buses,
                       uint32_t field14, const ModuleCounterTable* table, bool autoReport,
                       uint8_t spuCount);
void StopProfiling(ProfileOwner* owner, snd::r16::Allocator* allocator);
// Replays audit set `set` through the profiler, then every report period turns the module
// counters into load percentages.
void ProfileFrame(ProfileOwner* owner, uint32_t set, uint32_t elapsed);

}  // namespace snd::prof

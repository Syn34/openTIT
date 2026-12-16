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
struct ModuleCounter {
    uint8_t pad_0[0x68];
    uint64_t ticks_68;
};
struct ModuleCounterTable {
    uint8_t pad_0[0x14C];
    ModuleCounter* const* counters_14C;  // two slots per module
};
struct ProfileOwner {
    uint32_t eventBase_0;                // first event id of this owner's trace events
    uint8_t pad_4[0x14];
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

}  // namespace snd::prof

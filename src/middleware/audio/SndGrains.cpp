// SCREAM grain handlers (src/common/grains.cpp).
#include "middleware/audio/SndGrains.h"

#include <algorithm>

#include "middleware/audio/SndApi.h"
#include "middleware/audio/SndGlobals.h"
#include "middleware/audio/SndHandles.h"
#include "middleware/audio/SndLog.h"
#include "middleware/audio/SndRound8.h"
#include "middleware/audio/SndPlugins.h"
#include "middleware/audio/SndSmall2.h"
#include "middleware/audio/SndValloc.h"
#include "middleware/audio/SndVoices.h"

namespace snd::grain {

int32_t g_gotoJumpsThisTick = 0;

namespace {

constexpr const char* kFile = "src/common/grains.cpp";

void Trace(const Instance* s, const char* name) {
    if (r8::g_traceGrains) ErrorPrintf("%d: handle %x, grain %i: %s\n", GetTick(), s->handle_0, s->grain_236, name);
}

const uint8_t* Grains(const Instance* s, const GrainList* list) {
    return static_cast<const uint8_t*>(
        BankSection20Item(static_cast<SoundBank*>(s->bank_240), reinterpret_cast<const BankItem8*>(list)));
}
uint8_t TypeAt(const Instance* s, const GrainList* list, int index) { return Grains(s, list)[index * 8]; }

// Register access. Global register writes are gated by the reservation bitmap.
int8_t ReadRegister(const Instance* s, int8_t reg) {
    return reg >= 0 ? s->registers_164[reg] : api::g_globalRegisters[-reg - 1];
}
void WriteRegister(Instance* s, int8_t reg, int32_t value, const char* localFmt, const char* globalFmt) {
    if (reg >= 0) {
        s->registers_164[reg] = static_cast<int8_t>(value);
        GrainTracePrintf(localFmt, reg, value);
        return;
    }
    const int index = -reg - 1;
    if (small2::IsChannelFree(index)) api::g_globalRegisters[index] = static_cast<int8_t>(value);
    GrainTracePrintf(globalFmt, index + 1, value);
}
int32_t Clamp8(int32_t v) { return std::clamp(v, -128, 127); }

int32_t TraceOnly(Instance* s, const char* name) {
    Trace(s, name);
    return 0;
}

bool OwnsVoices(const Instance* s) {
    const int words = static_cast<int>(small2::g_voiceBitCount + 31) / 32;
    for (int i = 0; i < words; ++i)
        if (s->voiceBits_14[i]) return true;
    return false;
}
bool HasKind4Child(const Instance* s) {
    for (const Instance* c = s->firstChild_22C; c; c = c->nextSibling_230)
        if (hand::HandleType(c->handle_0) == 4) return true;
    return false;
}

}  // namespace

// @func 0x006DC33C XrefNum
int32_t XrefNum(Instance* s, const GrainList*, uint8_t*) { return TraceOnly(s, "XREF Num"); }
// @func 0x006DC3B4 Null
int32_t Null(Instance* s, const GrainList*, uint8_t*) { return TraceOnly(s, "Null"); }
// @func 0x006DCF80 LoopStart
int32_t LoopStart(Instance* s, const GrainList*, uint8_t*) { return TraceOnly(s, "Loop Start"); }
// @func 0x006DE66C Marker
int32_t Marker(Instance* s, const GrainList*, uint8_t*) { return TraceOnly(s, "Marker"); }
// @func 0x006E17AC Reverb
int32_t Reverb(Instance* s, const GrainList*, uint8_t*) { return TraceOnly(s, "Reverb"); }

// @func 0x006DD234 StopSound
int32_t StopSound(Instance* s, const GrainList*, uint8_t*) {
    Trace(s, "Stop Sound");
    return -1;
}

// Applies `fn` to the instance and to its direct children of handle type 4.
template <typename Fn>
static void ForSelfAndKind4Children(Instance* s, Fn fn) {
    fn(s);
    for (Instance* c = s->firstChild_22C; c; c = c->nextSibling_230)
        if (hand::HandleType(c->handle_0) == 4) fn(c);
}

// @func 0x006DF2B8 KeyOffVoices
int32_t KeyOffVoices(Instance* s, const GrainList*, uint8_t*) {
    Trace(s, "Key Off Voices");
    ForSelfAndKind4Children(s, valloc::KeyOffInstanceVoices);
    return 0;
}

// @func 0x006DF378 SilenceVoices
int32_t SilenceVoices(Instance* s, const GrainList*, uint8_t*) {
    Trace(s, "Silence Voices");
    ForSelfAndKind4Children(s, valloc::SilenceInstanceVoices);
    return 0;
}

// @func 0x006DF65C Plugin
// The grain's 24-bit operand points into the bank's plugin-data section:
// { proc id, callback index, payload... }. The payload is handed to the callback.
int32_t Plugin(Instance* s, const GrainList*, uint8_t* data) {
    Trace(s, "Plugin");
    const uint32_t offset = (uint32_t(data[1]) << 16) | (uint32_t(data[2]) << 8) | data[3];
    auto* entry = static_cast<uint8_t*>(BankSection34(static_cast<SoundBank*>(s->bank_240))) + offset;
    const auto* header = reinterpret_cast<const int32_t*>(entry);
    return plugin::CallPluginProc(header[0], header[1], static_cast<int32_t>(s->handle_0), entry + 8, s, 0, 0);
}

// @func 0x006DCFF8 LoopEnd
// Jumps back to the nearest preceding Loop Start. A sound loops at most once per tick:
// the second pass in the same tick yields for one tick (flag 0x40, cleared by the driver).
int32_t LoopEnd(Instance* s, const GrainList* list, uint8_t*) {
    Trace(s, "Loop End");
    for (int i = s->grain_236 - 1; i >= 0; --i) {
        if (TypeAt(s, list, i) != kLoopStart) continue;
        s->grain_236 = static_cast<int16_t>(i - 1);
        if (s->flags_4 & 0x40) return 1;
        s->flags_4 |= 0x40;
        return 0;
    }
    ErrorPrintf("%s(%d) : Loop End grain with no Loop Start.\n", kFile, 0x581);
    return -1;
}

// @func 0x006DD124 LoopContinue
// Leaves the current loop: continues after the next Loop End.
int32_t LoopContinue(Instance* s, const GrainList* list, uint8_t*) {
    Trace(s, "Loop Continue");
    for (int i = s->grain_236 + 1; i < list->count_4; ++i) {
        if (TypeAt(s, list, i) != kLoopEnd) continue;
        s->grain_236 = static_cast<int16_t>(i);
        return 0;
    }
    ErrorPrintf("%s(%d) : Loop Continue grain with no Loop End.\n", kFile, 0x5AF);
    return -1;
}

// @func 0x006DD98C RandomDelay
// Waits a random 0..max ticks (max = low 24 bits of the grain word).
int32_t RandomDelay(Instance* s, const GrainList*, uint8_t* data) {
    Trace(s, "Random Delay");
    const uint32_t max = (uint32_t(data[1]) << 16) | (uint32_t(data[2]) << 8) | data[3];
    const int32_t delay = static_cast<int32_t>(small2::R250Next() % (max + 1));
    GrainTracePrintf("  delay: %i\n", delay);
    return delay;
}

// @func 0x006DE034 SetRegister
int32_t SetRegister(Instance* s, const GrainList*, uint8_t* data) {
    Trace(s, "Set Register");
    WriteRegister(s, static_cast<int8_t>(data[1]), static_cast<int8_t>(data[2]), "  set local reg %i to %i\n",
                  "  set global reg %i to %i\n");
    return 0;
}

// @func 0x006DE144 SetRegisterRandom
// Register = random value in [data[2], data[3]].
int32_t SetRegisterRandom(Instance* s, const GrainList*, uint8_t* data) {
    Trace(s, "Set Register Random");
    const int32_t lo = static_cast<int8_t>(data[2]);
    const int32_t hi = static_cast<int8_t>(data[3]);
    const int32_t value = lo + static_cast<int32_t>(small2::R250Next()) % (hi - lo + 1);
    WriteRegister(s, static_cast<int8_t>(data[1]), value, "  set local reg %i to %i\n", "  set global reg %i to %i\n");
    return 0;
}

// @func 0x006DE290 IncrementRegister
int32_t IncrementRegister(Instance* s, const GrainList*, uint8_t* data) {
    Trace(s, "Increment Register");
    const int8_t reg = static_cast<int8_t>(data[1]);
    WriteRegister(s, reg, std::min(ReadRegister(s, reg) + 1, 127), "  set local reg %i to %i\n",
                  "  set global reg %i to %i\n");
    return 0;
}

// @func 0x006DE3CC DecrementRegister
int32_t DecrementRegister(Instance* s, const GrainList*, uint8_t* data) {
    Trace(s, "Decrement Register");
    const int8_t reg = static_cast<int8_t>(data[1]);
    WriteRegister(s, reg, std::max(ReadRegister(s, reg) - 1, -128), "  set local reg %i to %i\n",
                  "  set global reg %i to %i\n");
    return 0;
}

// @func 0x006DE508 TestRegister
// Compares register data[1] with data[3] using data[2] (0 <, 1 ==, 2 >, 3 !=); when the
// test fails the next grain is skipped.
int32_t TestRegister(Instance* s, const GrainList*, uint8_t* data) {
    Trace(s, "Test Register");
    const int32_t value = ReadRegister(s, static_cast<int8_t>(data[1]));
    const int32_t ref = static_cast<int8_t>(data[3]);
    bool pass;
    switch (static_cast<int8_t>(data[2])) {
        case 0: pass = value < ref; break;
        case 1: pass = value == ref; break;
        case 2: pass = value > ref; break;
        case 3: pass = value != ref; break;
        default: return 0;
    }
    if (!pass) ++s->grain_236;
    return 0;
}

// @func 0x006DE6E4 GotoMarker
// Jumps to the Marker grain with id data[1]. More than 8 jumps in one tick are deferred
// to the next tick so a marker loop cannot hang the synth.
int32_t GotoMarker(Instance* s, const GrainList* list, uint8_t* data) {
    Trace(s, "Goto Marker");
    if (++g_gotoJumpsThisTick > 8) {
        ReportErrorCause(0x84, 8, 0, 0, 0);
        --s->grain_236;
        return 1;
    }
    const int8_t marker = static_cast<int8_t>(data[1]);
    GrainTracePrintf("  marker %i\n", marker);
    for (int i = 0; i < list->count_4; ++i) {
        const uint8_t* g = Grains(s, list) + i * 8;
        if (g[0] == kMarker && static_cast<int8_t>(g[1]) == marker) {
            s->grain_236 = static_cast<int16_t>(i - 1);
            return 0;
        }
    }
    ReportErrorCause(0xB, 0, 0, 0, 0);
    return -1;
}

// @func 0x006DE8A8 GotoRandomMarker
// Jumps to a Marker grain whose id is picked at random in [data[1], data[2]].
int32_t GotoRandomMarker(Instance* s, const GrainList* list, uint8_t* data) {
    Trace(s, "Goto Random Marker");
    if (++g_gotoJumpsThisTick > 8) {
        ReportErrorCause(0x84, 8, 0, 0, 0);
        --s->grain_236;
        return 1;
    }
    const int32_t lo = static_cast<int8_t>(data[1]);
    const int32_t hi = static_cast<int8_t>(data[2]);
    const int32_t marker = lo + static_cast<int32_t>(small2::R250Next()) % (hi - lo + 1);
    GrainTracePrintf("  marker %i\n", marker);
    for (int i = 0; i < list->count_4; ++i) {
        const uint8_t* g = Grains(s, list) + i * 8;
        if (g[0] == kMarker && static_cast<int8_t>(g[1]) == marker) {
            s->grain_236 = static_cast<int16_t>(i - 1);
            return 0;
        }
    }
    ReportErrorCause(0xC, static_cast<uint32_t>(marker), 0, 0, 0);
    return -1;
}

// @func 0x006DDA4C Delay
// Waits a number of ticks described by a bank entry (offset = low 24 bits of the grain):
// kind 1 none; kind 4 the value of a register; bit 1 a random value below a constant
// (bit 2 clear) or below a register's value (bit 2 set).
int32_t Delay(Instance* s, const GrainList*, uint8_t* data) {
    Trace(s, "Delay");
    if (++g_gotoJumpsThisTick > 8) {
        ReportErrorCause(0x84, 8, 0, 0, 0);
        --s->grain_236;
        return 1;
    }
    const uint32_t offset = (uint32_t(data[1]) << 16) | (uint32_t(data[2]) << 8) | data[3];
    const uint8_t* entry = static_cast<const uint8_t*>(BankSection34(static_cast<SoundBank*>(s->bank_240))) + offset;
    auto randomBelow = [](int32_t limit) {
        const int32_t r = static_cast<int32_t>(small2::R250Next());
        return limit ? r % limit : 0;
    };
    int32_t delay = 0;
    const uint8_t kind = entry[0];
    if (kind != 1) {
        if (!(kind & 2)) {
            if (kind == 4) delay = ReadRegister(s, static_cast<int8_t>(entry[1]));
        } else if (!(kind & 4)) {
            delay = randomBelow((entry[2] << 8) | entry[3]);
        } else {
            delay = randomBelow(static_cast<uint16_t>(ReadRegister(s, static_cast<int8_t>(entry[1]))));
        }
    }
    GrainTracePrintf("  delay: %i\n", delay);
    return delay;
}

// @func 0x006DEF70 WaitForVoices
// Repeats this grain every tick while the sound (or a kind-4 child) still has voices.
int32_t WaitForVoices(Instance* s, const GrainList*, uint8_t*) {
    Trace(s, "Wait For Voices");
    if (OwnsVoices(s) || (s->flags_4 & 0x10) || HasKind4Child(s)) {
        --s->grain_236;
        return 1;
    }
    return 0;
}

// @func 0x006DF150 AddRegister
// Register data[2] += data[1], saturated to int8.
int32_t AddRegister(Instance* s, const GrainList*, uint8_t* data) {
    Trace(s, "Add Register");
    const int8_t reg = static_cast<int8_t>(data[2]);
    WriteRegister(s, reg, Clamp8(ReadRegister(s, reg) + static_cast<int8_t>(data[1])),
                  "  setting local reg %i to %i\n", "  setting global reg %i to %i\n");
    return 0;
}

// @func 0x006DF438 OnStopMarker
// Marks where execution resumes when the sound is stopped; reaching it normally ends the
// grain list (jumps to the end) and flags the stop as handled.
int32_t OnStopMarker(Instance* s, const GrainList* list, uint8_t*) {
    Trace(s, "On Stop Marker");
    s->grain_236 = static_cast<int16_t>(list->count_4 - 1);  // NOTE: count byte of the grain list
    s->grainFlags_23E |= 1;
    return 0;
}

// @func 0x006DF4D4 CopyRegister
int32_t CopyRegister(Instance* s, const GrainList*, uint8_t* data) {
    Trace(s, "Copy Register");
    const int8_t from = static_cast<int8_t>(data[1]);
    const int8_t to = static_cast<int8_t>(data[2]);
    if (from >= 0)
        GrainTracePrintf("  copy from local reg %i\n", from);
    else
        GrainTracePrintf("  copy from global reg %i\n", -from);
    const int8_t value = ReadRegister(s, from);
    if (to >= 0) {
        s->registers_164[to] = value;
        GrainTracePrintf("  copy to local reg %i\n", to);
    } else {
        if (small2::IsChannelFree(-to - 1)) api::g_globalRegisters[-to - 1] = value;
        GrainTracePrintf("  copy to global reg %i\n", -to);
    }
    GrainTracePrintf("  value: %i\n", value);
    return 0;
}

namespace {
float ClampBend(float v) { return v < -1.0f ? -1.0f : (v > 1.0f ? 1.0f : v); }
// Signed byte to -1..1 (negative values scale by 1/128, positive by 1/127).
float BendFromByte(int8_t v) { return v < 0 ? v * (1.0f / 128.0f) : v / 127.0f; }
}  // namespace

// @func 0x006DDC50 RandomPitchbend
// Pitchbend = random -1..1 scaled by data[1] percent.
int32_t RandomPitchbend(Instance* s, const GrainList*, uint8_t* data) {
    Trace(s, "Random Pitchbend");
    const float r = ClampBend(small2::R250Next() * 2 / 65535.0f - 1.0f);
    s->pitchBend_158 = r * (static_cast<int8_t>(data[1]) / 100.0f);
    voice::QueuePitchUpdate(s);
    GrainTracePrintf("  pitchbend: %f\n", s->pitchBend_158);
    return 0;
}

// @func 0x006DDDA8 SetPitchbend
int32_t SetPitchbend(Instance* s, const GrainList*, uint8_t* data) {
    Trace(s, "Set Pitchbend");
    s->pitchBend_158 = ClampBend(BendFromByte(static_cast<int8_t>(data[1])));
    voice::QueuePitchUpdate(s);
    GrainTracePrintf("  pitchbend: %f\n", s->pitchBend_158);
    return 0;
}

// @func 0x006DDEF0 AddPitchbend
// NOTE: the original traces with "%i" and a float argument; printed as %f here.
int32_t AddPitchbend(Instance* s, const GrainList*, uint8_t* data) {
    Trace(s, "Add Pitchbend");
    s->pitchBend_158 = ClampBend(s->pitchBend_158 + BendFromByte(static_cast<int8_t>(data[1])));
    voice::QueuePitchUpdate(s);
    GrainTracePrintf("  pitchbend: %f\n", s->pitchBend_158);
    return 0;
}

namespace {
// Starts a block: of `choices` consecutive blocks of `perBlock` grains (following this
// grain), run block `choice` and skip the rest.
void StartBlock(Instance* s, int choice, int choices, int perBlock) {
    s->blockRemaining_23A = static_cast<int16_t>(perBlock + 1);
    s->blockSkip_23C = static_cast<int16_t>((choices - choice) * perBlock - perBlock);
    s->grain_236 = static_cast<int16_t>(s->grain_236 + choice * perBlock);
    s->blockActive_238 = 1;
}
}  // namespace

// @func 0x006DD2AC RandomPlay
// data[1] = block count, data[2] = grains per block, data[3] = last block played (never
// repeated twice in a row; stored back into the grain).
int32_t RandomPlay(Instance* s, const GrainList* list, uint8_t* data) {
    Trace(s, "Random Play");
    if (s->blockActive_238) {
        auto* bank = static_cast<SoundBank*>(s->bank_240);
        const auto* table = static_cast<const uint8_t*>(BankSoundTable(bank));
        const int count = reinterpret_cast<const api::BankHeader*>(bank)->soundCount_16;
        int32_t sound = -1;
        for (int i = 0; i < count; ++i)
            if (table + i * 12 == reinterpret_cast<const uint8_t*>(list)) { sound = i; break; }
        ReportErrorCause(0xA, reinterpret_cast<const uint32_t*>(bank)[3], static_cast<uint32_t>(sound),
                         static_cast<uint32_t>(s->grain_236 + 1), 0);
        return -1;
    }
    const int choices = static_cast<int8_t>(data[1]);
    if (!choices || !data[2]) return 0;
    int choice = small2::R250Next() % choices;
    if (choice == static_cast<int8_t>(data[3]) && ++choice == choices) choice = 0;
    data[3] = static_cast<uint8_t>(choice);
    StartBlock(s, choice, choices, static_cast<int8_t>(data[2]));
    return 0;
}

// @func 0x006DF034 PlayCycle
// Like Random Play but steps through the blocks in order (cursor in data[3]).
int32_t PlayCycle(Instance* s, const GrainList*, uint8_t* data) {
    Trace(s, "Play Cycle");
    if (s->blockActive_238) {
        ReportErrorCause(0xD, 0, 0, 0, 0);
        return -1;
    }
    const int choices = static_cast<int8_t>(data[1]);
    const int choice = static_cast<int8_t>(data[3]);
    data[3] = static_cast<uint8_t>(choice + 1 == choices ? 0 : choice + 1);
    StartBlock(s, choice, choices, static_cast<int8_t>(data[2]));
    return 0;
}

// @func 0x006E0744 StreamMultiTrackVolumes
int32_t StreamMultiTrackVolumes(Instance* s, const GrainList*, uint8_t*) {
    Trace(s, "Stream MultiTrack Volumes");
    ErrorPrintf("%s(%d) : snd_SFX_GRAIN_TYPE_STREAM_MULTITRACK_VOLUMES deprecated.\n", kFile, 0xAFF);
    return 0;
}

}  // namespace snd::grain

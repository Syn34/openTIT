// SCREAM grain handlers (src/common/grains.cpp).
#include "middleware/audio/SndGrains.h"

#include <algorithm>
#include <cstring>

#include "middleware/audio/SndApi.h"
#include "middleware/audio/SndDucker.h"
#include "middleware/audio/SndRound16.h"
#include "middleware/audio/SndRound26.h"
#include "middleware/audio/SndGlobals.h"
#include "middleware/audio/SndHandles.h"
#include "middleware/audio/SndLfo.h"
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

// Value of a child-sound record field: >= 0 literal, -1..-4 local register, -5 random
// (reduced modulo `randomRange`), below that a global register.
int32_t ChildSoundValue(const Instance* s, int32_t v, int32_t randomRange) {
    if (v > -1) return v;
    if (v > -5) return s->registers_164[-v - 1];
    if (v == -5) return int32_t(small2::R250Next()) % randomRange;
    return r8::g_globalRegisters[-v];
}
float UnitVolume(int32_t v) { return float(std::clamp(v, 0, 127)) / 127.0f; }

// @func 0x006E0AC8 PlayChildSound
// Starts a child sound attached to the instance. The bank record (24-bit operand into
// section 0x34) gives the volume (+0, byte value) and pan (+4, short value), how they combine
// with the parent's and the sound's own defaults (+8: bits 0..3 volume mode, 4..6 pan mode,
// bit 7 use the parent's voice group) and the sound by index (+0xC) or name (as for
// BranchToChildSound). Always returns 0.
int32_t PlayChildSound(Instance* s, const GrainList*, uint8_t* data) {
    Trace(s, "Start Child Sound");
    if (s->flags_4 & 0x20) return 0;
    const uint32_t offset = (uint32_t(data[1]) << 16) | (uint32_t(data[2]) << 8) | data[3];
    const uint8_t* record = static_cast<uint8_t*>(BankSection34(static_cast<SoundBank*>(s->bank_240))) + offset;
    int32_t rawVolume, rawPan, index;
    std::memcpy(&rawVolume, record, 4);
    std::memcpy(&rawPan, record + 4, 4);
    std::memcpy(&index, record + 0xC, 4);
    // NOTE: the original sign-extends these two words in place (byte / short) each time.
    rawVolume = int8_t(rawVolume & 0xFF);
    rawPan = int16_t(rawPan & 0xFFFF);
    const uint8_t modes = record[8];
    const int volumeMode = modes & 0xF;
    const int panMode = (modes >> 4) & 7;
    if (s->baseVolume_11C == 0.0f && (volumeMode == 0 || volumeMode == 2)) return 0;

    SoundBank* bank = static_cast<SoundBank*>(s->bank_240);
    if (index > -1) {
        GrainTracePrintf("  by index: %i\n", index);
    } else {
        const uint32_t version = *reinterpret_cast<const uint32_t*>(bank->header_0 + 4);
        const bool hashedOnly = version < 4;
        const char* name = reinterpret_cast<const char*>(record + (hashedOnly ? 0x10 : 0x14));
        uint32_t hash = 0;
        if (!hashedOnly) std::memcpy(&hash, record + 0x10, sizeof(hash));
        GrainTracePrintf(hashedOnly ? "  by name: %.16s\n" : "  by name: %s\n", name);
        auto find = [&](SoundBank* in, SoundBank** found) {
            return hashedOnly ? api::FindSoundByNameHashed(in, name, found) : api::FindSoundByName(in, name, hash, found);
        };
        SoundBank* found = nullptr;
        index = find(nullptr, &found);
        if (index < 0 || !found) index = find(bank, &found);
        if (index < 0) return 0;
        bank = found;
    }
    const auto* sound = reinterpret_cast<const GrainList*>(static_cast<uint8_t*>(BankSoundTable(bank)) + index * 12);
    const auto* soundBytes = reinterpret_cast<const uint8_t*>(sound);
    int16_t soundPan;
    std::memcpy(&soundPan, soundBytes + 2, sizeof(soundPan));

    float volume = UnitVolume(ChildSoundValue(s, rawVolume, 128));
    const float soundVolume = UnitVolume(int8_t(soundBytes[0]));
    int32_t pan = ChildSoundValue(s, rawPan, 360) % 360;
    if (pan < 0) pan += 360;

    if (volumeMode == 0) volume *= s->baseVolume_11C;
    else if (volumeMode == 1) volume *= soundVolume;
    else if (volumeMode == 2) volume *= s->baseVolume_11C * soundVolume;
    if (panMode == 0) pan += int32_t(s->userData_130);
    else if (panMode == 1) pan += soundPan;
    else if (panMode == 2) pan += int32_t(s->userData_130) + soundPan;
    pan = int32_t(uint32_t(pan) % 360);
    const int8_t group = (modes & 0x80) ? s->group_10 : sound->group_1;

    // The child inherits the parent's live parameters.
    hand::SoundParams params{};
    params.field_0 = 0xDC;
    params.mask = 0x801F003F;
    params.flags = (s->flags_4 & 0x400000) ? 4 : 0;
    params.volume = s->volume_120;
    params.field_14 = s->field_12C;
    params.field_18 = s->field_13C;
    params.field_1C = s->field_144;
    params.field_20 = s->field_154;
    std::memcpy(params.registers, s->registers_164, sizeof(params.registers));
    params.positional = s->positional_168;

    const uint32_t child = PlayBankSound(bank, index, group, volume, uint32_t(pan), &params, s->streamUserData_21C);
    if (child) hand::AttachChild(s, child);
    return 0;
}

// @func 0x006DF730 BranchToChildSound
// Replaces the instance's sound with another one and restarts it from its first grain.
// The bank record (24-bit operand into section 0x34) names the sound by index (+0xC) or,
// with index -1, by name: banks before version 4 store a 16-character hashed name at +0x10,
// later ones a hash (+0x10) and the name (+0x14); every loaded bank is searched before the
// instance's own. Unless the record keeps them (+9), the current voices are silenced. The
// new sound's instance limit, group, volume and pan take effect; returns the first grain's
// delay, or -1 when the branch fails.
int32_t BranchToChildSound(Instance* s, const GrainList*, uint8_t* data) {
    Trace(s, "Branch To Child Sound");
    const uint32_t offset = (uint32_t(data[1]) << 16) | (uint32_t(data[2]) << 8) | data[3];
    const uint8_t* record = static_cast<uint8_t*>(BankSection34(static_cast<SoundBank*>(s->bank_240))) + offset;
    int32_t index;
    std::memcpy(&index, record + 0xC, sizeof(index));
    SoundBank* bank = static_cast<SoundBank*>(s->bank_240);
    if (index >= 0) {
        GrainTracePrintf("  by index: %i\n", index);
    } else {
        const uint32_t version = *reinterpret_cast<const uint32_t*>(bank->header_0 + 4);
        const bool hashedOnly = version < 4;
        const char* name = reinterpret_cast<const char*>(record + (hashedOnly ? 0x10 : 0x14));
        uint32_t hash = 0;
        if (!hashedOnly) std::memcpy(&hash, record + 0x10, sizeof(hash));
        GrainTracePrintf(hashedOnly ? "  by name: %.16s\n" : "  by name: %s\n", name);
        auto find = [&](SoundBank* in, SoundBank** found) {
            return hashedOnly ? api::FindSoundByNameHashed(in, name, found) : api::FindSoundByName(in, name, hash, found);
        };
        SoundBank* found = nullptr;
        index = find(nullptr, &found);
        if (index < 0 || !found) index = find(bank, &found);
        if (index < 0) {
            ErrorPrintf("%s(%d) : Missing sound name %s.\n", kFile, hashedOnly ? 0x9A7 : 0x9BA, name);
            return -1;
        }
        bank = found;
    }

    const int16_t soundCount = *reinterpret_cast<const int16_t*>(bank->header_0 + 0x16);
    if (index < 0 || index >= soundCount) {
        ErrorPrintf("%s(%d) : Unable to branch sound.\n", kFile, 0x9C3);
        return -1;
    }
    if (!record[9]) valloc::SilenceInstanceVoices(s);
    auto* sound = reinterpret_cast<const GrainList*>(static_cast<uint8_t*>(BankSoundTable(bank)) + index * 12);
    const auto* desc = reinterpret_cast<const SoundDesc*>(sound);
    if (desc->flags_6 & 8) {
        hand::SoundInstance* victim = nullptr;
        if (!CheckSoundInstanceLimit(desc, false, &victim)) return -1;
        if (victim && victim != s) r26::StopInstance(victim, 1, 0, 1);
    }
    if (!sound->count_4) {
        ErrorPrintf("%s(%d) : Attempt to branch sound with no grains.\n", kFile, 0x9DA);
        return -1;
    }

    // Move the instance and its voices to the new sound's group.
    if (hand::g_groupActiveCounts[s->group_10]) --hand::g_groupActiveCounts[s->group_10];
    valloc::MoveInstanceVoicesToGroup(s, sound->group_1);
    s->sound_54 = sound;
    const int8_t volume = static_cast<int8_t>(sound->field_0);
    s->baseVolume_11C = std::clamp(float(volume), 0.0f, 127.0f) / 127.0f;
    int16_t pan;
    std::memcpy(&pan, sound->pad_2, sizeof(pan));
    int32_t degrees = pan % 360;
    if (degrees < 0) degrees += 360;
    s->userData_130 = uint32_t(degrees);  // NOTE: the allocation value at +0x130 is the sound's pan
    s->group_10 = sound->group_1;
    s->grainWait_234 = 0;
    s->grain_236 = -1;  // the driver advances to grain 0
    s->blockActive_238 = s->blockRemaining_23A = s->blockSkip_23C = 0;
    s->bank_240 = bank;
    ++hand::g_groupActiveCounts[s->group_10];
    hand::QueueTreeVolumeUpdate(s);
    hand::QueueTreeUpdate(s);
    const auto* grains = static_cast<const uint8_t*>(BankSection20Item(bank, reinterpret_cast<const BankItem8*>(sound)));
    return *reinterpret_cast<const int32_t*>(grains + 4);
}

// @func 0x006E1658 Ducker
// Starts or releases a master volume ducker. The 24-bit operand points into the bank's
// plugin-data section at a record { u16 id/flags, s16 source, word, amount, attack,
// release } with the last three in 16.16 fixed point; flag 0x8000 releases the ducker.
int32_t Ducker(Instance* s, const GrainList*, uint8_t* data) {
    Trace(s, "Ducker");
    const uint32_t offset = (uint32_t(data[1]) << 16) | (uint32_t(data[2]) << 8) | data[3];
    const auto* record = static_cast<const uint8_t*>(BankSection34(static_cast<SoundBank*>(s->bank_240))) + offset;
    struct Record {
        uint16_t idFlags;
        int16_t source;
        int32_t field4;
        int32_t amount, attack, release;  // 16.16 fixed point
    };
    const auto* r = reinterpret_cast<const Record*>(record);
    const uint16_t idFlags = r->idFlags;
    duck::DuckerSettings settings;
    settings.source_0 = r->source;
    settings.field_4 = r->field4;
    settings.amount_8 = float(r->amount) / 65536.0f;
    settings.attackTime_C = float(r->attack) / 65536.0f;
    settings.releaseTime_10 = float(r->release) / 65536.0f;
    duck::SetMasterVolumeDucker(idFlags & 0xFF, (idFlags & 0x8000) ? nullptr : &settings);
    return 0;
}

// @func 0x006E13F4 StopChildSound
// Stops every child of the instance playing a given sound. The 24-bit operand points into
// the bank's plugin-data section at { ..., +0xC sound index (or negative), name }. Banks
// before version 4 store the bare name at +0x10, later ones its hash at +0x10 and the name
// at +0x14. Named sounds are looked up in every loaded bank first, then in the instance's.
int32_t StopChildSound(Instance* s, const GrainList*, uint8_t* data) {
    Trace(s, "Stop Child Sound");
    const uint32_t offset = (uint32_t(data[1]) << 16) | (uint32_t(data[2]) << 8) | data[3];
    const auto* record = static_cast<const uint8_t*>(BankSection34(static_cast<SoundBank*>(s->bank_240))) + offset;
    auto* ownBank = static_cast<SoundBank*>(s->bank_240);
    SoundBank* bank = nullptr;
    int32_t index = *reinterpret_cast<const int32_t*>(record + 0xC);
    if (index >= 0) {
        bank = ownBank;
        GrainTracePrintf("  by index: %i\n", index);
    } else {
        const bool hashed = reinterpret_cast<const api::BankHeader*>(ownBank)->pad_4 >= 4;
        const char* name = reinterpret_cast<const char*>(record + (hashed ? 0x14 : 0x10));
        const uint32_t hash = hashed ? *reinterpret_cast<const uint32_t*>(record + 0x10) : 0;
        auto find = [&](SoundBank* where) {
            return hashed ? api::FindSoundByName(where, name, hash, &bank) : api::FindSoundByNameHashed(where, name, &bank);
        };
        index = find(nullptr);
        GrainTracePrintf("  by name: %.16s\n", name);
        if (index < 0 || !bank) index = find(ownBank);
        if (index < 0) {
            ErrorPrintf("SCREAM: Didn't find child sound named -> %s\n", name);
            return 0;
        }
    }
    const auto* sound = static_cast<const uint8_t*>(BankSoundTable(bank)) + index * 12;
    while (r26::StopChildPlaying(s, sound)) {
    }
    return 0;
}

}  // namespace snd::grain
namespace snd::r26 {
// Position block of the MIDI player a Wait For Sync Event grain follows. NOTE: the same
// members as Stream +0x1F24.. (player at Stream +0x1EE8).
struct MidiSyncPosition {
    uint8_t pad_0[0x3C];
    uint32_t ticksPerQuarter_3C;
    uint32_t pad_40;
    uint32_t tick_44;
    uint32_t beat_48;
    uint32_t measure_4C;
    uint32_t unit4_50;
    uint32_t events_54;  // units crossed this update: 1 tick, 2 beat, 4 measure, 0x100 unit 4, 0x40 any
};
}  // namespace snd::r26
namespace snd::grain {

// Grain fast-forward (0x011D6098): while set, grains run back to back regardless of their
// delays, one per unit of g_grainFastForwardBudget (0x011D609C), and Wait For Sync Event
// grains pass straight through.
int32_t g_grainFastForward = 0;
int32_t g_grainFastForwardBudget = 0;

// @func 0x006E1198 WaitForSyncEvent
// Holds the grain list (one tick at a time) until the followed MIDI player crosses the
// boundary described by the bank record: unit (1 tick, 2 beat, 3 measure, 4 unit 4) and
// period. Record flags: bit 0 = carry on when no player runs, bit 1 = also release on any
// event (0x40).
int32_t WaitForSyncEvent(Instance* s, const GrainList*, uint8_t* data) {
    Trace(s, "Wait For Sync Event");
    if (!r26::g_streamPlugin || g_grainFastForward) return 0;
    const uint32_t offset = (uint32_t(data[1]) << 16) | (uint32_t(data[2]) << 8) | data[3];
    const auto* record = reinterpret_cast<const uint32_t*>(
        static_cast<const uint8_t*>(BankSection34(static_cast<SoundBank*>(s->bank_240))) + offset);
    const uint32_t flags = record[1], unit = record[2], period = record[3];
    const r26::MidiSyncPosition* player = r26::g_streamPlugin->syncPlayer_14();
    if (!player) return (flags & 1) ? 0 : -1;

    const uint32_t events = player->events_54;
    uint32_t phase = 1;  // non-zero: not on a boundary of the period
    switch (unit) {
    case 1:
        if (events & 1) phase = (player->tick_44 * 24 / player->ticksPerQuarter_3C + 1) % period;
        break;
    case 2:
        if (events & 2) phase = (player->beat_48 + 1) % period;
        break;
    case 3:
        if (events & 4) phase = player->measure_4C % period;
        break;
    case 4:
        if (events & 0x100) phase = player->unit4_50 % period;
        break;
    default:
        break;
    }
    if ((events & 0x40) && (flags & 2)) return 0;
    if (phase == 0) return 0;
    --s->grain_236;  // run this grain again next tick
    return 1;
}

namespace {

// Effect / parameter records that may follow a stream sound's header: {type, size} chains
// ended by type 0.
const r16::VoiceEffectRecord* FindRecord(const r16::VoiceEffectRecord* first, int32_t type) {
    for (const auto* r = first; r && r->type_0 != 0;
         r = reinterpret_cast<const r16::VoiceEffectRecord*>(reinterpret_cast<const uint8_t*>(r) + r->size_4))
        if (r->type_0 == type) return r;
    return nullptr;
}
struct DeferRecord : r16::VoiceEffectRecord {  // type 8
    uint32_t enabled_8;
};
struct ChannelLevelBytes : r16::VoiceEffectRecord {  // type 3: 0..127 or register selectors
    uint8_t pad_8[2];
    uint8_t count_A;
    uint8_t pad_B;
    int8_t levels_C[16];
};
struct ChannelLevelFloats : r16::VoiceEffectRecord {  // type 9: >= 0 literal, < 0 selector
    float levels_8[16];
};

// A 0..127 parameter (literal, register or random) as a 0..1 level.
float ParamLevel(const Instance* s, int8_t value) {
    const int32_t v = r8::ResolveParam(reinterpret_cast<const r8::ParamOwner*>(s), value);
    return float(std::min(v, 127)) / 127.0f;
}
// A float channel level: non-negative values are used as they are; negative ones select a
// register (scaled from 0..127) or, for -5 and below -69, a random 0..1 value.
float FloatLevel(const Instance* s, float value) {
    if (value >= 0.0f) return value;
    const int32_t selector = -static_cast<int32_t>(value);
    if (selector == 5 || selector >= 0x46) return float(small2::R250Next() % 0x10000) * (1.0f / 65536.0f);
    return ParamLevel(s, static_cast<int8_t>(-selector));
}

}  // namespace

// @func 0x006DFC80 BuildStreamPlayParams
// Fills the MultiStream play request for the stream sound record a Stream grain points at:
// file path ("<root>/<name>"), priority, volume and volume curve, pitch and pan, stream
// mode bits, the optional extra and effect blocks, per-channel levels and the owner's
// positional parameters.
void BuildStreamPlayParams(Instance* s, const GrainList* list, const uint8_t* grain, valloc::StreamPlayParams* out) {
    auto* bank = static_cast<SoundBank*>(s->bank_240);
    const uint32_t offset = (uint32_t(grain[1]) << 16) | (uint32_t(grain[2]) << 8) | grain[3];
    const auto* sound =
        reinterpret_cast<const valloc::StreamSoundRecord*>(static_cast<const uint8_t*>(BankSection34(bank)) + offset);
    const auto* soundBytes = reinterpret_cast<const uint8_t*>(sound);

    // The header grows by the optional level fields.
    uint32_t header = 0x24;
    if (sound->flags_E & 0x4000) header += 4;
    if (sound->flags_E & 0x8000) header += 8;
    const bool hasExtra = (sound->streamFlags_14 & 0x40) != 0;

    out->owner_0 = s;
    out->grain_4 = grain;
    out->field_1DC = sound->streamFlags_14;
    out->sound_1F4 = sound;
    out->extra_1F8 = hasExtra ? soundBytes + header : nullptr;
    out->effects_1FC = (sound->flags_E & 0x100)
                           ? reinterpret_cast<const r16::VoiceEffectRecord*>(soundBytes + header + (hasExtra ? 0x24 : 0))
                           : nullptr;
    const auto* defer = static_cast<const DeferRecord*>(FindRecord(out->effects_1FC, 8));
    const bool deferEnabled = defer && defer->enabled_8 != 0;

    uint32_t mode = (sound->flags_E & 0x10) ? 4 : 0;
    if (!(sound->flags_E & 1)) mode |= 8;
    if (sound->flags_E & 0x200) mode |= 0x10;
    out->streamMode_1D8 = mode;
    out->userData_1F0 = s->streamUserData_21C;

    out->pitch_1E0 = ParamLevel(s, sound->volume_1);
    out->pan_1E4 = static_cast<int32_t>(r26::ResolvePanAngle(s, reinterpret_cast<const r26::PanSource*>(sound)));

    // NOTE: the api handler table doubles as the table of file roots here.
    const char* root = sound->rootIndex_20 < 16 ? static_cast<const char*>(r8::g_apiHandlers[sound->rootIndex_20]) : nullptr;
    if (!root) root = "/app_home";
    const auto* name = static_cast<const char*>(BankSection24ItemB(bank, reinterpret_cast<const BankItem10*>(sound)));
    SafeSNPrintf(out->path_204, sizeof(out->path_204), "%s/%s", root, name);
    out->path_8 = out->path_204;
    out->field_C = 0;
    out->deferred_10 = (out->field_1DC & 0x10) ? 1 : 0;
    out->field_14 = sound->field_18;
    out->field_18 = sound->field_1C;
    out->ownerField8_24 = s->field_8;

    uint32_t flags = 0;
    if (sound->flags_E & 0x20) flags |= 2;
    if ((out->field_1DC & 0x20) && (out->field_1DC & 0x10)) flags |= 8;
    if (deferEnabled) flags |= 0x20;
    if (s->flags_4 & 0x200000) flags |= 1;
    if (s->flags_4 & 0x400000) flags |= 0x10;
    out->flags_28 = flags;
    out->priority_2D = sound->priority_0;
    static constexpr float kVolumeCurve[4] = {0.0f, 0.2f, 0.5f, 1.0f};
    out->volume_30 = kVolumeCurve[(sound->flags_E >> 1) & 3];
    out->group_2C = list->group_1;
    out->field_FC = 0xDC;
    out->field_100 = 0x3C;
    out->field_34 = sound->field_A;
    out->field_36 = sound->field_C;
    out->ownerVolume_10C = s->volume_120;
    out->ownerField12C_110 = s->field_12C;
    out->ownerField13C_114 = s->field_13C;
    std::memcpy(&out->positional_124, &s->positional_168, sizeof(out->positional_124));

    out->channels_38.flags_0 = 12;
    for (int i = 0; i < 16; ++i) {
        out->channels_38.volume_4[i] = 1.0f;
        out->channels_38.azimuth_44[i] = s->userData_130;
    }
    if (out->effects_1FC) {
        if (const auto* floats = static_cast<const ChannelLevelFloats*>(FindRecord(out->effects_1FC, 9))) {
            for (int i = 0; i < 16; ++i) out->channels_38.volume_4[i] = FloatLevel(s, floats->levels_8[i]);
        } else if (const auto* bytes = static_cast<const ChannelLevelBytes*>(FindRecord(out->effects_1FC, 3))) {
            const int count = std::min<int>(bytes->count_A, 16);
            for (int i = 0; i < 16; ++i) out->channels_38.volume_4[i] = i < count ? ParamLevel(s, bytes->levels_C[i]) : 0.0f;
        }
    }

    out->streamChild_200 = s->streamChild_248;
    if (!out->streamChild_200) out->field_1DC &= ~0xEu;
}

// @func 0x006E05D8 Stream
// Starts the stream sound the grain names as a child of the instance (once per instance).
// A sound started paused pauses its whole tree from the root.
int32_t Stream(Instance* s, const GrainList* list, uint8_t* data) {
    if (!r26::g_streamPlugin) return 0;
    Trace(s, " Stream");
    if (s->flags_4 & 0x20) return 0;
    s->flags_4 |= 0x10;
    valloc::StreamPlayParams params{};
    BuildStreamPlayParams(s, list, data, &params);
    if (const uint32_t child = r26::g_streamPlugin->startStream_0(&params)) hand::AttachChild(s, child);
    if (params.flags_28 & 1) {
        Instance* root = s;
        while (root->parent_228) root = root->parent_228;
        hand::PauseSound(root->handle_0);
    }
    return 0;
}

// @func 0x006E07E0 StreamMultiTrackVolumesEx
// Sets the volume of each track of the instance's stream child. The bank record holds a
// 16-bit track mask (+2), 16 volumes (+4, 0..127 or a register reference: -1..-4 local,
// -6..-69 global, other negatives random) and 16 pans (+0x44).
int32_t StreamMultiTrackVolumesEx(Instance* s, const GrainList*, uint8_t* data) {
    Trace(s, "Stream MultiTrack Volumes Ex");
    if (!r26::g_streamPlugin || !s->streamChild_248) return 0;
    void* stream = *s->streamChild_248;
    const uint32_t offset = (uint32_t(data[1]) << 16) | (uint32_t(data[2]) << 8) | data[3];
    const auto* record = static_cast<const uint8_t*>(BankSection34(static_cast<SoundBank*>(s->bank_240))) + offset;
    const uint16_t mask = *reinterpret_cast<const uint16_t*>(record + 2);
    const auto* volumes = reinterpret_cast<const float*>(record + 4);
    const auto* pans = reinterpret_cast<const float*>(record + 0x44);

    struct {
        int32_t count = 4;  // NOTE: written as 4 before the call, as in the original
        float levels[16];
    } info{};
    uint32_t tracks = 0;
    if (!r26::g_streamPlugin->getTracks_C(stream, &info, &tracks)) return 0;

    float trackPans[16] = {};
    int32_t trackFlags[16] = {};
    for (uint32_t i = 0; i < tracks && i < 16; ++i) {
        trackFlags[i] = 0x20;
        if (!(mask & (1u << i))) {
            trackPans[i] = 0.0f;
            continue;
        }
        int8_t value = static_cast<int8_t>(static_cast<int32_t>(volumes[i]));
        if (value < 0) {
            const int reg = -value;
            if (reg < 5) value = s->registers_164[reg - 1];
            else if (reg > 5 && reg < 0x46) value = r8::g_globalRegisters[reg];
            else value = static_cast<int8_t>(int16_t(small2::R250Next()) % 128);
            if (value < 0) value = 0;
        }
        info.levels[i] = std::min(float(value), 127.0f) / 127.0f;
        trackPans[i] = pans[i];
    }
    info.count = 4;
    r26::g_streamPlugin->setTrackVolumes_10(stream, &info, tracks, trackPans, trackFlags);
    return 0;
}

// @func 0x006DCED4 Lfo
// Starts (or stops) one of the instance's LFOs from the bank record the grain points at.
int32_t Lfo(Instance* s, const GrainList*, uint8_t* data) {
    Trace(s, "LFO");
    const uint32_t offset = (uint32_t(data[1]) << 16) | (uint32_t(data[2]) << 8) | data[3];
    lfo::StartLfo(s, static_cast<const uint8_t*>(BankSection34(static_cast<SoundBank*>(s->bank_240))) + offset);
    return 0;
}

// @func 0x006DEAA4 GotoRandomMarkerEx
// Goto Random Marker with a bank record: { s8 lo, s8 hi, s8 mode, s8 window, s8 historyPos,
// s8 history[16], u8 state }. Mode 0 picks any marker in [lo, hi]; mode 1 avoids the last
// `window` picks (kept in the record's circular history), and once all but one value is
// in the window it cycles deterministically through the one left out.
int32_t GotoRandomMarkerEx(Instance* s, const GrainList* list, uint8_t* data) {
    Trace(s, "Goto Random Marker Ex");
    if (++g_gotoJumpsThisTick > 8) {
        ReportErrorCause(0x84, 8, 0, 0, 0);
        --s->grain_236;
        return 1;
    }
    const uint32_t offset = (uint32_t(data[1]) << 16) | (uint32_t(data[2]) << 8) | data[3];
    struct Record {
        int8_t lo, hi, mode, window, pos;
        int8_t history[16];
        uint8_t state;  // 0 history not full yet, 1 full, 2 cycling through the left-out value
    };
    auto* rec = reinterpret_cast<Record*>(static_cast<uint8_t*>(BankSection34(static_cast<SoundBank*>(s->bank_240))) + offset);
    const int32_t span = int8_t(rec->hi - rec->lo + 1);
    int32_t window = std::min<int32_t>(rec->window < 16 ? rec->window : 16, span - 1);
    auto historyAt = [rec](int32_t i) { return int32_t(rec->history[((i % 16) + 16) % 16]); };
    auto randomPick = [&] { return rec->lo + int32_t(small2::R250Next()) % span; };

    if (rec->state == 0) rec->state = rec->history[window - 1 < 0 ? 0 : window - 1] != -1;
    int32_t marker = 0;
    if (rec->mode == 0) {
        marker = randomPick();
    } else if (rec->mode != 1) {
        ReportErrorCause(0xC, uint32_t(rec->mode), 0, 0, 0);
    } else if (rec->state == 1 && window == span - 1) {
        // Every value but one is in the window: take the missing one, then keep cycling.
        int32_t all = 0, seen = 0;
        for (int32_t i = 0; i < span - 1; ++i) {
            all += rec->lo + i;
            seen += rec->history[i];
        }
        marker = int8_t(all + rec->hi - seen);
        rec->state = 2;
    } else if (rec->state == 2) {
        marker = historyAt(rec->pos - window + 15);
    } else {
        const int32_t start = rec->pos - window + 16;
        bool repeat;
        do {
            marker = randomPick();
            repeat = false;
            for (int32_t i = start; i < rec->pos + 16 && !repeat; ++i) repeat = historyAt(i) == marker;
        } while (repeat);
    }
    GrainTracePrintf("  marker %i\n", marker);

    for (int i = 0; i < list->count_4; ++i) {
        const uint8_t* g = Grains(s, list) + i * 8;
        if (g[0] == kMarker && static_cast<int8_t>(g[1]) == marker) {
            s->grain_236 = static_cast<int16_t>(i - 1);
            rec->history[rec->pos] = int8_t(marker);
            rec->pos = int8_t((rec->pos + 1) % 16);
            return 0;
        }
    }
    ReportErrorCause(0xC, static_cast<uint32_t>(marker), 0, 0, 0);
    return -1;
}

// @func 0x006DD47C RandomPlayEx
// Random Play with a bank record { s8 choices, s8 perBlock, s8 mode, s8 window, s8 pos,
// s8 history[16], u8 state }: mode 1 avoids the last `window` blocks played (32 tries at
// most); once every block but one is in the window the left-out one is played and the
// history starts over.
int32_t RandomPlayEx(Instance* s, const GrainList* list, uint8_t* data) {
    Trace(s, "Random Play Ex");
    if (s->blockActive_238) {
        // Same report as Random Play: nested random blocks are not allowed.
        return RandomPlay(s, list, data);
    }
    if (++g_gotoJumpsThisTick > 8) {
        ReportErrorCause(0x84, 8, 0, 0, 0);
        --s->grain_236;
        return 1;
    }
    const uint32_t offset = (uint32_t(data[1]) << 16) | (uint32_t(data[2]) << 8) | data[3];
    struct Record {
        int8_t choices, perBlock, mode, window, pos;
        int8_t history[16];
        uint8_t state;
    };
    auto* rec = reinterpret_cast<Record*>(static_cast<uint8_t*>(BankSection34(static_cast<SoundBank*>(s->bank_240))) + offset);
    const int32_t n = rec->choices;
    const int32_t window = std::min<int32_t>(rec->window < 16 ? rec->window : 16, n - 1);
    auto historyAt = [rec](int32_t i) { return int32_t(rec->history[((i % 16) + 16) % 16]); };
    auto randomPick = [n] { return int32_t(small2::R250Next()) % n; };

    if (rec->state == 0) rec->state = rec->history[window - 1 < 0 ? 0 : window - 1] != -1;
    int32_t choice = 0;
    if (rec->mode == 0) {
        choice = randomPick();
    } else if (rec->mode != 1) {
        ReportErrorCause(0xC, uint32_t(rec->mode), 0, 0, 0);
    } else if (rec->state == 1 && window == n - 1) {
        int32_t all = 0, seen = 0;
        for (int32_t i = 0; i < n - 1; ++i) {
            all += i;
            seen += rec->history[i];
        }
        choice = int8_t(all + n - seen - 1);
        rec->state = 2;
    } else if (rec->state == 2) {
        choice = randomPick();
        rec->pos = 0;
        rec->state = 0;
        for (int8_t& h : rec->history) h = -1;
    } else {
        const int32_t start = rec->pos - window + 16;
        for (int tries = 0;; ++tries) {
            choice = randomPick();
            bool repeat = false;
            for (int32_t i = start; i < rec->pos + 16 && !repeat; ++i) repeat = historyAt(i) == choice;
            if (!repeat) break;
            if (tries + 1 >= 0x20) {  // give up avoiding repeats
                choice = randomPick();
                break;
            }
        }
    }
    StartBlock(s, choice, n, rec->perBlock);
    rec->history[rec->pos] = int8_t(choice);
    rec->pos = int8_t((rec->pos + 1) % 16);
    return 0;
}

namespace {
using Handler = int32_t (*)(Instance*, const GrainList*, uint8_t*);

int32_t NullTrace(Instance* s, const GrainList*, uint8_t*) {
    return r8::TraceNullGrain(reinterpret_cast<const r8::GrainState*>(s));
}
int32_t XrefTrace(Instance* s, const GrainList*, uint8_t*) {
    return r8::TraceXrefGrain(reinterpret_cast<const r8::GrainState*>(s));
}
int32_t Unsupported(Instance* s, const GrainList*, uint8_t* data) { return UnsupportedRequest(s, nullptr, data); }

// Grain handlers by opcode (table at 0x00F8DD78). Null entries are opcodes whose handler is
// not ported yet; they are reported as invalid.
constexpr Handler kHandlers[0x34] = {
    NullTrace, nullptr, XrefTrace, XrefNum,                                   // 0x00
    Lfo, PlayChildSound, StopChildSound, Plugin,                // 0x04
    BranchToChildSound, nullptr, Ducker, Reverb,                              // 0x08
    Unsupported, Unsupported, Unsupported, Unsupported,                       // 0x0C
    Unsupported, Unsupported, Unsupported, Unsupported,                       // 0x10
    Null, LoopStart, LoopEnd, LoopContinue,                                   // 0x14
    StopSound, RandomPlay, RandomDelay, RandomPitchbend,                      // 0x18
    SetPitchbend, AddPitchbend, SetRegister, SetRegisterRandom,               // 0x1C
    IncrementRegister, DecrementRegister, TestRegister, Marker,               // 0x20
    GotoMarker, GotoRandomMarker, WaitForVoices, PlayCycle,                   // 0x24
    AddRegister, KeyOffVoices, SilenceVoices, OnStopMarker,                   // 0x28
    CopyRegister, Stream, GotoRandomMarkerEx, Delay,                       // 0x2C
    RandomPlayEx, StreamMultiTrackVolumes, StreamMultiTrackVolumesEx, WaitForSyncEvent,              // 0x30
};
}  // namespace

// @func 0x006E1860 ExecuteGrain
// Runs the instance's current grain and moves to the next one. Returns true when the sound
// has finished (bad data, a handler asked to stop, or the list ended with no voices and no
// children left); otherwise grainWait_234 holds the ticks until the next grain.
bool ExecuteGrain(Instance* s) {
    const auto* list = static_cast<const GrainList*>(s->sound_54);
    if (!list) {
        ErrorPrintf("%s(%d) : Invalid Sound pointer in handler.\n", kFile, 0xD3F);
        s->grain_236 = -1;
        return true;
    }
    if (s->grain_236 >= list->count_4) {
        ErrorPrintf("%s(%d) : Invalid next grain index in handler.\n", kFile, 0xD52);
        s->grain_236 = -1;
        return true;
    }
    auto* grain = const_cast<uint8_t*>(Grains(s, list)) + s->grain_236 * 8;
    const uint8_t type = grain[0];
    if (type >= 0x34 || !kHandlers[type]) {
        ErrorPrintf("%s(%d) : Invalid Opcode type of %x.\n", kFile, type >= 0x34 ? 0xD5D : 0xD63, type);
        return true;
    }
    const int32_t delay = kHandlers[type](s, list, grain);
    if (delay < 0) {
        s->grain_236 = -1;
        return true;
    }
    // Inside a Random Play / Play Cycle block: after its last grain, skip the other choices.
    if (s->blockActive_238 && --s->blockRemaining_23A == 0) {
        s->blockActive_238 = 0;
        s->grain_236 = int16_t(s->grain_236 + s->blockSkip_23C);
    }
    ++s->grain_236;
    if (s->grain_236 > list->count_4 - 1) {
        s->grain_236 = -1;
        return !OwnsVoices(s) && !s->firstChild_22C;
    }
    const uint8_t* next = Grains(s, list) + s->grain_236 * 8;
    s->grainWait_234 = uint16_t(*reinterpret_cast<const uint32_t*>(next + 4) + delay);
    return false;
}

// @func 0x006D93A8 TickBlockSound
// One synth tick of a block sound (handle type 5): counts its grain delay down and runs
// grains until one asks to wait. True when the sound has finished.
bool TickBlockSound(Instance* s) {
    if (!s || !(s->handle_0 & 0x80000000u) || hand::HandleType(s->handle_0) != 5) {
        ErrorPrintf("%s(%d) : Invalid parameter.\n", "src/common/blocksnd.cpp", 0x51B);
        return false;
    }
    if (s->grain_236 == -1) return !OwnsVoices(s) && !s->firstChild_22C;
    s->flags_4 &= ~0x50u;
    --s->grainWait_234;
    g_gotoJumpsThisTick = 0;
    bool finished = false;
    for (;;) {
        const bool run = g_grainFastForward ? g_grainFastForwardBudget > 0 && s->grain_236 != -1
                                            : !finished && s->grain_236 != -1 && s->grainWait_234 == 0;
        if (!run) return finished;
        if (s->flags_4 & 2) {  // paused: hold the delay
            ++s->grainWait_234;
            return finished;
        }
        finished = ExecuteGrain(s);
        if (int16_t(s->grainWait_234) < 0) s->grainWait_234 = 0;
        if (g_grainFastForward && g_grainFastForwardBudget > 0) --g_grainFastForwardBudget;
    }
}

}  // namespace snd::grain

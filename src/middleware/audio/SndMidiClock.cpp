// See SndMidiClock.h.
#include "middleware/audio/SndMidiClock.h"

#include "middleware/audio/SndRound13.h"

namespace snd::midi {

namespace {
uint32_t ReadBe32(const uint8_t* p) { return uint32_t(p[0]) << 24 | uint32_t(p[1]) << 16 | uint32_t(p[2]) << 8 | p[3]; }
uint16_t ReadBe16(const uint8_t* p) { return uint16_t(p[0] << 8 | p[1]); }
}  // namespace

uint32_t MidiClock::ReadVarLen() {
    uint32_t value = 0;
    uint8_t byte;
    do {
        byte = data_0[pos_28++];
        value = (value << 7) | (byte & 0x7F);
    } while (byte & 0x80);
    return value;
}

// Steps over the event at the read position, handling the meta events the clock cares
// about. NOTE: a sysex status (0xF0) is not consumed, as in the original.
// @func 0x00704520 MidiClock::ProcessEvent
void MidiClock::ProcessEvent() {
    const uint8_t status = data_0[pos_28];
    if (status == 0xF0) return;
    if (status != 0xFF) {
        switch (status & 0xF0) {
        case 0x80: case 0x90: case 0xA0: case 0xB0: case 0xE0: pos_28 += 3; break;
        case 0xC0: case 0xD0: pos_28 += 2; break;
        case 0xF0: pos_28 += (status == 0xF2 || status == 0xF3) ? 3 : 1; break;
        default: break;  // running status is not supported
        }
        return;
    }
    const uint8_t type = data_0[pos_28 + 1];
    const uint8_t* event = data_0 + pos_28;
    switch (type) {
    case 0x2F:  // end of track
        pos_28 += 2 + event[2];
        flags_54 |= kEndOfTrack;
        break;
    case 0x51:  // tempo
        tempo_30 = uint32_t(event[3]) << 16 | uint32_t(event[4]) << 8 | event[5];
        pos_28 += 6;
        flags_54 |= kTempoChanged;
        break;
    case 0x58: {  // time signature: numerator, log2(denominator)
        static const uint32_t kPowersOfTwo[10] = {1, 2, 4, 8, 16, 32, 64, 128, 256, 512};  // 0x00F8EC24
        beatsPerMeasure_34 = event[3];
        beatUnit_38 = kPowersOfTwo[event[4] % 10];
        pos_28 += 7;
        flags_54 |= kTimeSignatureChanged;
        break;
    }
    case 0x59:  // key signature
        pos_28 += 2 + event[2] + 1;
        break;
    case 0x06: {  // marker: note-length and register commands
        pos_28 += 2;
        const uint32_t length = ReadVarLen();
        const char* text = reinterpret_cast<const char*>(data_0 + pos_28);
        if (text[0] == 'x' || text[0] == 'X') {
            ParseNoteLength(text, static_cast<uint8_t>(length));
            ++noteLengthMarkers_50;
            flags_54 |= kNoteLengthSet;
        } else if (text[0] == 'r' || text[0] == 'R') {
            r13::ApplyRegisterCommand(soundHandle_60, text, static_cast<uint8_t>(length));
        }
        pos_28 += length;
        break;
    }
    default:
        pos_28 += 2;
        pos_28 += ReadVarLen();
        break;
    }
}

// Runs every event whose delta time has elapsed (zero deltas chain), applies tempo and
// time-signature changes and reads the next delta.
// @func 0x0070494C MidiClock::ProcessDueEvents
void MidiClock::ProcessDueEvents() {
    while (tick_8 >= nextEvent_10) {
        tick_8 -= nextEvent_10;
        ProcessEvent();
        while (data_0[pos_28] == 0 && !(flags_54 & kEndOfTrack)) {
            ++pos_28;
            ProcessEvent();
        }
        if (flags_54 & kTimeSignatureChanged) {
            ticksPerBeat_3C = division_64 * 4u / beatUnit_38;
            tickInBeat_44 = beatInMeasure_48 = measure_4C = 0;
        }
        if (flags_54 & kTempoChanged) nsPerTick_40 = tempo_30 * 1000u / division_64;
        flags_54 &= ~uint32_t(kTempoChanged | kTimeSignatureChanged);
        if (flags_54 & kEndOfTrack) return;
        nextEvent_10 = ReadVarLen();
    }
}

// Consumes the pending ticks one by one, counting beats and measures and flagging
// note-length boundaries.
// @func 0x00704AFC MidiClock::AdvanceTicks
void MidiClock::AdvanceTicks() {
    while (pendingTicks_18 != 0) {
        --pendingTicks_18;
        flags_54 |= kTick;
        if (++tickInBeat_44 == ticksPerBeat_3C) {
            tickInBeat_44 = 0;
            flags_54 |= kBeat;
            if (++beatInMeasure_48 == beatsPerMeasure_34) {
                beatInMeasure_48 = 0;
                flags_54 |= kMeasure;
                ++measure_4C;
                if (noteMeasures_5C != 0 && measure_4C % noteMeasures_5C == 0) flags_54 |= kNoteLength;
            }
        }
        ++tick_8;
        ProcessDueEvents();
        if (flags_54 & kEndOfTrack) return;
        if (noteTicks_58 != 0 && (beatInMeasure_48 * ticksPerBeat_3C + tickInBeat_44) % noteTicks_58 == 0)
            flags_54 |= kNoteLength;
    }
}

// @func 0x00704C3C MidiClock::Open
int32_t MidiClock::Open(const uint8_t* smf, uint32_t soundHandle) {
    if (!smf) {
        flags_54 |= kEndOfTrack;
        return 1;
    }
    data_0 = smf;
    const uint16_t division = ReadBe16(smf + 0xC);
    division_64 = division;
    if (smf[0] != 'M' || smf[1] != 'T' || smf[2] != 'h' || smf[3] != 'd' || ReadBe32(smf + 4) != 6 ||
        ReadBe16(smf + 8) > 2 || (division & 0x8000) || division == 0)
        return 0;
    const uint8_t* track = smf + 0xE;
    if (track[0] != 'M' || track[1] != 'T' || track[2] != 'r' || track[3] != 'k') return 0;
    trackLength_2C = ReadBe32(track + 4);
    soundHandle_60 = soundHandle;
    tempo_30 = 500000;
    pos_28 = 0x16;
    beatsPerMeasure_34 = beatUnit_38 = 4;
    tickInBeat_44 = beatInMeasure_48 = measure_4C = noteLengthMarkers_50 = 0;
    pendingNs_20 = pendingTicks_18 = tick_8 = 0;
    noteTicks_58 = noteMeasures_5C = 0;
    ticksPerBeat_3C = division;
    nsPerTick_40 = 500000000u / division;
    flags_54 = 0;
    nextEvent_10 = ReadVarLen();
    ProcessDueEvents();
    flags_54 |= kTick | kBeat | kMeasure;
    return 1;
}

// @func 0x00704E3C MidiClock::AddTime
void MidiClock::AddTime(uint64_t ns) {
    if (flags_54 & kEndOfTrack) return;
    flags_54 &= ~uint32_t(kPerAdvance);
    pendingNs_20 += ns;
    if (pendingNs_20 < nsPerTick_40) return;
    pendingTicks_18 += pendingNs_20 / nsPerTick_40;
    pendingNs_20 %= nsPerTick_40;
    AdvanceTicks();
}

// @func 0x007043AC MidiClock::ParseNoteLength
void MidiClock::ParseNoteLength(const char* token, uint8_t length) {
    const char kind = token[1];
    if (kind == '-') {
        if (token[2] == '1') noteTicks_58 = noteMeasures_5C = 0;
        return;
    }
    if (kind == '0') {
        if (length == 2) {
            noteMeasures_5C = 0;
            noteTicks_58 = 1;
        }
        return;
    }
    uint32_t n = 0;
    for (uint32_t i = 2; i < length && token[i] >= '0' && token[i] <= '9'; ++i) n = n * 10 + (token[i] - '0');
    noteMeasures_5C = 0;
    switch (kind) {
    case 'T': case 't': noteTicks_58 = (division_64 >> 4) * n; break;
    case 'S': case 's': noteTicks_58 = (division_64 >> 2) * n; break;
    case 'E': case 'e': noteTicks_58 = (division_64 >> 1) * n; break;
    case 'Q': case 'q': noteTicks_58 = division_64 * n; break;
    case 'M': case 'm': noteTicks_58 = 0; noteMeasures_5C = n; break;
    default: noteTicks_58 = 1; break;
    }
}


}  // namespace snd::midi

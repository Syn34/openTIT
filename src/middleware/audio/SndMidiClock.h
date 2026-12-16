// MIDI clock of a 989snd sound: follows a type 0/1 Standard MIDI File's first track in
// real time to report ticks, beats, measures and note-length boundaries (tempo and time
// signature meta events, "x"/"X" note-length markers and "r"/"R" register commands).
#pragma once

#include <cstdint>

namespace snd::midi {

struct MidiClock {
    enum Flags : uint32_t {
        kTick = 0x1,
        kBeat = 0x2,
        kMeasure = 0x4,
        kTempoChanged = 0x8,
        kTimeSignatureChanged = 0x10,
        kEndOfTrack = 0x40,
        kNoteLength = 0x80,   // a note-length (or measure-count) boundary was crossed
        kNoteLengthSet = 0x100,
        kPerAdvance = kTick | kBeat | kMeasure | kNoteLength | kNoteLengthSet,
    };

    const uint8_t* data_0 = nullptr;  // the whole SMF image
    uint64_t tick_8 = 0;              // ticks since the last event
    uint64_t nextEvent_10 = 0;        // delta time of the next event
    uint64_t pendingTicks_18 = 0;
    uint64_t pendingNs_20 = 0;        // time not yet worth a tick
    uint32_t pos_28 = 0;              // read offset in data_0
    uint32_t trackLength_2C = 0;
    uint32_t tempo_30 = 500000;       // microseconds per quarter note
    uint32_t beatsPerMeasure_34 = 4;
    uint32_t beatUnit_38 = 4;
    uint32_t ticksPerBeat_3C = 0;
    uint32_t nsPerTick_40 = 0;
    uint32_t tickInBeat_44 = 0;
    uint32_t beatInMeasure_48 = 0;
    uint32_t measure_4C = 0;
    uint32_t noteLengthMarkers_50 = 0;
    uint32_t flags_54 = 0;
    uint32_t noteTicks_58 = 0;        // note-length period in ticks (0 = off)
    uint32_t noteMeasures_5C = 0;     // or in measures
    uint32_t soundHandle_60 = 0;      // owner of local registers
    uint16_t division_64 = 0;         // ticks per quarter note

    // Starts the clock on an SMF image ("MThd", format <= 2, metrical division, then
    // "MTrk"). 1 on success (and for no data: the clock is then at its end), 0 for a file
    // it cannot follow.
    int32_t Open(const uint8_t* smf, uint32_t soundHandle);
    // Advances by `ns` nanoseconds; per-advance flags are cleared first.
    void AddTime(uint64_t ns);
    // Note-length token ("<x>Q4", "<x>E2", "<x>M3", "<x>-1", ...): sets the period in ticks
    // from the division, or a measure count.
    void ParseNoteLength(const char* token, uint8_t length);

private:
    void AdvanceTicks();
    void ProcessDueEvents();
    void ProcessEvent();
    uint32_t ReadVarLen();
};

}  // namespace snd::midi

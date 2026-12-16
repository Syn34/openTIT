// Mixer settings records: the bus and master processing chains described by a BXL2
// settings tree (groups of type 1, values in type-4 records) applied to the bus/master
// module hosts.
#pragma once

#include <cstdint>

#include "middleware/audio/SndSmall2.h"

namespace snd::settings {

using small2::RecordHeader;

// A value record's payload (big-endian word at +4) read as integer, float or flag.
int32_t IntValue(const RecordHeader* group);
float FloatValue(const RecordHeader* group);
bool FlagValue(const RecordHeader* group);
// Decibels to linear gain.
float DbToGain(float db);

// Applies a bus settings group to bus `bus` (a negative bus takes the bus index stored in
// the group): oscillator/final volume/pre-amp gains (dB), mode and 409F module, the 3158
// module with its two dynamics stages, the optional routing to another host, and the four
// EQ bands. Returns 1.
int32_t ApplyBusSettings(const RecordHeader* group, int32_t bus);
// Applies a master settings group: oscillator, pre-amp gain, mode/409F, CA2B and 030A
// modules, ultra maximizer, 3158 module with its dynamics stages, four EQ bands, the D5BB
// mode and the 24-entry mix matrix. Returns 1.
int32_t ApplyMasterSettings(const RecordHeader* group);
// snd_bfgPresetHandler_LR1: applies an LR1 reverb preset group to the LR1 instance of a
// bus: the bus comes from the data when `apiBus` is -1 (and the data has one), else from
// `apiBus`. Sets the 12 reverb settings (gains in dB, times in ms, frequencies / 20 kHz),
// the output, the optional tap (mono 'M', stereo 'S' or default channel mode) and the
// filter. 1 when applied, 0 when the bus has no LR1 instance.
int32_t ApplyLr1Preset(const RecordHeader* group, int32_t apiBus, const char* name);

}  // namespace snd::settings

// PC sound output for Bink movies.
//
// The console hands decoded movie PCM to libaudio through the "sound system" installed
// with BinkSetSoundSystem. The port has no audio device layer yet, so this output keeps a
// per-track queue and mixes everything down to interleaved stereo on demand: whatever
// platform audio device the port grows pulls movie sound with MixMovieSound().
#pragma once

#include "middleware/bink/Bink.h"

#include <cstddef>
#include <cstdint>

namespace bink {

// The SoundSystemOpen callback for the queued PC output (param unused).
SoundOutput* OpenPcSoundOutput(void* param);

// Installs the PC output (bink::SetSoundSystem(OpenPcSoundOutput, nullptr)).
bool InstallPcSoundOutput();

// Mixes up to `frames` stereo frames of queued movie sound at `sampleRate` into `out`
// (interleaved L/R, int16) and consumes them. Missing data is written as silence.
// Returns the number of frames that carried movie sound.
size_t MixMovieSound(int16_t* out, size_t frames, uint32_t sampleRate);

}  // namespace bink

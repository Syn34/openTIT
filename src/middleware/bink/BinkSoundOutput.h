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

// BinkOpenLibAudio: sets the output speaker layout (<= 2 -> that many, else 8) and
// returns the open function for SetSoundSystem.
SoundSystemOpen OpenLibAudio(uint32_t speakers);

// Channel controls of the PC output (trackId ~0u = every track of the movie).
// Pan runs 0..0x10000 (0x8000 centre); speaker volumes are linear, 1.0 = unity.
void SetMovieSoundPan(const void* movie, uint32_t trackId, int32_t pan);
bool SetMovieSoundOn(const void* movie, uint32_t trackId, bool on);
bool PauseMovieSound(const void* movie, bool paused);
void SetMovieSoundSpeakerVolumes(const void* movie, uint32_t trackId, const float* volumes, uint32_t count);

// Mixes up to `frames` stereo frames of queued movie sound at `sampleRate` into `out`
// (interleaved L/R, int16) and consumes them. Missing data is written as silence.
// Returns the number of frames that carried movie sound.
size_t MixMovieSound(int16_t* out, size_t frames, uint32_t sampleRate);

}  // namespace bink

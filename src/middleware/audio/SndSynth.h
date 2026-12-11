// Boomrang synth interface (src/common/boomrang/snd_synth_interface.cpp): voice context
// queries, voice data type mapping and the counted synth lock.
#pragma once

#include <cstdint>

#include "middleware/audio/SndRound8.h"

namespace snd::synth {

// True once the voice behind `ctx` has stopped (or has faded below 0.2 after key-off).
bool IsVoiceContextFinished(r8::VoiceContext* ctx);
// Maps a bank data type (0..4, or the 0x8000000x aliases) to the synth voice type; -1 if unknown.
int32_t GetVoiceType(int32_t dataType);

// Counted synth lock: every lock must be matched by one unlock.
void MySynthLock();
void MySynthUnlock();

}  // namespace snd::synth

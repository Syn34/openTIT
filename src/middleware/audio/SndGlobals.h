// Library-wide state of the 989snd sound library and its accessors. The globals are
// named from how the library uses them (api.cpp error reporting, bank loading,
// sndhand.cpp handler list, output-mode setup, MultiStream init).
#pragma once

#include <cstdint>

namespace snd {

struct SoundHandler;  // active sound instance; linked through its "next" field

// Tick counter of the sound update loop; printed as the first field of handler
// diagnostics ("%d: handle %x, grain %i: %s"). Reset to 0 by snd init.
uint32_t GetTick();
void SetTick(uint32_t tick);

// Speaker/output mode chosen by snd_SetOutputMode (0..4 stereo/surround variants).
int32_t GetOutputMode();

// Result code of the last snd_BankLoadFromMemEx (0 = ok, 0x103 = misaligned address).
int32_t GetLastBankLoadError();

// Head of the active sound-handler list maintained by sndhand.cpp.
SoundHandler* GetFirstHandler();
void SetFirstHandler(SoundHandler* handler);

// Number of sounds playing in a voice group (0..31).
int32_t GetGroupActiveCount(int32_t group);

// Nesting count of voice-allocation locks; Unlock never drops below zero.
void LockVoiceAllocation();
void UnlockVoiceAllocation();
int32_t VoiceAllocationLockDepth();

// Number of output channels MultiStream was initialised for (2, 4, 6 or 8).
uint32_t GetStreamChannelCount();
void SetStreamChannelCount(uint32_t channels);

}  // namespace snd

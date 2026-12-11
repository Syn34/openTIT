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
void SetOutputMode(int32_t mode);

// Result code of the last snd_BankLoadFromMemEx (0 = ok, 0x103 = misaligned address).
int32_t GetLastBankLoadError();
void SetLastBankLoadError(int32_t error);

// Head of the active sound-handler list maintained by sndhand.cpp.
SoundHandler* GetFirstHandler();
void SetFirstHandler(SoundHandler* handler);

// Per-voice owner table, indexed by voice number (0 .. voice count-1).
// NOTE: "owner" is inferred from the voice routines that consult it.
constexpr int kMaxVoices = 256;
void* GetVoiceOwner(int voice);
void SetVoiceOwner(int voice, void* owner);

// Nesting count of voice-allocation locks; Unlock never drops below zero.
void LockVoiceAllocation();
void UnlockVoiceAllocation();
int32_t VoiceAllocationLockDepth();

// Number of output channels MultiStream was initialised for (2, 4, 6 or 8).
uint32_t GetStreamChannelCount();
void SetStreamChannelCount(uint32_t channels);

}  // namespace snd

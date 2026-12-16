#include "SndGlobals.h"
#include "middleware/audio/SndSpeakers.h"

namespace snd {

namespace {
uint32_t gTick = 0;
int32_t gOutputMode = 0;
int32_t gLastBankLoadError = 0;
SoundHandler* gFirstHandler = nullptr;
void* gVoiceOwners[kMaxVoices] = {};
int32_t gVoiceLockDepth = 0;

bool ValidVoice(int voice) { return voice >= 0 && voice < kMaxVoices; }
}  // namespace

// @func 0x006D4F74 GetTick
uint32_t GetTick() { return gTick; }

// @func 0x006E7EB4 SetTick
void SetTick(uint32_t tick) { gTick = tick; }

// @func 0x006D4F80 GetOutputMode
int32_t GetOutputMode() { return gOutputMode; }

void SetOutputMode(int32_t mode) { gOutputMode = mode; }

// @func 0x006D585C GetLastBankLoadError
int32_t GetLastBankLoadError() { return gLastBankLoadError; }

void SetLastBankLoadError(int32_t error) { gLastBankLoadError = error; }

// @func 0x006E6AA0 GetFirstHandler
SoundHandler* GetFirstHandler() { return gFirstHandler; }

void SetFirstHandler(SoundHandler* handler) { gFirstHandler = handler; }

// @func 0x006EAF04 GetVoiceOwner
void* GetVoiceOwner(int voice) { return ValidVoice(voice) ? gVoiceOwners[voice] : nullptr; }

void SetVoiceOwner(int voice, void* owner) {
    if (ValidVoice(voice)) gVoiceOwners[voice] = owner;
}

void LockVoiceAllocation() { ++gVoiceLockDepth; }

// @func 0x006EAF1C UnlockVoiceAllocation
void UnlockVoiceAllocation() {
    if (gVoiceLockDepth > 0) --gVoiceLockDepth;
}

int32_t VoiceAllocationLockDepth() { return gVoiceLockDepth; }

// @func 0x0070CF24 GetStreamChannelCount
// The speaker count of the output (spk::g_maxSpeakers, set when the brb speakers start).
uint32_t GetStreamChannelCount() { return spk::g_maxSpeakers; }

void SetStreamChannelCount(uint32_t channels) { spk::g_maxSpeakers = channels; }

}  // namespace snd

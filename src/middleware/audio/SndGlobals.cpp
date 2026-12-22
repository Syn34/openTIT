#include "SndGlobals.h"
#include "middleware/audio/SndApi.h"
#include "middleware/audio/SndHandles.h"
#include "middleware/audio/SndSpeakers.h"

namespace snd {

namespace {
uint32_t gTick = 0;
SoundHandler* gFirstHandler = nullptr;
int32_t gVoiceLockDepth = 0;
}  // namespace

// @func 0x006D4F74 GetTick
uint32_t GetTick() { return gTick; }

// @func 0x006E7EB4 SetTick
void SetTick(uint32_t tick) { gTick = tick; }

// @func 0x006D4F80 GetOutputMode
int32_t GetOutputMode() { return api::g_apiSpeakerMode; }

// @func 0x006D585C GetLastBankLoadError
int32_t GetLastBankLoadError() { return static_cast<int32_t>(g_lastBankLoadError); }

// @func 0x006E6AA0 GetFirstHandler
SoundHandler* GetFirstHandler() { return gFirstHandler; }

void SetFirstHandler(SoundHandler* handler) { gFirstHandler = handler; }

// @func 0x006EAF04 GetGroupActiveCount
int32_t GetGroupActiveCount(int32_t group) { return hand::g_groupActiveCounts[group]; }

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

// openTIT - Audio front end: voice parameters, pausing and bus fades
// (0x00444108, 0x0044A78C-0x0044D9C0).
#include "sly/game/AudioSystem.h"
#include "sly/game/AudioTuning.h"

#include <algorithm>

#include "ape/memory/ApeMem.h"
#include "ape/memory/ApeRegionHeap.h"

#include <cmath>

namespace sly {
namespace audio {

namespace {

// Pause state (0x010AF1BD, 0x010AF1C0, 0x010AF1C4) and the mask last sent
// to the library (0x00F65BE0).
bool g_pauseAll = false;
uint32_t g_pausedGroups = 0;
bool g_systemPause = false;
uint32_t g_appliedPauseMask = 0;
bool g_pauseChanged = false;    // 0x00F65B88 set by SetPauseAll, cleared by the audio update

// Bus volume fades: current, target and change per second (0x010AF09C,
// 0x010AF0A8, 0x010AF0B4). NOTE: the start values (1.0) are assumed; the
// console arrays are set up outside the ported code. NOTE: the music start
// (0x0044A3D4) resets three of these from the music state table and hands
// them to the music voice as registers 0..2, so they look like the music
// state registers rather than bus volumes.
constexpr uint32_t kBusCount = 4;
MusicRegister g_busFades[kBusCount];

// Sends the difference between the wanted and the applied pause mask.
void ApplyPauseMask()
{
    uint32_t mask = g_pauseAll ? 0xFFFFFFFFu : 0u;
    mask |= g_pausedGroups;
    if (g_systemPause)
        mask |= 2;
    if (AudioEnabled()) {
        const uint32_t added = mask & ~g_appliedPauseMask;
        const uint32_t removed = g_appliedPauseMask & ~mask;
        if (added)
            Backend().PauseGroups(added);
        if (removed)
            Backend().ResumeGroups(removed);
        g_appliedPauseMask = mask;
    }
}

// Voice groups of the categories (0x00F65AB0); dialog also plays on the
// second dialog group (0x00F65B28).
constexpr uint32_t kCategoryGroups[3] = { 0, 1, 2 };
constexpr uint32_t kDialogGroup2 = 0x1E;

// Audio heap and its memory (0x00F65B58 / 0x00F65B5C).
ape::ApeRegionHeap* g_audioHeap = nullptr;
void* g_audioHeapMemory = nullptr;
size_t g_audioHeapBytes = 0;
// Main audio heap (0x00F65B50, memory 0x00F65B54), created by the audio
// system start-up with this size. NOTE: the port creates it on first use.
constexpr size_t kMainAudioHeapBytes = 0x104CCCC;
ape::ApeRegionHeap* g_mainAudioHeap = nullptr;
void* g_mainAudioHeapMemory = nullptr;

bool InRegion(const void* p, const void* base, size_t bytes)
{
    const auto* b = static_cast<const uint8_t*>(base);
    const auto* q = static_cast<const uint8_t*>(p);
    return base && q >= b && q < b + bytes;
}

Voice* LiveVoice(VoiceId id)
{
    return AudioEnabled() ? Voices().Find(id) : nullptr;
}

} // namespace

// @func 0x0044A78C SetVoiceRegister
void SetVoiceRegister(VoiceId id, int reg, int8_t value)
{
    Voice* voice = LiveVoice(id);
    if (voice && Backend().IsPlaying(voice->handle))
        Backend().SetVoiceRegister(voice->handle, reg, value);
}

// @func 0x0044CEB0 SetGlobalRegister
void SetGlobalRegister(int reg, int8_t value)
{
    if (AudioEnabled())
        Backend().SetGlobalRegister(reg, value);
}

namespace {
void UpdateLiveVoice(VoiceId id, const LibraryVoiceParams& params)
{
    if (Voice* voice = LiveVoice(id))
        Backend().UpdateSound(voice->handle, params);
}
} // namespace

// @func 0x0044CB18 SetVoiceRate
void SetVoiceRate(VoiceId id, float rate)
{
    LibraryVoiceParams params;
    params.changed = kLib_Rate;
    params.rate = rate;
    UpdateLiveVoice(id, params);
}

// @func 0x0044CC08 SetVoicePitch
void SetVoicePitch(VoiceId id, int32_t pitch)
{
    LibraryVoiceParams params;
    params.changed = kLib_Pitch;
    params.pitch = pitch;
    UpdateLiveVoice(id, params);
}

// @func 0x0044CCF8 SetVoiceLowPass
void SetVoiceLowPass(VoiceId id, float frequency)
{
    LibraryVoiceParams params;
    params.changed = kLib_Mix;
    params.mixChanged = kLibMix_Filter1;
    params.filters[1].type = kLibFilter_LowPass;
    params.filters[1].cutoff = frequency;
    params.filters[1].resonance = g_audioGlobalLpfResonance;
    UpdateLiveVoice(id, params);
}

namespace {
float g_playbackRate = -1.0f;   // 0x00F65BE4 rate last given to the groups
} // namespace

// @func 0x0044D740 SetGlobalPlaybackRate
void SetGlobalPlaybackRate(float rate)
{
    if (!AudioEnabled())
        return;
    if (g_audioTimeScaleEnableOverride)
        rate = g_audioTimeScaleOverrideValue;
    if (rate <= 0.0f || std::fabs(g_playbackRate - rate) < 1e-5f)
        return;
    g_playbackRate = rate;
    for (int group = 0; group < 31; ++group)
        if (GroupTimeScaled(group))
            Backend().SetGroupPlaybackRate(group, rate);
}

// @func 0x0044C758 SetVoicePosition
bool SetVoicePosition(VoiceId id, const float position[3], float volume, int32_t spread)
{
    if (!AudioEnabled())
        return false;
    if (Voice* voice = Voices().Find(id)) {
        constexpr float kEpsilon = 1e-5f;
        if (std::fabs(voice->position[0] - position[0]) >= kEpsilon ||
            std::fabs(voice->position[1] - position[1]) >= kEpsilon ||
            std::fabs(voice->position[2] - position[2]) >= kEpsilon) {
            voice->position[0] = position[0];
            voice->position[1] = position[1];
            voice->position[2] = position[2];
            voice->positionDirty = true;
        }
        VoiceMix& mix = voice->wanted;
        mix.spreadOverride = true;
        mix.requestedVolume = volume;
        mix.spread = spread;
        mix.volume = volume * mix.emitterVolume * mix.zoneVolume;
    }
    return true;
}

// @func 0x00444108 VoiceLevel
float VoiceLevel(VoiceId id)
{
    Voice* voice = LiveVoice(id);
    if (!voice)
        return 0.0f;
    float level = 0.0f;
    const int count = Backend().SubVoiceCount(voice->handle);
    for (int i = 0; i < count; ++i)
        level = std::fmax(level, Backend().SubVoiceLevel(Backend().SubVoice(voice->handle, i)));
    return level;
}

// @func 0x0044C888 VoiceStreamPosition
float VoiceStreamPosition(VoiceId id)
{
    Voice* voice = LiveVoice(id);
    if (!voice)
        return 0.0f;
    const int count = Backend().SubVoiceCount(voice->handle);
    for (int i = 0; i < count; ++i) {
        float seconds = 0.0f;
        if (Backend().SubVoiceStreamPosition(Backend().SubVoice(voice->handle, i), &seconds))
            return seconds;
    }
    return 0.0f;
}

// @func 0x0044C9D0 VoiceStreamLoops
int32_t VoiceStreamLoops(VoiceId id)
{
    Voice* voice = LiveVoice(id);
    if (!voice)
        return 0;
    const int count = Backend().SubVoiceCount(voice->handle);
    for (int i = 0; i < count; ++i) {
        int32_t loops = 0;
        if (Backend().SubVoiceStreamLoops(Backend().SubVoice(voice->handle, i), &loops))
            return loops;
    }
    return 0;
}

// @func 0x0044BCDC SetPadAudioOutput
void SetPadAudioOutput(uint32_t padMask, bool enable)
{
    (void)padMask;
    (void)enable;
}

// @func 0x0044D9DC OnLevelAudioLeft
void OnLevelAudioLeft()
{
}

// @func 0x0044BA6C SetPauseAll
void SetPauseAll(bool paused)
{
    g_pauseChanged = true;
    g_pauseAll = paused;
    ApplyPauseMask();
}

bool PauseJustChanged()
{
    return g_pauseChanged;
}

void ClearPauseChanged()
{
    g_pauseChanged = false;
}

// @func 0x0044BB3C IsPauseAll
bool IsPauseAll()
{
    return g_pauseAll;
}

// @func 0x0044BB48 PauseGroups
void PauseGroups(uint32_t mask)
{
    g_pausedGroups |= mask;
    ApplyPauseMask();
}

// @func 0x0044BC10 ResumeGroups
void ResumeGroups(uint32_t mask)
{
    g_pausedGroups &= ~mask;
    ApplyPauseMask();
}

// @func 0x0044BCE0 OutputChannelCount
int OutputChannelCount()
{
    if (!AudioEnabled())
        return 2;
    switch (Backend().SpeakerMode()) {
    case 3: return 6;   // 5.1
    case 4: return 8;   // 7.1
    default: return 2;
    }
}

MusicRegister* MusicRegisters()
{
    return g_busFades;
}

// @func 0x0044A8A8 FadeBusVolume
void FadeBusVolume(uint32_t bus, float volume, float seconds)
{
    if (bus >= kBusCount)
        return;
    MusicRegister& fade = g_busFades[bus];
    fade.target = volume;
    if (std::fabs(seconds) < 1e-5f || seconds <= 0.0f) {
        fade.current = volume;
        fade.rate = 0.0f;
    } else {
        fade.rate = (volume - fade.current) / seconds;
    }
}

// @func 0x0044D2E0 IsCategoryPlaying
bool IsCategoryPlaying(SoundCategory category)
{
    if (category == kCategory_None || !AudioEnabled())
        return false;
    if (category == kCategory_Dialog)
        return Backend().IsGroupActive(kCategoryGroups[kCategory_Dialog]) || Backend().IsGroupActive(kDialogGroup2);
    return Backend().IsGroupActive(kCategoryGroups[category]);
}

// @func 0x0044D3AC IsCategoryPlayingByHash
bool IsCategoryPlayingByHash(uint32_t nameHash)
{
    if (!AudioEnabled())
        return false;
    return IsCategoryPlaying(CategoryFromHash(nameHash));
}

// @func 0x0044D4C8 IsTrackedVoicePlaying
bool IsTrackedVoicePlaying(uint32_t key)
{
    return IsVoiceValid(TrackedVoiceId(key));
}

// @func 0x0044D880 SetAudioHeapSize
void SetAudioHeapSize(int kilobytes)
{
    if (g_audioHeap) {
        g_audioHeap->Destroy();
        delete g_audioHeap;
        g_audioHeap = nullptr;
    }
    if (g_audioHeapMemory) {
        ape::MemFree(g_audioHeapMemory);
        g_audioHeapMemory = nullptr;
    }
    if (kilobytes <= 0)
        return;
    const size_t bytes = static_cast<size_t>(kilobytes & 0x3FFFFF) << 10;
    g_audioHeapMemory = ape::MemAlloc(bytes, ape::kMemClass_Default, 16);
    if (!g_audioHeapMemory)
        return;
    g_audioHeapBytes = bytes;
    g_audioHeap = new ape::ApeRegionHeap();
    g_audioHeap->Init(g_audioHeapMemory, bytes, false);
}

void* AudioHeapAlloc(uint32_t size)
{
    if (!g_mainAudioHeapMemory) {
        g_mainAudioHeapMemory = ape::MemAlloc(kMainAudioHeapBytes, ape::kMemClass_Default, 16);
        if (!g_mainAudioHeapMemory)
            return nullptr;
        g_mainAudioHeap = new ape::ApeRegionHeap();
        g_mainAudioHeap->Init(g_mainAudioHeapMemory, kMainAudioHeapBytes, false);
    }
    void* data = g_mainAudioHeap->Alloc(16, size);
    if (!data && g_audioHeap)
        data = g_audioHeap->Alloc(16, size);
    return data;
}

void FreeMainAudioHeap()
{
    if (!g_mainAudioHeapMemory)
        return;
    g_mainAudioHeap->Destroy();
    delete g_mainAudioHeap;
    g_mainAudioHeap = nullptr;
    ape::MemFree(g_mainAudioHeapMemory);
    g_mainAudioHeapMemory = nullptr;
}

void AudioHeapFree(void* data)
{
    if (!data || !g_mainAudioHeapMemory)
        return;
    if (g_audioHeap && InRegion(data, g_audioHeapMemory, g_audioHeapBytes))
        g_audioHeap->Free(data);
    else
        g_mainAudioHeap->Free(data);
}

// @func 0x004431A0 IsRequestReady
bool IsRequestReady(const SoundRequest* request)
{
    if (!request->hasVoice)
        return false;
    const Voice* voice = Voices().Find(request->voice);
    const SoundHandle handle = voice ? voice->handle : 0;
    const int count = Backend().SubVoiceCount(handle);
    if (count == 0) {
        // Nothing to buffer: ready unless it is a multi-part sound.
        const SoundDef* def = request->name ? request->name->def : nullptr;
        return !def || def->variantCount <= 0;
    }
    for (int i = 0; i < count; ++i) {
        if (!Backend().SubVoiceStarted(Backend().SubVoice(handle, i)))
            return false;
    }
    return true;
}

// @func 0x00444260 RequestDuration
float RequestDuration(const SoundRequest* request)
{
    if (!request->hasVoice || !IsRequestReady(request) || !AudioEnabled())
        return 0.0f;
    const Voice* voice = Voices().Find(request->voice);
    if (!voice)
        return 0.0f;
    const int count = Backend().SubVoiceCount(voice->handle);
    float longest = 0.0f;
    for (int i = 0; i < count; ++i)
        longest = std::max(longest, Backend().SubVoiceDuration(Backend().SubVoice(voice->handle, i)));
    return longest;
}

namespace {
uint8_t g_dynamicRange = 0;   // 0x010B0100
} // namespace

// @func 0x0044D9B8 SetSpeakerFormat
void SetSpeakerFormat(uint8_t /*format*/)
{
    // NOTE: empty in the shipping build; the output format comes from the
    // system settings.
}

// @func 0x0044D9BC SetCenterSpeakerSize
void SetCenterSpeakerSize(uint8_t /*size*/)
{
    // NOTE: empty in the shipping build.
}

// @func 0x0044D9C0 SetDynamicRange
void SetDynamicRange(uint8_t range)
{
    g_dynamicRange = range;
}

uint8_t DynamicRange()
{
    return g_dynamicRange;
}

// @func 0x004440E8 SoundNameDebugString
const char* SoundNameDebugString(const SoundName*)
{
    return "[UNKNOWN]";
}

// @func 0x004440F4 SoundRequestDebugString
const char* SoundRequestDebugString(const SoundRequest*)
{
    return "[UNKNOWN]";
}

} // namespace audio
} // namespace sly

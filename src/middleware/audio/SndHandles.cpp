// 989snd sound handles and pause/continue.
#include "middleware/audio/SndHandles.h"

#include "middleware/audio/SndLog.h"
#include "middleware/audio/SndRound8.h"

namespace snd::hand {

HandlerType* g_handlerTypes[32] = {};
SoundInstance g_blockSounds[256] = {};

namespace {

constexpr uint32_t kBlockSoundType = 5;

// TODO(0x006E9B40 PauseInstanceVoices)
void PauseInstanceVoices(SoundInstance*) {}
// TODO(0x006E9E0C ResumeInstanceVoices)
void ResumeInstanceVoices(SoundInstance*) {}

bool IsLive(const SoundInstance* instance) {
    return instance && (instance->handle_0 & 0x80000000u);
}

void NotifyPauseChanged(SoundInstance* instance, int32_t paused) {
    uint32_t type = HandleType(instance->handle_0);
    if (type >= 8) return;
    HandlerType* desc = g_handlerTypes[type];
    if (desc && desc->onPauseChanged_24) desc->onPauseChanged_24(instance, paused);
}

}  // namespace

// @func 0x006E5B6C GetSoundInstance
SoundInstance* GetSoundInstance(uint32_t handle) {
    if (!(handle & 0x80000000u)) return nullptr;
    const uint32_t type = HandleType(handle);
    const uint32_t slot = HandleSlot(handle);
    SoundInstance* found = nullptr;
    r8::ApiSynthLock();
    if (type == kBlockSoundType) {
        if (slot < 256 && g_blockSounds[slot].handle_0 == handle) found = &g_blockSounds[slot];
    } else if (HandlerType* desc = g_handlerTypes[type]) {
        if (static_cast<int32_t>(slot) < desc->count_8) {
            auto* candidate =
                reinterpret_cast<SoundInstance*>(desc->instances_10 + desc->stride_C * slot);
            if (candidate->handle_0 == handle) found = candidate;
        }
    }
    r8::ApiSynthUnlock();
    return found;
}

// @func 0x006E5F4C PauseInstance
void PauseInstance(SoundInstance* instance, bool children, uint32_t pauseBits) {
    if (!IsLive(instance)) {
        ErrorPrintf("%s(%d) : Invalid parameter.\n", "src/common/sndhand.cpp", 0x3B7);
        return;
    }
    if (children)
        for (SoundInstance* c = instance->firstChild_22C; c; c = c->nextSibling_230)
            PauseInstance(c, true, pauseBits);
    PauseInstanceVoices(instance);
    instance->flags_4 |= pauseBits;
    NotifyPauseChanged(instance, 1);
}

// @func 0x006E60A4 UnpauseInstance
void UnpauseInstance(SoundInstance* instance, bool children, uint32_t pauseBits) {
    if (!IsLive(instance)) {
        ErrorPrintf("%s(%d) : Invalid parameter.\n", "src/common/sndhand.cpp", 0x3FA);
        return;
    }
    if (children)
        for (SoundInstance* c = instance->firstChild_22C; c; c = c->nextSibling_230)
            UnpauseInstance(c, true, pauseBits);
    instance->flags_4 &= ~pauseBits;
    if (instance->flags_4 & kPauseMask) return;  // still paused for another reason
    ResumeInstanceVoices(instance);
    NotifyPauseChanged(instance, 0);
}

// The three setters write the value into the whole child tree, children first.
// @func 0x006D7E04 SetTreeField128
void SetTreeField128(SoundInstance* instance, float value) {
    for (SoundInstance* c = instance->firstChild_22C; c; c = c->nextSibling_230)
        SetTreeField128(c, value);
    instance->field_128 = value;
}

// @func 0x006D7B68 SetTreeField150
void SetTreeField150(SoundInstance* instance, int32_t value) {
    for (SoundInstance* c = instance->firstChild_22C; c; c = c->nextSibling_230)
        SetTreeField150(c, value);
    instance->field_150 = value;
}

// @func 0x006D7908 SetTreeField160
void SetTreeField160(SoundInstance* instance, float value) {
    for (SoundInstance* c = instance->firstChild_22C; c; c = c->nextSibling_230)
        SetTreeField160(c, value);
    instance->field_160 = value;
}

// @func 0x006D5E70 snd_PauseSound
uint32_t PauseSound(uint32_t handle) {
    r8::ApiSynthLock();
    uint32_t result = 0;
    if (SoundInstance* instance = GetSoundInstance(handle)) {
        PauseInstance(instance, true, 2);
        result = handle;
    }
    r8::ApiSynthUnlock();
    return result;
}

// @func 0x006D5DA0 snd_ContinueSound
uint32_t ContinueSound(uint32_t handle) {
    r8::ApiSynthLock();
    uint32_t result = 0;
    if (SoundInstance* instance = GetSoundInstance(handle)) {
        UnpauseInstance(instance, true, 2);
        result = handle;
    }
    r8::ApiSynthUnlock();
    return result;
}

// @func 0x006D5E10 snd_SoundIsStillPlaying
uint32_t SoundIsStillPlaying(uint32_t handle) {
    r8::ApiSynthLock();
    uint32_t result = GetSoundInstance(handle) ? handle : 0;
    r8::ApiSynthUnlock();
    return result;
}

}  // namespace snd::hand

namespace snd::hand {

// api.cpp: install handler `index` (0..15). Index 16 is accepted but rejected with -1;
// a null handler or a larger index is an invalid parameter.
// @func 0x006D5260 RegisterApiHandler
int32_t RegisterApiHandler(uint32_t index, void* handler) {
    if (index > 16 || !handler) {
        ErrorPrintf("%s(%d) : Invalid parameter.\n", "src/common/api.cpp", 0x6E8);
        return 0;
    }
    if (index >= 16) return -1;
    r8::g_apiHandlers[index] = handler;
    return 1;
}

}  // namespace snd::hand

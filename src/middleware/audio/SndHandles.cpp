// 989snd sound handles and pause/continue.
#include "middleware/audio/SndHandles.h"

#include "middleware/audio/SndLog.h"
#include "middleware/audio/SndRound8.h"
#include "middleware/audio/SndVoices.h"

namespace snd::hand {

HandlerType* g_handlerTypes[32] = {};
SoundInstance g_blockSounds[256] = {};

namespace {

using namespace snd::voice;

constexpr uint32_t kBlockSoundType = 5;

// Calls fn(voice, bit) for every voice in the instance's ownership bitmap, after checking
// that the voice table agrees the instance owns it.
template <typename Fn>
void ForEachOwnedVoice(SoundInstance* instance, int line, Fn fn) {
    const int words = static_cast<int>(g_voiceCount + 31) / 32;
    for (int w = 0; w < words; ++w) {
        if (!instance->voiceBits_14[w]) continue;
        for (int v = w * 32; v < w * 32 + 32 && v < static_cast<int>(g_voiceCount); ++v) {
            const uint32_t bit = 1u << (v & 31);
            if (!(instance->voiceBits_14[w] & bit)) continue;
            const VoiceAlloc& alloc = g_voiceAllocs[v];
            if (!alloc.inUse_10 || alloc.owner_28 != instance) {
                ErrorPrintf("%s(%d) : Bad voice channel.\n", "src/common/valloc.cpp", line);
                ErrorPrintf("%s(%d) : Invalid parameter.\n", "src/common/valloc.cpp", line + 1);
                continue;
            }
            fn(w, bit);
        }
    }
}

// @func 0x006E9B40 PauseInstanceVoices
// Queues every voice of the instance for pausing (and cancels any pending resume).
void PauseInstanceVoices(SoundInstance* instance) {
    if (!instance) {
        ErrorPrintf("%s(%d) : Invalid parameter.\n", "src/common/valloc.cpp", 0x4E9);
        return;
    }
    r8::ApiSynthLock();
    ForEachOwnedVoice(instance, 0x4FE, [](int w, uint32_t bit) {
        g_resumeVoiceMask[w] &= ~bit;
        g_pauseVoiceMask[w] |= bit;
    });
    r8::ApiSynthUnlock();
}

// @func 0x006E9E0C ResumeInstanceVoices
// Queues every voice of the instance for resuming, unless its whole voice group is paused.
void ResumeInstanceVoices(SoundInstance* instance) {
    if (!instance) {
        ErrorPrintf("%s(%d) : Invalid parameter.\n", "src/common/valloc.cpp", 0x51D);
        return;
    }
    r8::ApiSynthLock();
    ForEachOwnedVoice(instance, 0x532, [instance](int w, uint32_t bit) {
        if (g_groupFlags[instance->group_10] & 2) return;
        g_pauseVoiceMask[w] &= ~bit;
        g_resumeVoiceMask[w] |= bit;
    });
    r8::ApiSynthUnlock();
}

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

// @func 0x006E7300 FindAttachment
Attachment* FindAttachment(SoundInstance* instance, uint32_t kinds) {
    if (!instance || !kinds) {
        ErrorPrintf("%s(%d) : Invalid parameter.\n", "src/common/sndhand.cpp", 0x876);
        return nullptr;
    }
    for (Attachment* a = instance->attachments_58; a; a = a->next_C)
        if (a->kindBits_0 & kinds) return a;
    return nullptr;
}

// @func 0x006E762C ClaimFreeRecord
void* ClaimFreeRecord(void* records, int32_t count, int32_t stride) {
    struct Record {
        uint32_t flags_0;
        uint8_t pad_4[8];
        void* link_C;
    };
    void* claimed = nullptr;
    r8::ApiSynthLock();
    auto* bytes = static_cast<uint8_t*>(records);
    for (int i = 0; i < count; ++i, bytes += stride) {
        auto* r = reinterpret_cast<Record*>(bytes);
        if (r->flags_0 & 1) continue;
        r->flags_0 |= 1;
        r->link_C = nullptr;
        claimed = r;
        break;
    }
    r8::ApiSynthUnlock();
    return claimed;
}

}  // namespace snd::hand

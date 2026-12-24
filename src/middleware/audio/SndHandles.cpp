// 989snd sound handles and pause/continue.
#include "middleware/audio/SndHandles.h"

#include <algorithm>

#include "middleware/audio/SndGlobals.h"
#include "middleware/audio/SndLog.h"
#include "middleware/audio/SndRound8.h"
#include "middleware/audio/SndRound13.h"
#include "middleware/audio/SndSynth.h"
#include "middleware/audio/SndVoices.h"
#include "middleware/audio/SndLfo.h"
#include "middleware/audio/SndSmall2.h"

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

// NOTE: unless its error flag (0x00F8DAD8) is set, the original carries on after the
// self/already-child errors and attaches anyway; the port refuses.
// @func 0x006E5CB4 AttachChild
void AttachChild(SoundInstance* parent, uint32_t childHandle) {
    static const char* const kFile = "src/common/sndhand.cpp";
    if (!parent || !(childHandle & 0x80000000u)) {
        ErrorPrintf("%s(%d) : Invalid parameter.\n", kFile, 0x370);
        return;
    }
    r8::ApiSynthLock();
    if (static_cast<int32_t>(HandleSlot(childHandle)) > 0xFF)
        ErrorPrintf("%s(%d) : Invalid parameter.\n", kFile, 0x5CA);
    SoundInstance* child = GetSoundInstance(childHandle);
    if (child) {
        if (child == parent) {
            ErrorPrintf("%s(%d) : Attempt to make handle %x a child of itself.\n", kFile, 0x382, childHandle);
            ErrorPrintf("%s(%d) : Invalid parameter.\n", kFile, 0x383);
        } else if (child->parent_228) {
            ErrorPrintf("%s(%d) : Handle %x is already a child.\n", kFile, 0x389, childHandle);
            ErrorPrintf("%s(%d) : Invalid parameter.\n", kFile, 0x38A);
        } else {
            child->parent_228 = parent;
            child->nextSibling_230 = parent->firstChild_22C;
            parent->firstChild_22C = child;
        }
    }
    r8::ApiSynthUnlock();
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

// @func 0x006E4910 ApplySoundParams
void ApplySoundParams(SoundInstance* instance, const SoundParams* params) {
    if (!instance || !params) {
        ErrorPrintf("%s(%d) : Invalid parameter.\n", "src/common/sndhand.cpp", 0x98);
        return;
    }
    for (SoundInstance* c = instance->firstChild_22C; c; c = c->nextSibling_230)
        ApplySoundParams(c, params);

    const uint32_t mask = params->mask;
    if (mask & SoundParams::kFlags) {
        // Flags are only ever added here, never cleared.
        if (!(mask & SoundParams::kKeepFlag0) && (params->flags & 1)) instance->flags_4 |= 0x20000;
        if (params->flags & 2) instance->flags_4 |= 0x200000;
        if (params->flags & 4) instance->flags_4 |= 0x400000;
    }
    if (mask & SoundParams::kField8) instance->field_8 = params->field_C;
    for (int i = 0; i < 4; ++i)
        if (mask & (0x10000u << i)) instance->registers_164[i] = params->registers[i];

    if (mask & SoundParams::kVolume) {
        float v = params->volume;
        if (static_cast<int>(v) < 0) v = 0.0f;
        else if (v > 1.0f) v = 1.0f;
        instance->volume_120 = v;
    }
    if (mask & SoundParams::kField12C) instance->field_12C = params->field_14;
    if (instance->field_12C > 359) instance->field_12C = 359;  // negative means unset
    if (mask & SoundParams::kField13C) instance->field_13C = params->field_18;
    instance->field_13C = std::clamp(instance->field_13C, 0, 360);
    if (mask & SoundParams::kField144) instance->field_144 = params->field_1C;
    instance->field_144 = std::clamp(instance->field_144, -7680, 7680);
    if (mask & SoundParams::kField154) instance->field_154 = params->field_20;
    float f = instance->field_154;
    if (static_cast<int>(f) < -1) f = -1.0f;
    else if (f > 1.0f) f = 1.0f;
    instance->field_154 = f;

    if (mask & SoundParams::kPositional)
        synth::MergePositionalParams(&instance->positional_168, &params->positional);
}

namespace {
// Runs `queue` on a live instance and all its descendants (children first).
template <typename Fn>
void QueueTree(SoundInstance* instance, int line, Fn queue) {
    if (!instance || !(instance->handle_0 & 0x80000000u)) {
        ErrorPrintf("%s(%d) : Invalid parameter.\n", "src/common/sndhand.cpp", line);
        return;
    }
    for (SoundInstance* c = instance->firstChild_22C; c; c = c->nextSibling_230)
        QueueTree(c, line, queue);
    queue(instance);
}
}  // namespace

// @func 0x006E6854 QueueTreeUpdate
void QueueTreeUpdate(SoundInstance* instance) { QueueTree(instance, 0x54B, QueueUpdateB); }
// @func 0x006E6654 QueueTreeVolumeUpdate
void QueueTreeVolumeUpdate(SoundInstance* instance) { QueueTree(instance, 0x4CE, QueueUpdateA); }
// @func 0x006E6918 QueueTreePitchUpdate
void QueueTreePitchUpdate(SoundInstance* instance) { QueueTree(instance, 0x573, QueuePitchUpdate); }

// @func 0x006E69DC QueueTreeUpdateD
void QueueTreeUpdateD(SoundInstance* instance) { QueueTree(instance, 0x59B, voice::QueueUpdateD); }

namespace {
// Stream handlers (type-4 handles) use the bytes from +0x240 for their own state; the root
// of a stream tree is flagged at +0x245.
bool IsStreamRoot(const SoundInstance* instance) {
    return HandleType(instance->handle_0) == 4 &&
           reinterpret_cast<const r13::StreamHandler*>(instance)->topOfTree_245 != 0;
}
}  // namespace

// @func 0x006E6718 CountStreamRoots
uint32_t CountStreamRoots(const SoundInstance* instance) {
    uint32_t n = IsStreamRoot(instance) ? 1 : 0;
    for (const SoundInstance* c = instance->firstChild_22C; c; c = c->nextSibling_230) n += CountStreamRoots(c);
    return n;
}

// @func 0x006E67B0 FindStreamRoot
uint32_t FindStreamRoot(const SoundInstance* instance, int16_t n) {
    if (IsStreamRoot(instance)) {
        if (n == 0) return instance->handle_0;
        --n;
    }
    for (const SoundInstance* c = instance->firstChild_22C; c; c = c->nextSibling_230) {
        const uint32_t r = FindStreamRoot(c, n);
        if (HandleType(r) == 4) return r;
        n = static_cast<int16_t>(r);
    }
    return static_cast<uint32_t>(static_cast<int32_t>(n));
}

// @func 0x006E5434 ClearHandleChain
void ClearHandleChain(HandleLink* link) {
    if (!link) {
        ErrorPrintf("%s(%d) : Invalid parameter.\n", "src/common/sndhand.cpp", 0x81E);
        return;
    }
    if (link->next_C) ClearHandleChain(link->next_C);
    link->handle_0 = 0;
}

// @func 0x006D75E0 SetTreeField138
void SetTreeField138(SoundInstance* instance, int32_t value) {
    for (SoundInstance* c = instance->firstChild_22C; c; c = c->nextSibling_230)
        SetTreeField138(c, value);
    instance->field_138 = value;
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
        // PC: a sound started held is paused by its stream grain on the first synth tick. Let go before
        // that tick (the audio thread was late), it would be paused afterwards for good, and a scene
        // that waits for it would never end.
        constexpr uint32_t kStartHeld = 0x200000;
        instance->flags_4 &= ~kStartHeld;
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

// @func 0x006E76D4 AppendAttachment
void AppendAttachment(SoundInstance* instance, Attachment* attachment) {
    if (!instance || !(instance->handle_0 & 0x80000000u) || !attachment) {
        ErrorPrintf("%s(%d) : Invalid parameter.\n", "src/common/sndhand.cpp", 0x8ED);
        return;
    }
    Attachment** link = &instance->attachments_58;
    while (*link) link = &(*link)->next_C;
    *link = attachment;
}

namespace {
// NOTE: 64-record pool (0x011D73C8, 0x24 bytes each) reset together with the block sounds.
struct PoolRecord {
    uint32_t field_0;
    uint8_t pad_4[8];
    uint32_t field_C;
    uint8_t pad_10[0x24 - 0x10];
};
PoolRecord g_poolRecords[64];
uint32_t g_poolCountA = 0;  // NOTE: address unverified (not 0x00F8E560/564: those are the active list head/tail)
uint32_t g_poolCountB = 0;
}  // namespace

// @func 0x006E4C58 InitBlockSounds
void InitBlockSounds() {
    const int words = static_cast<int>(g_voiceCount + 31) / 32;
    for (uint32_t i = 0; i < 256; ++i) {
        SoundInstance& s = g_blockSounds[i];
        s.handle_0 = (kBlockSoundType << 24) | (i << 16) | 1;
        s.sound_54 = nullptr;
        s.attachments_58 = nullptr;
        s.flags_4 = 0;
        s.group_10 = 0;
        for (int w = 0; w < words; ++w) s.voiceBits_14[w] = 0;
    }
    for (PoolRecord& r : g_poolRecords) r.field_0 = r.field_C = 0;
    g_poolCountA = g_poolCountB = 0;
}

// @func 0x006E6D34 FindNextOwnedVoice
int32_t FindNextOwnedVoice(SoundInstance* instance, int32_t start) {
    if (!instance || start < 0 || start > static_cast<int32_t>(g_voiceCount)) {
        ErrorPrintf("%s(%d) : Invalid parameter.\n", "src/common/sndhand.cpp", 0x705);
        return 0;
    }
    r8::ApiSynthLock();
    int32_t found = -1;
    for (int32_t v = start; v < static_cast<int32_t>(g_voiceCount); ++v) {
        if (instance->voiceBits_14[v / 32] & (1u << (v % 32))) {
            found = v;
            break;
        }
    }
    r8::ApiSynthUnlock();
    return found;
}

// @func 0x006E73B4 RemoveAttachment
void RemoveAttachment(SoundInstance* instance, uint32_t kinds) {
    if (!instance || !(instance->handle_0 & 0x80000000u) || !kinds) {
        ErrorPrintf("%s(%d) : Invalid parameter.\n", "src/common/sndhand.cpp", 0x849);
        return;
    }
    Attachment* found = FindAttachment(instance, kinds);
    if (!found) return;
    r8::ApiSynthLock();
    found->kindBits_0 &= ~1u;  // record free again
    Attachment** link = &instance->attachments_58;
    while (*link && *link != found) link = &(*link)->next_C;
    if (*link) *link = found->next_C;
    r8::ApiSynthUnlock();
}

// @func 0x006E79AC UnregisterHandlerType
void UnregisterHandlerType(HandlerType* type) {
    if (!type || type->typeIndex_4 >= 8) {
        ErrorPrintf("%s(%d) : Invalid parameter.\n", "src/common/sndhand.cpp", 0x960);
        return;
    }
    r8::ApiSynthLock();
    if (g_handlerTypes[type->typeIndex_4] == type)
        g_handlerTypes[type->typeIndex_4] = nullptr;
    else
        ErrorPrintf("%s(%d) : Registered sound type %d handler missmatch.\n", "src/common/sndhand.cpp", 0x968,
                    type->typeIndex_4);
    r8::ApiSynthUnlock();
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

SoundInstance* g_lastActive = nullptr;
int32_t g_groupActiveCounts[32] = {};

// @func 0x006E51E0 ActivateInstance
void ActivateInstance(SoundInstance* instance) {
    constexpr uint32_t kActive = 0x80000000u;
    if (!instance || (instance->handle_0 & kActive)) {
        ErrorPrintf("%s(%d) : Invalid parameter.\n", "src/common/sndhand.cpp", 0x206);
        return;
    }
    r8::ApiSynthLock();
    auto* first = reinterpret_cast<SoundInstance*>(GetFirstHandler());
    for (SoundInstance* s = first; s; s = s->nextActive_224)
        if (s == instance)
            ErrorPrintf("%s(%d) : Handler %x already on list.\n", "src/common/sndhand.cpp", 0x214, instance->handle_0);
    instance->prevActive_220 = nullptr;
    instance->nextActive_224 = nullptr;
    instance->handle_0 |= kActive;
    if (!first != !g_lastActive) {
        ErrorPrintf("%s(%d) : Corrupt handler list.\n", "src/common/sndhand.cpp", 0x230);
        r8::ApiSynthUnlock();
        return;
    }
    if (!first) {
        g_lastActive = instance;
        SetFirstHandler(reinterpret_cast<SoundHandler*>(instance));
    } else if (g_lastActive == instance) {
        ErrorPrintf("%s(%d) : Corrupt handler list.\n", "src/common/sndhand.cpp", 0x24D);
    } else if (instance->flags_4 & (1u << 18)) {
        instance->nextActive_224 = first;
        first->prevActive_220 = instance;
        SetFirstHandler(reinterpret_cast<SoundHandler*>(instance));
    } else {
        g_lastActive->nextActive_224 = instance;
        instance->prevActive_220 = g_lastActive;
        g_lastActive = instance;
    }
    ++g_groupActiveCounts[instance->group_10];
    r8::ApiSynthUnlock();
}

// @func 0x006E77A8 RegisterHandlerType
void RegisterHandlerType(HandlerType* type) {
    if (!type || type->typeIndex_4 >= 8) {
        ErrorPrintf("%s(%d) : Invalid parameter.\n", "src/common/sndhand.cpp", 0x93D);
        return;
    }
    r8::ApiSynthLock();
    const uint32_t index = type->typeIndex_4;
    if (g_handlerTypes[index]) {
        ErrorPrintf("%s(%d) : Handler for sound type %d already registered.\n", "src/common/sndhand.cpp", 0x945, index);
        r8::ApiSynthUnlock();
        return;
    }
    g_handlerTypes[index] = type;
    if (!type->instances_10 || type->count_8 < 0 || type->count_8 > 0x100 || type->stride_C < 0x234) {
        ErrorPrintf("%s(%d) : Invalid parameter.\n", "src/common/sndhand.cpp", 0xFD);
        r8::ApiSynthUnlock();
        return;
    }
    // Every slot gets its handle (type in bits 24..28, slot in bits 16..23, bit 0 set) and
    // starts empty.
    for (int32_t i = 0; i < type->count_8; ++i) {
        auto* inst = reinterpret_cast<SoundInstance*>(type->instances_10 + i * type->stride_C);
        inst->handle_0 = (index << 24) | (uint32_t(i) << 16) | 1;
        inst->sound_54 = nullptr;
        inst->attachments_58 = nullptr;
        inst->flags_4 = 0;
        inst->group_10 = 0;
        for (int w = 0; w < voice::VoiceMaskWords(); ++w) inst->voiceBits_14[w] = 0;
    }
    r8::ApiSynthUnlock();
}

// @func 0x006E4DC8 AllocateInstance
// Takes a free instance (no sound yet) of handle type `type` from a handler pool of `count`
// entries `stride` bytes apart and resets it for `sound`: new handle serial, flags (plus the
// paused bit when its voice group is paused), volume, user data, cleared links, registers,
// LFOs and positional parameters. Null when the pool is full or the arguments are invalid.
SoundInstance* AllocateInstance(SoundInstance* pool, int32_t count, uint32_t type, int32_t stride,
                                const void* sound, uint32_t flags, float volume, uint32_t userData, int8_t group) {
    constexpr const char* kFile = "src/common/sndhand.cpp";
    if (!pool || type > 0x1F || count < 0 || count > 0x100 || stride < 0x234) {
        ErrorPrintf("%s(%d) : Invalid parameter.\n", kFile, 0x178);
        return nullptr;
    }
    r8::ApiSynthLock();
    auto* base = reinterpret_cast<uint8_t*>(pool);
    for (int32_t i = 0; i < count; ++i) {
        auto* s = reinterpret_cast<SoundInstance*>(base + size_t(i) * size_t(stride));
        if (HandleType(s->handle_0) != type) {
            ErrorPrintf("%s(%d) : Invalid handler array.\n", kFile, 0x187);
            ErrorPrintf("%s(%d) : Invalid parameter.\n", kFile, 0x188);
            r8::ApiSynthUnlock();
            return nullptr;
        }
        if (s->sound_54) continue;
        if (s->attachments_58) {
            ErrorPrintf("%s(%d) : Inactive handler with effects.\n", kFile, 0x192);
            s->attachments_58 = nullptr;
        }
        s->sound_54 = sound;
        s->nextActive_224 = nullptr;
        s->handle_0 = (s->handle_0 & 0xFFFF0000u) | ((s->handle_0 + 1) & 0xFFFFu);  // new serial
        s->flags_4 = (flags & 0x10000) | ((voice::g_groupFlags[group] & 2) ? 4 : 0);
        s->prevActive_220 = s->parent_228 = s->firstChild_22C = s->nextSibling_230 = nullptr;
        const int words = int(small2::g_voiceBitCount + 31) / 32;
        for (int w = 0; w < words; ++w) s->voiceBits_14[w] = 0;
        s->field_8 = 0;
        s->group_10 = group;
        s->baseVolume_11C = volume;
        s->volume_120 = s->lfoVolume_124 = s->field_128 = 1.0f;
        s->userData_130 = userData;
        s->field_12C = s->lfoPan_134 = s->field_138 = 0;
        s->field_13C = 0;
        s->elevation_140 = 0;
        s->field_144 = 0;
        s->pitchOffset_148 = 0;
        s->lfoPitch_14C = s->field_150 = 0;
        s->field_154 = s->pitchBend_158 = s->lfoFilter_15C = s->field_160 = 0.0f;
        for (int8_t& r : s->registers_164) r = 0;
        lfo::StopInstanceLfos(s);
        lfo::LfoSlot* lfos = reinterpret_cast<lfo::LfoSlot*>(s->lfos_5C);
        for (int l = 0; l < lfo::kLfosPerInstance; ++l) {
            lfos[l].waveform_0 = 0;
            lfos[l].destination_2 = 0;
            lfos[l].flags_4 = 0;
            lfos[l].state_5 = 0;
            lfos[l].phase_C = 0;
            lfos[l].owner_28 = s;
        }
        synth::InitPositionalParams(&s->positional_168);
        s->startTick_C = GetTick();
        r8::ApiSynthUnlock();
        return s;
    }
    r8::ApiSynthUnlock();
    return nullptr;
}

}  // namespace snd::hand

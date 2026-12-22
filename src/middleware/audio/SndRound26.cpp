#include "middleware/audio/SndRound26.h"
#include "middleware/audio/SndAdsr.h"

#include <algorithm>
#include <iterator>
#include <cstdio>
#include <cstring>

#include "middleware/audio/SndBank.h"
#include "middleware/audio/SndHandles.h"
#include "middleware/audio/SndGrains.h"
#include "middleware/audio/SndDucker.h"
#include "middleware/audio/SndFile.h"
#include "middleware/audio/MsRing.h"
#include "middleware/audio/SndSmall2.h"
#include "middleware/audio/SndSynth.h"
#include "middleware/audio/SndGlobals.h"
#include "middleware/audio/SndLfo.h"
#include "middleware/audio/SndLog.h"
#include "middleware/audio/SndRound13.h"
#include "middleware/audio/SndRound16.h"
#include "middleware/audio/SndRound8.h"
#include "middleware/audio/SndValloc.h"
#include "middleware/audio/SndVoices.h"
#include "middleware/audio/SndStreamEx.h"
#include "middleware/audio/SndApi.h"
#include "middleware/audio/SndRound22.h"
#include "middleware/audio/SndStreamInst.h"

namespace snd::r26 {

using hand::SoundInstance;

namespace {

constexpr uint32_t kHandleLive = 0x80000000u;
constexpr uint32_t kFlagStopping = 0x80;
constexpr uint32_t kFlagStoppedByParent = 0x20;
constexpr uint32_t kFlagNotifyRelease = 0x20000;

const char* const kHandFile = "src/common/sndhand.cpp";
const char* const kBlockFile = "src/common/blocksnd.cpp";

bool HasVoices(const SoundInstance* s) {
    for (int w = 0; w < voice::VoiceMaskWords(); ++w)
        if (s->voiceBits_14[w]) return true;
    return false;
}

// Wait (in ticks) stored with grain `index` of the instance's sound.
uint32_t GrainWait(SoundInstance* s, int32_t index) {
    const auto* list = static_cast<const BankItem8*>(s->sound_54);
    auto* bank = static_cast<SoundBank*>(s->bank_240);
    const auto* grains = static_cast<const uint8_t*>(BankSection20Item(bank, list));
    if (!grains) return 0;
    uint32_t wait;
    std::memcpy(&wait, grains + index * 8 + 4, sizeof(wait));
    return wait;
}

SoundInstance* FirstActive() { return reinterpret_cast<SoundInstance*>(GetFirstHandler()); }
void SetFirstActive(SoundInstance* s) { SetFirstHandler(reinterpret_cast<SoundHandler*>(s)); }

void Corrupt(const char* what, int line, const SoundInstance* s) {
    ErrorPrintf(what, kHandFile, line, s->handle_0 | kHandleLive);
    ErrorPrintf("%s(%d) : Invalid parameter.\n", kHandFile, line + 1);
}

}  // namespace

// @func 0x006D9584 StopBlockSound
bool StopBlockSound(SoundInstance* instance, int32_t force) {
    if (!instance || !(instance->handle_0 & kHandleLive) || hand::HandleType(instance->handle_0) != 5) {
        ErrorPrintf("%s(%d) : Invalid parameter.\n", kBlockFile, 0x584);
        return false;
    }
    r8::ApiSynthLock();
    // A stop already requested on a voiceless instance cannot wait for its marker.
    if (!HasVoices(instance) && (instance->grainFlags_23E & 1)) force = 1;
    const int32_t marker = force ? -1 : FindGrainType2BInInstance(instance);
    if (marker >= 0) {
        // Continue after the on-stop marker; wait out both the marker's and the next
        // grain's delay first.
        instance->grain_236 = static_cast<int16_t>(marker + 1);
        instance->grainWait_234 = static_cast<uint16_t>(GrainWait(instance, marker));
        instance->grainWait_234 = static_cast<uint16_t>(instance->grainWait_234 + GrainWait(instance, marker + 1) + 1);
    } else {
        instance->grain_236 = -1;
    }
    const bool busy = instance->grain_236 != -1 || instance->firstChild_22C || HasVoices(instance);
    r8::ApiSynthUnlock();
    return !busy;
}

// @func 0x006E54B8 ReleaseInstance
void ReleaseInstance(SoundInstance* instance, int32_t withChildren) {
    if (!instance) {
        ErrorPrintf("%s(%d) : Invalid parameter.\n", kHandFile, 0x274);
        return;
    }
    if (!(instance->handle_0 & kHandleLive)) return;
    if (!withChildren && !instance->parent_228 && instance->firstChild_22C) {
        // A root cannot hand its children to anybody: they go with it.
        ReportErrorCause(0x78, 0, 0, 0, 0);
        withChildren = 1;
    }
    r8::ApiSynthLock();
    if ((instance->flags_4 & kFlagNotifyRelease) && r13::g_voiceHandleRelease)
        r13::g_voiceHandleRelease(instance->handle_0, static_cast<int32_t>(instance->field_8), 0);
    if (withChildren)
        while (instance->firstChild_22C) ReleaseInstance(instance->firstChild_22C, withChildren);
    if (instance->attachments_58) {
        hand::ClearHandleChain(reinterpret_cast<hand::HandleLink*>(instance->attachments_58));
        instance->attachments_58 = nullptr;
    }

    // Unlink from the active handler list.
    if (SoundInstance* prev = instance->prevActive_220) {
        if (prev->nextActive_224 != instance) Corrupt("%s(%d) : Corrupt handler list found unlinking handle %x.\n", 0x2A8, instance);
        prev->nextActive_224 = instance->nextActive_224;
    } else {
        if (FirstActive() != instance) Corrupt("%s(%d) : Corrupt handler list found unlinking handle %x.\n", 0x2B3, instance);
        SetFirstActive(instance->nextActive_224);
    }
    if (SoundInstance* next = instance->nextActive_224) {
        if (next->prevActive_220 != instance) Corrupt("%s(%d) : Corrupt handler list found unlinking handle %x.\n", 0x2C1, instance);
        next->prevActive_220 = instance->prevActive_220;
    } else {
        if (hand::g_lastActive != instance) Corrupt("%s(%d) : Corrupt handler list found unlinking handle %x.\n", 0x2CC, instance);
        hand::g_lastActive = instance->prevActive_220;
    }

    instance->sound_54 = nullptr;
    instance->handle_0 &= ~kHandleLive;
    if (hand::HandleType(instance->handle_0) == 5) {
        // Block sounds own four LFO slots (0x30 bytes from +0x60, active bit at +0x61).
        const auto* bytes = reinterpret_cast<const uint8_t*>(instance);
        for (int i = 0; i < 4; ++i)
            if (bytes[0x61 + i * 0x30] & 1) ErrorPrintf("%s(%d) : Handler with active LFO\n", kHandFile, 0x2DF);
    }
    int32_t& groupCount = hand::g_groupActiveCounts[instance->group_10];
    if (groupCount == 0) ErrorPrintf("%s(%d) : Invalid playing handler count.\n", kHandFile, 0x2EC);
    else --groupCount;

    // Leave the parent's family; remaining children move up to the parent.
    if (SoundInstance* parent = instance->parent_228) {
        if (parent->firstChild_22C == instance) {
            parent->firstChild_22C = instance->nextSibling_230;
        } else {
            SoundInstance* s = parent->firstChild_22C;
            while (s && s->nextSibling_230 != instance) s = s->nextSibling_230;
            if (!s) {
                ErrorPrintf("%s(%d) : Corrupt family list found unlinking handle %x.\n", kHandFile, 0x30B, instance->handle_0 | kHandleLive);
                r8::ApiSynthUnlock();
                return;
            }
            s->nextSibling_230 = instance->nextSibling_230;
        }
        if (SoundInstance* children = instance->firstChild_22C) {
            SoundInstance* last = nullptr;
            for (SoundInstance* c = children; c; c = c->nextSibling_230) {
                if (c->parent_228 != instance) Corrupt("%s(%d) : Corrupt family list found unlinking handle %x.\n", 0x320, instance);
                if (!c->nextSibling_230) last = c;
                c->parent_228 = parent;
            }
            if (parent->firstChild_22C) {
                if (!last) Corrupt("%s(%d) : Corrupt family list found unlinking handle %x.\n", 0x33E, instance);
                else last->nextSibling_230 = parent->firstChild_22C;
            }
            parent->firstChild_22C = children;
        }
    }
    r8::ApiSynthUnlock();
}

// @func 0x006E620C StopInstance
void StopInstance(SoundInstance* instance, int32_t stopChildren, int32_t silence, int32_t fromParent) {
    // A parent-driven stop of an instance that is already stopping has nothing to add.
    if (fromParent && !silence && (instance->flags_4 & kFlagStopping)) return;
    r8::ApiSynthLock();
    const uint32_t handle = instance->handle_0;
    if (!(handle & kHandleLive)) {
        ErrorPrintf("%s(%d) : Attempt to stop an inactive handler.\n", kHandFile, 0x45E);
        r8::ApiSynthUnlock();
        return;
    }
    uint32_t flags = instance->flags_4;
    if (fromParent) flags |= kFlagStoppedByParent;
    if (flags & kFlagStopping) {
        // Second stop request: escalate to a full, immediate stop.
        stopChildren = 1;
        silence = 1;
    } else if (flags & hand::kPauseMask) {
        silence = 1;  // a paused sound cannot play out its release
    }
    instance->flags_4 = flags | kFlagStopping;
    if (stopChildren) {
        SoundInstance* child = instance->firstChild_22C;
        while (child) {
            StopInstance(child, stopChildren, silence, fromParent);
            child = child->nextSibling_230;
        }
    }

    // Children can release their parent; continue only while the handle still resolves.
    SoundInstance* live = hand::GetSoundInstance(handle);
    if (!live) {
        ErrorPrintf("%s(%d) : Attempt to stop an inactive handler.\n", kHandFile, 0x489);
        r8::ApiSynthUnlock();
        return;
    }
    int32_t cut = 0;
    if (hand::HandleType(handle) == 5) {
        cut = StopBlockSound(live, silence) ? 1 : 0;
    } else if (const hand::HandlerType* type = hand::g_handlerTypes[hand::HandleType(handle)]) {
        if (type->stop_20) cut = type->stop_20(live, silence);
    }
    if (!silence && !cut) {
        valloc::KeyOffInstanceVoices(live);
    } else {
        valloc::SilenceInstanceVoices(live);
        lfo::StopInstanceLfos(live);
        if (SoundInstance* again = hand::GetSoundInstance(handle)) {
            const bool orphanedRoot = !again->parent_228 && again->firstChild_22C;
            ReleaseInstance(again, orphanedRoot ? 1 : 0);
        }
    }
    r8::ApiSynthUnlock();
}

// @func 0x006E6AAC StopAllInstancesOfSound
void StopAllInstancesOfSound(const void* sound, int32_t silence, int32_t fromParent) {
    if (!sound) {
        ErrorPrintf("%s(%d) : Invalid parameter.\n", kHandFile, 0x658);
        return;
    }
    r8::ApiSynthLock();
    for (SoundInstance* s = FirstActive(); s; s = s->nextActive_224) {
        if (!(s->handle_0 & kHandleLive)) {
            ErrorPrintf("%s(%d) : Deactivated handler on active list.\n", kHandFile, 0x669);
            continue;
        }
        if (s->sound_54 == sound) StopInstance(s, 1, silence, fromParent);
    }
    r8::ApiSynthUnlock();
}

// @func 0x006E6C10 StopChildPlaying
bool StopChildPlaying(SoundInstance* parent, const void* sound) {
    if (!parent || !(parent->handle_0 & kHandleLive) || !sound) {
        ErrorPrintf("%s(%d) : Invalid parameter.\n", kHandFile, 0x69F);
        return false;
    }
    SoundInstance* prev = nullptr;
    for (SoundInstance* c = parent->firstChild_22C; c; prev = c, c = c->nextSibling_230) {
        if (c->sound_54 != sound) continue;
        if (prev) prev->nextSibling_230 = c->nextSibling_230;
        else parent->firstChild_22C = c->nextSibling_230;
        c->parent_228 = nullptr;
        c->nextSibling_230 = nullptr;
        StopInstance(c, 1, 0, 0);
        return true;
    }
    return false;
}

// @func 0x006E6E58 StopFinishedInstances
void StopFinishedInstances() {
    r8::ApiSynthLock();
    for (SoundInstance* s = FirstActive(); s; s = s->nextActive_224) {
        const uint32_t type = hand::HandleType(s->handle_0);
        if (type == 5 || type >= 8) continue;
        const hand::HandlerType* handler = hand::g_handlerTypes[type];
        if (handler && handler->poll_18 && handler->poll_18(s)) StopInstance(s, 1, 0, 0);
    }
    r8::ApiSynthUnlock();
}

// @func 0x006E6F4C FireCountdownChain
int32_t FireCountdownChain(CountdownRecord* record, SoundInstance* instance) {
    if (!instance || !(instance->handle_0 & kHandleLive) || !record) {
        ErrorPrintf("%s(%d) : Invalid parameter.\n", kHandFile, 0x7EE);
        return 0;
    }
    if (record->next_C && FireCountdownChain(record->next_C, instance) == 1) return 1;
    if (record->flags_0 & 0x80000000u) return 0;
    if (record->kind_8 == 1) --record->count_4;
    return record->count_4 == 0 ? record->fire_10(record, instance) : 0;
}

// @func 0x006DC06C ResolveSampleLoop
void ResolveSampleLoop(bool fromHeader, bool loop, uint32_t format, uint8_t** data, uint32_t* size, uintptr_t* loopStart) {
    switch (format) {
    case 0x80000000u: {
        uint32_t header[2];
        std::memcpy(header, *data, sizeof(header));
        *data += 16;
        if (fromHeader) {
            *loopStart = reinterpret_cast<uintptr_t>(*data + header[0] * 2);
            *size = header[1] * 2;
        } else {
            *loopStart = loop ? reinterpret_cast<uintptr_t>(*data) : 0;
            *size -= 16;
        }
        break;
    }
    case 0x80000001u:
        if (fromHeader) {
            const uint8_t* trailer = *data + *size - 16;
            int32_t marker;
            std::memcpy(&marker, trailer, sizeof(marker));
            if (marker == -1) {
                uint32_t loopSample;
                std::memcpy(&loopSample, trailer + 4, sizeof(loopSample));
                *size -= 16;
                *loopStart = reinterpret_cast<uintptr_t>(*data + (loopSample / 28) * 16);  // 28 samples per block
            } else {
                // NOTE: the original scans the blocks for loop flags here but reports no
                // loop either way.
                *loopStart = 0;
            }
        } else {
            *loopStart = loop ? reinterpret_cast<uintptr_t>(*data) : 0;
            *size -= 16;
        }
        break;
    case 0x80000002u:
        *loopStart = (fromHeader || loop) ? 1 : 0;
        break;
    default:
        break;
    }
}

uint32_t g_currentPanRouting = 0;

// @func 0x006ECDD8 PanPositionAngle
float PanPositionAngle(uint32_t code) {
    if (!(code & 0x80000000u)) return 6.2831855f - float(code) * 0.017453292f;
    const uint32_t routing = g_currentPanRouting;
    const bool narrow = routing == 1 || routing == 11;
    auto angle = [&](uint32_t channel) { return r16::GetChannelGain(channel, routing); };
    switch (code & 0x7FFFFFFFu) {
    case 1: return angle(1);
    case 2: return angle(6);
    case 3: return angle(2);
    case 4: return angle(5);
    case 7: return angle(3);
    case 8: return angle(4);
    case 9: {
        if (narrow) return angle(2);
        const float a = angle(2);
        return a + (angle(3) - a) * 0.5f;
    }
    case 10: {
        if (narrow) return angle(5);
        const float a = angle(5);
        const float b = angle(4);
        return b + (a - b) * 0.5f;
    }
    default: return 0.0f;
    }
}

// @func 0x006D60AC StopSoundHandle
uint32_t StopSoundHandle(uint32_t handle, int32_t silence) {
    uint32_t result = 0;
    r8::ApiSynthLock();
    if (SoundInstance* s = hand::GetSoundInstance(handle)) {
        StopInstance(s, 1, silence, 0);
        result = handle;
    }
    r8::ApiSynthUnlock();
    return result;
}

}  // namespace snd::r26

namespace snd::r26 {

using r13::StreamDesc;

uint32_t g_streamFileOpens = 0;
uint32_t g_streamFileCloses = 0;
uint32_t g_midiBufferAllocs = 0;
uint32_t g_streamInitFlags = 0;
ms::RingIndex g_parseQueue = {};
StreamDesc* g_parseQueueSlots[kParseQueueSlots] = {};

namespace {

const char* const kThreadingFile = "src/common/snd_stream_threading.cpp";
const char* const kParsingFile = "src\\common\\snd_stream_parsing.cpp";

// The game's file callbacks, as the stream code calls them.
using OpenFn = int32_t (*)(const char* path, int32_t* fd, int32_t mode, int32_t flags, int32_t ctx);
using RateHintFn = int32_t (*)(int32_t fd, uint32_t bitsPerSecond, int32_t reserved);
using SeekFn = int64_t (*)(int32_t fd, int64_t offset, int32_t whence, int32_t ctx);
using ReadFn = int32_t (*)(int32_t fd, void* dst, uint64_t size, uint32_t* got, int32_t a, int32_t b, int32_t ctx);
using CloseFn = int32_t (*)(int32_t fd, int32_t ctx);

int64_t SeekFile(const StreamDesc* d, int32_t fd, int64_t offset, int32_t whence) {
    return reinterpret_cast<SeekFn>(d->fileOps_8->seek_8)(fd, offset, whence, d->userContext_C);
}
void CloseFile(const StreamDesc* d, int32_t fd) {
    reinterpret_cast<CloseFn>(d->fileOps_8->close_10)(fd, d->userContext_C);
    ++g_streamFileCloses;
}
uint32_t HandleOfHandler(const r13::StreamHandler* h) { return reinterpret_cast<const SoundInstance*>(h)->handle_0; }

// Closes the description's file if it is open.
void CloseDescFile(StreamDesc* d) {
    if (!d || !d->fileOps_8 || d->fd_4 == -1) return;
    CloseFile(d, d->fd_4);
    d->fd_4 = -1;
}

// First free MIDI buffer of the pool, marked used; null when all are taken.
uint8_t* AllocateMidiBuffer() {
    for (uint32_t i = 0; i < r13::g_midiBufferCount; ++i) {
        const uint32_t bit = 1u << i;
        if (r13::g_midiBufferUsedMask & bit) continue;
        r13::g_midiBufferUsedMask |= bit;
        ++g_midiBufferAllocs;
        return r13::g_midiBuffers + i * r13::g_midiBufferStride;
    }
    return nullptr;
}

}  // namespace

// @func 0x006FEE58 ApplyMidiSyncedAction
void ApplyMidiSyncedAction(r13::Stream* stream) {
    const uint32_t handle = stream->syncedHandle_1EC0;
    if (!handle) return;
    const uint32_t events = stream->midiClock_1EE8.flags_54;
    const uint32_t period = stream->syncPeriod_1ECC;
    // Position within the period of the unit that was just crossed (0 = on the boundary).
    uint32_t phase = 1;
    switch (stream->syncUnit_1EC8) {
    case 1:
        if (events & 1) phase = (stream->midiClock_1EE8.tickInBeat_44 * 24 / stream->midiClock_1EE8.ticksPerBeat_3C + 1) % period;
        break;
    case 2:
        if (events & 2) phase = (stream->midiClock_1EE8.beatInMeasure_48 + 1) % period;
        break;
    case 3:
        if (events & 4) phase = stream->midiClock_1EE8.measure_4C % period;
        break;
    case 4:
        if (events & 0x100) phase = stream->midiClock_1EE8.noteLengthMarkers_50 % period;
        break;
    default:
        break;
    }
    if (events & 0x40) {
        if (stream->syncedAction_1EC4 & 2) r13::StreamUnpauseSound(handle);
        else StopSoundHandle(handle, 1);
    } else if (phase == 0) {
        r13::StreamUnpauseSound(handle);
    } else {
        return;
    }
    stream->syncedHandle_1EC0 = 0;
}

// @func 0x006FEB68 RunQueuedTransition
// Starts the stream's queued sound once its MIDI boundary is reached (`onMidiEvent`: called
// from the MIDI player's event pass; otherwise only an immediate transition starts), then
// fades out or stops the sound it replaces and makes the new stream the sync player.
void RunQueuedTransition(r13::Stream* stream, bool onMidiEvent) {
    if (!stream->queuedHandle_1E9C) return;
    bool start = false;
    if (!onMidiEvent) {
        start = stream->transitionFlags_1EA0 & 1;
    } else {
        const uint32_t events = stream->midiClock_1EE8.flags_54;
        const uint32_t period = stream->transitionPeriod_1EA8;
        uint32_t phase = 1;
        switch (stream->transitionUnit_1EA4) {
        case 1:
            if (events & 1) phase = (stream->midiClock_1EE8.tickInBeat_44 * 24 / stream->midiClock_1EE8.ticksPerBeat_3C + 1) % period;
            break;
        case 2:
            if (events & 2) phase = (stream->midiClock_1EE8.beatInMeasure_48 + 1) % period;
            break;
        case 3:
            if (events & 4) phase = stream->midiClock_1EE8.measure_4C % period;
            break;
        case 4:
            if (events & 0x100) phase = stream->midiClock_1EE8.noteLengthMarkers_50 % period;
            break;
        default:
            break;
        }
        if (events & 0x80) phase = 0;
        if (events & 0x40) {
            if (!(stream->transitionFlags_1EA0 & 2)) {
                StopSoundHandle(stream->queuedHandle_1E9C, 1);
                stream->queuedHandle_1E9C = 0;
                return;
            }
            start = true;
        } else {
            start = phase == 0;
        }
    }
    if (!start) return;

    int32_t ready = 0;
    const uint32_t handle = streamex::GetFormat(stream->queuedHandle_1E9C, &ready, nullptr, nullptr, nullptr);
    stream->queuedHandle_1E9C = handle;
    if (!ready) return;
    r13::StreamUnpauseSound(handle);
    if (stream->fadeInTime_1EB0 > 0.0f) api::SndAutoVolume(handle, 0.0f, 0.0f, 0x20);
    api::SndAutoVolume(handle, stream->fadeInLevel_1EB4, stream->fadeInTime_1EB0, 0x20);

    if (r13::Stream* next = r13::StreamFromHandle(handle)) {
        SoundInstance* oldRoot = small2::FindLastBeforeTerminator(&stream->handlers_6A8->instance_0);
        SoundInstance* newRoot = small2::FindLastBeforeTerminator(&next->handlers_6A8->instance_0);
        bool handOver = true;
        if (stream->transitionMode_1EAC == 1)
            api::SndAutoVolume(oldRoot->handle_0, stream->fadeOutLevel_1EBC, stream->fadeOutTime_1EB8, 0x21);
        else if (stream->transitionMode_1EAC == 2)
            StopSoundHandle(oldRoot->handle_0, 0);
        else
            handOver = false;
        if (handOver) {
            small2::SetContext(next);
            // NOTE: the sound that started the new stream (its play request owner, kept at
            // +0x1ED8) records the new root instance in its grain state (+0x248).
            struct OwnerGrainState {
                uint8_t pad_0[0x248];
                SoundInstance* streamRoot_248;
            };
            if (next->owner_1ED8) reinterpret_cast<OwnerGrainState*>(next->owner_1ED8)->streamRoot_248 = newRoot;
        }
    }
    stream->queuedHandle_1E9C = 0;
}

hand::HandlerType g_streamHandlerType = {};
void* g_streamMemory = nullptr;
uint32_t g_streamMemoryFrees = 0;
const StreamPlugin* g_streamPlugin = nullptr;

// @func 0x006F7484 StreamShutdown
int32_t StreamShutdown() {
    if (ms::g_streamChannelCount == 0) return -1;
    synth::MySynthLock();
    g_streamPlugin = nullptr;
    synth::MySynthUnlock();

    for (uint32_t i = 0; i < r13::g_streamHandlerCount; ++i)
        if (r13::g_streamHandlers[i].topOfTree_245) StopSoundHandle(HandleOfHandler(&r13::g_streamHandlers[i]), 1);
    // Wait (polling every 100 ms) for each root to finish its outstanding work.
    for (uint32_t i = 0; i < r13::g_streamHandlerCount; ++i) {
        const r13::StreamHandler& h = r13::g_streamHandlers[i];
        while (h.topOfTree_245 && h.busy_240) small2::SleepMicroseconds(100000);
    }
    hand::UnregisterHandlerType(&g_streamHandlerType);
    r8::StopStreamThreads();
    if (g_streamMemory) {
        ++g_streamMemoryFrees;
        // The aligned block keeps the address of the raw allocation just before it.
        g_externalFree(static_cast<void**>(g_streamMemory)[-1]);
        g_streamMemory = nullptr;
    }
    file::g_fileInterface = nullptr;
    ms::g_streamChannels = nullptr;
    r13::g_streamHandlers = nullptr;
    r13::g_streamHandlerCount = 0;
    ms::g_streamChannelCount = 0;
    r13::g_midiBufferUsedMask = 0;
    r13::g_midiBufferStride = 0;
    r13::g_midiBufferCount = 0;
    r13::g_midiBuffers = nullptr;
    return 0;
}

uint8_t* g_streamFileRecords = nullptr;
uint32_t g_streamFileRecordSize = 0;
uint32_t g_streamFileRecordCount = 0;

namespace {

constexpr uint32_t kStreamRecordMagic = 0xA1559ABF;
constexpr uint32_t Align128(uint32_t n) { return (n + 0x7F) & ~0x7Fu; }

// Plugin entry adapters: the grain code addresses a stream by its root sound instance.
uint32_t RootHandle(void* stream) { return static_cast<hand::SoundInstance*>(stream)->handle_0; }
struct GrainTrackLevels {
    int32_t count;
    float levels[16];
};
int32_t PluginGetTracks(void* stream, void* info, uint32_t* trackCount) {
    streamex::StreamChannelInfo channels{};
    int32_t count = 0;
    const uint32_t result = streamex::GetChannelInfo(RootHandle(stream), &channels, &count);
    auto* out = static_cast<GrainTrackLevels*>(info);
    for (int i = 0; i < 16; ++i) out->levels[i] = channels.volume[i];
    *trackCount = static_cast<uint32_t>(count);
    return static_cast<int32_t>(result);
}
void PluginSetTrackVolumes(void* stream, const void* volumes, uint32_t trackCount, const float* pans,
                           const int32_t* flags) {
    const auto* in = static_cast<const GrainTrackLevels*>(volumes);
    streamex::StreamChannelInfo mix{};
    mix.structSize = static_cast<uint32_t>(in->count);
    for (int i = 0; i < 16; ++i) mix.volume[i] = in->levels[i];
    streamex::SetChannelMix(RootHandle(stream), &mix, trackCount, const_cast<float*>(pans),
                            reinterpret_cast<const uint32_t*>(flags));
}
const MidiSyncPosition* PluginSyncPlayer() { return small2::GetContextSub1EE8(); }

// The entry points MultiStream gives the SCREAM grain handlers (0x00F8EC0C).
const StreamPlugin kStreamPlugin = {
    valloc::StartGrainStream,
    {reinterpret_cast<void*>(&valloc::ReapplyStreamGrain), reinterpret_cast<void*>(&r16::RelocateStreamBuffers)},
    PluginGetTracks,
    PluginSetTrackVolumes,
    PluginSyncPlayer,
};

int32_t StreamHandlerTick(hand::SoundInstance* instance) {
    return streaminst::UpdateChannelVolumeFades(static_cast<streaminst::StreamInstance*>(instance));
}
int32_t StreamHandlerStop(hand::SoundInstance* instance, int32_t force) {
    return streaminst::RequestStreamUpdate(instance, force != 0);
}
void StreamHandlerPauseChanged(hand::SoundInstance*, int32_t) {}

void ResetStreamGlobals() {
    ms::g_streamChannels = nullptr;
    r13::g_streamHandlers = nullptr;
    ms::g_streamChannelCount = 0;
    r13::g_streamHandlerCount = 0;
    file::g_fileInterface = &file::g_defaultFileInterface;
}

}  // namespace

// @func 0x006F6C50 StreamInitialize
int32_t StreamInitialize(uint32_t streamCount, uint32_t bufferSize, const StreamSystemConfig* config) {
    static const char* const kFile = "src/common/snd_stream.cpp";
    if (streamCount == 0 || bufferSize == 0 || !config) {
        ErrorPrintf("%s(%d) : Invalid parameter.\n", kFile, 0x432);
        return -7;
    }
    ErrorPrintf("SndStream Version %d.%d.%d ", 7, 0, 0x75);
    ErrorPrintf("Built on %s at %s\n", "Jun 23 2012", "14:47:26");

    g_streamPoolStats = {};
    g_streamInitFlags = config->flags_14;
    g_parseQueue.Init(kParseQueueSlots);
    valloc::g_streamRebuffering = 1;
    if (ms::g_streamChannelCount != 0) return -5;
    if (config->size_0 != sizeof(StreamSystemConfig) && config->size_0 != 0x28) return -7;
    if (config->buffersPerStream_1C == 1 || config->buffersPerStream_1C > 16) return -7;

    // Streams: one per sound plus the extras that may be stolen.
    uint32_t streams = streamCount + config->extraStreams_24;
    if (config->extraStreams_24 > streamCount) {
        ErrorPrintf("%s(%d) : Too many extraStreamsForStealing = %d. Can only use 2*handleCount in worst case.\n",
                    kFile, 0x2A3, config->extraStreams_24);
        streams = 2 * streamCount;
    }
    // Handlers: one per stream, or 1.5x when streams may carry sub-streams.
    uint32_t handlers = streams;
    if (!(config->flags_14 & kInitNoMultiStreams)) handlers = (3 * streams + 3) / 2;
    if (handlers > 0xFF) {
        ErrorPrintf("%s(%d) : ERROR number of SndStreamTreeNodes %d exceeds HANDLER_MAX_INDEX.\n", kFile, 0x2BC,
                    handlers);
        ResetStreamGlobals();
        return -3;
    }
    g_buffersPerStream = static_cast<uint8_t>(config->buffersPerStream_1C > 1 ? config->buffersPerStream_1C : 8);

    // One block for everything, each part 128-byte aligned.
    const size_t streamBytes = Align128(uint32_t(streams * sizeof(r13::Stream)));
    const size_t pairBytes = Align128(uint32_t(streamCount * sizeof(StreamChannelPair)));
    const size_t handlerBytes = Align128(uint32_t(handlers * sizeof(r13::StreamHandler)));
    const uint32_t buffer = Align128(bufferSize);
    const size_t bufferBytes = size_t(buffer) * streamCount;
    g_streamFileRecordSize = (config->flags_14 & 4) ? 0x198 : 0x298;
    g_streamFileRecordCount = config->fileRecordCount_18;
    const size_t recordBytes = size_t(g_streamFileRecordSize) * g_streamFileRecordCount;
    size_t midiBytes = 0;
    r13::g_midiBufferCount = 0;
    if (config->midiBufferCount_C) {
        r13::g_midiBufferCount = std::min<uint32_t>(config->midiBufferCount_C, std::min<uint32_t>(streams * 8, 32));
        r13::g_midiBufferStride = config->midiBufferSize_10 ? Align128(config->midiBufferSize_10) : 0x800;
        midiBytes = size_t(r13::g_midiBufferCount) * r13::g_midiBufferStride;
    }
    const size_t total = streamBytes + pairBytes + handlerBytes + bufferBytes + recordBytes + midiBytes;

    // The aligned block keeps the raw allocation's address just before it (see StreamShutdown).
    constexpr size_t kAlign = 128;
    void* raw = g_externalAlloc(static_cast<uint32_t>(total + kAlign + sizeof(void*)));
    if (!raw) {
        ResetStreamGlobals();
        return -3;
    }
    auto* base = reinterpret_cast<uint8_t*>(
        (reinterpret_cast<uintptr_t>(raw) + sizeof(void*) + kAlign - 1) & ~uintptr_t(kAlign - 1));
    reinterpret_cast<void**>(base)[-1] = raw;
    g_streamMemory = base;

    uint8_t* cursor = base;
    ms::g_streamChannels = reinterpret_cast<r13::Stream*>(cursor);
    cursor += streamBytes;
    g_streamChannelPairs = reinterpret_cast<StreamChannelPair*>(cursor);
    cursor += pairBytes;
    r13::g_streamHandlers = reinterpret_cast<r13::StreamHandler*>(cursor);
    cursor += handlerBytes;
    uint8_t* buffers = cursor;
    cursor += bufferBytes;
    g_streamFileRecords = g_streamFileRecordCount ? cursor : nullptr;
    if (g_streamFileRecords) std::memset(g_streamFileRecords, 0, recordBytes);
    cursor += recordBytes;
    r13::g_midiBuffers = r13::g_midiBufferCount ? cursor : nullptr;

    // Channel pairs: each owns one read buffer.
    for (uint32_t i = 0; i < streamCount; ++i) {
        StreamChannelPair& pair = g_streamChannelPairs[i];
        pair.primary_0 = pair.secondary_4 = nullptr;
        pair.bufferBase_8 = buffers + size_t(i) * buffer;
        pair.bufferSize_C = buffer;
    }
    r8::g_maxInterleaveSize = ms::DivideAligned128(buffer, g_buffersPerStream);

    // Channel records: closed, with eight idle sub-stream slots each.
    for (uint32_t i = 0; i < streams; ++i) {
        r13::Stream& stream = ms::g_streamChannels[i];
        std::memset(static_cast<void*>(&stream), 0, sizeof(stream));
        stream.field_0 = kStreamRecordMagic;
        stream.id_4 = static_cast<int32_t>(i);
        stream.request_1E08 = -1;
        stream.state_1E68 = 10;
        stream.field_1E4C = 1.0f;
        stream.subStreamSet_6B8.ring_0.Init(8);
        for (r13::SubStream& sub : stream.subStreamSet_6B8.subStreams_10) {
            std::memset(static_cast<void*>(&sub), 0, sizeof(sub));
            sub.desc.stream_2B8 = &stream;
            sub.state_2DC = 30;
        }
    }
    for (uint32_t i = 0; i < handlers; ++i)
        std::memset(static_cast<void*>(&r13::g_streamHandlers[i]), 0, sizeof(r13::StreamHandler));
    // NOTE: the original also stores each handler's index at +0x234; the port's handle
    // allocation derives the slot itself.
    g_streamChannelPairCount = static_cast<int32_t>(streamCount);
    ms::g_streamChannelCount = static_cast<int32_t>(streams);
    r13::g_streamHandlerCount = handlers;

    synth::MySynthLock();
    file::g_fileInterface = &file::g_defaultFileInterface;
    synth::MySynthUnlock();

    r22::StreamThreadConfig threads{};
    threads.field_0 = config->size_0;
    threads.priority_4 = config->threadPriority_4;
    threads.field_8 = config->threadCore_8;
    threads.stackSize_20 = config->stackSize_20;
    if (r22::StartStreamThreads(&threads) != 0) {
        ++g_streamMemoryFrees;
        g_externalFree(raw);
        g_streamMemory = nullptr;
        ResetStreamGlobals();
        return -4;
    }

    g_streamHandlerType.typeIndex_4 = 4;
    g_streamHandlerType.count_8 = static_cast<int32_t>(handlers);
    g_streamHandlerType.stride_C = static_cast<int32_t>(sizeof(r13::StreamHandler));
    g_streamHandlerType.instances_10 = reinterpret_cast<uint8_t*>(r13::g_streamHandlers);
    g_streamHandlerType.poll_18 = valloc::ProcessStreamTick;
    g_streamHandlerType.tick_1C = StreamHandlerTick;
    g_streamHandlerType.stop_20 = StreamHandlerStop;
    g_streamHandlerType.onPauseChanged_24 = StreamHandlerPauseChanged;
    hand::RegisterHandlerType(&g_streamHandlerType);

    synth::MySynthLock();
    g_streamPlugin = &kStreamPlugin;
    synth::MySynthUnlock();
    return 0;
}

int32_t g_streamHandlersAllocated = 0;  // NOTE: synth state (0x00F8E958) +0x44

// @func 0x006F7DD8 AllocateStreamHandler
// Takes a free stream handler (its sound instance is allocated as handle type 4) and sets it
// up for `params`: the parameters are copied in, missing mix arrays get their defaults
// (unit volumes, no pans or sends), the starting mix is remembered and the per-track state
// cleared. Null when every handler is busy.
r13::StreamHandler* AllocateStreamHandler(const r13::StreamParams& params) {
    for (uint32_t i = 0; i < r13::g_streamHandlerCount; ++i) {
        r13::StreamHandler& h = r13::g_streamHandlers[i];
        if (h.busy_240) continue;
        auto* instance = hand::AllocateInstance(reinterpret_cast<hand::SoundInstance*>(&h), 1, 4,
                                                int32_t(sizeof(r13::StreamHandler)), reinterpret_cast<const void*>(1),
                                                (params.flags_0 & 4) ? 0x10000u : 0u, 1.0f, 0, params.group_4);
        if (!instance) continue;
        h.parent_238 = nullptr;
        h.flag_588 = h.flag_589 = h.flag_58A = 0;
        h.subStreams_586 = h.bitStreams_587 = 1;
        h.childCount_244 = 0;
        h.topOfTree_245 = 0;
        h.ownerStream_23C = nullptr;
        h.stream_57C = nullptr;
        h.flag_584 = 1;
        h.flag_585 = 0;
        h.field_580 = 0;
        h.params_248 = params;
        r13::StreamParams& p = h.params_248;
        if (!(p.mixFlags_10 & 4))
            for (float& v : p.trackVolumes_14) v = 1.0f;
        if (!(p.mixFlags_10 & 8))
            for (int32_t& v : p.trackPans_54) v = 0;
        if (!(p.mixFlags_10 & 0x10))
            for (int32_t& v : p.trackSends_94) v = 0;
        std::memcpy(h.initialMix_3F8, &p.mixFlags_10, sizeof(h.initialMix_3F8));
        for (auto& row : h.trackState_4BC)
            for (uint32_t& v : row) v = 0;
        h.busy_240 = 1;
        ++g_streamHandlersAllocated;
        return &h;
    }
    return nullptr;
}

uint32_t g_tickBase = 0;

// @func 0x006E7078 TickInstances
void TickInstances(uint32_t ticks) {
    r8::ApiSynthLock();
    std::fill(std::begin(duck::g_groupNonDuckingCounts), std::end(duck::g_groupNonDuckingCounts), 0);
    for (auto* s = reinterpret_cast<hand::SoundInstance*>(GetFirstHandler()); s; s = s->nextActive_224) {
        if (s->flags_4 & 1) ++duck::g_groupNonDuckingCounts[s->group_10];
        const float due = float(g_tickBase) / (valloc::g_groupPitch[s->group_10] * 240.0f);
        if (!(float(ticks) >= due)) continue;
        const bool paused = (s->flags_4 & hand::kPauseMask) != 0;
        const uint32_t type = hand::HandleType(s->handle_0);
        int32_t finished = 0;
        if (type == 5) {
            const uint32_t bankFlags = *reinterpret_cast<const uint32_t*>(static_cast<const uint8_t*>(s->bank_240) + 8);
            if (!paused && !(bankFlags & 0x400)) finished = grain::TickBlockSound(s);
        } else if (type < 8) {
            const hand::HandlerType* handler = hand::g_handlerTypes[type];
            if (handler && handler->tick_1C) finished = handler->tick_1C(s);
        }
        if (finished) {
            StopInstance(s, 1, 0, 0);
            continue;
        }
        if (s->attachments_58 && !paused)
            FireCountdownChain(reinterpret_cast<CountdownRecord*>(s->attachments_58), s);
    }
    r8::ApiSynthUnlock();
}

}  // namespace snd::r26

namespace snd::r13 {
// @func 0x006F76DC Stream::Reset
void Stream::Reset() {
    channelTable_8.Reset();
    // Everything from the sub-stream set up to +0x1E80 starts cleared.
    subStreamSet_6B8.ring_0.Init(8);
    for (SubStream& sub : subStreamSet_6B8.subStreams_10) {
        sub = SubStream{};
        sub.desc.stream_2B8 = this;
        sub.state_2DC = 30;
    }
    for (Stream*& c : channels_1DC8) c = nullptr;
    request_1E08 = -1;
    std::memset(pad_1E0C, 0, sizeof(pad_1E0C));
    bufferPosition_1E18 = 0;
    field_1E4C = 1.0f;
    bendDown_1E50 = bendUp_1E51 = 0;
    desc_1E54 = desc_1E58 = desc_1E5C = desc_1E60 = nullptr;
    outstanding_1E64 = 0;
    state_1E68 = 10;
    opened_1E6C = 0;
    rebufferTicks_1E70 = 0;
    field_1E74 = 0;
    flag_1E78 = 0;
    numChannels_1E79 = 0;
    std::memset(pad_1E7A, 0, sizeof(pad_1E7A));

    midiClock_1EE8 = midi::MidiClock{};
    std::memset(static_cast<void*>(&midiClock_1EE8), 0, sizeof(midiClock_1EE8));
    flag_6B1 = flag_6B2 = readPending_6B4 = 0;
    field_1E88 = 0;
    field_1E90 = 0;
    owner_1ED8 = nullptr;
    grain_1EDC = nullptr;
    effects_1EE0 = nullptr;
    bank_1EE4 = nullptr;
    field_1F54 = 0;
    field_1E94 = -1;
    queuedHandle_1E9C = 0;
    syncedHandle_1EC0 = 0;
    pendingEvents_1F50 = 0;
    field_1E98 = 0;
    // Default envelope: the SPU registers 0x80FF / 0xDFE0.
    adsr::AdsrToTimes(0x80FF, 0xDFE0, reinterpret_cast<adsr::AdsrTimes*>(&settings_1E20));
}

// @func 0x006F7858 Stream::Init
void Stream::Init(const StreamParams& params, uint32_t userData) {
    Reset();
    paramFlag8_6B5 = (params.flags_0 & 8) != 0;
    mode_1ED0 = ((params.flags_0 & 0x10) ? 0x80u : 0u) | ((params.flags_0 & 2) ? 1u : 0u);
    priority_6B3 = params.priority_5;
    volume_1ED4 = params.volume_8;
    handlers_6A8->instance_0.streamUserData_21C = userData;
}
}  // namespace snd::r13

namespace snd::r26 {

// Channel pairs (synth state 0x00F8E958 +0xA8 / +0xAC): each gives a stream its buffer
// memory; a second stream may wait on a pair (taking it over once the first one ends).
StreamChannelPair* g_streamChannelPairs = nullptr;
int32_t g_streamChannelPairCount = 0;
uint8_t g_buffersPerStream = 0;      // NOTE: synth state +0x238
StreamPoolStats g_streamPoolStats;   // NOTE: synth state +0x34..+0x48

namespace {
r13::Stream* StreamAt(int32_t i) { return &ms::g_streamChannels[i]; }

// Gives the stream's pool slot back: it leaves its channel pair (a waiting stream moves up)
// and the slot is unclaimed.
void ReleaseStreamSlot(r13::Stream* stream) {
    if (!stream->claimed_6B0) return;
    if (auto* pair = static_cast<StreamChannelPair*>(stream->channelPair_6AC)) {
        if (pair->primary_0 == stream) {
            pair->primary_0 = pair->secondary_4;
            pair->secondary_4 = nullptr;
            ++g_streamPoolStats.pairsLeft_38;
        } else if (pair->secondary_4 == stream) {
            pair->secondary_4 = nullptr;
            ++g_streamPoolStats.pairsLeft_38;
        } else {
            ErrorPrintf("%s(%d) : sndsi_FreeStreamBuffer: but not owner or thief! streamHandler = %p\n",
                        "src/common/snd_stream.cpp", 0x163, static_cast<void*>(stream));
        }
        stream->channelPair_6AC = nullptr;
    }
    ++g_streamPoolStats.slotsFreed_40;
    stream->claimed_6B0 = 0;
}

void ReleaseHandler(r13::StreamHandler* handler) {
    handler->instance_0.sound_54 = nullptr;
    handler->parent_238 = nullptr;
    if (!handler->busy_240) return;
    handler->busy_240 = 0;
    handler->topOfTree_245 = 0;
    ++g_streamPoolStats.handlersFreed_48;
}
}  // namespace

// @func 0x006F88DC QueueStreamFile
int32_t QueueStreamFile(r13::StreamHandler* handler, const FileToken* token, const StreamTiming* timing,
                        const r13::StreamDesc* source, r13::StreamDesc* desc, bool advance) {
    constexpr const char* kStreamFile = "src/common/snd_stream.cpp";
    r13::Stream* stream = handler->stream_57C;
    if (timing) {
        desc->field_2CC = timing->field_0;
        desc->timeOffset_2D8 = timing->timeOffset_4;
    } else if (token) {
        desc->field_2CC = token->field_C;
        desc->timeOffset_2D8 = token->timeOffset_18;
    }
    if (advance) stream->subStreamSet_6B8.ring_0.AdvanceRead();

    if (source) {
        // Already parsed: take its description, with a private copy of its MIDI buffer.
        std::memcpy(desc, source, offsetof(r13::StreamDesc, pathBuffer_198));
        if (source->midiBuffer_78) {
            small3::BitmapPool& pool = small3::SoundBlockPool();
            desc->midiBuffer_78 = static_cast<uint8_t*>(pool.Allocate());
            if (!desc->midiBuffer_78) {
                ErrorPrintf("%s(%d) : ERROR Allocating MIDI buffer for copy of file token.\n", kStreamFile, 0x4FF);
                return -1;
            }
            std::memcpy(desc->midiBuffer_78, source->midiBuffer_78, pool.stride);
        }
        std::snprintf(desc->pathBuffer_198, sizeof desc->pathBuffer_198, "%s", source->path_190);
        desc->path_190 = desc->pathBuffer_198;
        stream->AdvanceState10To11();
        return 0;
    }

    // From the token: a fresh description the parse thread opens and parses.
    desc->tokenPath_298 = token->path_0;
    desc->tokenFileOps_29C = token->fileOps_4;
    desc->tokenFlags_2A0 = token->flags_8;
    desc->tokenContext_2B0 = token->context_1C;
    std::memset(desc, 0, offsetof(r13::StreamDesc, pathBuffer_198));
    desc->magic_0 = r13::kStreamDescMagic;
    desc->pathBuffer_198[0] = '\0';
    desc->path_190 = desc->pathBuffer_198;
    desc->flags_11 |= 8;  // the path lives in the description's own buffer
    desc->valid_12 = 0;
    if (!r8::g_streamThreadA.running) {
        ErrorPrintf("%s(%d) ERROR Background parsing thread has died!\n", kStreamFile, 0x648);
        return -1;
    }
    if (desc->magic_0 != r13::kStreamDescMagic) {
        ErrorPrintf("%s(%d) : sndsi_SetupFileInfoFromParseParams failed! FileToken not allocated.\n",
                    "src/common/snd_file.cpp", 0x190);
        return -1;
    }
    if (desc->flags_11 & 8)
        std::snprintf(desc->pathBuffer_198, sizeof desc->pathBuffer_198, "%s", desc->tokenPath_298);
    else
        desc->path_190 = desc->tokenPath_298;
    desc->fileOps_8 = desc->tokenFileOps_29C ? desc->tokenFileOps_29C : file::g_fileInterface;
    desc->userContext_C = desc->tokenContext_2B0;
    desc->flags_10 = static_cast<uint8_t>(desc->tokenFlags_2A0);

    if (g_parseQueue.IsFull()) {
        ErrorPrintf("%s(%d) : ERROR Parsing queue is full.\n", kStreamFile, 0x517);
        return -1;
    }
    const int32_t slot = g_parseQueue.ReadSlot();
    g_parseQueueSlots[slot] = desc;
    desc->result_2BC = slot + 1;
    g_parseQueue.AdvanceRead();
    r8::g_streamThreadA.Signal();
    return 0;
}

// @func 0x006F8C44 StartStream
uint32_t StartStream(const FileToken* token, const StreamTiming* timing, const StreamStartParams* params,
                     uint32_t userData, const r13::StreamDesc* source) {
    constexpr const char* kStreamFile = "src/common/snd_stream.cpp";
    if (!params) {
        ErrorPrintf("%s(%d) : Invalid SndStartParams.\n", kStreamFile, 0x7E1);
        return 0;
    }
    constexpr uint32_t kMixMaskBits = 0x4 | 0x8 | 0x10;
    if (params->stream.mixFlags_10 & ~kMixMaskBits) {
        ErrorPrintf("%s(%d) : ERROR stray bits in SndStartParams.bitstreamParams.mask = 0x%08X\n", kStreamFile, 0x7E9,
                    params->stream.mixFlags_10);
        return 0;
    }
    if (source) {
        if (!source->path_190) {
            ErrorPrintf("%s(%d) : ERROR NULL file pathname in FileToken\n", kStreamFile, 0x7F3);
            return 0;
        }
        if (r8::CheckInterleaveSize(reinterpret_cast<const r8::StreamLayout*>(source)) != 0) return 0;
    }

    synth::MySynthLock();
    uint8_t subStreams = 1, bitStreams = 1;
    if (source) {
        subStreams = source->bytesPerSample_15;
        bitStreams = source->field_16;
    }
    r13::Stream* stream = AllocateStream(params->stream);
    r13::StreamHandler* handler = stream ? stream->handlers_6A8 : nullptr;
    auto fail = [&]() -> uint32_t {
        if (handler) StopInstance(&handler->instance_0, 1, 1, 0);
        synth::MySynthUnlock();
        return 0;
    };
    if (!stream) return fail();
    handler->topOfTree_245 = 1;
    handler->stream_57C = stream;
    handler->flag_585 = 0;
    if (source) {
        handler->flag_585 = source->dataType_14;
        handler->flag_588 = source->numChannels_17;
        handler->bitStreams_587 = source->field_16;
        handler->subStreams_586 = source->bytesPerSample_15;
        handler->field_580 = source->sampleRate_58;
    }
    hand::ApplySoundParams(&handler->instance_0, &params->sound);
    stream->Init(params->stream, userData);

    // The stream is its own first channel; its first sub-stream gets the file.
    stream->channels_1DC8[stream->numChannels_1E79++] = stream;
    r13::SubStreamSet& set = stream->subStreamSet_6B8;
    r13::SubStream& sub = set.subStreams_10[set.ring_0.ReadSlot()];
    sub = r13::SubStream{};
    sub.desc.stream_2B8 = stream;
    sub.state_2DC = 30;
    stream->SetDefaultTargets(&sub.desc);
    if (QueueStreamFile(handler, token, timing, source, &sub.desc, true) != 0) return fail();

    handler->subStreams_586 = subStreams;
    handler->bitStreams_587 = bitStreams;
    if (params->stream.flags_0 & 8) handler->instance_0.flags_4 |= 0x40000;
    hand::ActivateInstance(&handler->instance_0);
    handler->busy_240 = handler->instance_0.handle_0;
    if (params->stream.flags_0 & 1) hand::PauseInstance(&handler->instance_0, false, 2);
    if (subStreams * bitStreams > 1 && AddSubStreams(stream, stream, subStreams, bitStreams, 1) != 0) return fail();

    // Sound and per-channel mix parameters now reach every channel of the tree.
    hand::ApplySoundParams(&handler->instance_0, &params->sound);
    if (r13::Stream* owner = handler->stream_57C) {
        const uint32_t channels = owner->numChannels_1E79 < 16 ? owner->numChannels_1E79 : 16;
        // NOTE: the mix block (flags, 16 volumes, pans, sends) has the channel-source layout.
        const auto* mix = reinterpret_cast<const r16::ChannelParamSource*>(&handler->params_248.mixFlags_10);
        for (uint32_t c = 0; c < channels; ++c)
            r16::ApplyChannelParams(&owner->channels_1DC8[c]->handlers_6A8->instance_0, mix, static_cast<int32_t>(c),
                                    handler->instance_0.parent_228);
        const uint32_t mixFlags = handler->params_248.mixFlags_10;
        if (mixFlags & 0x4) hand::QueueTreeVolumeUpdate(&handler->instance_0);
        if (mixFlags & 0x18) hand::QueueTreeUpdate(&handler->instance_0);
    }
    if (source) stream->AdvanceState10To11();
    handler->flag_589 = 1;
    const uint32_t handle = handler->instance_0.handle_0;
    synth::MySynthUnlock();
    return handle;
}

namespace {
constexpr const char* kStreamApiFile = "src/common/snd_stream.cpp";
bool ValidFileToken(const FileToken* token) {
    if (!token || !token->path_0) {
        ErrorPrintf("%s(%d) : Invalid SndFileParams.\n", kStreamApiFile, 0x88E);
        return false;
    }
    return file::ValidateFileInterface(token->fileOps_4) >= 0;
}
// The root handler of a stream sound handle; null (logged) for bad or non-root handles.
r13::StreamHandler* RootStreamHandler(uint32_t handle) {
    r13::StreamHandler* handler = r13::StreamHandlerFromHandle(handle);
    if (handler && !handler->topOfTree_245) {
        ErrorPrintf("%s(%d) : ERROR SndStreamEx 0x%08X handle not top of tree.\n", kStreamApiFile, 0xEB, handle);
        return nullptr;
    }
    return handler;
}
bool SameFormat(const r13::StreamHandler& h, const r13::StreamDesc& d) {
    return h.flag_585 == d.dataType_14 && h.flag_588 == d.numChannels_17 && h.bitStreams_587 == d.field_16 &&
           h.subStreams_586 == d.bytesPerSample_15 && h.field_580 == d.sampleRate_58;
}
}  // namespace

// @func 0x006F9108 SndStreamExPlayFile
uint32_t StreamPlayFile(const FileToken* token, const StreamStartParams* params, uint32_t userData) {
    if (!token || !token->path_0) {
        ErrorPrintf("%s(%d) : Invalid SndFileParams.\n", kStreamApiFile, 0x88E);
        return 0;
    }
    if (file::ValidateFileInterface(token->fileOps_4) < 0) return 0;
    return StartStream(token, nullptr, params, userData, nullptr);
}

// @func 0x006F91B8 SndStreamExQueueTransition
uint32_t StreamQueueTransition(uint32_t handle, const StreamSyncParams* sync, const StreamFadeParams* fades,
                               const FileToken* token, const StreamStartParams* params) {
    if (!handle || !sync || !fades || !token || !params) {
        ErrorPrintf("%s(%d) : Invalid parameter.\n", kStreamApiFile, 0x9AE);
        return 0;
    }
    if (sync->flags_0 & ~3u) {
        ErrorPrintf("%s(%d) : ERROR stray bits in SndSyncParams.syncFlags = 0x%08X\n", kStreamApiFile, 0x9B7,
                    sync->flags_0);
        return 0;
    }
    if (static_cast<uint32_t>(sync->unit_4) > 4) {
        ErrorPrintf("%s(%d) : ERROR invalid SndSyncParams.syncUnit = %d\n", kStreamApiFile, 0x9BF, sync->unit_4);
        return 0;
    }
    synth::MySynthLock();
    uint32_t started = 0;
    r13::StreamHandler* handler = RootStreamHandler(handle);
    r13::Stream* stream = handler ? handler->stream_57C : nullptr;
    if (stream && stream->handlers_6A8 && stream->handlers_6A8->busy_240) {
        // Replace whatever was queued, then queue the new sound paused.
        if (stream->queuedHandle_1E9C & 0x80000000u) {
            StopSoundHandle(stream->queuedHandle_1E9C, 1);
            stream->queuedHandle_1E9C = 0;
        }
        if (ValidFileToken(token)) started = StartStream(token, nullptr, params, 0xFFFFFFFFu, nullptr);
        if (started) {
            r13::StreamPauseSound(started);
            stream->queuedHandle_1E9C = started;
            stream->transitionMode_1EAC = fades->mode_0;
            stream->fadeInTime_1EB0 = fades->fadeInTime_4;
            stream->fadeInLevel_1EB4 = fades->fadeInLevel_8;
            stream->fadeOutTime_1EB8 = fades->fadeOutTime_C;
            stream->fadeOutLevel_1EBC = fades->fadeOutLevel_10;
            stream->transitionFlags_1EA0 = sync->flags_0;
            stream->transitionUnit_1EA4 = sync->unit_4;
            stream->transitionPeriod_1EA8 = sync->period_8 ? sync->period_8 : 1;
        }
    } else if ((sync->flags_0 & 1) && ValidFileToken(token)) {
        started = StartStream(token, nullptr, params, 0xFFFFFFFFu, nullptr);
    }
    synth::MySynthUnlock();
    return started;
}

// @func 0x006F9580 SndStreamExQueueFile
uint32_t StreamQueueFile(uint32_t handle, uint32_t maxQueued, const FileToken* token, const StreamTiming* timing,
                         const StreamStartParams* params, const r13::StreamDesc* source) {
    if (source) {
        if (!source->path_190) {
            ErrorPrintf("%s(%d) : ERROR NULL file pathname in FileToken\n", kStreamApiFile, 0xA4D);
            return 0;
        }
        if (r8::CheckInterleaveSize(reinterpret_cast<const r8::StreamLayout*>(source)) != 0) return 0;
    }
    synth::MySynthLock();
    r13::StreamHandler* handler = RootStreamHandler(handle);
    if (!handler || !handler->busy_240) {
        synth::MySynthUnlock();
        return params ? StartStream(token, timing, params, 0xFFFFFFFFu, source) : 0;
    }
    const uint32_t current = handler->instance_0.handle_0;
    auto fail = []() -> uint32_t {
        synth::MySynthUnlock();
        return 0;
    };
    if (source) {
        if (!handler->flag_585) {
            handler->flag_585 = source->dataType_14;
            handler->flag_588 = source->numChannels_17;
            handler->bitStreams_587 = source->field_16;
            handler->subStreams_586 = source->bytesPerSample_15;
            handler->field_580 = source->sampleRate_58;
        } else if (!SameFormat(*handler, *source)) {
            ErrorPrintf("%s(%d) : File of incompatible type queued to stream: %s\n", kStreamApiFile, 0xA65,
                        source->path_190);
            return fail();
        }
    }
    r13::Stream* stream = handler->stream_57C;
    r13::SubStreamSet& set = stream->subStreamSet_6B8;
    if (maxQueued >= 7 && set.ring_0.IsReserveFull()) {
        ErrorPrintf("%s(%d) : Queue limit exceeded.\n", kStreamApiFile, 0xA23);
        return fail();
    }
    if (static_cast<uint32_t>(set.ring_0.ReadMinusReserve()) > maxQueued) {
        ErrorPrintf("%s(%d) ERROR Inserting into the middle of a queue is not currently supported!\n", kStreamApiFile,
                    0xA2D);
        return fail();
    }
    r13::SubStream& sub = set.subStreams_10[set.ring_0.ReadSlot()];
    sub = r13::SubStream{};
    sub.desc.stream_2B8 = stream;
    sub.state_2DC = 30;
    if (QueueStreamFile(handler, token, timing, source, &sub.desc, true) != 0) return fail();
    synth::MySynthUnlock();
    return current;
}

// @func 0x006F9988 SndStreamExQueueFileApi
uint32_t StreamQueueFileApi(uint32_t handle, uint32_t maxQueued, const FileToken* token,
                            const StreamStartParams* params) {
    if (!token || !token->path_0) {
        ErrorPrintf("%s(%d) : Invalid parameter.\n", kStreamApiFile, 0xABA);
        return 0;
    }
    return StreamQueueFile(handle, maxQueued, token, nullptr, params, nullptr);
}

// @func 0x006F8248 AllocateStream
// Takes a stream handler and a free stream for `params` and gives the stream a channel pair
// (buffer memory). With every pair in use, the lowest-priority stream that does not keep its
// pair (mode bit 0) and has no waiting stream is stopped and its pair taken over, if its
// priority is below ours. Null (everything released again) when that fails.
r13::Stream* AllocateStream(const r13::StreamParams& params) {
    r13::StreamHandler* handler = AllocateStreamHandler(params);
    if (!handler) return nullptr;
    r13::Stream* stream = nullptr;
    for (int32_t i = 0; i < ms::g_streamChannelCount && !stream; ++i) {
        r13::Stream* s = StreamAt(i);
        if (s->claimed_6B0) continue;
        s->claimed_6B0 = 1;
        ++g_streamPoolStats.slotsClaimed_3C;
        stream = s;
    }
    if (!stream) {
        ReleaseHandler(handler);
        return nullptr;
    }

    StreamChannelPair* pair = nullptr;
    r13::Stream* victim = nullptr;
    int32_t victimPriority = 0x7F;
    for (int32_t i = 0; i < g_streamChannelPairCount; ++i) {
        StreamChannelPair& p = g_streamChannelPairs[i];
        if (!p.primary_0) {
            p.primary_0 = stream;
            ++g_streamPoolStats.pairsTaken_34;
            pair = &p;
            break;
        }
        r13::Stream* owner = p.primary_0;
        if (!p.secondary_4 && owner->priority_6B3 < victimPriority && !(owner->mode_1ED0 & 1) &&
            owner->channelPair_6AC == &p) {
            victim = owner;
            victimPriority = owner->priority_6B3;
        }
    }
    if (!pair && victim && victimPriority < params.priority_5) {
        // Wait on the victim's pair and stop the victim's sound tree.
        pair = static_cast<StreamChannelPair*>(victim->channelPair_6AC);
        pair->secondary_4 = stream;
        ++g_streamPoolStats.pairsTaken_34;
        StopSoundHandle(small2::FindTerminatorOrTail(&victim->handlers_6A8->instance_0)->handle_0, 1);
    }
    if (!pair) {
        ReleaseStreamSlot(stream);
        ReleaseHandler(handler);
        return nullptr;
    }
    stream->channelPair_6AC = pair;
    stream->manager_8.Init(pair->bufferBase_8, pair->bufferSize_C,
                                                                      g_buffersPerStream);
    handler->ownerStream_23C = stream;
    stream->handlers_6A8 = handler;
    return stream;
}

// @func 0x006F852C AddSubStreams
int32_t AddSubStreams(r13::Stream* root, r13::Stream* stream, uint8_t count, uint8_t nested, int32_t depth) {
    r13::StreamHandler* parent = stream->handlers_6A8;
    const r13::StreamParams& params = parent->params_248;
    auto adopt = [parent](r13::StreamHandler* child) {
        hand::ActivateInstance(&child->instance_0);
        hand::AttachChild(&parent->instance_0, child->instance_0.handle_0);
        ++parent->childCount_244;
        child->parent_238 = parent;
    };

    // The stream itself moves to a new handler below the current one.
    r13::StreamHandler* handler = AllocateStreamHandler(params);
    if (!handler) return -1;
    parent->ownerStream_23C = nullptr;
    parent->stream_57C = stream;
    handler->ownerStream_23C = stream;
    stream->handlers_6A8 = handler;
    adopt(handler);
    if (nested > 1 && AddSubStreams(root, stream, nested, 1, depth + 1) < 0) return -1;

    for (int32_t i = 1; i < count; ++i) {
        r13::Stream* sub = AllocateStream(stream->handlers_6A8->params_248);
        if (!sub) {
            ErrorPrintf("%s(%d) ERROR Could not allocate enough stream handlers.\n", "src/common/snd_stream.cpp", 0x7AB);
            return -1;
        }
        // NOTE: the root's channel table lists the sibling streams.
        root->channels_1DC8[root->numChannels_1E79++] = sub;
        r13::StreamHandler* subHandler = sub->handlers_6A8;
        subHandler->topOfTree_245 = 0;
        sub->Init(params, stream->handlers_6A8->instance_0.streamUserData_21C);
        sub->owner_1ED8 = stream->owner_1ED8;
        sub->grain_1EDC = stream->grain_1EDC;
        sub->effects_1EE0 = stream->effects_1EE0;
        sub->mode_1ED0 = stream->mode_1ED0;
        // Same positional and mix state as the stream's own handler.
        const hand::SoundInstance& from = stream->handlers_6A8->instance_0;
        hand::SoundInstance& to = subHandler->instance_0;
        std::memcpy(&to.positional_168, &from.positional_168, 0x5C);  // NOTE: the first 0x5C bytes
        to.field_128 = from.field_128;
        to.field_138 = from.field_138;
        to.field_160 = from.field_160;
        to.field_150 = from.field_150;
        adopt(subHandler);
        if (nested > 1 && AddSubStreams(root, sub, nested, 1, depth + 1) < 0) return -1;
    }
    parent->subStreams_586 = count;
    parent->bitStreams_587 = nested;
    return 0;
}

namespace {

const char* const kParsingFileFwd = "src/common/snd_stream_parsing.cpp";

uint16_t Le16(const uint8_t* p) { return uint16_t(p[0] | p[1] << 8); }
uint32_t Le32(const uint8_t* p) { return uint32_t(p[0]) | uint32_t(p[1]) << 8 | uint32_t(p[2]) << 16 | uint32_t(p[3]) << 24; }
uint32_t Be32(const uint8_t* p) { return uint32_t(p[0]) << 24 | uint32_t(p[1]) << 16 | uint32_t(p[2]) << 8 | p[3]; }
bool IsTag(const uint8_t* p, const char* tag) { return std::memcmp(p, tag, 4) == 0; }

int32_t ReadFile(const StreamDesc* d, void* dst, uint32_t size, uint32_t* got) {
    return reinterpret_cast<ReadFn>(d->fileOps_8->read_C)(d->fd_4, dst, size, got, 0, -4, d->userContext_C);
}
void* ReaderContext(const StreamDesc* d) {
    return reinterpret_cast<void*>(static_cast<intptr_t>(d->userContext_C));
}
// Drops whatever the reader had buffered (the original's reset of the reader block).
void ResetReader(r16::StreamReader& reader) { reader = r16::StreamReader{}; }

// WAVE_FORMAT_EXTENSIBLE sub-format GUID of ATRAC9.
constexpr uint8_t kAt9Guid[16] = {0xD2, 0x42, 0xE1, 0x47, 0xBA, 0x36, 0x8D, 0x4D,
                                  0x88, 0xFC, 0x61, 0x65, 0x4F, 0x8C, 0x83, 0x6C};
constexpr uint8_t kTypeAt9 = 7;

int32_t ParseErrorAt(const char* msg, int line, r16::StreamReader* reader) {
    ErrorPrintf(msg, kParsingFileFwd, line);
    if (reader) ResetReader(*reader);
    return 0;
}

}  // namespace

// @func 0x006FB5C0 ParseWaveFile
// RIFF/WAVE: walks the chunks after the 12-byte RIFF header until 'fmt ', 'fact' and 'data'
// have all been seen. PCM (tag 1) needs no 'fact'; WAVE_FORMAT_EXTENSIBLE must carry the
// ATRAC9 sub-format. Leaves the file positioned at the sample data. 1 on success.
int32_t ParseWaveFile(StreamDesc* desc, uint64_t chunkBytes) {
    r16::StreamReader reader;
    uint8_t buffer[0x100];
    void* const ctx = ReaderContext(desc);
    reader.Init(desc->fileOps_8, desc->fd_4, buffer, sizeof(buffer), ctx);
    if (reader.Seek(12, 1, ctx) < 0) {
        ErrorPrintf("%s(%d) : File seek error.\n", kParsingFileFwd, 0xD2);
        return 0;
    }

    bool haveFmt = false, haveFact = false, haveData = false;
    uint32_t factSamples = 0;
    uint16_t channels = 0, blockAlign = 0, bitsPerSample = 0;
    uint32_t sampleRate = 0, dataSize = 0;
    int64_t dataPos = 0;
    uint64_t consumed = 0;  // bytes walked past the RIFF header
    uint32_t got = 1;

    while (!(haveFmt && haveFact && haveData) && uint32_t(consumed) < uint32_t(chunkBytes) && got != 0) {
        uint8_t header[8];
        got = 0;
        const int32_t rc = reader.Read(header, 8, &got, 0, -4, ctx);
        if (rc < 0 || got != 8) return ParseErrorAt("%s(%d) : File read error.\n", 0xE7, nullptr);
        consumed += 8;
        uint32_t remaining = Le32(header + 4);

        if (IsTag(header, "fact")) {
            uint8_t fact[12] = {};
            reader.Read(fact, std::min<uint32_t>(remaining, sizeof(fact)), &got, 0, -4, ctx);
            factSamples = Le32(fact);
            haveFact = true;
            remaining -= got;
            consumed += got;
        } else if (IsTag(header, "data")) {
            dataPos = static_cast<int64_t>(reader.position_0 + reader.offset_1C);
            dataSize = remaining;
            haveData = true;
        } else if (IsTag(header, "fmt ")) {
            uint8_t fmt[18] = {};
            reader.Read(fmt, std::min<uint32_t>(remaining, sizeof(fmt)), &got, 0, -4, ctx);
            remaining -= got;
            consumed += got;
            const uint16_t tag = Le16(fmt);
            channels = Le16(fmt + 2);
            sampleRate = Le32(fmt + 4);
            blockAlign = Le16(fmt + 12);
            bitsPerSample = Le16(fmt + 14);
            const uint16_t extension = Le16(fmt + 16);
            if (tag == 1) {
                desc->dataType_14 = 1;  // PCM: no 'fact' chunk needed
                haveFact = true;
            } else if (tag == 0xFFFE) {
                if (extension < 30) {
                    ErrorPrintf("%s(%d) : File read extension not big enough for AT9 = %d\n", kParsingFileFwd, 0x11E, extension);
                    ResetReader(reader);
                    return 0;
                }
                // valid bits, channel mask, sub-format GUID, AT9 version and config data
                uint8_t ext[30] = {};
                desc->dataType_14 = kTypeAt9;
                reader.Read(ext, sizeof(ext), &got, 0, -4, ctx);
                remaining -= got;
                consumed += got;
                if (std::memcmp(ext + 6, kAt9Guid, sizeof(kAt9Guid)) != 0)
                    return ParseErrorAt("%s(%d) : AT9 GUID does not match.\n", 0x142, &reader);
            } else {
                ErrorPrintf("%s(%d) : File format error.\n", kParsingFileFwd, 0x148);
                return 0;
            }
            haveFmt = true;
        }

        // Skip the rest of the chunk (chunks are padded to an even size).
        if (remaining & 1) ++remaining;
        if (remaining != 0) {
            if (reader.Seek(remaining, 1, ctx) < 0) {
                ErrorPrintf("%s(%d) : File seek error.\n", kParsingFileFwd, 0x182);
                return 0;
            }
            consumed += remaining;
        }
    }

    if (!haveFmt) return ParseErrorAt("%s(%d) : Missing 'fmt ' chunk in WAVE file.\n", 0x18A, &reader);
    if (!haveFact) return ParseErrorAt("%s(%d) : Missing 'fact' chunk in WAVE file.\n", 0x18F, &reader);
    if (!haveData) return ParseErrorAt("%s(%d) : Missing 'data' chunk in WAVE file.\n", 0x194, &reader);

    ResetReader(reader);
    if (SeekFile(desc, desc->fd_4, dataPos, 0) < 0) return ParseErrorAt("%s(%d) : File seek error.\n", 0x1A0, &reader);
    if (channels > 8) return ParseErrorAt("%s(%d) : File read error.\n", 0x1A7, &reader);

    desc->field_6C = 0;
    desc->interleave_5C = 1;
    desc->sampleRate_58 = sampleRate;
    desc->sampleBytes_13 = static_cast<uint8_t>(bitsPerSample ? bitsPerSample / 8 : 2);
    desc->numChannels_17 = static_cast<uint8_t>(channels);
    desc->dataSize_54 = dataSize;
    desc->dataOffset_70 = dataPos;
    desc->totalSamples_68 = factSamples;
    desc->bytesPerSample_15 = 1;
    desc->field_16 = 1;
    desc->frameSize_60 = blockAlign;
    desc->samplesPerFrame_64 = 1;
    return 1;
}

namespace {

// Optional handler for one application-defined XVAG chunk: called with the chunk data in
// pieces of up to 0x100 bytes (ownerHandle, chunk size, offset of the piece, piece, piece
// size, user value). NOTE: the registering call was not identified; the port keeps the
// three globals (0x00F8EBC0 handler, 0x00F8EBC4 user value, 0x00F8EBC8 chunk tag) here.
using XvagChunkHandler = void (*)(uint32_t owner, uint32_t chunkSize, uint32_t offset, const uint8_t* data,
                                  uint32_t size, uint32_t user);
XvagChunkHandler g_xvagChunkHandler = nullptr;
uint32_t g_xvagChunkUser = 0;
char g_xvagChunkTag[4] = {};

// cpan speaker bits -> speaker codes (the first matching bit wins).
constexpr uint8_t kCpanSpeakerBits[10][2] = {{0, 1}, {1, 2}, {2, 5}, {4, 6}, {4, 3},
                                              {8, 4}, {9, 7}, {16, 8}, {18, 9}, {17, 10}};

// Channel position of one cpan entry: a speaker code (0x8000 | code) when bit 31 is set,
// otherwise a pan angle in degrees.
uint16_t CpanPosition(uint32_t word) {
    if (!(word & 0x80000000u)) return static_cast<uint16_t>(word % 360);
    for (const auto& entry : kCpanSpeakerBits)
        if (word & (1u << entry[0])) return static_cast<uint16_t>(0x8000 | entry[1]);
    return 0;
}

}  // namespace

// @func 0x006FBEA4 ParseXvagFile
// Sony XVAG: a 0x20-byte header ("XVAG", header size, flags: bit 0 big-endian, bit 1
// interleave padded) and tagged chunks up to the "0000" terminator: "fmat" format, "pmod"
// (ignored), "cpan" channel positions, "mpin" MP3 info and one optional client chunk.
// Encodings 6/7 are VAG ADPCM, 8 is MP3.
int32_t ParseXvagFile(StreamDesc* desc, uint32_t ownerHandle) {
    void* const ctx = ReaderContext(desc);
    const int64_t start = SeekFile(desc, desc->fd_4, 0, 1);
    if (start < 0) {
        ErrorPrintf("%s(%d) : File seek error.\n", kParsingFileFwd, 0x316);
        return 0;
    }
    r16::StreamReader reader;
    uint8_t buffer[0x100];
    reader.Init(desc->fileOps_8, desc->fd_4, buffer, sizeof(buffer), ctx);

    uint32_t got = 0;
    uint8_t header[0x20];
    if (reader.Read(header, sizeof(header), &got, 0, -4, ctx) < 0 || got != sizeof(header))
        return ParseErrorAt("%s(%d) : File read error.\n", 0x32C, nullptr);
    const bool bigEndian = header[8] & 1;
    const bool interleavePadded = header[8] & 2;
    auto word = [bigEndian](const uint8_t* p) { return bigEndian ? Be32(p) : Le32(p); };
    const uint32_t headerSize = word(header + 4);

    uint32_t fmat[9] = {};  // channels, encoding, ?, samples, interleave, rate, data size,
                            // bitstreams, channels per bitstream
    bool haveFmat = false, haveMpin = false, bitstreamsGiven = false;
    uint8_t cpan[0x800] = {};  // 16 bytes per channel; only word 0 is used

    for (;;) {
        uint8_t chunk[8];
        if (reader.Read(chunk, 8, &got, 0, -4, ctx) < 0 || got != 8)
            return ParseErrorAt("%s(%d) : File read error.\n", 0x354, nullptr);
        const uint32_t size = word(chunk + 4);
        uint32_t skip = 0;  // unread bytes of the chunk

        if (IsTag(chunk, "0000")) break;
        if (IsTag(chunk, "fmat")) {
            uint8_t raw[0x24] = {};
            const uint32_t want = std::min<uint32_t>(size, sizeof(raw));
            if (reader.Read(raw, want, &got, 0, -4, ctx) < 0 || got != want)
                return ParseErrorAt("%s(%d) : File read error.\n", 0x380, nullptr);
            for (int i = 0; i < 9; ++i) fmat[i] = word(raw + 4 * i);
            haveFmat = true;
            bitstreamsGiven = fmat[7] != 0;
            if (fmat[7] == 0) fmat[7] = 1;
            if (fmat[8] == 0) fmat[8] = 1;
            if (fmat[0] / fmat[8] > 8) {
                ErrorPrintf("%s:%d : ERROR File format error. Too many channelsPerSubstream = %d\n",
                            kParsingFileFwd, 0x3A3, fmat[0] / fmat[8]);
                return 0;
            }
            skip = size - want;
        } else if (IsTag(chunk, "pmod")) {
            uint8_t raw[0x10];
            const uint32_t want = std::min<uint32_t>(size, sizeof(raw));
            if (reader.Read(raw, want, &got, 0, -4, ctx) < 0 || got != want)
                return ParseErrorAt("%s(%d) : File read error.\n", 0x3C1, nullptr);
            skip = size - want;
        } else if (IsTag(chunk, "cpan")) {
            uint8_t raw[0x10];
            if (reader.Read(raw, sizeof(raw), &got, 0, -4, ctx) < 0 || got != sizeof(raw))
                return ParseErrorAt("%s(%d) : File read error.\n", 0x3DC, nullptr);
            for (int i = 0; i < 3; ++i) desc->cpanHeader_80[i] = word(raw + 4 * i);
            std::memcpy(&desc->cpanHeader_80[3], raw + 12, 4);  // NOTE: kept in file order
            skip = size - 0x10;
            const uint32_t perStream = desc->cpanHeader_80[0] / (fmat[8] * fmat[7]);
            if (perStream > 8) {
                ErrorPrintf("%s(%d) : ERROR File cpan contains %d channels/bitstream. Max is %d.\n",
                            kParsingFileFwd, 0x3EC, perStream, 8);
                return 0;
            }
            const uint32_t want = std::min<uint32_t>(skip, std::min<uint32_t>(fmat[0] * fmat[7] * 16, sizeof(cpan)));
            if (reader.Read(cpan, want, &got, 0, -4, ctx) < 0 || got != want)
                return ParseErrorAt("%s(%d) : File read error.\n", 0x401, nullptr);
            skip -= got;
            desc->field_7C = 1;
        } else if (IsTag(chunk, "mpin")) {
            uint8_t raw[0x3C];
            if (reader.Read(raw, sizeof(raw), &got, 0, -4, ctx) < 0 || got != sizeof(raw))
                return ParseErrorAt("%s(%d) : File read error.\n", 0x424, nullptr);
            for (int i = 0; i < 15; ++i) desc->mpin_18[i] = word(raw + 4 * i);
            desc->mpin_18[12] = 0;
            haveMpin = true;
            skip = size - sizeof(raw);
        } else if (g_xvagChunkHandler && std::memcmp(chunk, g_xvagChunkTag, 4) == 0) {
            uint8_t piece[0x100];
            for (uint32_t offset = 0; offset < size; offset += got) {
                const uint32_t want = std::min<uint32_t>(size - offset, sizeof(piece));
                if (reader.Read(piece, want, &got, 0, -4, ctx) < 0 || got != want)
                    return ParseErrorAt("%s(%d) : File read error.\n", 0x459, nullptr);
                g_xvagChunkHandler(ownerHandle, size, offset, piece, got, g_xvagChunkUser);
            }
        } else {
            skip = size;
        }
        skip = (skip + 3) & ~3u;  // chunks are padded to four bytes
        if (skip && reader.Seek(skip, 1, ctx) < 0) {
            ErrorPrintf("%s(%d) : File seek error.\n", kParsingFile, 0x476);
            return 0;
        }
    }

    // End of the header chunks: drop the reader and rewind; the data position is recorded.
    ResetReader(reader);
    if (SeekFile(desc, desc->fd_4, 0, 0) < 0) {
        ErrorPrintf("%s(%d) : File seek error.\n", kParsingFile, 0x485);
        return 0;
    }
    if (!haveFmat) {
        ErrorPrintf("%s(%d) : File format error.\n", kParsingFile, 0x48C);
        return 0;
    }
    if (fmat[7] > 0x10) {
        ErrorPrintf("%s(%d) : num too high\n", kParsingFile, 0x492, fmat[7]);
        return 0;
    }
    if (fmat[7] * fmat[8] > 0x10) {
        ErrorPrintf("%s(%d) : num bitstreams too high\n", kParsingFile, 0x497);
        return 0;
    }

    desc->field_6C = 0;
    desc->dataSize_54 = fmat[6];
    desc->dataOffset_70 = start + headerSize;
    desc->bytesPerSample_15 = static_cast<uint8_t>(fmat[7]);  // bitstreams
    desc->field_16 = static_cast<uint8_t>(fmat[8]);           // channels per bitstream
    desc->numChannels_17 = static_cast<uint8_t>(fmat[0]);
    desc->sampleRate_58 = fmat[5];
    desc->sampleBytes_13 = 1;
    desc->interleave_5C = fmat[4] ? fmat[4] : 1;
    const uint32_t channels = fmat[0];
    const uint32_t encoding = fmat[1];

    if (encoding == 6 || encoding == 7) {
        desc->dataType_14 = 4;  // XVAG ADPCM
        desc->frameSize_60 = 0x10;
        desc->samplesPerFrame_64 = 0x1C;
        desc->totalSamples_68 = fmat[3];
        if (!bitstreamsGiven) {
            if (channels == 1) {
                desc->bytesPerSample_15 = 1;
            } else if (channels == 2 && desc->interleave_5C == 1) {
                desc->bytesPerSample_15 = 1;  // stereo frames interleaved per frame
                desc->frameSize_60 = 0x20;
            } else {
                desc->bytesPerSample_15 = static_cast<uint8_t>(channels);
                desc->numChannels_17 = 1;
            }
            desc->field_16 = 1;
        }
    } else if (encoding == 8) {
        if (!haveMpin) {
            ErrorPrintf("%s(%d) : ERROR Missing MPIN chunk from XVAG MP3\n", kParsingFile, 0x4D6);
            return 0;
        }
        const uint32_t streams = uint32_t(desc->bytesPerSample_15) * desc->field_16;
        const uint32_t frameBytes = desc->mpin_18[7];
        const uint32_t codecDelay = desc->mpin_18[8];
        const uint32_t outputLength = desc->mpin_18[9];
        desc->frameSize_60 = frameBytes;
        desc->totalSamples_68 = outputLength;
        desc->dataType_14 = 6;  // XVAG MP3
        desc->samplesPerFrame_64 = 0x480;
        const uint32_t pcmFrames = fmat[6] / (frameBytes * streams) * 0x480;
        if (outputLength == 0) {
            ErrorPrintf("%s(%d) : ERROR OFL is missing. Use -oofl option with svag.\n", kParsingFileFwd, 0x2C2);
            return 0;
        }
        const uint32_t needed = codecDelay + outputLength;
        if (pcmFrames < needed) {
            ErrorPrintf("%s(%d) : ERROR OFL is too big. codecDelay = %u, OFL = %u\n", kParsingFileFwd, 0x2C9,
                        codecDelay, outputLength);
            return 0;
        }
        const uint32_t mp3Frames = (needed + 0x47F) / 0x480;
        const uint32_t usedBytes = mp3Frames * streams * frameBytes;
        if (fmat[6] > usedBytes) desc->dataSize_54 = usedBytes;
        if (streams > 1) {
            if (desc->interleave_5C < 8) {
                ErrorPrintf("%s(%d) : Interleave must be >=%d for multisound streams.\n", kParsingFileFwd, 0x2DE, 8);
                return 0;
            }
            if (mp3Frames % desc->interleave_5C == 1)
                ErrorPrintf("%s(%d) : WARNING - only 1 MP3 frame with %d PCM frames in last interleave group. "
                            "Try changing -il option. %s\n",
                            kParsingFileFwd, 0x2E6, needed % 0x480, desc->path_190);
        } else if (desc->interleave_5C > 1) {
            ErrorPrintf("%s(%d) : WARNING - single bitstream file has interleave = %d. Setting it to 1. %s\n",
                        kParsingFileFwd, 0x2EF, desc->interleave_5C, desc->path_190);
            desc->interleave_5C = 1;
        }
    } else {
        ErrorPrintf("%s(%d) : File encoding not supported = %d\n", kParsingFile, 0x4E9, encoding);
        return 0;
    }

    // One mono bitstream carrying several channels is treated as that many bitstreams.
    if (desc->bytesPerSample_15 == 1 && desc->field_16 > 1) {
        const uint8_t n = desc->field_16;
        desc->field_16 = 1;
        desc->bytesPerSample_15 = n;
        desc->numChannels_17 = static_cast<uint8_t>(desc->numChannels_17 / n);
    }

    // Channel map: from cpan when present, else speakers 1, 2, ... for each bitstream.
    std::fill(std::begin(desc->channelMap_90), std::end(desc->channelMap_90), uint16_t(0));
    if (desc->field_7C) {
        const uint32_t count = std::min<uint32_t>(uint32_t(desc->numChannels_17) * desc->bytesPerSample_15, 0x80);
        for (uint32_t i = 0; i < count; ++i) desc->channelMap_90[i] = CpanPosition(word(cpan + 16 * i));
    } else {
        const uint32_t streams = uint32_t(desc->field_16) * desc->bytesPerSample_15;
        const uint32_t perStream = desc->field_16 ? desc->numChannels_17 / desc->field_16 : 0;
        uint32_t out = 0;
        for (uint32_t i = 0; i < streams; ++i)
            for (uint32_t k = 0; k < perStream && out < 0x80; ++k)
                desc->channelMap_90[out++] = static_cast<uint16_t>(0x8000 | (k + 1));
    }

    if (uint32_t(desc->bytesPerSample_15) * desc->field_16 > 1 && !interleavePadded) {
        ErrorPrintf("%s(%d) : ERROR Multi-bitstream file not interleave padded. Use -ip with svag.\n",
                    kParsingFile, 0x500);
        return 0;
    }
    return 1;
}

namespace {

// Sony VAG ("VAGp", big-endian; "pGAV" when written little-endian): one channel of ADPCM.
int32_t ParseVagHeader(StreamDesc* desc) {
    uint8_t h[0x30];
    uint32_t got = 0;
    if (ReadFile(desc, h, sizeof(h), &got) < 0 || got != sizeof(h)) {
        ErrorPrintf("%s(%d) : File read error.\n", kParsingFileFwd, 0x1F8);
        return 0;
    }
    const bool swapped = IsTag(h, "pGAV");
    desc->sampleRate_58 = swapped ? Le32(h + 0x10) : Be32(h + 0x10);
    desc->dataSize_54 = swapped ? Le32(h + 0x0C) : Be32(h + 0x0C);
    desc->numChannels_17 = 1;
    desc->sampleBytes_13 = 1;
    desc->dataOffset_70 = SeekFile(desc, desc->fd_4, 0, 1);
    desc->interleave_5C = 1;
    desc->field_6C = 0;
    desc->frameSize_60 = 0x10;        // one ADPCM block ...
    desc->samplesPerFrame_64 = 0x1C;  // ... holds 28 samples
    desc->dataType_14 = 2;
    return 1;
}

// VPK (" KPV", little-endian): interleaved multi-channel VAG.
int32_t ParseVpkHeader(StreamDesc* desc) {
    uint8_t h[0x118];
    uint32_t got = 0;
    if (ReadFile(desc, h, sizeof(h), &got) < 0 || got != sizeof(h)) {
        ErrorPrintf("%s(%d) : File read error.\n", kParsingFileFwd, 0x22F);
        return 0;
    }
    const uint32_t size = Le32(h + 4), dataStart = Le32(h + 8), interleave = Le32(h + 0xC);
    const uint32_t rate = Le32(h + 0x10), channels = Le32(h + 0x14);
    if (channels > 8) {
        ErrorPrintf("%s(%d) : File format error.\n", kParsingFileFwd, 0x23B);
        return 0;
    }
    if (SeekFile(desc, desc->fd_4, uint32_t(dataStart - sizeof(h)), 1) < 0) {
        ErrorPrintf("%s(%d) : File seek error.\n", kParsingFileFwd, 0x246);
        return 0;
    }
    const uint32_t block = interleave / 2;  // the header gives the interleave of a channel pair
    desc->numChannels_17 = static_cast<uint8_t>(channels);
    desc->sampleRate_58 = rate;
    desc->sampleBytes_13 = 1;
    desc->dataSize_54 = (size + block - 1) / block * block * uint8_t(channels);
    desc->dataOffset_70 = SeekFile(desc, desc->fd_4, 0, 1);
    desc->field_6C = 0;
    desc->interleave_5C = block;
    desc->frameSize_60 = 0x10;
    desc->samplesPerFrame_64 = 0x1C;
    desc->dataType_14 = 3;
    return 1;
}

}  // namespace

// @func 0x006FCFB0 ParseStreamHeader
int32_t ParseStreamHeader(StreamDesc* desc, uint32_t ownerHandle) {
    uint8_t magic[12];
    uint32_t got = 0;
    if (ReadFile(desc, magic, sizeof(magic), &got) < 0 || got != sizeof(magic)) {
        ErrorPrintf("%s(%d) : ERROR File read failed.\n", kParsingFile, 0x582);
        return 0;
    }
    if (SeekFile(desc, desc->fd_4, -12, 1) < 0) {
        ErrorPrintf("%s(%d) : ERROR File seek failed.\n", kParsingFile, 0x58D);
        return 0;
    }

    int32_t ok;
    if (IsTag(magic, "RIFF") && IsTag(magic + 8, "WAVE")) {
        // NOTE: the original passed the RIFF size word without byte-swapping it, which made
        // the chunk walk effectively unbounded; the decoded size (minus "WAVE") is used here.
        ok = ParseWaveFile(desc, Le32(magic + 4) - 4);
    } else if (IsTag(magic, " KPV")) {
        ok = ParseVpkHeader(desc);
    } else if (IsTag(magic, "XVAG")) {
        ok = ParseXvagFile(desc, ownerHandle);
    } else if (IsTag(magic, "VAGp") || IsTag(magic, "pGAV")) {
        ok = ParseVagHeader(desc);
    } else {
        ErrorPrintf("%s(%d) : ERROR Unsupported file type = %02X,%02X,%02X,%02X\n", kParsingFile, 0x5A5,
                    int8_t(magic[0]), int8_t(magic[1]), int8_t(magic[2]), int8_t(magic[3]));
        ok = 0;
    }
    if (ok && desc->totalSamples_68 == 0)
        desc->totalSamples_68 = desc->dataSize_54 / desc->frameSize_60 * desc->samplesPerFrame_64;
    if (desc->bytesPerSample_15 == 0) desc->bytesPerSample_15 = 1;
    if (desc->numChannels_17 == 0) desc->numChannels_17 = 1;
    if (desc->field_16 == 0) desc->field_16 = 1;
    return ok;
}

// @func 0x006FB240 LoadMidiFile
int32_t LoadMidiFile(StreamDesc* desc) {
    // Same path with the extension replaced by "mid" (a path without a dot keeps its first
    // character and gets "mid" after it, as in the original).
    char name[0x100] = {'X'};
    int lastDot = 0;
    int i = 0;
    for (; i < 0xFF; ++i) {
        name[i] = desc->path_190[i];
        if (name[i] == 0) break;
        if (name[i] == '.') lastDot = i;
    }
    std::snprintf(name + lastDot + 1, sizeof(name) - lastDot - 1, "%s", "mid");

    int32_t fd = -1;
    if (reinterpret_cast<OpenFn>(desc->fileOps_8->open_0)(name, &fd, 0, -7, desc->userContext_C) < 0) {
        ErrorPrintf("%s(%d) : ERROR opening MIDI file: %s\n", kParsingFile, 0x53A, name);
        return -0x67;
    }
    ++g_streamFileOpens;
    const int64_t size = SeekFile(desc, fd, 0, 2);
    if (size < 0) {
        ErrorPrintf("%s(%d) : ERROR MIDI file seek error: %s\n", kParsingFile, 0x546, name);
        CloseFile(desc, fd);
        return -0x6A;
    }
    if (size > static_cast<int64_t>(r13::g_midiBufferStride)) {
        ErrorPrintf("%s(%d) : ERROR MIDI file size exceeds max size of %d bytes.\n", kParsingFile, 0x54E, r13::g_midiBufferStride);
        CloseFile(desc, fd);
        return -0x74;
    }
    SeekFile(desc, fd, 0, 0);
    uint32_t got = 0;
    const int32_t rc = reinterpret_cast<ReadFn>(desc->fileOps_8->read_C)(fd, desc->midiBuffer_78, static_cast<uint64_t>(size), &got, 0, -8, desc->userContext_C);
    CloseFile(desc, fd);
    if (rc < 0 || got != static_cast<uint64_t>(size)) {
        ErrorPrintf("%s(%d) : ERROR reading MIDI file: %s\n", kParsingFile, 0x563, name);
        return -0x6A;
    }
    return 0;
}

// @func 0x007008E8 OpenStreamFile
int32_t OpenStreamFile(StreamDesc* desc, int64_t startOffset, uint32_t ownerHandle) {
    desc->fd_4 = -1;
    desc->field_7C = 0;
    if (reinterpret_cast<OpenFn>(desc->fileOps_8->open_0)(desc->path_190, &desc->fd_4, 0, -3, desc->userContext_C) != 0) {
        ErrorPrintf("%s(%d) : File open error for \"%s\"\n", kThreadingFile, 0x137, desc->path_190);
        return -0x67;
    }
    ++g_streamFileOpens;

    int32_t err = 0;
    if (startOffset != 0 && SeekFile(desc, desc->fd_4, startOffset, 0) != startOffset) {
        ErrorPrintf("%s(%d) : File seek error.\n", kThreadingFile, 0x144);
        err = -0x6A;
    } else if (!(desc->flags_11 & 2) && ParseStreamHeader(desc, ownerHandle) == 0) {
        // NOTE: the header parser returns 0 when it could not parse the file.
        ErrorPrintf("%s(%d) : ERROR File not parsed, ' \"%s\"\n", kThreadingFile, 0x150, desc->path_190);
        err = -0x68;
    } else if (!small2::IsSupportedFormat(desc->dataType_14)) {
        ErrorPrintf("%s(%d) : ERROR Unsupported file type for %s\n", kThreadingFile, 0x158, desc->path_190);
        err = -0x69;
    } else if (desc->dataSize_54 % desc->frameSize_60 != 0) {
        ErrorPrintf("%s(%d) : ERROR File data size is not a multiple of the complete frame size. dataSize = %u, frameSize = %u\n",
                    kThreadingFile, 0x160, desc->dataSize_54, desc->frameSize_60);
        err = -0x68;
    } else {
        const uint32_t interleaveTotal = desc->interleave_5C * desc->frameSize_60;
        if (interleaveTotal > r8::g_maxInterleaveSize) {
            ErrorPrintf("%s(%d) : ERROR Interleave size %d too big in %s\n", kThreadingFile, 0x120, desc->interleave_5C, desc->path_190);
            err = -0x6D;
        } else if (desc->field_16 * desc->bytesPerSample_15 > 1 && (g_streamInitFlags & kInitNoMultiStreams)) {
            ErrorPrintf("%s(%d) : ERROR File has multiple bitstreams but SND_SS_INIT_NO_MULTISTREAMS flag set.\n", kThreadingFile, 0x171);
            err = -0x69;
        }
    }
    if (err == 0) {
        // Tell the file layer roughly how fast the data will be consumed.
        if (desc->fileOps_8->reserved_4) {
            const float bits = float(desc->sampleRate_58) * 16.0f * float(desc->numChannels_17);
            uint32_t rate = 0;
            switch (desc->dataType_14) {
            case 1: rate = static_cast<uint32_t>(bits); break;          // 16-bit PCM
            case 2: case 3: case 4: rate = static_cast<uint32_t>(bits / 3.5f); break;  // ADPCM
            default: break;
            }
            reinterpret_cast<RateHintFn>(desc->fileOps_8->reserved_4)(desc->fd_4, rate, 0);
        }
        if (desc->flags_10 & 1) {
            desc->midiBuffer_78 = AllocateMidiBuffer();
            if (!desc->midiBuffer_78) {
                ErrorPrintf("%s(%d) : ERROR Unable to allocate midi file buffer.\n", kThreadingFile, 0x1A0);
                err = -0x72;
            } else if ((err = LoadMidiFile(desc)) != 0) {
                r13::MidiBufferUser holder{};
                holder.buffer_78 = desc->midiBuffer_78;
                r13::FreeMidiBuffer(&holder);
                desc->midiBuffer_78 = nullptr;
            } else {
                desc->flags_11 |= 1;
            }
        }
    }
    if (err != 0) {
        CloseDescFile(desc);
        return err;
    }
    CloseDescFile(desc);
    desc->valid_12 = 1;
    return 0;
}

}  // namespace snd::r26

namespace snd::r26 {

// @func 0x006D9874 BlockSoundVoiceCallback
// Voice event callback of block sounds (handler type 5). When one of the instance's voices
// ends (events 1, 2 and 4) and the instance has no voices left, is not running a grain and
// is not a root still waiting for its children, its LFOs stop and the instance is released.
// Events 3 and 5 need no action.
void BlockSoundVoiceCallback(void* /*user*/, hand::SoundInstance* instance, int32_t event) {
    const uint32_t type = (instance->handle_0 >> 24) & 0x1F;
    if (type != 5) {
        ErrorPrintf("%s(%d) : Invalid type id %d.\n", "src/common/blocksnd.cpp", 0x5C3, type);
        return;
    }
    switch (event) {
    case 3:
    case 5:
        return;
    case 1:
    case 2:
    case 4:
        break;
    default:
        ErrorPrintf("%s(%d) : Invalid voice callback type %d.\n", "src/common/blocksnd.cpp", 0x5CE, event);
        return;
    }
    if (reinterpret_cast<const small2::VoiceBitmap*>(instance->voiceBits_14)->Any()) return;
    if (instance->grain_236 != -1) return;
    if (!instance->parent_228 && instance->firstChild_22C) return;
    lfo::StopInstanceLfos(instance);
    if (instance->handle_0 & 0x80000000u) ReleaseInstance(instance, 0);
}

}  // namespace snd::r26

namespace snd::r26 {

namespace {
int32_t WrapAngle360(int32_t degrees) {
    while (degrees < 0) degrees += 360;
    return degrees % 360;
}
// Register values (-127..127) map onto a full turn.
int32_t RegisterToDegrees(int8_t value) { return value * 360 / 127; }
}  // namespace

// @func 0x006DB7B4 ResolvePanAngle
// Pan angle (0..359 degrees) a tone or grain asks for. Non-negative values are angles;
// -1..-4 read the instance's local registers and -6..-69 the global registers (scaled from
// -127..127 to a turn); other negative values pick a random angle. The reserved values
// -20000..-20007, and tones flagged 0x400, return pan mode codes 0x80000001..8 instead.
uint32_t ResolvePanAngle(const hand::SoundInstance* instance, const PanSource* source) {
    if (source->flags_E & 0x400) return kPanModeBase | 5;
    const int32_t pan = source->pan_4;
    if (pan <= -20000 && pan >= -20007) return kPanModeBase | uint32_t(-20000 - pan + 1);
    if (pan >= 0) return uint32_t(pan % 360);
    const uint32_t reg = uint32_t(-pan);
    if (reg < 5) return uint32_t(WrapAngle360(RegisterToDegrees(instance->registers_164[reg - 1])));
    if (reg > 5 && reg < 0x46) return uint32_t(WrapAngle360(RegisterToDegrees(r8::g_globalRegisters[reg])));
    return uint32_t(WrapAngle360(small2::R250Next() % 360));
}

}  // namespace snd::r26

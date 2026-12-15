#include "middleware/audio/SndRound26.h"

#include <cstdio>
#include <cstring>

#include "middleware/audio/SndBank.h"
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
    const uint32_t events = stream->events_1F3C;
    const uint32_t period = stream->syncPeriod_1ECC;
    // Position within the period of the unit that was just crossed (0 = on the boundary).
    uint32_t phase = 1;
    switch (stream->syncUnit_1EC8) {
    case 1:
        if (events & 1) phase = (stream->tick_1F2C * 24 / stream->ticksPerQuarter_1F24 + 1) % period;
        break;
    case 2:
        if (events & 2) phase = (stream->beat_1F30 + 1) % period;
        break;
    case 3:
        if (events & 4) phase = stream->measure_1F34 % period;
        break;
    case 4:
        if (events & 0x100) phase = stream->field_1F38 % period;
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

hand::HandlerType g_streamHandlerType = {};
void* g_streamMemory = nullptr;
uint32_t g_streamMemoryFrees = 0;
int32_t g_streamPendingFlag = 0;

// @func 0x006F7484 StreamShutdown
int32_t StreamShutdown() {
    if (ms::g_streamChannelCount == 0) return -1;
    synth::MySynthLock();
    g_streamPendingFlag = 0;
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

// TODO(0x006F852C AddSubStreams)
int32_t AddSubStreams(void*, r13::Stream*, uint8_t, uint8_t, int32_t) { return -1; }

// TODO(0x006FCFB0 ParseStreamHeader)
int32_t ParseStreamHeader(StreamDesc*, uint32_t) { return 0; }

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

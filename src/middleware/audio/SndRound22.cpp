#include "middleware/audio/SndRound22.h"

#include <cmath>
#include <cstddef>
#include <cstring>
#include <initializer_list>

#include "middleware/audio/SndLog.h"
#include "middleware/audio/SndMisc.h"
#include "middleware/audio/SndRound13.h"
#include "middleware/audio/SndRound26.h"
#include "middleware/audio/SndSmall2.h"
#include "middleware/audio/SndSmall3.h"
#include "middleware/audio/SndStreamInst.h"
#include "middleware/audio/SndSynth.h"

namespace snd::r22 {

using synth::MySynthLock;
using synth::MySynthUnlock;

mod::ModuleHost* g_hostTable[kHostTableSize] = {};

// @func 0x006F4634 ConnectHostsByIndex
int32_t ConnectHostsByIndex(int32_t from, int32_t to) {
    return r16::ConnectPort(g_hostTable[from], 2, reinterpret_cast<uintptr_t>(g_hostTable[to]));
}

// Highest times (usec) one pass of each stream thread has taken, and the number of passes
// in which a stream handler update reported an error.
// NOTE: synth state (0x00F8E958) +0x64 / +0x68 / +0x70.
uint32_t g_maxStreamRequestPassUsec = 0;
uint32_t g_maxHandlerPassUsec = 0;
int32_t g_handlerPassErrors = 0;

namespace {
r13::StreamHandler* OwnerHandler(r13::Stream* stream) {
    auto* first = reinterpret_cast<hand::SoundInstance*>(stream->handlers_6A8);
    return reinterpret_cast<r13::StreamHandler*>(small2::FindLastBeforeTerminator(first));
}
uint32_t HandleOf(const r13::StreamHandler* h) { return reinterpret_cast<const hand::SoundInstance*>(h)->handle_0; }
}  // namespace

// Parse thread step: takes the next queued stream file, opens and parses it outside the
// synth lock, and hands the parsed description back to the stream that queued it. A
// queued file must match the format of the one playing (a stream still waiting for its
// first parse, state 10, may grow extra sub-streams). The client is told the outcome
// through the synth event callback; on failure the stream is stopped.
// @func 0x007030B0 ServiceStreamRequest
int32_t ServiceStreamRequest() {
    if (r26::g_parseQueue.IsEmpty()) return 0;
    r13::StreamDesc*& slot = r26::g_parseQueueSlots[r26::g_parseQueue.WriteSlot()];
    bool failed = true;
    int32_t rc = 0;
    if (r13::StreamDesc* request = slot) {
        uint32_t owner = 0;
        if (request->stream_2B8) owner = HandleOf(OwnerHandler(request->stream_2B8));
        // Work on a private copy (header and path) while the lock is released.
        r13::StreamDesc parsed;
        std::memcpy(&parsed, request, offsetof(r13::StreamDesc, tokenPath_298));
        const int64_t startOffset = request->startOffset_2A8;
        MySynthUnlock();
        rc = r26::OpenStreamFile(&parsed, startOffset, owner);
        MySynthLock();
        failed = rc != 0;
        request = slot;  // the request may have been withdrawn meanwhile
        if (!failed && request && request->stream_2B8) {
            r13::Stream* stream = request->stream_2B8;
            r13::StreamHandler* handler = OwnerHandler(stream);
            if (hand::GetSoundInstance(HandleOf(handler))) {
                std::memcpy(request, &parsed, offsetof(r13::StreamDesc, pathBuffer_198));
                request->path_190 = request->pathBuffer_198;
                const int previous = handler->subStreams_586 * handler->bitStreams_587;
                auto* cache = reinterpret_cast<small3::FormatCache*>(handler);
                if (!cache->MatchOrAdopt(*reinterpret_cast<const small3::FormatDescriptor*>(request))) {
                    ErrorPrintf("%s(%d) : ERROR Queued file of different type or channels or rate.\n",
                                "src/common/snd_stream_threading.cpp", 0x741);
                    failed = true;
                } else {
                    const int count = request->bytesPerSample_15 * request->field_16;
                    if (count != previous && stream->state_1E68 != 10) {
                        ErrorPrintf("%s(%d) : ERROR Parsing Thread parsed file %s with different # substreams and bitstreams than current.\n",
                                    "src/common/snd_stream_threading.cpp", 0x74F, request->path_190);
                        failed = true;
                    } else if (count != previous && count > 1 &&
                               r26::AddSubStreams(stream, stream, request->bytesPerSample_15, request->field_16, 1) != 0) {
                        failed = true;
                    } else {
                        streaminst::ReapplyStreamParams(reinterpret_cast<streaminst::StreamInstance*>(handler));
                        if (stream->state_1E68 == 10) stream->state_1E68 = 11;
                    }
                }
            }
        }
        if (request) {
            r13::StreamHandler* first = request->stream_2B8->handlers_6A8;
            request->result_2BC = 0;
            misc::DispatchSynthEvent(static_cast<int32_t>(HandleOf(first)), 0, request->userContext_C, rc);
            if (failed) {
                auto* tail = small2::FindTerminatorOrTail(reinterpret_cast<hand::SoundInstance*>(first));
                r26::StopSoundHandle(tail->handle_0, 1);
            }
        }
    }
    slot = nullptr;
    r26::g_parseQueue.AdvanceWrite();
    return 0;
}
// TODO(0x00701E28 UpdateStreamHandler)
int32_t UpdateStreamHandler(r13::StreamHandler*) { return 0; }

// Thread A: services queued stream requests under the synth lock until the queue is
// drained, then sleeps up to 50 ms (or until signalled).
// @func 0x00703460 StreamThreadAProc
void StreamThreadAProc(WorkerThread* self) {
    MySynthLock();
    while (self->failed == 0) {
        const uint32_t start = GetTimeUsec32();
        const int32_t more = ServiceStreamRequest();
        const uint32_t elapsed = GetTimeUsec32() - start;
        if (elapsed > g_maxStreamRequestPassUsec) g_maxStreamRequestPassUsec = elapsed;
        if (more == 0) {
            MySynthUnlock();
            self->Wait(50000);
            MySynthLock();
        }
    }
    MySynthUnlock();
    self->MarkExited();
}

// Thread B: every 5 ms, updates each root stream handler that is busy. The synth lock is
// briefly released after each update so other threads can get in.
// @func 0x00703540 StreamThreadBProc
void StreamThreadBProc(WorkerThread* self) {
    while (self->failed == 0) {
        MySynthLock();
        const uint32_t start = GetTimeUsec32();
        int32_t result = 0;
        for (uint32_t i = 0; i < r13::g_streamHandlerCount; ++i) {
            r13::StreamHandler* handler = &r13::g_streamHandlers[i];
            if (!handler->topOfTree_245) continue;
            if (handler->busy_240 == 0) continue;
            if (int32_t r = UpdateStreamHandler(handler)) result = r;
            MySynthUnlock();
            MySynthLock();
        }
        if (result < 0) ++g_handlerPassErrors;
        const uint32_t elapsed = GetTimeUsec32() - start;
        if (elapsed > g_maxHandlerPassUsec) g_maxHandlerPassUsec = elapsed;
        MySynthUnlock();
        self->Wait(5000);
    }
    self->MarkExited();
}

// @func 0x00701124 StartStreamThreads
int32_t StartStreamThreads(const StreamThreadConfig* config) {
    const uint32_t stackSize = config->stackSize_20 ? config->stackSize_20 : 0x4000;
    const int32_t err = r8::g_streamThreadA.Start(config->priority_4, stackSize, StreamThreadAProc);
    if (err != 0) return err;
    return r8::g_streamThreadB.Start(config->priority_4, stackSize, StreamThreadBProc);
}

// @func 0x00705F24 TanF
float TanF(float x) { return std::tan(x); }

// @func 0x007064C4 CosF
float CosF(float x) { return std::cos(x); }

}  // namespace snd::r22

namespace snd::r13 {

namespace {
// Returns a descriptor's MIDI buffer to the pool (FreeMidiBuffer inlined in the original).
int32_t ReleaseDescMidiBuffer(StreamDesc* desc) {
    if (!desc || !desc->midiBuffer_78) return 0;
    MidiBufferUser holder{};
    holder.buffer_78 = desc->midiBuffer_78;
    const int32_t rc = FreeMidiBuffer(&holder);
    desc->midiBuffer_78 = nullptr;
    desc->flags_11 &= ~1u;
    return rc;
}
}  // namespace

// @func 0x007017A8 Stream::Release
int32_t Stream::Release() {
    int32_t result = 0;
    for (StreamDesc* desc : {desc_1E54, desc_1E5C, desc_1E58, desc_1E60}) {
        if (const int32_t rc = ReleaseDescMidiBuffer(desc)) result = rc;
    }
    small2::ClearContextIf(this);
    if (syncedHandle_1EC0 != 0) r26::StopSoundHandle(syncedHandle_1EC0, 1);
    if (queuedHandle_1E9C != 0) r26::StopSoundHandle(queuedHandle_1E9C, 1);

    // Drain the queued sub-streams (at most all eight slots).
    int32_t drainError = 0;
    ms::RingIndex& ring = subStreamSet_6B8.ring_0;
    for (int remaining = 8; !ring.IsEmpty() && remaining > 0; --remaining) {
        if (const int32_t rc = ReleaseDescMidiBuffer(&subStreamSet_6B8.subStreams_10[ring.WriteSlot()].desc))
            drainError = rc;
        ring.AdvanceWrite();
    }
    if (drainError != 0) result = drainError;
    Reset();
    return result;
}

}  // namespace snd::r13

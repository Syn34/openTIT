#include "middleware/audio/SndRound22.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <initializer_list>

#include "middleware/audio/MsRing.h"
#include "middleware/audio/SndFile.h"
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
// MultiStream stream-thread state machine (BumpServiceStreamStateMachine). A root stream's
// state (Stream::state_1E68):
//   10 idle, no file;            11 open the next queued file;   12 open in progress;
//   13 waiting for channel buffers; 14 streaming (issue reads);    15 file done, drain and close;
//   16 failed (sound stopped);   17 stop requested while opening; 18 stopping, drain reads;
//   19 released.
namespace {
enum StreamState : int32_t {
    kIdle = 10, kOpenNext = 11, kOpening = 12, kWaitBuffers = 13, kStreaming = 14,
    kFileDone = 15, kFailed = 16, kStopWhileOpening = 17, kStopping = 18, kReleased = 19,
};

// Statistics. NOTE: synth state (0x00F8E958) +0x14 / +0x1C / +0x24.
int32_t g_asyncFilesOpened = 0;
int32_t g_bitstreamsOpened = 0;
int32_t g_asyncReadsIssued = 0;

constexpr const char* kThreadingFile = "src/common/snd_stream_threading.cpp";

// The file interface calls of a descriptor (original argument order).
int32_t FileAsyncOpen(const r13::StreamDesc* d, intptr_t* request, int32_t aheadMs, int32_t priority, int32_t channel) {
    return d->fileOps_8->asyncOpen_14(d->path_190, request, aheadMs, priority, d->userContext_C,
                                                            channel);
}
int32_t FileAsyncIsOpenComplete(const r13::StreamDesc* d, intptr_t request, int32_t channel) {
    return d->fileOps_8->asyncIsOpenComplete_18(request, d->userContext_C, channel);
}
int32_t FileAsyncOpenBitstream(const r13::StreamDesc* d, intptr_t request, int32_t channel) {
    return d->fileOps_8->asyncOpenBitstream_1C(request, d->userContext_C, channel);
}
int32_t FileAsyncRead(const r13::StreamDesc* d, intptr_t request, void* buffer, uint32_t size, int64_t offset,
                      int32_t aheadMs, int32_t priority, int32_t channel, int32_t slot) {
    return d->fileOps_8->asyncRead_20(request, buffer, size, offset, aheadMs, priority,
                                                            d->userContext_C, channel, slot);
}

// The channel's buffer ring (Stream+8) as claim ring and as cursor pair.
small3::ClaimRing& Claims(r13::Stream* c) { return *reinterpret_cast<small3::ClaimRing*>(&c->channelTable_8); }
ms::LapCursors& Cursors(r13::Stream* c) { return *reinterpret_cast<ms::LapCursors*>(&c->channelTable_8); }

// How far (ms) the data requested so far runs ahead of the data queued for playback; the
// file layer uses it as the read deadline.
int32_t MillisecondsAhead(const r13::Stream& s, const r13::StreamDesc& d) {
    const double samples = static_cast<double>(s.samplesQueued_1E10 - s.bufferPosition_1E18);
    return static_cast<int32_t>(samples / d.sampleRate_58 * 1000.0);
}

// Interleave units of the file not yet requested (never negative).
uint32_t RemainingUnits(const r13::Stream& s, const r13::StreamDesc& d) {
    const uint32_t subStreams = d.bytesPerSample_15 * d.field_16;
    const int32_t total = static_cast<int32_t>(d.dataSize_54 / (d.frameSize_60 * subStreams));
    const int32_t left = total - static_cast<int32_t>(s.field_1E74 * d.interleave_5C);
    return left < 0 ? 0u : static_cast<uint32_t>(left);
}

// Opens the per-channel bitstreams of a freshly opened file; the first refusal stops the
// loop. Returns the refusal when it is an error, else 0.
int32_t OpenChannelBitstreams(r13::Stream& master) {
    const r13::StreamDesc* d = master.desc_1E54;
    for (uint32_t ch = 0; ch < master.numChannels_1E79; ++ch) {
        r13::Stream* c = master.channels_1DC8[ch];
        const int32_t rc = FileAsyncOpenBitstream(d, master.request_1E08, c->id_4);
        if (rc != 0) {
            c->readPending_6B4 = 0;
            return rc < 0 ? rc : 0;
        }
        ++g_bitstreamsOpened;
        c->readPending_6B4 = 1;
    }
    return 0;
}

// Every channel owns its buffer pair (a stream waiting to take a pair over cannot read yet).
bool ChannelsOwnBuffers(const r13::Stream& s) {
    for (uint32_t ch = 0; ch < s.numChannels_1E79; ++ch) {
        const r13::Stream* c = s.channels_1DC8[ch];
        const auto* pair = static_cast<const r26::StreamChannelPair*>(c->channelPair_6AC);
        if (!pair || pair->primary_0 != c) return false;
    }
    return true;
}

// Rewinds the read position to the start of the file for another pass.
void RestartFile(r13::Stream& s, r13::StreamDesc& d) {
    ++d.loopsPlayed_2D0;
    s.field_1E74 = 0;
    s.flag_1E78 = 0;
    for (uint32_t ch = 0; ch < s.numChannels_1E79; ++ch) s.channels_1DC8[ch]->filePosition_1E80 = d.field_6C;
}

// Fills in the slot bookkeeping of a read that was just started: the bytes it will
// deliver (cut at the end of the file), the samples it holds, decoder samples to skip
// (MP3 codec delay at the start of the file) and the file record it belongs to.
void DescribeRead(r13::Stream& s, r13::Stream& c, r13::StreamDesc& d, int32_t slot, uint32_t size) {
    uint32_t frames = size / d.frameSize_60;
    frames = std::min(frames, RemainingUnits(s, d));
    const uint32_t samplesPerFrame = d.samplesPerFrame_64;
    uint32_t samples = frames * samplesPerFrame;
    if (c.filePosition_1E80 + samples > d.totalSamples_68) {
        samples = d.totalSamples_68 - c.filePosition_1E80;
        if (d.dataType_14 != 6) frames = (samples + samplesPerFrame - 1) / samplesPerFrame;
    }
    if (frames == 0)
        ErrorPrintf("%s(%d) : WARNING truncated buffer size to ZERO. total = %u, written = %u\n", kThreadingFile, 0x269,
                    d.totalSamples_68, c.filePosition_1E80);
    ms::StreamManager& m = c.manager_8;
    m.SetEntryField04(slot, static_cast<int32_t>(frames * d.frameSize_60));
    uint32_t skip = 0;
    if ((d.dataType_14 == 5 || d.dataType_14 == 6) && c.filePosition_1E80 == 0) skip = d.mpin_18[8];
    const uint32_t played = samples - skip;
    m.SetSlot44(slot, static_cast<int32_t>(skip));
    m.SetSlot48(slot, static_cast<int32_t>(played));
    c.samplesQueued_1E10 += played;
    m.SetSlot50(slot, static_cast<int32_t>(c.filePosition_1E80));
    c.filePosition_1E80 += played;
    m.SetSlot4C(slot, 0);
    m.SetSlot40(slot, &d);
}

// Starts up to eight channel reads, block by block across the channels. Returns 0 when the
// reads went out, 1 when a channel buffer is full or the file layer is busy, 2 at the end
// of the file and a negative error otherwise.
int32_t IssueReads(r13::Stream& s) {
    const r13::StreamDesc& first = *s.desc_1E54;
    const uint32_t blocksPerRow = first.bytesPerSample_15 * first.field_16;
    int32_t result = 0;
    for (int budget = 8; budget > 0; --budget) {
        const uint32_t ch = s.flag_1E78;
        r13::Stream* c = s.channels_1DC8[ch];
        if (ch == 0 && RemainingUnits(s, *s.desc_1E54) == 0) return 2;
        const uint32_t unit = (s.field_1E74 * blocksPerRow + ch) * first.interleave_5C;
        const uint32_t bufferBytes = static_cast<uint32_t>(c->manager_8.GetField69C());

        r13::StreamDesc& d = *s.desc_1E54;
        uint32_t count;  // interleave units per read
        if (d.bytesPerSample_15 * d.field_16 > 1) {
            count = d.interleave_5C;
        } else {
            // One sub-stream: split what is left into equal reads that fit the buffer.
            const uint32_t perBuffer = bufferBytes / d.frameSize_60;
            const uint32_t left = RemainingUnits(s, d);
            const uint32_t reads = perBuffer ? (left + perBuffer - 1) / perBuffer : 0;
            count = reads ? left / reads : 0;
        }
        const uint32_t step = count / first.interleave_5C;

        const int32_t slot = Claims(c).TryClaimWrite();
        if (slot < 0) return 1;
        int32_t rc = -1;
        if (count != 0) {
            const uint32_t size = count * d.frameSize_60;
            const int64_t offset = d.dataOffset_70 + static_cast<uint32_t>(unit * d.frameSize_60);
            const int32_t priority = c->flag_6B1 ? -6 : -5;  // a primed channel's reads are less urgent
            rc = FileAsyncRead(&d, s.request_1E08, c->manager_8.EntryData(slot), size, offset,
                               MillisecondsAhead(s, d), priority, c->id_4, slot);
            if (rc < 0) ErrorPrintf("%s(%d) : ERROR AsyncRead failed on %s\n", kThreadingFile, 0x31B, d.path_190);
            if (rc == 0) {
                ++s.outstanding_1E64;
                ++g_asyncReadsIssued;
                DescribeRead(s, *c, d, slot, size);
            }
        }
        if (rc == 0) {
            Cursors(c).AdvanceWrite();
        } else {
            c->channelTable_8.flags.ClearFlagA(slot);  // give the claimed slot back
        }
        result = rc;
        if (rc < 0 || rc == 1) return rc;
        if (++s.flag_1E78 >= blocksPerRow) {
            s.flag_1E78 = 0;
            s.field_1E74 += step;
        }
    }
    return result;
}

// Releases the stream's channels and the handlers that were created for them, then the
// root handler itself.
int32_t ReleaseStreamTree(r13::StreamHandler* root, r13::Stream& s) {
    int32_t result = 0;
    r13::Stream* channels[16];
    const uint32_t count = s.numChannels_1E79;
    for (uint32_t ch = 0; ch < count; ++ch) {
        channels[ch] = s.channels_1DC8[ch];
        s.channels_1DC8[ch] = nullptr;
    }
    for (uint32_t ch = 0; ch < count; ++ch) {
        r13::Stream* c = channels[ch];
        r13::StreamHandler* h = c ? c->handlers_6A8 : nullptr;
        if (!h) continue;
        if (c->field_1E94 != -1)
            ErrorPrintf("%s(%d) : sndi_FreeStreamHandler: voice still allocated! %d\n", kThreadingFile, 0x575,
                        c->field_1E94);
        if (const int32_t rc = c->Release()) result = rc;
        r26::ReleaseStreamSlot(c);
        h->ownerStream_23C = nullptr;
        // Parent handlers up to (not including) the root belong to this channel.
        for (r13::StreamHandler* p = h->parent_238; p && p != root;) {
            r13::StreamHandler* next = p->parent_238;
            r26::ReleaseHandler(p);
            p = next;
        }
        r26::ReleaseHandler(h);
    }
    s.numChannels_1E79 = 0;
    return result;
}

// After an update: a channel whose buffers are all filled (or whose stream has nothing more
// to read) is primed; flag_6B2 remembers that it was primed once.
void MarkPrimedChannels(r13::Stream& s) {
    const bool noMoreData =
        s.subStreamSet_6B8.ring_0.IsEmpty() && s.state_1E68 == kOpenNext && s.outstanding_1E64 == 0;
    for (uint32_t ch = 0; ch < s.numChannels_1E79; ++ch) {
        r13::Stream* c = s.channels_1DC8[ch];
        if (c->flag_6B1) continue;
        bool primed = noMoreData;
        if (!primed) {
            const ms::LapCursors& cur = Cursors(c);
            const uint32_t filled = cur.LapsAhead();
            primed = filled != 0 && cur.count == filled - Claims(c).CountWriteClaimedPending();
        }
        c->flag_6B1 = primed;
        c->flag_6B2 |= primed;
    }
}

// The open finished (rc 1): tell the client and wait for the channel buffers if needed.
void OnFileOpened(r13::StreamHandler* handler, r13::Stream& s) {
    misc::DispatchSynthEvent(static_cast<int32_t>(handler->instance_0.handle_0), 1, s.desc_1E54->userContext_C, 0);
    s.state_1E68 = ChannelsOwnBuffers(s) ? kStreaming : kWaitBuffers;
}

int32_t FailStream(r13::StreamHandler* handler, r13::Stream& s, int32_t error) {
    s.state_1E68 = kFailed;
    r26::StopSoundHandle(handler->instance_0.handle_0, 1);
    return error;
}

// State 11: opens the next queued file. Returns an error, or 0.
int32_t OpenNextQueuedFile(r13::StreamHandler* handler, r13::Stream& s) {
    if (s.subStreamSet_6B8.ring_0.IsEmpty()) return 0;
    r13::SubStream& sub = s.subStreamSet_6B8.subStreams_10[s.subStreamSet_6B8.ring_0.WriteSlot()];
    r13::StreamDesc& d = sub.desc;
    if (d.magic_0 != r13::kStreamDescMagic)
        ErrorPrintf("%s(%d) : sndsi_OpenAsyncNextQueuedFile failed! FileToken not allocated.\n", kThreadingFile, 0x410);
    if (!d.valid_12) return 0;  // still being parsed

    int32_t rc;
    if (s.request_1E08 != -1) {
        ErrorPrintf("%s(%d) : ERROR Previous async file was not closed!\n", kThreadingFile, 0x1E9);
        rc = -1;
    } else {
        // -3 for the first file of the stream, -2 for a follow-up file.
        const int32_t priority = s.opened_1E6C ? -2 : -3;
        const int32_t aheadMs = MillisecondsAhead(s, d);
        synth::MySynthUnlock();
        rc = FileAsyncOpen(&d, &s.request_1E08, aheadMs, priority, s.id_4);
        synth::MySynthLock();
        if (rc >= 0) {
            ++g_asyncFilesOpened;
            ++s.opened_1E6C;
            s.SetDefaultTargets(&d);
            if (rc == 1) {
                if (const int32_t err = OpenChannelBitstreams(*handler->stream_57C)) rc = err;
            }
        } else {
            ErrorPrintf("%s(%d) : ERROR Opening file for async reads.\n", kThreadingFile, 0x1FC);
        }
        if (rc == 0 || rc == 1) {
            // The file is now the stream's current one: take it off the queue.
            s.subStreamSet_6B8.ring_0.AdvanceWrite();
            s.field_1F54 = 0;
            d.loopsPlayed_2D0 = 0;
            d.field_2D4 = 0;
            for (uint32_t ch = 0; ch < s.numChannels_1E79; ++ch) s.channels_1DC8[ch]->filePosition_1E80 = d.field_6C;
        }
    }
    if (rc < 0) {
        ErrorPrintf("%s(%d) : ERROR file open error = %d\n", kThreadingFile, 0x5F7, rc);
        misc::DispatchSynthEvent(static_cast<int32_t>(handler->instance_0.handle_0), 1, s.desc_1E54->userContext_C, rc);
        return FailStream(handler, s, rc);
    }
    if (rc == 0) s.state_1E68 = kOpening;
    else if (rc == 1) OnFileOpened(handler, s);
    return 0;
}

// Polls an open in progress: 1 when it finished (bitstreams opened), 0 while pending,
// negative on failure.
int32_t PollOpen(r13::StreamHandler* handler, r13::Stream& s) {
    int32_t rc = FileAsyncIsOpenComplete(s.desc_1E54, s.request_1E08, s.id_4);
    if (rc == 1) {
        if (const int32_t err = OpenChannelBitstreams(*handler->stream_57C)) rc = err;
    }
    return rc;
}
}  // namespace

// Stream thread B's update of one root stream handler: moves the stream's file through
// open, read and close (see the states above), then marks the channels whose buffers are
// primed. Returns 0 or a negative error.
// @func 0x00701E28 UpdateStreamHandler
int32_t UpdateStreamHandler(r13::StreamHandler* handler) {
    r13::Stream* stream = handler->stream_57C;
    r13::Stream& s = *stream;
    int32_t result = 0;

    if (handler->flag_58A) {
        // Stop request: withdraw queued parses, then drain and close.
        handler->flag_58A = 0;
        if (stream) {
            for (r13::SubStream& sub : s.subStreamSet_6B8.subStreams_10) {
                if (sub.desc.result_2BC == 0) continue;
                r26::g_parseQueueSlots[sub.desc.result_2BC - 1] = nullptr;
                sub.desc.result_2BC = 0;
            }
        }
        s.state_1E68 = s.state_1E68 == kOpening ? kStopWhileOpening : kStopping;
    }

    switch (s.state_1E68) {
    case kIdle:
    case kFailed:
    case kReleased:
        break;
    case kOpenNext:
        result = OpenNextQueuedFile(handler, s);
        if (result < 0) return result;
        break;
    case kOpening: {
        const int32_t rc = PollOpen(handler, s);
        if (rc < 0) {
            ErrorPrintf("%s(%d) : ERROR bitstream open error = %d\n", kThreadingFile, 0x61C, rc);
            return FailStream(handler, s, rc);
        }
        if (rc == 1) OnFileOpened(handler, s);
        break;
    }
    case kWaitBuffers:
        if (ChannelsOwnBuffers(s)) s.state_1E68 = kStreaming;
        break;
    case kStreaming: {
        const int32_t collected = streaminst::CollectCompletedReads(&s);
        if (collected < 0) return FailStream(handler, s, collected);
        const int32_t rc = IssueReads(s);
        if (rc < 0) return FailStream(handler, s, rc);
        if (rc == 2) {
            // End of the file: play it again or move on to the next queued file.
            r13::StreamDesc& d = *s.desc_1E54;
            const int32_t limit = static_cast<int32_t>(d.field_2CC);
            bool again;
            if (limit == -2) again = s.subStreamSet_6B8.ring_0.IsEmpty();
            else if (limit == -1) again = true;
            else again = static_cast<int32_t>(d.loopsPlayed_2D0) < limit;
            if (again) RestartFile(s, d);
            else s.state_1E68 = kFileDone;
        }
        break;
    }
    case kFileDone: {
        const int32_t collected = streaminst::CollectCompletedReads(&s);
        if (collected < 0) return FailStream(handler, s, collected);
        if (s.outstanding_1E64 == 0) {
            streaminst::CloseAsyncFilePlayer(&s, s.desc_1E54);
            s.state_1E68 = kOpenNext;
        }
        break;
    }
    case kStopWhileOpening: {
        const int32_t rc = PollOpen(handler, s);
        if (rc < 0) {
            ErrorPrintf("%s(%d) : ERROR bitstream open error = %d\n", kThreadingFile, 0x67E, rc);
            return FailStream(handler, s, rc);
        }
        if (rc == 1) s.state_1E68 = kStopping;
        break;
    }
    case kStopping: {
        if (s.outstanding_1E64 != 0) {
            const int32_t collected = streaminst::CollectCompletedReads(&s);
            if (collected < 0) result = collected;
        }
        bool voicesPlaying = false;
        for (uint32_t ch = 0; ch < s.numChannels_1E79; ++ch) voicesPlaying |= s.channels_1DC8[ch]->field_1E94 != -1;
        if (s.outstanding_1E64 != 0 || voicesPlaying) {
            if (result < 0) return result;
            break;
        }
        streaminst::CloseAsyncFilePlayer(&s, s.desc_1E54);
        s.state_1E68 = kReleased;
        result = handler->stream_57C ? ReleaseStreamTree(handler, *handler->stream_57C) : 0;
        r26::ReleaseHandler(handler);
        if (result < 0) return result;
        break;
    }
    default:
        ErrorPrintf("%s(%d) : BumpServiceStreamStateMachine: invalid state = %d\n", kThreadingFile, 0x6A7,
                    s.state_1E68);
        return -0x6B;
    }

    MarkPrimedChannels(s);
    return result;
}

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

// The original also takes a quadrant offset (0 gives the sine instead); the port's sines use std::sin.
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

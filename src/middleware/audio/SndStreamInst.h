#pragma once
// Stream sound instances: a SoundInstance that drives a multichannel stream, pushing its
// per-channel volume / azimuth / elevation down to the stream's channel voices.
#include <cstddef>
#include <cstdint>
#include "SndHandles.h"
#include "SndRound16.h"
#include "SndRound13.h"

namespace snd::streaminst {

using r16::ChannelParamSource;

// The stream voices and file players are the r13 stream records: every channel of a stream
// is an r13::Stream (the master one also holds the channel table) and a file player is
// the stream's descriptor (operations = its file interface).
using StreamVoice = r13::Stream;
using AsyncFilePlayer = r13::StreamDesc;

struct StreamInstance : hand::SoundInstance {
    // The handler's fields up to its mix flags.
    uint8_t pad_238[offsetof(r13::StreamHandler, params_248) + offsetof(r13::StreamParams, mixFlags_10) -
                    sizeof(hand::SoundInstance)];
    ChannelParamSource channelParams_258;  // flags: 0x4 volume, 0x8 azimuth, 0x10 elevation
    hand::SoundParams params_31C;
    uint32_t field_3F8;
    float channelVolume_3FC[16];      // current per-channel volume (fades toward volume_4 of 0x258)
    uint32_t panAndSend_43C[2][16];   // the other two channel values of the mix
    float channelVolumeStep_4BC[16];  // per-tick fade step (sign gives the direction)
    // The record is a stream handler (r13::StreamHandler); the handler's own fields are read
    // through that view, so both views agree on them.
    // NOTE: the original's stream pointer (+0x57C), state (+0x584), stop request (+0x58A)
    // and started byte (+0x245).
    r13::StreamHandler& Handler() { return *reinterpret_cast<r13::StreamHandler*>(this); }
    const r13::StreamHandler& Handler() const { return *reinterpret_cast<const r13::StreamHandler*>(this); }
    StreamVoice* Stream() const;
    uint8_t State() const;    // 1: starting, 2: playing
    uint8_t Started() const;

    // Asks the stream thread to stop the stream (UpdateStreamHandler sees the request).
    // @func 0x00701084 StreamInstance::MarkPending
    void MarkPending();
};

// Applies `params` to up to `maxChannels` stream channels and queues the matching tree
// updates; the number of channels updated (0 without a stream).
uint32_t ApplyChannelParamsToStream(StreamInstance* inst, const ChannelParamSource* params,
                                    uint32_t maxChannels);
// Re-applies the instance's stored sound and channel params (all channels).
void ReapplyStreamParams(StreamInstance* inst);
// Per-tick channel volume fades of a playing stream: steps each channel toward its target,
// writes the result (scaled by the parent volume) to the channel voice and queues a volume
// update when anything moved. Always 0.
int32_t UpdateChannelVolumeFades(StreamInstance* inst);

// Handler hook: asks a stream instance to update (stops a running linked stream first).
// Returns 0 when the stream is neither starting nor forced.
int32_t RequestStreamUpdate(hand::SoundInstance* inst, bool force);
// sndi_CloseAsyncFilePlayer: cancels the queued channel reads of the voice's stream, closes
// the player's request stream and resets the voice's stream state.
void CloseAsyncFilePlayer(StreamVoice* voice, AsyncFilePlayer* player);

// Collects the finished channel reads of the stream whose master voice is `master`: each
// completed ring slot is fixed up (16-bit PCM byte-swapped when needed, MP3 blocks trimmed to
// their whole frames) and released to the reader. Returns 0, or the first error.
int32_t CollectCompletedReads(StreamVoice* master);

extern int32_t g_asyncPlayersClosed;   // NOTE: synth state (0x00F8E958) +0x18
extern int32_t g_lostChannelReads;     // NOTE: synth state (0x00F8E958) +0x20
extern int32_t g_completedChannelReads;  // NOTE: synth state (0x00F8E958) +0x28
extern uint8_t g_swapPcm16;              // NOTE: 0x011D8B08, stream PCM needs byte-swapping

}  // namespace snd::streaminst

#pragma once
// Stream sound instances: a SoundInstance that drives a multichannel stream, pushing its
// per-channel volume / azimuth / elevation down to the stream's channel voices.
#include <cstdint>
#include "SndHandles.h"
#include "SndRound16.h"

namespace snd::streaminst {

using r16::ChannelParamSource;
using r16::ChannelParamTarget;

struct StreamVoice;

// Asynchronous file player feeding a stream (operations table at +8).
struct AsyncFilePlayer {
    struct Ops {
        uint8_t pad_0[0x24];
        // Polls the read of one channel into ring slot `slot`: bytes read (> 0), 0 while
        // pending, < 0 on failure.
        int32_t (*isReadComplete_24)(int32_t request, uint32_t player, int32_t channel, int32_t slot);
        // Cancels the read queued for one channel; 0 when nothing was pending.
        int32_t (*cancelRead_28)(int32_t request, uint32_t player, int32_t channel);
        // Closes the player's request stream.
        void (*close_2C)(int32_t request, uint32_t player, int32_t voiceId);
    };
    uint32_t pad_0[2];
    const Ops* ops_8;
    uint32_t id_C;
    uint8_t pad_10[0x13 - 0x10];
    uint8_t bytesPerSample_13;
    uint8_t format_14;  // 1: 16-bit PCM, 6: interleaved MP3
    uint8_t pad_15[0x190 - 0x15];
    char name_190[1];   // NOTE: file name, length unknown
    uint8_t pad_191[0x2DC - 0x191];
    uint8_t state_2DC;  // 0x1F: running, 0x20: stop event sent
};

// Stream bookkeeping of a voice (at +0x6B8). The master voice of a stream keeps the table of
// its channel voices here. (Formerly modelled separately as VoiceBlock / Stream::Channels.)
struct StreamState {
    uint8_t pad_0[0x1710];
    StreamVoice* channels_1710[16];
    int32_t request_1750;  // file-player request stream, -1 when closed
    uint8_t pad_1754[0x179C - 0x1754];
    AsyncFilePlayer* player_179C;       // player in use
    AsyncFilePlayer* firstPlayer_17A0;  // first player attached since the last reset
    AsyncFilePlayer* basePlayer_17A4;   // first player ever attached
    uint32_t pad_17A8;
    int32_t outstanding_17AC;  // reads still queued
    int32_t state_17B0;        // 10: closed, 11: reopened
    int32_t opened_17B4;       // number of times a player was attached
    uint32_t pad_17B8;
    int32_t field_17BC;
    uint8_t flag_17C0;
    uint8_t count_17C1;        // channel voices in channels_1710

    void AdvanceState10To11();  // closed (10) -> reopened (11)
    // Makes `player` current (and first / base player where those are still unset).
    void SetDefaultTargets(AsyncFilePlayer* player);
};

// One voice of a multichannel stream. Every channel is a voice; the stream's master voice
// (StreamInstance::stream_57C) also holds the channel table.
struct StreamVoice {
    uint32_t pad_0;
    int32_t id_4;
    uint8_t pad_8[0x6A8 - 0x8];
    // Sound instance driving this voice (its parent chain leads to the StreamInstance).
    // NOTE: also read through the ChannelParamTarget view for per-channel volume/angles.
    ChannelParamTarget* params_6A8;
    uint8_t pad_6AC[0x6B4 - 0x6AC];
    uint8_t readPending_6B4;  // a read for this channel is queued in the file player
    uint8_t pad_6B5[3];
    StreamState state_6B8;

    hand::SoundInstance* Owner() const { return reinterpret_cast<hand::SoundInstance*>(params_6A8); }
};

struct StreamInstance : hand::SoundInstance {
    ChannelParamSource channelParams_258;  // flags: 0x4 volume, 0x8 azimuth, 0x10 elevation
    hand::SoundParams params_31C;
    float channelVolume_3FC[16];      // current per-channel volume (fades toward volume_4 of 0x258)
    float channelVolumeStep_4BC[16];  // per-tick fade step (sign gives the direction)
    StreamVoice* stream_57C;          // master voice of the stream
    uint8_t state_584;                // 1: starting, 2: playing
    uint8_t pad_585[0x58A - 0x585];
    uint8_t pendingUpdate_58A;
    // NOTE: the original keeps this byte at +0x245, inside the base layout's tail.
    uint8_t started_245;

    // @func 0x00701084 StreamInstance::MarkPending
    void MarkPending() { pendingUpdate_58A = 1; }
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

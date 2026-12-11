#pragma once
// Stream sound instances: a SoundInstance that drives a multichannel stream, pushing its
// per-channel volume / azimuth / elevation down to the stream's channel voices.
#include <cstdint>
#include "SndHandles.h"
#include "SndRound16.h"

namespace snd::streaminst {

using r16::ChannelParamSource;
using r16::ChannelParamTarget;

// One output channel of a stream (NOTE: 0x6A8 = its parameter target).
struct StreamChannel {
    uint8_t pad_0[0x6A8];
    ChannelParamTarget* params_6A8;
};

// Stream object behind the instance (field 0x57C); the channel table sits at +0x6B8.
struct Stream {
    uint8_t pad_0[0x6B8];
    struct Channels {
        uint8_t pad_0[0x1710];
        StreamChannel* channels_1710[16];
        uint8_t pad_1750[0x17C1 - 0x1750];
        uint8_t count_17C1;
    } channels_6B8;
};

struct StreamInstance : hand::SoundInstance {
    ChannelParamSource channelParams_258;  // flags: 0x4 volume, 0x8 azimuth, 0x10 elevation
    hand::SoundParams params_31C;
    float channelVolume_3FC[16];      // current per-channel volume (fades toward volume_4 of 0x258)
    float channelVolumeStep_4BC[16];  // per-tick fade step (sign gives the direction)
    Stream* stream_57C;
    uint8_t state_584;                // 1: starting, 2: playing
    // NOTE: the original keeps this byte at +0x245, inside the base layout's tail.
    uint8_t started_245;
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

}  // namespace snd::streaminst

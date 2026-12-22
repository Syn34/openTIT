// MultiStream SndStreamEx queries (snd_stream.cpp): information about a playing stream,
// addressed by its root stream handle. All take the synth API lock while they look.
#pragma once

#include <cstdint>

#include "middleware/audio/SndRound13.h"

namespace snd::streamex {

using r13::StreamSettings;

// Per-channel values reported by SndStreamExGetChannelInfo.
struct StreamChannelInfo {
    uint32_t structSize;  // always 0x1C on return  NOTE: meaning guessed
    float volume[16];
    uint32_t field130[16];
    uint32_t field140[16];
};

// Each returns `handle` on success and 0 on failure.
uint32_t GetDuration(uint32_t handle, float* seconds, int32_t* userContext);
uint32_t GetPlayTime(uint32_t handle, float* seconds, int32_t* userContext);
uint32_t GetBufferInfo(uint32_t handle, uint32_t* a, uint32_t* b, int32_t* userContext);
uint32_t SetSettings(uint32_t handle, const StreamSettings* settings);
uint32_t GetFormat(uint32_t handle, int32_t* ready, int32_t* frameBytes, int32_t* numChannels,
                   float* sampleRate);
uint32_t GetChannelInfo(uint32_t handle, StreamChannelInfo* info, int32_t* numChannels);
// Fades the stream's channels to new values over `fadeSeconds[i]` (at least 5 ms): volumes
// (structSize bit 0x4), azimuths through SndAutoPan with `panFlags[i]` (0x8) and elevations
// through SndSetSoundParams (0x10), for the first `count` channels (at most the stream's).
// The number of channels changed, or 0 on failure.
uint32_t SetChannelMix(uint32_t handle, const StreamChannelInfo* mix, uint32_t count, float* fadeSeconds,
                       const uint32_t* panFlags);

}  // namespace snd::streamex

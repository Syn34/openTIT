#include "middleware/audio/SndStreamEx.h"

#include <initializer_list>

#include "middleware/audio/SndLog.h"
#include "middleware/audio/SndRound8.h"

namespace snd::streamex {

using r13::Stream;
using r13::StreamDesc;

namespace {

constexpr const char* kStreamFile = "src/common/snd_stream.cpp";

void InvalidParameter(int line) { ErrorPrintf("%s(%d) : Invalid parameter.\n", kStreamFile, line); }

// Holds the synth API lock for the duration of a query.
class ApiLock {
public:
    ApiLock() { r8::ApiSynthLock(); }
    ~ApiLock() { r8::ApiSynthUnlock(); }
    ApiLock(const ApiLock&) = delete;
    ApiLock& operator=(const ApiLock&) = delete;
};

// Description of the stream a root handle plays, or null.
const StreamDesc* DescOf(uint32_t handle) {
    const Stream* stream = r13::StreamFromHandle(handle);
    return stream ? stream->desc_1E5C : nullptr;
}

}  // namespace

// @func 0x006F9A18 SndStreamExGetDuration
uint32_t GetDuration(uint32_t handle, float* seconds, int32_t* userContext) {
    if (!seconds) {
        InvalidParameter(0xB48);
        return 0;
    }
    const StreamDesc* desc;
    {
        ApiLock lock;
        desc = DescOf(handle);
        if (desc) {
            if (!desc->valid_12) return 0;
            *seconds = float(desc->totalSamples_68) / float(desc->sampleRate_58);
            if (userContext) *userContext = desc->userContext_C;
            return handle;
        }
    }
    ErrorPrintf("%s(%d) : GetLockedStreamFromHandle returned NULL\n", kStreamFile, 0xB50);
    return 0;
}

// @func 0x006F9CA8 SndStreamExGetPlayTime
uint32_t GetPlayTime(uint32_t handle, float* seconds, int32_t* userContext) {
    if (!seconds) {
        InvalidParameter(0xB96);
        return 0;
    }
    ApiLock lock;
    const StreamDesc* desc = DescOf(handle);
    if (!desc) return 0;
    float played = 0.0f;
    if (desc->sampleRate_58 != 0) played = float(desc->samplesPlayed_2C8) / float(desc->sampleRate_58);
    if (userContext) *userContext = desc->userContext_C;
    *seconds = played + desc->timeOffset_2D8;
    return handle;
}

// @func 0x006F9F1C SndStreamExGetBufferInfo
uint32_t GetBufferInfo(uint32_t handle, uint32_t* a, uint32_t* b, int32_t* userContext) {
    if (!a) {
        InvalidParameter(0xC3B);
        return 0;
    }
    if (!b) {
        InvalidParameter(0xC43);
        return 0;
    }
    ApiLock lock;
    const StreamDesc* desc = DescOf(handle);
    if (!desc) return 0;
    *a = desc->field_2CC;
    *b = desc->field_2D4;
    if (userContext) *userContext = desc->userContext_C;
    return handle;
}

// @func 0x006FA184 SndStreamExSetSettings
uint32_t SetSettings(uint32_t handle, const StreamSettings* settings) {
    ApiLock lock;
    r13::StreamHandler* handler = r13::StreamHandlerFromHandle(handle);
    if (!handler) return 0;
    if (!handler->topOfTree_245) {
        r13::StreamFromHandle(handle);  // logs "handle not top of tree"
        return 0;
    }
    if (Stream* stream = handler->stream_57C) stream->settings_1E20 = *settings;
    return handle;
}

// @func 0x006FA384 SndStreamExGetFormat
uint32_t GetFormat(uint32_t handle, int32_t* ready, int32_t* frameBytes, int32_t* numChannels,
                   float* sampleRate) {
    for (int32_t* out : {ready, frameBytes, numChannels})
        if (out) *out = 0;
    if (sampleRate) *sampleRate = 0.0f;
    if (!ready) {
        InvalidParameter(0xCFB);
        return 0;
    }
    ApiLock lock;
    if (!r13::StreamHandlerFromHandle(handle)) return 0;
    const Stream* stream = r13::StreamFromHandle(handle);
    if (!stream) return 0;
    // The format is only known once every channel has primed its buffer.
    for (uint32_t i = 0; i < stream->numChannels_1E79; ++i)
        if (!stream->channels_1DC8[i]->flag_6B2) return handle;
    *ready = 1;
    if (const StreamDesc* desc = stream->desc_1E5C) {
        if (frameBytes) *frameBytes = desc->bytesPerSample_15 * desc->field_16;
        if (numChannels) *numChannels = desc->numChannels_17;
        if (sampleRate) *sampleRate = float(desc->sampleRate_58);
    }
    return handle;
}

// @func 0x006FA664 SndStreamExGetChannelInfo
uint32_t GetChannelInfo(uint32_t handle, StreamChannelInfo* info, int32_t* numChannels) {
    if (numChannels) *numChannels = 0;
    if (!info) return 0;
    ApiLock lock;
    if (!r13::StreamHandlerFromHandle(handle)) return 0;
    const Stream* stream = r13::StreamFromHandle(handle);
    if (!stream) return 0;
    const uint32_t count = stream->numChannels_1E79;
    for (uint32_t i = 0; i < count; ++i) {
        const hand::SoundInstance& voice = stream->channels_1DC8[i]->handlers_6A8->instance_0;
        info->structSize = 0x1C;
        info->volume[i] = voice.baseVolume_11C;
        info->field130[i] = voice.userData_130;    // azimuth
        info->field140[i] = voice.elevation_140;
    }
    if (numChannels) *numChannels = static_cast<int32_t>(count);
    return handle;
}

}  // namespace snd::streamex

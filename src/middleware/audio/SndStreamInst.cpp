// Stream sound instance parameter propagation.
#include "SndStreamInst.h"
#include <algorithm>

namespace snd::streaminst {

namespace {
// Pushes `params` into the first `count` channels of the stream.
void PushToChannels(StreamInstance* inst, const ChannelParamSource* params, uint32_t count) {
    auto* parent = static_cast<const ChannelParamTarget*>(inst->channelParent_228);
    for (uint32_t ch = 0; ch < count; ++ch)
        r16::ApplyChannelParams(inst->stream_57C->channels_6B8.channels_1710[ch]->params_6A8,
                                params, static_cast<int32_t>(ch), parent);
}
// Volume changes refresh the volume of the instance tree; angle changes refresh everything.
void QueueUpdatesFor(StreamInstance* inst, uint32_t flags) {
    if (flags & 0x4) hand::QueueTreeVolumeUpdate(inst);
    if (flags & 0x18) hand::QueueTreeUpdate(inst);
}
}  // namespace

// @func 0x006F7BC4 StreamInstance::ApplyChannelParams
uint32_t ApplyChannelParamsToStream(StreamInstance* inst, const ChannelParamSource* params,
                                    uint32_t maxChannels) {
    if (!inst->stream_57C) return 0;
    const uint32_t count = std::min<uint32_t>(maxChannels, inst->stream_57C->channels_6B8.count_17C1);
    PushToChannels(inst, params, count);
    QueueUpdatesFor(inst, params->flags_0);
    return count;
}

// @func 0x006F7CC4 StreamInstance::ReapplyParams
void ReapplyStreamParams(StreamInstance* inst) {
    hand::ApplySoundParams(inst, &inst->params_31C);
    if (!inst->stream_57C) return;
    const uint32_t count = std::min<uint32_t>(16, inst->stream_57C->channels_6B8.count_17C1);
    PushToChannels(inst, &inst->channelParams_258, count);
    QueueUpdatesFor(inst, inst->channelParams_258.flags_0);
}

}  // namespace snd::streaminst

namespace snd::streaminst {

// @func 0x006FF820 StreamInstance::UpdateChannelVolumeFades
int32_t UpdateChannelVolumeFades(StreamInstance* inst) {
    if (!inst->started_245 || inst->state_584 != 2 || !inst->stream_57C) return 0;
    Stream::Channels& chans = inst->stream_57C->channels_6B8;
    auto* parent = static_cast<const ChannelParamTarget*>(inst->channelParent_228);
    bool changed = false;
    for (uint32_t ch = 0; ch < chans.count_17C1; ++ch) {
        const float current = inst->channelVolume_3FC[ch];
        const float target = inst->channelParams_258.volume_4[ch];
        if (current == target) continue;
        const float step = inst->channelVolumeStep_4BC[ch];
        float next = current + step;
        next = step < 0.0f ? std::max(next, target) : std::min(next, target);
        if (StreamChannel* channel = chans.channels_1710[ch]; channel && channel->params_6A8)
            channel->params_6A8->volume_11C = parent ? next * parent->volume_11C : next;
        inst->channelVolume_3FC[ch] = next;
        changed = true;
    }
    if (changed) hand::QueueTreeVolumeUpdate(inst);
    return 0;
}

}  // namespace snd::streaminst

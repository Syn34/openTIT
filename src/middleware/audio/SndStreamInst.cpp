// Stream sound instance parameter propagation.
#include "SndStreamInst.h"
#include <algorithm>

#include "SndGlobals.h"
#include "SndLog.h"
#include "SndMisc.h"
#include "SndSmall2.h"
#include "SndSynth.h"

namespace snd::streaminst {

namespace {
// Pushes `params` into the first `count` channels of the stream.
void PushToChannels(StreamInstance* inst, const ChannelParamSource* params, uint32_t count) {
    auto* parent = reinterpret_cast<const ChannelParamTarget*>(inst->parent_228);  // NOTE: parent seen as channel params
    for (uint32_t ch = 0; ch < count; ++ch)
        r16::ApplyChannelParams(inst->stream_57C->state_6B8.channels_1710[ch]->params_6A8,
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
    const uint32_t count = std::min<uint32_t>(maxChannels, inst->stream_57C->state_6B8.count_17C1);
    PushToChannels(inst, params, count);
    QueueUpdatesFor(inst, params->flags_0);
    return count;
}

// @func 0x006F7CC4 StreamInstance::ReapplyParams
void ReapplyStreamParams(StreamInstance* inst) {
    hand::ApplySoundParams(inst, &inst->params_31C);
    if (!inst->stream_57C) return;
    const uint32_t count = std::min<uint32_t>(16, inst->stream_57C->state_6B8.count_17C1);
    PushToChannels(inst, &inst->channelParams_258, count);
    QueueUpdatesFor(inst, inst->channelParams_258.flags_0);
}

}  // namespace snd::streaminst

namespace snd::streaminst {

// @func 0x006FF820 StreamInstance::UpdateChannelVolumeFades
int32_t UpdateChannelVolumeFades(StreamInstance* inst) {
    if (!inst->started_245 || inst->state_584 != 2 || !inst->stream_57C) return 0;
    StreamState& chans = inst->stream_57C->state_6B8;
    auto* parent = reinterpret_cast<const ChannelParamTarget*>(inst->parent_228);  // NOTE: parent seen as channel params
    bool changed = false;
    for (uint32_t ch = 0; ch < chans.count_17C1; ++ch) {
        const float current = inst->channelVolume_3FC[ch];
        const float target = inst->channelParams_258.volume_4[ch];
        if (current == target) continue;
        const float step = inst->channelVolumeStep_4BC[ch];
        float next = current + step;
        next = step < 0.0f ? std::max(next, target) : std::min(next, target);
        if (StreamVoice* channel = chans.channels_1710[ch]; channel && channel->params_6A8)
            channel->params_6A8->volume_11C = parent ? next * parent->volume_11C : next;
        inst->channelVolume_3FC[ch] = next;
        changed = true;
    }
    if (changed) hand::QueueTreeVolumeUpdate(inst);
    return 0;
}

}  // namespace snd::streaminst

namespace snd::streaminst {

int32_t g_asyncPlayersClosed = 0;
int32_t g_lostChannelReads = 0;

// @func 0x00701090 StreamState::AdvanceState10To11
void StreamState::AdvanceState10To11() {
    if (state_17B0 == 10) state_17B0 = 11;
}

// @func 0x006F8820 StreamState::SetDefaultTargets
void StreamState::SetDefaultTargets(AsyncFilePlayer* player) {
    if (!basePlayer_17A4) basePlayer_17A4 = player;
    if (!firstPlayer_17A0) firstPlayer_17A0 = player;
    player_179C = player;
}

// Stream handler slot (table at 0x00F8EC00).
// @func 0x007005BC RequestStreamUpdate
int32_t RequestStreamUpdate(hand::SoundInstance* inst, bool force) {
    auto* top = static_cast<StreamInstance*>(small2::FindLastBeforeTerminator(inst));
    if (top->state_584 != 1 && !force) return 0;
    // NOTE: the "started" byte is read from the instance passed in, not from the top one.
    if (!static_cast<StreamInstance*>(inst)->started_245) return 1;
    AsyncFilePlayer* base = top->stream_57C->state_6B8.basePlayer_17A4;
    if (base && base->state_2DC == 0x1F) {
        misc::DispatchSynthEvent(static_cast<int32_t>(top->handle_0), 6, static_cast<int32_t>(base->id_C), 0);
        base->state_2DC = 0x20;
    }
    top->MarkPending();
    return 1;
}

// @func 0x007011D8 sndi_CloseAsyncFilePlayer
void CloseAsyncFilePlayer(StreamVoice* voice, AsyncFilePlayer* player) {
    StreamState& state = voice->state_6B8;
    if (!player || !player->ops_8 || state.request_1750 == -1) return;
    if (state.outstanding_17AC != 0)
        ErrorPrintf("[%d]: WARNING: sndi_CloseAsyncFilePlayer has %d requests outstanding.\n", GetTick(),
                    state.outstanding_17AC);

    // Cancel every channel read still queued in the stream's current player.
    auto* top = static_cast<StreamInstance*>(small2::FindLastBeforeTerminator(voice->Owner()));
    StreamState& master = top->stream_57C->state_6B8;
    AsyncFilePlayer* current = master.player_179C;
    for (uint32_t ch = 0; ch < master.count_17C1; ++ch) {
        StreamVoice* channel = master.channels_1710[ch];
        if (!channel->readPending_6B4) continue;
        channel->readPending_6B4 = 0;
        if (current->ops_8->cancelRead_28(master.request_1750, current->id_C, channel->id_4) == 0)
            ++g_lostChannelReads;
    }

    // The close callback runs outside the synth lock.
    synth::MySynthUnlock();
    player->ops_8->close_2C(state.request_1750, player->id_C, voice->id_4);
    misc::DispatchSynthEvent(static_cast<int32_t>(top->handle_0), 3, static_cast<int32_t>(player->id_C), 0);
    synth::MySynthLock();

    state.player_179C = nullptr;
    state.request_1750 = -1;
    ++g_asyncPlayersClosed;
    state.outstanding_17AC = 0;
    state.state_17B0 = 10;
    state.field_17BC = 0;
    state.flag_17C0 = 0;
}

}  // namespace snd::streaminst

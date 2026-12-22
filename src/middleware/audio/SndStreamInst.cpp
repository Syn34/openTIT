// Stream sound instance parameter propagation.
#include "SndStreamInst.h"
#include <algorithm>

#include "SndGlobals.h"
#include "SndLog.h"
#include "SndMisc.h"
#include "SndSmall2.h"
#include "SndSmall3.h"
#include "MsRing.h"
#include "SndRound13.h"
#include "SndSynth.h"

namespace snd::streaminst {

StreamVoice* StreamInstance::Stream() const { return Handler().stream_57C; }
uint8_t StreamInstance::State() const { return Handler().flag_584; }
uint8_t StreamInstance::Started() const { return Handler().topOfTree_245; }
void StreamInstance::MarkPending() { Handler().flag_58A = 1; }

static_assert(offsetof(StreamInstance, channelVolume_3FC) == offsetof(r13::StreamHandler, initialMix_3F8) + 4 &&
                  offsetof(StreamInstance, channelVolumeStep_4BC) == offsetof(r13::StreamHandler, trackState_4BC),
              "two views of a stream handler");

namespace {
// Pushes `params` into the first `count` channels of the stream.
void PushToChannels(StreamInstance* inst, const ChannelParamSource* params, uint32_t count) {
    for (uint32_t ch = 0; ch < count; ++ch)
        r16::ApplyChannelParams(inst->Stream()->channels_1DC8[ch]->Owner(), params, static_cast<int32_t>(ch),
                                inst->parent_228);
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
    if (!inst->Stream()) return 0;
    const uint32_t count = std::min<uint32_t>(maxChannels, inst->Stream()->numChannels_1E79);
    PushToChannels(inst, params, count);
    QueueUpdatesFor(inst, params->flags_0);
    return count;
}

// @func 0x006F7CC4 StreamInstance::ReapplyParams
void ReapplyStreamParams(StreamInstance* inst) {
    hand::ApplySoundParams(inst, &inst->params_31C);
    if (!inst->Stream()) return;
    const uint32_t count = std::min<uint32_t>(16, inst->Stream()->numChannels_1E79);
    PushToChannels(inst, &inst->channelParams_258, count);
    QueueUpdatesFor(inst, inst->channelParams_258.flags_0);
}

}  // namespace snd::streaminst

namespace snd::streaminst {

// @func 0x006FF820 StreamInstance::UpdateChannelVolumeFades
int32_t UpdateChannelVolumeFades(StreamInstance* inst) {
    if (!inst->Started() || inst->State() != 2 || !inst->Stream()) return 0;
    StreamVoice* master = inst->Stream();
    const hand::SoundInstance* parent = inst->parent_228;
    bool changed = false;
    for (uint32_t ch = 0; ch < master->numChannels_1E79; ++ch) {
        const float current = inst->channelVolume_3FC[ch];
        const float target = inst->channelParams_258.volume_4[ch];
        if (current == target) continue;
        const float step = inst->channelVolumeStep_4BC[ch];
        float next = current + step;
        next = step < 0.0f ? std::max(next, target) : std::min(next, target);
        if (StreamVoice* channel = master->channels_1DC8[ch]; channel && channel->handlers_6A8)
            channel->Owner()->baseVolume_11C = parent ? next * parent->baseVolume_11C : next;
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
int32_t g_completedChannelReads = 0;
uint8_t g_swapPcm16 = 0;

}  // namespace snd::streaminst

namespace snd::r13 {
// @func 0x00701090 Stream::AdvanceState10To11
void Stream::AdvanceState10To11() {
    if (state_1E68 == 10) state_1E68 = 11;
}

// @func 0x006F8820 Stream::SetDefaultTargets
void Stream::SetDefaultTargets(StreamDesc* player) {
    if (!desc_1E5C) desc_1E5C = player;
    if (!desc_1E58) desc_1E58 = player;
    desc_1E54 = player;
}

hand::SoundInstance* Stream::Owner() const { return handlers_6A8 ? &handlers_6A8->instance_0 : nullptr; }
}  // namespace snd::r13

namespace snd::streaminst {
namespace {
// The file player's asynchronous operations (its file interface slots).
int32_t PlayerIsReadComplete(const AsyncFilePlayer* p, intptr_t request, int32_t channel, int32_t slot) {
    return p->fileOps_8->asyncIsReadComplete_24(request, p->userContext_C, channel, slot);
}
int32_t PlayerCancelRead(const AsyncFilePlayer* p, intptr_t request, int32_t channel) {
    return p->fileOps_8->asyncCloseBitstream_28(request, p->userContext_C, channel);
}
void PlayerClose(const AsyncFilePlayer* p, intptr_t request, int32_t voiceId) {
    p->fileOps_8->asyncClose_2C(request, p->userContext_C, voiceId);
}
}  // namespace

// Stream handler slot (table at 0x00F8EC00).
// @func 0x007005BC RequestStreamUpdate
int32_t RequestStreamUpdate(hand::SoundInstance* inst, bool force) {
    auto* top = static_cast<StreamInstance*>(small2::FindLastBeforeTerminator(inst));
    if (top->State() != 1 && !force) return 0;
    // NOTE: the "started" byte is read from the instance passed in, not from the top one.
    if (!static_cast<StreamInstance*>(inst)->Started()) return 1;
    AsyncFilePlayer* base = top->Stream()->desc_1E5C;
    if (base && r13::SubStreamOf(base)->state_2DC == 0x1F) {
        misc::DispatchSynthEvent(static_cast<int32_t>(top->handle_0), 6, base->userContext_C, 0);
        r13::SubStreamOf(base)->state_2DC = 0x20;
    }
    top->MarkPending();
    return 1;
}

// @func 0x007011D8 sndi_CloseAsyncFilePlayer
void CloseAsyncFilePlayer(StreamVoice* voice, AsyncFilePlayer* player) {
    if (!player || !player->fileOps_8 || voice->request_1E08 == -1) return;
    if (voice->outstanding_1E64 != 0)
        ErrorPrintf("[%d]: WARNING: sndi_CloseAsyncFilePlayer has %d requests outstanding.\n", GetTick(),
                    voice->outstanding_1E64);

    // Cancel every channel read still queued in the stream's current player.
    auto* top = static_cast<StreamInstance*>(small2::FindLastBeforeTerminator(voice->Owner()));
    StreamVoice* master = top->Stream();
    AsyncFilePlayer* current = master->desc_1E54;
    for (uint32_t ch = 0; ch < master->numChannels_1E79; ++ch) {
        StreamVoice* channel = master->channels_1DC8[ch];
        if (!channel->readPending_6B4) continue;
        channel->readPending_6B4 = 0;
        if (PlayerCancelRead(current, master->request_1E08, channel->id_4) == 0)
            ++g_lostChannelReads;
    }

    // The close callback runs outside the synth lock.
    synth::MySynthUnlock();
    PlayerClose(player, voice->request_1E08, voice->id_4);
    misc::DispatchSynthEvent(static_cast<int32_t>(top->handle_0), 3, player->userContext_C, 0);
    synth::MySynthLock();

    voice->desc_1E54 = nullptr;
    voice->request_1E08 = -1;
    ++g_asyncPlayersClosed;
    voice->outstanding_1E64 = 0;
    voice->state_1E68 = 10;
    voice->field_1E74 = 0;
    voice->flag_1E78 = 0;
}

// @func 0x007013E4 CollectCompletedReads
int32_t CollectCompletedReads(StreamVoice* master) {
    static const char* const kFile = "src/common/snd_stream_threading.cpp";
    if (!master->desc_1E54) return 0;
    int32_t result = 0;
    for (uint32_t ch = 0; ch < master->numChannels_1E79; ++ch) {
        StreamVoice* channel = master->channels_1DC8[ch];
        // The channel's buffer ring at +8, seen as claim ring, entry table and flag table.
        auto* ring = reinterpret_cast<small3::ClaimRing*>(&channel->channelTable_8);
        auto* entries = &channel->manager_8;
        auto* flags = &channel->channelTable_8.flags;
        result = 0;
        for (int32_t slot = ring->FirstReadyFromRead(); slot >= 0 && result >= 0; slot = ring->NextReadyAfter(slot)) {
            AsyncFilePlayer* player = master->desc_1E54;
            if (!player) continue;
            const int32_t read = PlayerIsReadComplete(player, master->request_1E08, channel->id_4, slot);
            if (read == 0) continue;  // still in flight
            ++g_completedChannelReads;
            if (master->outstanding_1E64 != 0) --master->outstanding_1E64;
            if (read < 0) {
                ErrorPrintf("%s(%d) : ERROR AsyncIsReadComplete failed on %s\n", kFile, 0x3DD, player->path_190);
                entries->SetEntryField04(slot, 0);
                flags->ClearFlagA(slot);
                result = read;
                continue;
            }
            // NOTE: the entry value holds the slot buffer address (32-bit in the original).
            uint8_t* data = entries->EntryData(slot);
            if (player->dataType_14 == 1 && g_swapPcm16 && player->sampleBytes_13 == 2) {
                const uint32_t samples = static_cast<uint32_t>(entries->EntryField04(slot)) / 2;
                for (uint32_t i = 0; i < samples; ++i) std::swap(data[2 * i], data[2 * i + 1]);
            }
            if (player->dataType_14 == 6) {
                // Keep only the whole MP3 frames at the start of the block.
                const int32_t size = entries->EntryField04(slot);
                if (size == 0) {
                    ErrorPrintf("%s:%d, ERROR read buffer size is zero!\n", kFile, 0x3C1);
                    result = -0x68;
                }
                int32_t valid = 0;
                for (int32_t left = size; left != 0;) {
                    r13::Mp3FrameInfo frame;
                    if (r13::ParseMp3FrameHeader(data + valid, &frame) != 0) break;
                    left -= frame.frameBytes_8;
                    valid += frame.frameBytes_8;
                }
                if (valid == 0) {
                    ErrorPrintf("%s:%d, ERROR interleaved MP3 block sized %d contains no valid data. data[0] = 0x%02X\n",
                                kFile, 0x3C9, size, data[0]);
                    result = -0x68;
                }
                if (valid != size) entries->SetEntryField04(slot, valid);
            }
            flags->ClearFlagA(slot);
        }
        if (result < 0) return result;
    }
    return result;
}

}  // namespace snd::streaminst

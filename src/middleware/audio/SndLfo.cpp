// 989snd sound LFO list management.
#include "middleware/audio/SndLfo.h"

#include "middleware/audio/SndSmall2.h"

#include "middleware/audio/SndHandles.h"
#include "middleware/audio/SndSmall3.h"
#include "middleware/audio/SndRound8.h"
#include "middleware/audio/SndVoices.h"

#include <algorithm>
#include <cstdint>

namespace snd::lfo {

LfoSlot* g_activeLfos = nullptr;
int32_t g_activeLfoCount = 0;

namespace {
LfoSlot* InstanceLfos(hand::SoundInstance* instance) {
    // NOTE: the slots live inside SoundInstance at +0x5C (inside its padding there).
    return reinterpret_cast<LfoSlot*>(reinterpret_cast<uint8_t*>(instance) + 0x5C);
}
}  // namespace

void UnlinkLfo(LfoSlot* slot) {
    if (g_activeLfos == slot) {
        g_activeLfos = slot->next_2C;
        --g_activeLfoCount;
        return;
    }
    for (LfoSlot* p = g_activeLfos; p; p = p->next_2C) {
        if (p->next_2C == slot) {
            p->next_2C = slot->next_2C;
            --g_activeLfoCount;
            return;
        }
    }
}

// @func 0x006E322C StopInstanceLfos
void StopInstanceLfos(hand::SoundInstance* instance) {
    LfoSlot* slots = InstanceLfos(instance);
    for (int i = 0; i < kLfosPerInstance; ++i) {
        slots[i].state_5 &= ~1u;
        UnlinkLfo(&slots[i]);
    }
}

// @func 0x006E2A54 RandomWaveStep
int32_t RandomWaveStep(LfoSlot* slot, int32_t phase) {
    if (phase >= 0x400) {
        if (slot->field_1C == 1) {
            slot->field_1C = 0;
            slot->field_18 = (small2::R250Next() % 0x8000) * 2 - 0x7FFE;
        }
    } else if (slot->field_1C == 0) {
        slot->field_1C = 1;
        const int32_t magnitude = small2::R250Next() % 0x8000;
        const bool negative = small2::R250Next() & 1;
        slot->field_18 = negative ? -magnitude : 0;
    }
    return slot->field_18;
}

int32_t g_lfoTickScale = 2;
int32_t g_maxActiveLfos = 10;

namespace {
// Waveform value (-0x7FFF..0x7FFF) at `phase` (0..0x7FF) (table at 0x00F8E310).
int32_t WaveValue(LfoSlot* slot, int32_t phase) {
    switch (slot->waveform_0) {
    case 1: return small2::FixedCos(0, phase);
    case 2: return phase < slot->field_18 ? 0x7FFF : -0x7FFF;  // square, duty in field_18
    case 3: return small3::TriangleLfo(slot, phase);
    case 4: return small2::Expand11BitSigned(phase);
    case 5: return RandomWaveStep(slot, phase);
    default: return 0;
    }
}
}  // namespace

// @func 0x006E2B68 StepLfo
void StepLfo(LfoSlot* slot, LfoOutput* out) {
    out->flags_4 = 0;
    const int32_t phase = slot->phase_C;
    slot->phase_C += slot->rate_10 * g_lfoTickScale;
    if (slot->phase_C > 0x7FFFFFF) slot->phase_C -= 0x8000000;
    int32_t value = WaveValue(slot, phase >> 16);
    if (slot->flags_4 & 1) value = -value;
    const uint32_t depth = slot->depth_6;
    const float scaled = float(value) / 32767.0f * (float(depth) * (1.0f / 1024.0f));
    LfoSlot* lfos = InstanceLfos(slot->owner_28);
    switch (slot->destination_2) {
    case 1: {  // volume: full depth swings it between 1 and 0
        float v = 1.0f - float(value + 0x7FFF) / 65534.0f * (float(depth) * (1.0f / 1024.0f));
        if (int32_t(v) < 0) v = 0.0f;
        else if (v > 1.0f) v = 1.0f;
        out->volume_10 = v;
        out->flags_4 |= 4;
        break;
    }
    case 2: {  // pan
        int32_t angle = int32_t(int64_t(scaled * 360.0f));
        if (float(value) / 32767.0f < 0.0f) angle += 360;
        out->pan_14 = uint32_t(angle) % 360;
        out->flags_4 |= 8;
        break;
    }
    case 3:  // pitch, up to +-7680
        out->pitch_1C = std::clamp(int32_t(scaled * 7680.0f), -0x1E00, 0x1E00);
        out->flags_4 |= 1;
        break;
    case 4:  // filter
        out->filter_20 = int32_t(scaled) < -1 ? -1.0f : (scaled > 1.0f ? 1.0f : scaled);
        out->flags_4 |= 2;
        break;
    case 5: {  // rate of another LFO of the sound
        LfoSlot& other = lfos[slot->targetLfo_3];
        const uint32_t swing = ((uint32_t(other.baseRate_14) >> 8) * depth) >> 10;
        other.rate_10 = other.baseRate_14 + ((int32_t(value * swing) >> 15) << 8);
        break;
    }
    case 6: {  // depth of another LFO of the sound
        LfoSlot& other = lfos[slot->targetLfo_3];
        const uint32_t swing = (uint32_t(other.baseDepth_8) * depth) >> 10;
        other.depth_6 = uint16_t(other.baseDepth_8 + (int32_t(value * swing) >> 15));
        break;
    }
    default:
        break;
    }
}

// @func 0x006E2F4C StartLfo
// Record: [0] slot, [1] destination, [2] target LFO, [3] waveform, u16 +4 square duty,
// u16 +6 depth, u16 +8 flags, u16 +0xA start phase, u32 +0xC rate.
int32_t StartLfo(hand::SoundInstance* instance, const uint8_t* record) {
    LfoSlot* slot = &InstanceLfos(instance)[int8_t(record[0]) % kLfosPerInstance];
    auto u16At = [record](int off) { return *reinterpret_cast<const uint16_t*>(record + off); };
    slot->destination_2 = record[1];
    if (!slot->destination_2) {
        slot->state_5 &= ~1u;
        UnlinkLfo(slot);
        slot->waveform_0 = 0;
        return 0;
    }
    slot->waveform_0 = record[3];
    slot->targetLfo_3 = record[2];
    slot->flags_4 = uint8_t(u16At(8));
    slot->baseDepth_8 = u16At(6);
    slot->depth_6 = u16At(6);
    slot->rate_10 = slot->baseRate_14 = *reinterpret_cast<const int32_t*>(record + 0xC);
    slot->field_18 = slot->waveform_0 == 2 ? u16At(4) : 0;
    slot->field_1C = 0;
    slot->field_20 = 0;
    int32_t phase = (slot->flags_4 & 2) ? (small2::R250Next() % 0x800) << 16 : int32_t(u16At(0xA)) << 16;
    slot->phase_C = phase;
    if (slot->waveform_0 == 1) {  // cosine starts a quarter cycle on
        slot->phase_C = phase + 0x2000000;
        if (slot->phase_C > 0x7FFFFFF) slot->phase_C = phase - 0x6000000;
    }
    slot->ownerHandle_24 = int32_t(slot->owner_28->handle_0);
    if (slot->waveform_0 == 5) {
        const int32_t magnitude = small2::R250Next() % 0x8000;
        slot->field_18 = magnitude * -(small2::R250Next() % 2);
        slot->field_1C = 1;
    }

    int32_t full = 0;
    r8::ApiSynthLock();
    if (!(slot->state_5 & 1)) {
        if (g_activeLfoCount == g_maxActiveLfos) {
            r8::ApiSynthUnlock();
            return 1;
        }
        ++g_activeLfoCount;
        slot->next_2C = nullptr;
        slot->state_5 |= 1;
        if (!g_activeLfos) {
            g_activeLfos = slot;
        } else {
            LfoSlot* tail = g_activeLfos;
            while (tail->next_2C) tail = tail->next_2C;
            tail->next_2C = slot;
        }
    }
    LfoOutput unused{};
    StepLfo(slot, &unused);
    r8::ApiSynthUnlock();
    return full;
}

namespace {
// Applies `set` to the instance and to its children of handle type 4, queueing the update.
template <typename Set>
void ApplyToTree(hand::SoundInstance* instance, Set set, void (*queue)(hand::SoundInstance*)) {
    set(instance);
    queue(instance);
    for (hand::SoundInstance* c = instance->firstChild_22C; c; c = c->nextSibling_230) {
        if (hand::HandleType(c->handle_0) != 4) continue;
        set(c);
        queue(c);
    }
}
}  // namespace

// @func 0x006E32D0 UpdateLfos
// Synth tick: steps every active LFO and hands its result to the owning instance.
void UpdateLfos() {
    for (LfoSlot* slot = g_activeLfos; slot; slot = slot->next_2C) {
        LfoOutput out{};
        StepLfo(slot, &out);
        hand::SoundInstance* owner = slot->owner_28;
        if (out.flags_4 & 4)
            ApplyToTree(owner, [&](hand::SoundInstance* i) { i->lfoVolume_124 = out.volume_10; }, voice::QueueUpdateA);
        if (out.flags_4 & 8)
            ApplyToTree(owner, [&](hand::SoundInstance* i) { i->lfoPan_134 = int32_t(out.pan_14); }, voice::QueueUpdateB);
        if (out.flags_4 & 1)
            ApplyToTree(owner, [&](hand::SoundInstance* i) { i->lfoPitch_14C = out.pitch_1C; }, voice::QueuePitchUpdate);
        if (out.flags_4 & 2)
            ApplyToTree(owner, [&](hand::SoundInstance* i) { i->lfoFilter_15C = out.filter_20; }, voice::QueuePitchUpdate);
    }
}

}  // namespace snd::lfo

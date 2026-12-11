// 989snd sound LFO list management.
#include "middleware/audio/SndLfo.h"

#include "middleware/audio/SndHandles.h"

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

}  // namespace snd::lfo

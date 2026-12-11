// 989snd voice allocator (src/common/valloc.cpp): releasing voices, and the key-off /
// silence requests issued for every voice an instance owns.
#pragma once

#include <cstdint>

namespace snd::hand { struct SoundInstance; }

namespace snd::valloc {

// Hardware (SPU) voice as seen from the PPU: a control block shared with the mixer.
struct HwVoiceControl;
struct HwVoice {
    uint8_t pad_0[0x10];
    HwVoiceControl* control_10;
    struct HwVoicePlay* play_14;
};

// Synth voice context: up to two hardware voices plus the free-pool it returns to.
struct SynthVoiceContext {
    uint8_t pad_0[0x68];
    uint8_t pool_68;        // index of the free-context pool this context belongs to
    uint8_t pad_69[3];
    HwVoice* primary_6C;
    HwVoice* secondary_70;  // optional (stereo pair)
};

// Requests a hardware voice to stop. `immediate` cuts it at once, otherwise it is keyed off
// and allowed to release.
void HwVoiceRequestStop(HwVoice* voice, bool immediate);
// snd_SynthKeyOffVoice: keys off both hardware voices; voices that already finished
// (or were already keyed off) are cut immediately.
void SynthKeyOffVoice(SynthVoiceContext* ctx);
// snd_SynthSilenceVoice: cuts both hardware voices immediately.
void SynthSilenceVoice(SynthVoiceContext* ctx);
// Stops the context's hardware voices and returns the context to its free pool.
void ReleaseVoiceContext(SynthVoiceContext* ctx);

// Empties the free synth-context pools (static initialisation).
void InitVoiceContextPools();

// Puts a voice slot back into its idle state and clears every pending request bit.
void ResetVoice(int32_t voice);
// Unlinks a voice from the active list, updates group/type counters, releases its synth
// context (unless `keepContext`) and resets the slot.
void FreeVoice(int32_t voice, bool keepContext);

// Key-off every voice of the instance: voices still waiting to start are freed at once,
// playing ones get a key-off request.
void KeyOffInstanceVoices(hand::SoundInstance* instance);
// Silence every voice of the instance: waiting voices are freed, playing ones are cut.
void SilenceInstanceVoices(hand::SoundInstance* instance);

}  // namespace snd::valloc

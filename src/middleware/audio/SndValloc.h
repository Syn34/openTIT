// 989snd voice allocator (src/common/valloc.cpp): releasing voices, and the key-off /
// silence requests issued for every voice an instance owns.
#pragma once

#include <atomic>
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
    uint8_t pad_0[0x60];
    int32_t bufferId_60;    // buffer the voice was last fed
    uint32_t submitFrame_64;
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

// snd_SynthGetVoicePlaybackLength: length reported by the voice's sampler module (MP3,
// MP3 stream or ADPCM by pool type); 0 when the voice was reused or has finished.
uint32_t SynthGetVoicePlaybackLength(SynthVoiceContext* ctx);

// snd_SynthGetFreeVoiceBufferId: the voice's buffer id once its sampler no longer uses it
// (at least 3 mixer frames after submission), otherwise -1.
int32_t SynthGetFreeVoiceBufferId(SynthVoiceContext* ctx);
// snd_SynthQueueVoiceBuffer: queues the next data buffer on the voice's sampler.
int32_t SynthQueueVoiceBuffer(SynthVoiceContext* ctx, const void* buffer, uint32_t size, uint32_t mp3A, uint32_t mp3B);

// Hardware voice rack of a synth bus: 0x30-byte voice slots with an in-use bitmap.
struct HwVoiceSlot {
    HwVoice voice;
    uint8_t pad[0x30 - sizeof(HwVoice) > 0 ? 0x30 - sizeof(HwVoice) : 1];
};
struct HwVoiceRack {
    uint32_t field_44, field_48, field_4C;
    std::atomic<uint32_t> flags_80;  // bit 1: stop requested, bit 2: with flag
    HwVoiceSlot* voices_90;
    uint32_t count_98;
    uint32_t inUse_A4[8];
};
// Stops the rack: every voice in use that is playing, or whose release has not yet
// reached 0.2, is cut (voices already stopping are left alone); then records the three
// values and raises the rack's stop request.
void StopRack(void* unused, HwVoiceRack* rack, bool flag, uint32_t a, uint32_t b, uint32_t c);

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

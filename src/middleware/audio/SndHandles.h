// 989snd sound handles (src/common/sndhand.cpp) and the public pause/continue/query calls
// built on them.
//
// A sound handle packs: bit 31 = valid, bits 24..28 = handler type, bits 16..23 = slot.
// Type 5 is the built-in block-sound pool (256 instances of 0x24C bytes); every other type
// is a registered handler type with its own instance array. A handle resolves only while
// the instance in its slot still carries that exact handle value.
#pragma once

#include <cstdint>

namespace snd::hand {

constexpr uint32_t kPauseMask = 0x0E;  // instance flags_4 bits that mean "paused"

struct SoundInstance {
    uint32_t handle_0;
    uint32_t flags_4;
    uint8_t pad_8[0x128 - 0x8];
    float field_128;  // NOTE: per-instance float propagated down the child tree
    uint8_t pad_12C[0x150 - 0x12C];
    int32_t field_150;  // NOTE: per-instance value propagated down the child tree
    uint8_t pad_154[0x160 - 0x154];
    float field_160;  // NOTE: ramped value (fade target), propagated down the child tree
    uint8_t pad_164[0x22C - 0x164];
    SoundInstance* firstChild_22C;
    SoundInstance* nextSibling_230;
    uint8_t pad_234[0x24C - 0x234];
};
// NOTE: 0x24C bytes on PS3 (32-bit pointers); offsets in field names refer to that layout.

// Registered handler type descriptor (g_handlerTypes, 0x00F8E540).
struct HandlerType {
    uint8_t pad_0[8];
    int32_t count_8;
    int32_t stride_C;
    uint8_t* instances_10;
    uint8_t pad_14[0x24 - 0x14];
    void (*onPauseChanged_24)(SoundInstance* instance, int32_t paused);
};
extern HandlerType* g_handlerTypes[32];
extern SoundInstance g_blockSounds[256];  // 0x011B1498

inline uint32_t HandleType(uint32_t handle) { return (handle >> 24) & 0x1F; }
inline uint32_t HandleSlot(uint32_t handle) { return (handle >> 16) & 0xFF; }

SoundInstance* GetSoundInstance(uint32_t handle);
void PauseInstance(SoundInstance* instance, bool children, uint32_t pauseBits);
void UnpauseInstance(SoundInstance* instance, bool children, uint32_t pauseBits);

void SetTreeField128(SoundInstance* instance, float value);
void SetTreeField150(SoundInstance* instance, int32_t value);
void SetTreeField160(SoundInstance* instance, float value);

// Public API: each returns the handle when it still names a live sound, else 0.
uint32_t PauseSound(uint32_t handle);
uint32_t ContinueSound(uint32_t handle);
uint32_t SoundIsStillPlaying(uint32_t handle);
int32_t RegisterApiHandler(uint32_t index, void* handler);

}  // namespace snd::hand

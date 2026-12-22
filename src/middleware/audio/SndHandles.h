// 989snd sound handles (src/common/sndhand.cpp) and the public pause/continue/query calls
// built on them.
//
// A sound handle packs: bit 31 = valid, bits 24..28 = handler type, bits 16..23 = slot.
// Type 5 is the built-in block-sound pool (256 instances of 0x24C bytes); every other type
// is a registered handler type with its own instance array. A handle resolves only while
// the instance in its slot still carries that exact handle value.
#pragma once

#include <cstdint>

#include "middleware/audio/SndParams.h"

namespace snd::hand {

constexpr uint32_t kPauseMask = 0x0E;  // instance flags_4 bits that mean "paused"

// Node of an instance's attachment list (+0x58): kind bits and link.
struct Attachment {
    uint32_t kindBits_0;
    uint8_t pad_4[8];
    Attachment* next_C;
    uint8_t pad_10[0x10];
    // Bit 5: keep the effect when the parameter it drives is set directly (SndSetSoundParams).
    // NOTE: kind 4 records keep this word at +0x24, the others at +0x20.
    uint32_t flags_20;
    uint32_t flags_24;
};

struct SoundInstance {
    uint32_t handle_0;
    uint32_t flags_4;
    uint32_t field_8;  // NOTE: set by SoundParams::kField8
    uint32_t startTick_C;     // NOTE: allocation order; smaller = older

    int8_t group_10;          // voice group (index into the group flag table)
    uint8_t pad_11[3];
    uint32_t voiceBits_14[8]; // voices owned by this instance, one bit per voice
    uint8_t pad_34[0x54 - 0x34];
    const void* sound_54;     // sound descriptor this instance plays
    struct Attachment* attachments_58;
    // The four LFO slots (lfo::LfoSlot, see lfo::InstanceLfos); they hold pointers.
    alignas(void*) uint8_t lfos_5C[sizeof(void*) == 8 ? 4 * 0x40 : 0x11C - 0x5C];
    float baseVolume_11C;
    float volume_120;
    float lfoVolume_124;  // volume multiplier from the instance LFOs
    float field_128;  // NOTE: per-instance float propagated down the child tree
    int32_t field_12C;  // azimuth set by the game: added to the voice pan, or a speaker code
    uint32_t userData_130;  // NOTE: value given at allocation
    int32_t lfoPan_134;   // pan from the instance LFOs (degrees)
    int32_t field_138;  // NOTE: per-instance value propagated down the child tree
    int32_t field_13C;  // NOTE: 0..360
    uint32_t elevation_140;  // stream channel elevation (degrees)
    int32_t field_144;  // NOTE: -7680..7680 (pitch offset in cents?)
    int32_t pitchOffset_148;  // NOTE: pitch offset (1/128 semitones), summed into the voice pitch
    int32_t lfoPitch_14C;  // pitch offset from the instance LFOs
    int32_t field_150;  // NOTE: per-instance value propagated down the child tree
    float field_154;    // NOTE: -1..1
    float pitchBend_158;  // -1..1
    float lfoFilter_15C;  // filter offset from the instance LFOs
    float field_160;  // NOTE: ramped value (fade target), propagated down the child tree
    int8_t registers_164[4];  // local grain registers 0..3
    PositionalParams positional_168;  // gain at +0x68 (instance +0x1D0)
    uint32_t streamUserData_21C;  // NOTE: stream handlers: word handed down to sub-streams
    SoundInstance* prevActive_220;  // active handler list links
    SoundInstance* nextActive_224;
    // Owning (parent) instance; also the parent whose channel params streams inherit.
    SoundInstance* parent_228;
    SoundInstance* firstChild_22C;
    SoundInstance* nextSibling_230;
    uint16_t grainWait_234;        // ticks left before the next grain runs
    int16_t grain_236;             // index of the grain being executed
    int16_t blockActive_238;       // a Random Play / Play Cycle block is running
    int16_t blockRemaining_23A;    // grains left in the chosen block (+1)
    int16_t blockSkip_23C;         // grains to skip after the block
    uint16_t grainFlags_23E;       // bit 0: stop requested (jump to the on-stop marker)
    void* bank_240;                // SoundBank the sound was started from
    const void* parentSound_244;   // NOTE: descriptor of the owning (parent) sound
    // Root sound instance of the stream child a Stream grain started (its first word is the
    // child's handle; set by valloc::StartGrainStream).
    void* const* streamChild_248;
};
// NOTE: 0x24C bytes on PS3 (32-bit pointers); offsets in field names refer to that layout.

// Registered handler type descriptor (g_handlerTypes, 0x00F8E540).
struct HandlerType {
    uint8_t pad_0[4];
    uint32_t typeIndex_4;  // slot in g_handlerTypes
    int32_t count_8;
    int32_t stride_C;
    uint8_t* instances_10;
    uint8_t pad_14[0x18 - 0x14];
    // Polled every tick: non-zero when the instance has finished and should be stopped.
    int32_t (*poll_18)(SoundInstance* instance);
    // Synth tick of an instance of this type; non-zero when it has finished.
    int32_t (*tick_1C)(SoundInstance* instance);
    // Stop request for an instance of this type; non-zero when it must be silenced now.
    int32_t (*stop_20)(SoundInstance* instance, int32_t force);
    void (*onPauseChanged_24)(SoundInstance* instance, int32_t paused);
};
extern HandlerType* g_handlerTypes[32];
extern SoundInstance g_blockSounds[256];  // 0x011B1498

inline uint32_t HandleType(uint32_t handle) { return (handle >> 24) & 0x1F; }
inline uint32_t HandleSlot(uint32_t handle) { return (handle >> 16) & 0xFF; }

SoundInstance* GetSoundInstance(uint32_t handle);
// Makes the instance named by `childHandle` the newest child of `parent`. Refused (with a
// log line) for an invalid parent or handle, a handle that already has a parent, or the
// parent itself.
void AttachChild(SoundInstance* parent, uint32_t childHandle);
// Puts an instance on the active handler list (at the front when flags bit 18 is set,
// otherwise at the back), marks its handle active and counts it in its group.
void ActivateInstance(SoundInstance* instance);
extern SoundInstance* g_lastActive;            // NOTE: 0x00F8E564 (list head: GetFirstHandler)
extern int32_t g_groupActiveCounts[32];        // NOTE: 0x011D8754

// Installs a handler type (index < 8) and initialises the handles of its instance slots.
void RegisterHandlerType(HandlerType* type);
void PauseInstance(SoundInstance* instance, bool children, uint32_t pauseBits);
void UnpauseInstance(SoundInstance* instance, bool children, uint32_t pauseBits);

// Parameter change request applied to a sound instance and all its children.
struct SoundParams {
    enum : uint32_t {
        kField144 = 1u << 0,
        kField154 = 1u << 1,
        kVolume = 1u << 2,
        kField12C = 1u << 3,
        kField13C = 1u << 4,
        kPositional = 1u << 5,
        kField8 = 1u << 6,
        kRegisters = 0xFu << 16,  // one bit per local register
        kFlags = 1u << 20,
        kKeepFlag0 = 1u << 31,  // with kFlags: don't apply flag bit 0
    };
    uint32_t field_0;
    uint32_t mask;
    uint32_t flags;  // bit 0 -> instance flag 0x20000, bit 1 -> 0x200000, bit 2 -> 0x400000
    uint32_t field_C;
    float volume;
    int32_t field_14;
    int32_t field_18;
    int32_t field_1C;
    float field_20;
    int8_t registers[4];
    PositionalParams positional;
};

// Applies the selected parts of `params` to the instance's children and then the instance.
void ApplySoundParams(SoundInstance* instance, const SoundParams* params);
// Queues a voice update (QueueUpdateB) for a live instance and its whole child tree.
void QueueTreeUpdate(SoundInstance* instance);
// Same for the volume (QueueUpdateA) and pitch (QueuePitchUpdate) update queues.
void QueueTreeVolumeUpdate(SoundInstance* instance);
void QueueTreePitchUpdate(SoundInstance* instance);
void QueueTreeUpdateD(SoundInstance* instance);
// Number of stream roots (type-4 handles flagged top-of-tree) in the instance's tree.
uint32_t CountStreamRoots(const SoundInstance* instance);
// Handle of the n-th stream root of the tree (depth first, parents first); when there are
// fewer, the remaining count instead (a value that is not a type-4 handle).
uint32_t FindStreamRoot(const SoundInstance* instance, int16_t n);
// Chain of handle links (+0xC next): clears the handle word of every link, last first.
struct HandleLink {
    uint32_t handle_0;
    uint32_t pad_4[2];
    HandleLink* next_C;
};
void ClearHandleChain(HandleLink* link);

void SetTreeField128(SoundInstance* instance, float value);
void SetTreeField150(SoundInstance* instance, int32_t value);
void SetTreeField138(SoundInstance* instance, int32_t value);
void SetTreeField160(SoundInstance* instance, float value);

// Public API: each returns the handle when it still names a live sound, else 0.
uint32_t PauseSound(uint32_t handle);
uint32_t ContinueSound(uint32_t handle);
uint32_t SoundIsStillPlaying(uint32_t handle);
// First attachment of `instance` whose kind bits intersect `kinds`, or null.
Attachment* FindAttachment(SoundInstance* instance, uint32_t kinds);
// Claims the first free record (bit 0 of its first word clear) of an array, marks it used
// and clears its +0xC link; returns null when every record is taken.
void* ClaimFreeRecord(void* records, int32_t count, int32_t stride);

// Appends an attachment to the end of a live instance's attachment chain.
void AppendAttachment(SoundInstance* instance, Attachment* attachment);
// Static reset of the block-sound instances (handles 0x05ss0001) and the attachment
// record pool.
void InitBlockSounds();
// First voice >= `start` owned by the instance, or -1.
int32_t FindNextOwnedVoice(SoundInstance* instance, int32_t start);
// Detaches (and marks free) the first attachment whose kind bits intersect `kinds`.
void RemoveAttachment(SoundInstance* instance, uint32_t kinds);
// Removes a handler type from g_handlerTypes (only if it is the one registered in its slot).
void UnregisterHandlerType(HandlerType* type);

int32_t RegisterApiHandler(uint32_t index, void* handler);

// Allocates a free instance of a handler pool (see AllocateInstance in SndHandles.cpp).
SoundInstance* AllocateInstance(SoundInstance* pool, int32_t count, uint32_t type, int32_t stride,
                                const void* sound, uint32_t flags, float volume, uint32_t userData, int8_t group);

}  // namespace snd::hand

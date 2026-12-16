// SCREAM sound-bank (blocksnd.cpp) accessors. A loaded bank is one block whose header
// stores byte offsets to its sections; these helpers resolve section and item addresses.
// Every accessor validates its arguments: a null bank or item reports
// "src/common/blocksnd.cpp(<line>) : Invalid parameter." and yields null / false.
#pragma once

#include <cstdint>

namespace snd {

struct SoundBank {
    uint8_t header_0[0x1C];
    uint32_t soundTableOffset_1C;   // 12-byte sound entries
    uint32_t section20Offset_20;
    uint32_t section24Offset_24;
    uint8_t pad_28[8];
    uint32_t bankIndex_30;          // 1-based slot in the loaded-bank table, 0 = none
    uint32_t section34Offset_34;
    uint32_t section38Offset_38;
    uint32_t section3COffset_3C;
};
struct BankItem8 {
    uint8_t pad[8];
    uint32_t offset_8;
};
struct BankItem10 {
    uint8_t pad[0x10];
    uint32_t offset_10;
};

void* BankSoundTable(SoundBank* bank);
void* BankSection34(SoundBank* bank);
void* BankSection38(SoundBank* bank);
void* BankSection3C(SoundBank* bank);
void* BankLoadedEntry(SoundBank* bank);
bool BankSoundFlag0(SoundBank* bank, uint32_t sound);
void* BankSection20Item(SoundBank* bank, const BankItem8* item);
void* BankSection24Item(SoundBank* bank, const BankItem10* item);
void* BankSection24ItemB(SoundBank* bank, const BankItem10* item);
void* BankSection38Data(SoundBank* bank);

// Sound descriptor fields used by the instance-limit check.
struct SoundDesc {
    uint8_t pad_0[5];
    int8_t maxInstances_5;
    uint16_t flags_6;  // 0x10 = steal quietest, 0x20 = steal oldest (0x08: limited, no stealing)
};
namespace hand { struct SoundInstance; }
// True if another instance of `sound` may start; when the limit is reached and the sound
// allows stealing, *victim receives the instance to replace.
bool CheckSoundInstanceLimit(const SoundDesc* sound, bool includeChildren, hand::SoundInstance** victim);
namespace hand { struct SoundParams; }
// Starts sound `index` of `bank` as a new block-sound instance (voice group `group`, volume
// 0..1, pan 0..359, user word at +0x21C): honours the sound's "stop others" (0x2),
// instance-limit (0x8) flags, applies `params` and activates it on its first grain.
// Returns the instance handle, 0 on failure.
uint32_t PlayBankSound(SoundBank* bank, int32_t index, int8_t group, float volume, uint32_t pan,
                       const hand::SoundParams* params, uint32_t userData);

// Grain list of a bank item: count byte at +4, 8-byte grains in section 0x20.
struct GrainList {
    uint8_t field_0;
    int8_t group_1;  // voice group of the sound's voices / streams
    uint8_t pad_2[2];
    uint8_t count_4;
    uint8_t pad_5[3];
    uint32_t offset_8;
};
// Index of the first grain of type 0x2D, or -1.
int32_t FindGrainType2D(SoundBank* bank, const GrainList* list);
namespace hand { struct SoundInstance; }
int32_t FindGrainType2BInInstance(hand::SoundInstance* s);

// Registers a .bnk image in memory (RegisterBankInMemory) / the public, checked entry.
SoundBank* RegisterBankInMemory(void* file);
SoundBank* SndBankLoadFromMem(void* file);
extern uint32_t g_lastBankLoadError;  // 0x011D71B4
extern void** g_loadedBankTable;  // 0x00F8E340
extern uint32_t g_loadedBankSlots;  // NOTE: 0x011D71B8
// Frees the unloaded banks whose free delay has passed (see g_lockedBankList).
void FreeUnloadedBanks();
// Unlinks a bank from its loaded chain after stopping its sounds.
void SndUnloadBank(SoundBank* bank);
// Public unload: unlinks the bank and queues it on g_lockedBankList for a deferred free.
void SndUnloadBankDeferred(SoundBank* bank);

// Clears the "holds a voice-allocation lock" flag (0x2000) of every sound in the bank,
// releasing one allocation lock per flagged sound; optionally queues a refresh of all voices.
bool ReleaseBankSoundLocks(SoundBank* bank, bool refresh);

}  // namespace snd

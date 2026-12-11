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

extern void** g_loadedBankTable;  // 0x00F8E340

}  // namespace snd

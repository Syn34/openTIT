#include "middleware/audio/SndBank.h"

#include "middleware/audio/SndGlobals.h"
#include "middleware/audio/SndHandles.h"
#include "middleware/audio/SndLog.h"
#include "middleware/audio/SndRound8.h"
#include "middleware/audio/SndVoices.h"

namespace snd {

void** g_loadedBankTable = nullptr;

namespace {
void InvalidParameter(int line) { ErrorPrintf("%s(%d) : Invalid parameter.\n", "src/common/blocksnd.cpp", line); }

uint8_t* At(SoundBank* bank, uint32_t offset) { return reinterpret_cast<uint8_t*>(bank) + offset; }

// Resolve one header offset, reporting a null bank with the caller's line number.
void* Section(SoundBank* bank, uint32_t SoundBank::*offset, int line) {
    if (!bank) {
        InvalidParameter(line);
        return nullptr;
    }
    return At(bank, bank->*offset);
}
}  // namespace

// @func 0x006D8098 BankSoundTable
void* BankSoundTable(SoundBank* bank) { return Section(bank, &SoundBank::soundTableOffset_1C, 0x23C); }
// @func 0x006D8B64 BankSection34
void* BankSection34(SoundBank* bank) { return Section(bank, &SoundBank::section34Offset_34, 0x2E3); }
// @func 0x006D8018 BankSection38
void* BankSection38(SoundBank* bank) { return Section(bank, &SoundBank::section38Offset_38, 0x304); }
// @func 0x006D8BE4 BankSection3C
void* BankSection3C(SoundBank* bank) { return Section(bank, &SoundBank::section3COffset_3C, 0x325); }

// @func 0x006D89E4 BankLoadedEntry
void* BankLoadedEntry(SoundBank* bank) {
    if (!bank) {
        InvalidParameter(0x346);
        return nullptr;
    }
    if (bank->bankIndex_30 == 0) return nullptr;
    return g_loadedBankTable[bank->bankIndex_30 - 1];
}

// Sound entries are 12 bytes; bit 0 of the halfword at +6 is a per-sound flag.
// @func 0x006D811C BankSoundFlag0
bool BankSoundFlag0(SoundBank* bank, uint32_t sound) {
    if (!bank) {
        InvalidParameter(0x23C);
        return false;
    }
    struct SoundEntry {
        uint8_t pad[6];
        uint16_t flags;
        uint32_t field_8;
    };
    const SoundEntry* table = static_cast<const SoundEntry*>(BankSoundTable(bank));
    return (table[sound].flags & 1) != 0;
}

// @func 0x006D883C ReleaseBankSoundLocks
bool ReleaseBankSoundLocks(SoundBank* bank, bool refresh) {
    struct CountView {
        uint8_t pad[0x16];
        int16_t soundCount;
    };
    struct SoundEntry {
        uint8_t pad[6];
        uint16_t flags;
        uint32_t field_8;
    };
    constexpr uint16_t kHoldsAllocLock = 0x2000;
    const int count = reinterpret_cast<const CountView*>(bank)->soundCount;
    bool released = false;
    for (int i = 0; i < count; ++i) {
        auto* table = static_cast<SoundEntry*>(BankSoundTable(bank));
        if (!(table[i].flags & kHoldsAllocLock)) continue;
        released = true;
        table[i].flags &= ~kHoldsAllocLock;
        UnlockVoiceAllocation();
    }
    if (released && refresh) voice::QueueUpdateAAll();
    return released;
}

// @func 0x006D83B0 BankSection20Item
void* BankSection20Item(SoundBank* bank, const BankItem8* item) {
    if (!item || !bank) {
        InvalidParameter(item ? 0x25D : 0x27F);
        return nullptr;
    }
    return At(bank, bank->section20Offset_20 + item->offset_8);
}

// @func 0x006D8A84 BankSection24Item
void* BankSection24Item(SoundBank* bank, const BankItem10* item) {
    if (!item || !bank) {
        InvalidParameter(item ? 0x2A0 : 0x2C2);
        return nullptr;
    }
    return At(bank, bank->section24Offset_24 + item->offset_10);
}

// Second copy of the same lookup used by another caller (different assert lines).
// @func 0x006D8C64 BankSection24ItemB
void* BankSection24ItemB(SoundBank* bank, const BankItem10* item) {
    if (!item || !bank) {
        InvalidParameter(item ? 0x2A0 : 0x36B);
        return nullptr;
    }
    return At(bank, bank->section24Offset_24 + item->offset_10);
}

// Section 0x38 starts with its own offset (at +8) to its data block.
// @func 0x006D8D44 BankSection38Data
void* BankSection38Data(SoundBank* bank) {
    if (!bank) {
        InvalidParameter(0x38B);
        return nullptr;
    }
    BankItem8* section = static_cast<BankItem8*>(Section(bank, &SoundBank::section38Offset_38, 0x304));
    return reinterpret_cast<uint8_t*>(section) + section->offset_8;
}

// @func 0x006D81C0 CheckSoundInstanceLimit
bool CheckSoundInstanceLimit(const SoundDesc* sound, bool includeChildren, hand::SoundInstance** victim) {
    if (!sound || !victim) {
        InvalidParameter(0xB2);
        return false;
    }
    *victim = nullptr;
    if (!(sound->flags_6 & 0x38) || sound->maxInstances_5 == 0) return false;
    const bool stealQuietest = sound->flags_6 & 0x10;
    const bool stealOldest = sound->flags_6 & 0x20;
    auto loudness = [](const hand::SoundInstance* s) { return s->volume_120 * s->field_128 * s->positional_168.gain_68; };

    r8::ApiSynthLock();
    hand::SoundInstance* best = nullptr;
    int count = 0;
    for (auto* s = reinterpret_cast<hand::SoundInstance*>(GetFirstHandler()); s; s = s->nextActive_224) {
        if (hand::HandleType(s->handle_0) != 5) continue;
        const bool matches = s->sound_54 == sound || (includeChildren && s->parentSound_244 == sound);
        if (!matches || (s->flags_4 & 0x80)) continue;
        ++count;
        if (!stealQuietest && !stealOldest) continue;
        if (!best || (stealQuietest ? loudness(s) < loudness(best) : s->startTick_C < best->startTick_C))
            best = s;
    }
    if (count < sound->maxInstances_5) {
        r8::ApiSynthUnlock();
        return true;
    }
    if (best) *victim = best;
    r8::ApiSynthUnlock();
    return best != nullptr;
}

// @func 0x006D86A4 FindGrainType2D
int32_t FindGrainType2D(SoundBank* bank, const GrainList* list) {
    if (!list) {
        InvalidParameter(0x19A);
        return 0;
    }
    if (!bank) {
        InvalidParameter(0x25D);
        return -1;
    }
    const uint8_t* grains = At(bank, bank->section20Offset_20 + list->offset_8);
    for (int i = 0; i < list->count_4; ++i)
        if (grains[i * 8] == 0x2D) return i;
    return -1;
}

// @func 0x006D8494 FindGrainType2BInInstance
// For a running block sound (handle type 5): index of its first type 0x2B grain, or -1
// when there is none, it is the last grain, or the sound has finished (no grain running
// and no voices left).
int32_t FindGrainType2BInInstance(hand::SoundInstance* s) {
    if (!s || hand::HandleType(s->handle_0) != 5) {
        InvalidParameter(0x10D);
        return 0;
    }
    if (s->grain_236 < 0) {
        bool anyVoices = false;
        for (int i = 0; i < voice::VoiceMaskWords(); ++i) anyVoices |= s->voiceBits_14[i] != 0;
        if (!anyVoices) return -1;
    }
    const auto* list = static_cast<const GrainList*>(s->sound_54);
    auto* bank = static_cast<SoundBank*>(s->bank_240);
    if (!list || !bank) {
        InvalidParameter(!list ? 0x137 : 0x25D);
        return 0;
    }
    const uint8_t* grains = At(bank, bank->section20Offset_20 + list->offset_8);
    for (int i = 0; i < list->count_4; ++i) {
        if (grains[i * 8] != 0x2B) continue;
        return i == list->count_4 - 1 ? -1 : i;
    }
    return -1;
}

}  // namespace snd

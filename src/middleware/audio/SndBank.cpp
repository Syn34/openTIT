#include "middleware/audio/SndBank.h"
#include "middleware/audio/SndThreads.h"

#include "middleware/audio/SndApi.h"
#include "middleware/audio/SndGlobals.h"
#include "middleware/audio/SndHandles.h"
#include "middleware/audio/SndLog.h"
#include "middleware/audio/SndRound8.h"
#include "middleware/audio/SndVoices.h"
#include "middleware/audio/SndRound26.h"

#include <cstdio>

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

uint32_t g_loadedBankSlots = 0;  // NOTE: 0x011D71B8, capacity of g_loadedBankTable

namespace {
// Fields of the bank header used when a bank's memory is given back.
struct BankFreeView {
    uint32_t magic_0;
    uint32_t version_4;
    uint32_t flags_8;   // 0x20: the memory belongs to the caller, not to the loader
    uint8_t pad_C[6];
    int16_t headerOffset_12;  // distance from the allocation start to the bank
    uint16_t freeTick_14;     // tick at which the bank was unloaded
};
constexpr uint32_t kBankFreeDelayTicks = 3;  // NOTE: the value 0x006ED9A8 returns
constexpr uint32_t kAllocationMarker = 3;    // first word of a loader allocation
}  // namespace

// @func 0x006E3F44 FreeUnloadedBanks
// Unloaded banks stay on g_lockedBankList for a few ticks so voices still reading them can
// stop. Banks whose delay has passed are unlinked and, unless their memory belongs to the
// caller, handed back to the external free function. The chain is linked through the
// loaded-bank slots: a bank's slot holds the next bank, so unlinking moves the successor's
// slot index to the predecessor (and clears the predecessor's old slot).
void FreeUnloadedBanks() {
    SoundBank* bank = g_lockedBankList;
    while (bank) {
        SoundBank* const next = static_cast<SoundBank*>(BankLoadedEntry(bank));
        auto* view = reinterpret_cast<BankFreeView*>(bank);
        const uint16_t now = static_cast<uint16_t>(r8::GetGlobalWord());
        const uint16_t elapsed = static_cast<uint16_t>(now - view->freeTick_14);
        if (elapsed >= kBankFreeDelayTicks && g_lockedBankList) {
            SoundBank* prev = nullptr;
            SoundBank* b = g_lockedBankList;
            while (b && b != bank) {
                prev = b;
                b = static_cast<SoundBank*>(BankLoadedEntry(b));
            }
            if (b == bank) {
                r8::ApiSynthLock();
                if (!prev) {
                    g_lockedBankList = next;
                } else {
                    const uint32_t oldSlot = prev->bankIndex_30;
                    if (oldSlot != 0 && oldSlot <= g_loadedBankSlots) g_loadedBankTable[oldSlot - 1] = nullptr;
                    prev->bankIndex_30 = bank->bankIndex_30;
                }
                if (!(view->flags_8 & 0x20)) {
                    auto* start = reinterpret_cast<uint8_t*>(bank) - view->headerOffset_12;
                    if (*reinterpret_cast<uint32_t*>(start) != kAllocationMarker) {
                        start = reinterpret_cast<uint8_t*>(reinterpret_cast<uintptr_t>(start) & ~uintptr_t(0xF));
                        if (*reinterpret_cast<uint32_t*>(start) != kAllocationMarker)
                            ErrorPrintf("%s(%d) : Unable to find start of bank in memory. Handle %x\n",
                                        "src/common/loader.cpp", 0x2E6, bank);
                    }
                    g_externalFree(start);
                }
                r8::ApiSynthUnlock();
            }
        }
        bank = next;
    }
}

// @func 0x006E3954 SndUnloadBank
// Takes a bank out of its loaded chain (native banks: g_bankList, others the first-loaded
// chain) after stopping every sound it plays. A native bank also records the unload tick
// and gives back its voice-allocation locks.
void SndUnloadBank(SoundBank* bank) {
    if (!bank) return;
    constexpr uint32_t kNativeMagic = 0x6B6C4253;  // 'klBS'
    const bool native = *reinterpret_cast<const uint32_t*>(bank) == kNativeMagic;
    SoundBank*& head = native ? g_bankList : r8::g_firstLoadedBank;
    SoundBank* prev = nullptr;
    SoundBank* b = head;
    while (b && b != bank) {
        prev = b;
        b = static_cast<SoundBank*>(BankLoadedEntry(b));
    }
    if (b != bank) return;
    api::SndStopAllSoundsInBank(bank, 1);
    if (native) {
        reinterpret_cast<BankFreeView*>(bank)->freeTick_14 = static_cast<uint16_t>(r8::GetGlobalWord());
        ReleaseBankSoundLocks(bank, true);
    }
    r8::ApiSynthLock();
    if (!prev) {
        head = static_cast<SoundBank*>(BankLoadedEntry(bank));
    } else {
        const uint32_t oldSlot = prev->bankIndex_30;
        if (oldSlot != 0 && oldSlot <= g_loadedBankSlots) g_loadedBankTable[oldSlot - 1] = nullptr;
        prev->bankIndex_30 = bank->bankIndex_30;
    }
    r8::ApiSynthUnlock();
}

// @func 0x006E3B78 SndUnloadBankDeferred
// Unloads a native bank: it leaves g_bankList (see SndUnloadBank) and joins the end of
// g_lockedBankList, where FreeUnloadedBanks gives its memory back a few ticks later. The
// chain link to it takes a free loaded-bank slot.
void SndUnloadBankDeferred(SoundBank* bank) {
    const char* const kLoader = "src/common/loader.cpp";
    SoundBank* b = (bank && bank != reinterpret_cast<SoundBank*>(-1)) ? g_bankList : nullptr;
    while (b && b != bank) b = static_cast<SoundBank*>(BankLoadedEntry(b));
    if (!b) {
        ErrorPrintf("%s(%d) : Attempt to unload unloaded block handle %x.\n", kLoader, 0x28A, bank);
        return;
    }
    r8::ApiSynthLock();
    if (reinterpret_cast<const BankFreeView*>(bank)->flags_8 & 0x400) {
        ErrorPrintf("%s(%d) : ERROR: Attempt to unload a block that is being relocated. %x.\n", kLoader, 0x292, bank);
        r8::ApiSynthUnlock();
        return;
    }
    SndUnloadBank(bank);

    bank->bankIndex_30 = 0;
    if (!g_lockedBankList) {
        g_lockedBankList = bank;
    } else {
        SoundBank* last = g_lockedBankList;
        while (last->bankIndex_30 != 0) last = static_cast<SoundBank*>(BankLoadedEntry(last));
        uint32_t slot = 0;
        while (slot < g_loadedBankSlots && g_loadedBankTable[slot]) ++slot;
        if (slot < g_loadedBankSlots) {
            g_loadedBankTable[slot] = bank;
            last->bankIndex_30 = slot + 1;
        } else {
            ErrorPrintf("Warning : Ran out of SCREAM bank reference tokens!  Increase the maxBanks value at SCREAM init time to fix.\n");
            last->bankIndex_30 = 0;
        }
    }
    r8::ApiSynthUnlock();
}

namespace {
struct BankLoadView {   // bank block as the in-memory loader sets it up
    uint32_t magic_0;
    uint32_t version_4;
    uint32_t flags_8;   // 1: already set up, 0x20: caller-owned memory, 8: cleared once listed
    uint8_t pad_C[0x24 - 0xC];
    uint32_t dataSize_24;
};
struct BankFileHeader {  // .bnk file as found in memory
    uint32_t version_0;  // 1 or 3
    uint32_t pad_4;
    uint32_t bankOffset_8;
    uint32_t pad_C;
    uint32_t fileSize_10;
};
}  // namespace

uint32_t g_lastBankLoadError = 0;  // 0x011D71B4

// @func 0x006E35B0 RegisterBankInMemory
// Sets up the bank found in a .bnk file image and appends it to g_bankList (taking a
// loaded-bank slot for the chain link). Null for an unknown file version.
SoundBank* RegisterBankInMemory(void* file) {
    auto* header = static_cast<const BankFileHeader*>(file);
    if (header->version_0 != 1 && header->version_0 != 3) {
        ErrorPrintf("%s(%d) : Invalid .bnk file.\n", "src/common/loader.cpp", 0x1A9);
        g_lastBankLoadError = 0x107;
        return nullptr;
    }
    auto* bank = reinterpret_cast<SoundBank*>(static_cast<uint8_t*>(file) + header->bankOffset_8);
    auto* view = reinterpret_cast<BankLoadView*>(bank);
    const bool fresh = !(view->flags_8 & 1);
    if (fresh) {
        view->flags_8 |= 0x21;
        view->dataSize_24 = header->fileSize_10 - header->bankOffset_8;
    }
    r8::ApiSynthLock();
    bank->bankIndex_30 = 0;
    if (!g_bankList) {
        g_bankList = bank;
    } else {
        SoundBank* last = g_bankList;
        while (last->bankIndex_30 != 0) last = static_cast<SoundBank*>(BankLoadedEntry(last));
        uint32_t slot = 0;
        while (slot < g_loadedBankSlots && g_loadedBankTable[slot]) ++slot;
        if (slot < g_loadedBankSlots) {
            g_loadedBankTable[slot] = bank;
            last->bankIndex_30 = slot + 1;
        } else {
            ErrorPrintf("Warning : Ran out of SCREAM bank reference tokens!  Increase the maxBanks value at SCREAM "
                        "init time to fix.\n");
            last->bankIndex_30 = 0;
        }
    }
    r8::ApiSynthUnlock();
    if (fresh) view->flags_8 &= ~8u;
    return bank;
}

// @func 0x006D5770 snd_BankLoadFromMemEx
// Public entry: registers a bank image already in memory (16-byte aligned).
SoundBank* SndBankLoadFromMem(void* file) {
    if (!file) {
        ErrorPrintf("%s(%d) : Invalid parameter.\n", "src/common/api.cpp", 0xC3C);
        return nullptr;
    }
    if (snd::IsSoundSystemReady()) {
        ErrorPrintf("snd_BankLoadFromMemEx(): Banks cannot be loaded or unloaded when a bank relocation is in progress!\n");
        return nullptr;
    }
    g_lastBankLoadError = 0;
    if (reinterpret_cast<uintptr_t>(file) & 0xF) {
        ErrorPrintf("snd_BankLoadFromMemEx(): Bank address (0x%p) is not 16-byte aligned!\n", file);
        g_lastBankLoadError = 0x103;
        return nullptr;
    }
    return RegisterBankInMemory(file);
}

}  // namespace snd

namespace snd {

// @func 0x006D8E28 PlayBankSound
uint32_t PlayBankSound(SoundBank* bank, int32_t index, int8_t group, float volume, uint32_t pan,
                       const hand::SoundParams* params, uint32_t userData) {
    if (!bank || index < 0 || index >= reinterpret_cast<const api::BankHeader*>(bank)->soundCount_16 || volume > 1.0f || volume < 0.0f ||
        pan > 359 || !params) {
        InvalidParameter(0x49E);
        return 0;
    }
    auto* sound = reinterpret_cast<SoundDesc*>(static_cast<uint8_t*>(BankSoundTable(bank)) + index * 12);
    const auto* grains = reinterpret_cast<const GrainList*>(sound);
    if (grains->count_4 == 0) {
        char bankName[9] = "Unknown";
        char soundName[128] = "Unknown";
        if (reinterpret_cast<const api::BankHeader*>(bank)->flags_8 & 0x100)
            std::snprintf(bankName, 8, "%s", static_cast<const char*>(BankSection38Data(bank)));
        api::GetSoundName(bank, static_cast<int16_t>(index), soundName);
        ErrorPrintf("%s(%d) : Attempt to play sound with no grains. (Bank: \"%s\", Sound: \"%s\")\n",
                    "src/common/blocksnd.cpp", 0x4B3, bankName, soundName);
        return 0;
    }

    r8::ApiSynthLock();
    if (reinterpret_cast<const api::BankHeader*>(bank)->flags_8 & 0x400) {  // NOTE: bank is being unloaded
        r8::ApiSynthUnlock();
        return 0;
    }
    if (sound->flags_6 & 0x2) r26::StopAllInstancesOfSound(sound, 0, 1);
    const uint32_t instanceFlags = (sound->flags_6 & 0x4) ? 0x10000u : 0u;
    if (sound->flags_6 & 0x8) {
        hand::SoundInstance* victim = nullptr;
        if (!CheckSoundInstanceLimit(sound, !(params->mask & 0x80000000u), &victim)) {
            r8::ApiSynthUnlock();
            return 0;
        }
        if (victim) r26::StopInstance(victim, 1, 0, 1);
    }
    hand::SoundInstance* s = hand::AllocateInstance(hand::g_blockSounds, 0x100, 5, sizeof(hand::SoundInstance), sound, instanceFlags,
                                                    volume, pan, group);
    if (!s) {
        r8::ApiSynthUnlock();
        return 0;
    }
    s->grainFlags_23E = 0;
    hand::ApplySoundParams(s, params);

    const uint8_t* firstGrain = At(bank, bank->section20Offset_20 + grains->offset_8);
    s->bank_240 = bank;
    s->parentSound_244 = sound;
    s->grain_236 = 0;
    s->blockActive_238 = s->blockRemaining_23A = s->blockSkip_23C = 0;
    s->grainWait_234 = static_cast<uint16_t>(*reinterpret_cast<const uint32_t*>(firstGrain + 4) + 1);
    s->streamChild_248 = nullptr;
    if (sound->flags_6 & 0x2000) s->flags_4 |= 0x80000;
    if (sound->flags_6 & 0x4000) s->flags_4 |= 0x100000;
    s->streamUserData_21C = userData;
    hand::ActivateInstance(s);
    const uint32_t handle = s->handle_0;
    r8::ApiSynthUnlock();
    return handle;
}

}  // namespace snd

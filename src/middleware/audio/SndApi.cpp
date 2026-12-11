// 989snd public API queries/setters (src/common/api.cpp).
#include "middleware/audio/SndApi.h"

#include <cstdio>

#include "middleware/audio/SndHandles.h"
#include "middleware/audio/SndLog.h"
#include "middleware/audio/SndRound8.h"
#include "middleware/audio/SndSmall2.h"
#include "middleware/audio/SndSmall3.h"
#include "middleware/audio/SndGlobals.h"
#include "middleware/audio/SndVoices.h"
#include "middleware/audio/SndRound13.h"

namespace snd::api {

int8_t g_globalRegisters[64] = {};

namespace {

void InvalidParameter(int line) { ErrorPrintf("%s(%d) : Invalid parameter.\n", "src/common/api.cpp", line); }

BankHeader* Header(SoundBank* bank) { return reinterpret_cast<BankHeader*>(bank); }


// Non-native bank types register an operations table (FindRegisteredId keyed by magic).
struct BankTypeOps {
    int32_t (*soundFlag)(SoundBank* bank, int32_t sound);
};
struct BankTypeRecord {
    int32_t id;
    uint8_t pad_4[0x14 - 4];
    const BankTypeOps* ops_14;
};

// Sound name directory entry (section 0x38 data, 16 bytes).
struct SoundNameEntry {
    uint32_t nameOffset_0;
    uint8_t pad_4[8];
    int16_t sound_C;
    uint8_t pad_E[2];
};
struct SoundNameSection {
    uint8_t pad_0[0xC];
    uint32_t stringsOffset_C;
};

// Sound table entry (12 bytes).
struct SoundEntry {
    int8_t byte_0;
    int8_t byte_1;
    uint8_t pad_2[10];
};

// Effect slot layouts: only the header fields reset by the pool initialisers.
template <size_t Size>
struct EffectSlot {
    uint32_t pad_0;
    uint32_t field_4;
    uint32_t field_8;
    uint32_t pad_C;
    EffectUpdateFn update_10;
    uint8_t rest[Size - 0x14];
};
EffectSlot<0x28> g_effectPoolA[64];  // 0x011AEF50
EffectSlot<0x24> g_effectPoolB[64];  // 0x011AF950
EffectSlot<0x24> g_effectPoolC[64];  // 0x011B0250
EffectSlot<0x24> g_effectPoolD[64];  // 0x011B0B50

// NOTE: the per-pool update routines (0x006D7680, 0x006D7984, 0x006D7BE4, 0x006D7E80)
// are not ported yet; slots start with no callback until they are.
template <typename Pool>
void ResetPool(Pool& pool, EffectUpdateFn update) {
    for (auto& slot : pool) {
        slot.update_10 = update;
        slot.field_8 = 0;
        slot.field_4 = 0;
    }
}

}  // namespace

// @func 0x006D4518 InitParams::SetDefaults
void InitParams::SetDefaults() {
    field_0 = 4;
    field_4 = 6;
    field_8 = 10;
    tickSeconds_C = 0.0084f;
    frameSeconds_10 = 0.0167f;
    frameSeconds_14 = 0.0167f;
    scale_18 = 1.0f;
    field_1C = field_20 = field_24 = 0;
    field_5C = 0x400;
    field_60 = 0xC0;
    field_64 = 0x20;
    field_68 = field_6C = 0;
    reinterpret_cast<small3::ParamBlock*>(paramBlock_28)->SetDefaults();
}

// @func 0x006D4F94 GetGlobalRegister
int32_t GetGlobalRegister(int32_t channel) {
    if (channel < 1 || channel > 64) {
        InvalidParameter(0x480);
        return 0;
    }
    return g_globalRegisters[channel - 1];
}

// @func 0x006D5038 SetGlobalRegister
// NOTE: writes are gated by the reservation bitmap (small2::IsChannelFree) like every
// other global register write.
void SetGlobalRegister(int32_t channel, int8_t value) {
    if (channel < 1 || channel > 64) {
        InvalidParameter(0x4AF);
        return;
    }
    if (small2::IsChannelFree(channel - 1)) g_globalRegisters[channel - 1] = value;
}

// @func 0x006D50F0 SetLocalRegister
uint32_t SetLocalRegister(uint32_t handle, int32_t bus, int8_t level) {
    if (bus < 1 || bus > 4) {
        InvalidParameter(0x518);
        return 0;
    }
    uint32_t result = 0;
    r8::ApiSynthLock();
    if (hand::SoundInstance* instance = hand::GetSoundInstance(handle)) {
        instance->registers_164[bus - 1] = level;
        result = handle;
    }
    r8::ApiSynthUnlock();
    return result;
}

// @func 0x006D5B60 GetBankSoundCount
int32_t GetBankSoundCount(SoundBank* bank) {
    if (!bank) {
        InvalidParameter(0xDE2);
        return 0;
    }
    return Header(bank)->soundCount_16;
}

// @func 0x006D5BFC GetSoundName
// Copies the name of `sound` (looked up by id in the bank's name directory) into a
// 128-byte buffer. Only native banks built with names support this.
bool GetSoundName(SoundBank* bank, int16_t sound, char* out128) {
    if (!bank || !out128) {
        InvalidParameter(0xE1B);
        return false;
    }
    BankHeader* header = Header(bank);
    if (header->magic_0 != kBankMagic || !(header->flags_8 & 0x100) || sound > header->soundCount_16)
        return false;
    auto* entries = static_cast<const SoundNameEntry*>(BankSection38Data(bank));
    auto* section = static_cast<const uint8_t*>(BankSection38(bank));
    const char* strings = reinterpret_cast<const char*>(section) +
                          reinterpret_cast<const SoundNameSection*>(section)->stringsOffset_C;
    for (int i = 0; i < header->soundCount_16; ++i) {
        if (entries[i].sound_C != sound) continue;
        std::snprintf(out128, 0x7F, "%s", strings + entries[i].nameOffset_0);
        out128[0x7F] = '\0';
        return true;
    }
    return false;
}

// @func 0x006D63B4 GetSoundFlag
int32_t GetSoundFlag(SoundBank* bank, int16_t sound) {
    if (!bank || sound < 0) {
        InvalidParameter(0x1262);
        return 0;
    }
    if (Header(bank)->magic_0 == kBankMagic) return BankSoundFlag0(bank, sound);
    auto* type = reinterpret_cast<BankTypeRecord*>(small3::FindRegisteredId(static_cast<int32_t>(Header(bank)->magic_0)));
    if (!type || !type->ops_14) return 0;
    return type->ops_14->soundFlag(bank, sound);
}

// @func 0x006D66F4 GetSoundByte1
// NOTE: second byte of the 12-byte sound entry (likely the sound's priority/type).
int32_t GetSoundByte1(SoundBank* bank, int16_t sound) {
    if (!bank || sound < 0) {
        InvalidParameter(0x148C);
        return -1;
    }
    if (sound >= Header(bank)->soundCount_16) return -1;
    return static_cast<const SoundEntry*>(BankSoundTable(bank))[sound].byte_1;
}

// @func 0x006D67C0 GetSoundExtraRecord
// Address of the sound's 0x30-byte extra record in section 0x3C (native banks only).
void* GetSoundExtraRecord(SoundBank* bank, int16_t sound) {
    if (!bank || sound < 0) {
        InvalidParameter(0x151C);
        return nullptr;
    }
    BankHeader* header = Header(bank);
    if (header->magic_0 != kBankMagic || sound >= header->soundCount_16 || !(header->flags_8 & 0x200))
        return nullptr;
    return static_cast<uint8_t*>(BankSection3C(bank)) + sound * 0x30;
}

// @func 0x006DBAC8 WrapDegrees
// NOTE: lives with the 3D positioning code in the original; kept here as a shared helper.
int16_t WrapDegrees(int16_t degrees) {
    int16_t r = static_cast<int16_t>(degrees % 360);
    return r < 0 ? static_cast<int16_t>(r + 360) : r;
}

// @func 0x006D7588 ResetEffectPoolA
void ResetEffectPoolA() { ResetPool(g_effectPoolA, nullptr); }
// @func 0x006D78B0 ResetEffectPoolB
void ResetEffectPoolB() { ResetPool(g_effectPoolB, nullptr); }
// @func 0x006D7B10 ResetEffectPoolC
void ResetEffectPoolC() { ResetPool(g_effectPoolC, nullptr); }
// @func 0x006D7DAC ResetEffectPoolD
void ResetEffectPoolD() { ResetPool(g_effectPoolD, nullptr); }

namespace {
// NOTE: upper bound for group parameter values (0x011D886C); its producer is not ported.
int32_t g_groupParamLimit = 0x7FFFFFFF;

template <typename Fn>
void ForEachSoundInGroups(uint32_t groupMask, Fn fn) {
    for (auto* s = reinterpret_cast<hand::SoundInstance*>(GetFirstHandler()); s; s = s->nextActive_224)
        if (groupMask & (1u << s->group_10)) fn(s);
}
}  // namespace

// @func 0x006D530C snd_PauseGroups
void PauseGroups(uint32_t groupMask) {
    if (!groupMask) {
        InvalidParameter(0x715);
        return;
    }
    r8::ApiSynthLock();
    voice::PauseGroups(groupMask);
    ForEachSoundInGroups(groupMask, [](hand::SoundInstance* s) { hand::PauseInstance(s, true, 4); });
    r8::ApiSynthUnlock();
}

// @func 0x006D53F0 snd_ContinueGroups
void ContinueGroups(uint32_t groupMask) {
    if (!groupMask) {
        InvalidParameter(0x75D);
        return;
    }
    r8::ApiSynthLock();
    voice::UnpauseGroups(groupMask);
    ForEachSoundInGroups(groupMask, [](hand::SoundInstance* s) { hand::UnpauseInstance(s, true, 4); });
    r8::ApiSynthUnlock();
}

// @func 0x006D54D4 snd_SetGroupParam
void SetGroupParam(int32_t group, int32_t value) {
    if (group < 0 || group >= 32 || value <= -2 || value >= g_groupParamLimit) {
        InvalidParameter(0x906);
        return;
    }
    voice::SetGroupParam(group, value);
}

// @func 0x006D7358 snd_GetVoiceHandle
uint32_t GetVoiceHandle(uint32_t index) {
    if (index > 8) {
        InvalidParameter(0x1B74);
        return 0;
    }
    return r13::VoiceHandleForIndex(index);
}

// @func 0x006D65F0 SoundHasGrain2D
bool SoundHasGrain2D(SoundBank* bank, int16_t sound) {
    if (!bank || sound < 0) {
        InvalidParameter(0x1365);
        return false;
    }
    BankHeader* header = Header(bank);
    if (header->magic_0 != kBankMagic || sound >= header->soundCount_16) return false;
    const auto* entries = static_cast<const uint8_t*>(BankSoundTable(bank));
    return FindGrainType2D(bank, reinterpret_cast<const GrainList*>(entries + sound * 12)) >= 0;
}

}  // namespace snd::api

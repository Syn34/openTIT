// 989snd public API queries/setters (src/common/api.cpp).
#include "middleware/audio/SndApi.h"

#include <algorithm>
#include <cstdio>
#include <cstring>

#include "middleware/audio/SndHandles.h"
#include "middleware/audio/SndLog.h"
#include "middleware/audio/SndRound8.h"
#include "middleware/audio/SndSmall2.h"
#include "middleware/audio/SndSmall3.h"
#include "middleware/audio/SndGlobals.h"
#include "middleware/audio/SndVoices.h"
#include "middleware/audio/SndRound13.h"
#include "middleware/audio/SndRound16.h"
#include "middleware/audio/SndRound26.h"
#include "middleware/audio/SndBank.h"
#include "middleware/audio/SndThreads.h"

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
    uint32_t hash_4;        // FNV-1 hash of the name (see HashSoundName)
    int16_t bucketHead_8;   // first entry of hash bucket <this index>
    int16_t next_A;         // next entry in the same bucket, -1 at the end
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

// Effect slots are instance attachments (see hand::Attachment) that the voice update calls
// every tick through update_10 until the effect finishes.
struct EffectHeader {
    uint32_t kindBits_0;
    uint32_t field_4;
    uint32_t field_8;
    void* next_C;
    EffectUpdateFn update_10;
};
// Auto-pan: moves the pan angle (degrees, wrapping at 360) from `start` towards `target`.
struct AutoPanEffect : EffectHeader {
    float step_14;
    float start_18;
    float target_1C;
    float current_20;
    uint32_t flags_24;  // bit 0: result when done, bit 2: turn the other way, bit 5: whole tree
};
// Linear ramp of one instance value towards `target` by `step` per update
// (pitch bend, pitch, volume).
struct RampEffect : EffectHeader {
    float step_14;
    float field_18;
    float target_1C;
    uint32_t flags_20;  // bit 0: result when done, bit 5: whole tree
};
constexpr uint32_t kEffectDoneResult = 1u << 0;
constexpr uint32_t kEffectReverse = 1u << 2;
constexpr uint32_t kEffectWholeTree = 1u << 5;

AutoPanEffect g_effectPoolA[64];  // 0x011AEF50
RampEffect g_effectPoolB[64];     // 0x011AF950
RampEffect g_effectPoolC[64];     // 0x011B0250
RampEffect g_effectPoolD[64];     // 0x011B0B50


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

// @func 0x006D68B8 SndAutoPan
// Pans a playing sound (bit 5 of `flags`: the tree pan) to `targetDeg` (0..359) over
// `seconds`, clockwise unless flag bit 2 (or, with bit 3, whichever way is shorter). Zero
// time applies it at once; flag bit 0 then also stops the sound. With a pan already
// running, flag bit 1 sends it back to where it started. Returns the handle, 0 when it no
// longer resolves or for bad arguments.
uint32_t SndAutoPan(uint32_t handle, uint32_t targetDeg, float seconds, uint32_t flags) {
    constexpr uint32_t kShortestWay = 1u << 3;
    if (targetDeg > 359 || ((flags & kEffectReverse) && (flags & kShortestWay))) {
        InvalidParameter(0x1683);
        InvalidParameter(0x1684);
        return 0;
    }
    r8::ApiSynthLock();
    hand::SoundInstance* instance = hand::GetSoundInstance(handle);
    if (!instance) {
        r8::ApiSynthUnlock();
        return 0;
    }
    if (instance->field_12C & 0x80000000) {
        ErrorPrintf("%s(%d) : Unable to pan from SND_PAN_TO_SPEAKER.\n", "src/common/api.cpp", 0x1697);
        r8::ApiSynthUnlock();
        return handle;
    }
    const bool tree = (flags & kEffectWholeTree) != 0;
    auto applyNow = [&] {
        if (tree) {
            hand::SetTreeField138(instance, static_cast<int32_t>(targetDeg));
            hand::QueueTreeUpdate(instance);
        } else {
            hand::SoundParams params{};
            params.field_0 = 0xDC;  // size member
            params.mask = hand::SoundParams::kField12C;
            params.field_14 = static_cast<int32_t>(targetDeg);
            SndSetSoundParams(handle, &params);
        }
        if (flags & kEffectDoneResult) {
            r8::ApiSynthLock();
            if (hand::SoundInstance* again = hand::GetSoundInstance(handle)) r26::StopInstance(again, 1, 0, 0);
            r8::ApiSynthUnlock();
        }
    };
    if (seconds <= 0.0f) {
        applyNow();
        r8::ApiSynthUnlock();
        return handle;
    }
    auto* pan = reinterpret_cast<AutoPanEffect*>(hand::FindAttachment(instance, 4));
    if (pan && (flags & 2)) {
        // Send the running pan back to its start.
        const float start = pan->start_18;
        pan->target_1C = start;
        pan->start_18 = pan->current_20;
        pan->step_14 = -pan->step_14;
        pan->flags_24 ^= kEffectReverse;
        r8::ApiSynthUnlock();
        return handle;
    }
    if (!pan) {
        pan = static_cast<AutoPanEffect*>(hand::ClaimFreeRecord(g_effectPoolA, 64, sizeof(AutoPanEffect)));
        if (!pan) {
            applyNow();
            ErrorPrintf("%s(%d) : Insufficient effect resources.\n", "src/common/api.cpp", 0x16CF);
            r8::ApiSynthUnlock();
            return handle;
        }
        hand::AppendAttachment(instance, reinterpret_cast<hand::Attachment*>(pan));
    }
    const uint32_t from = static_cast<uint32_t>(tree ? instance->field_138 : instance->field_12C);
    const uint32_t clockwise = from > targetDeg ? 360 - (from - targetDeg) : targetDeg - from;
    const uint32_t counter = from < targetDeg ? 360 - (targetDeg - from) : from - targetDeg;
    if ((flags & kShortestWay) && counter < clockwise) flags |= kEffectReverse;
    pan->kindBits_0 |= 4;
    pan->start_18 = static_cast<float>(from);
    pan->current_20 = static_cast<float>(from);
    pan->target_1C = static_cast<float>(targetDeg);
    pan->flags_24 = flags;
    const float distance = (flags & kEffectReverse) ? -static_cast<float>(counter) : static_cast<float>(clockwise);
    pan->step_14 = distance / (seconds * 240.0f);  // 240 updates per second
    r8::ApiSynthUnlock();
    return handle;
}

// @func 0x006D6DB8 SndAutoVolume
// Ramps a playing sound's volume (bit 5 of `flags`: the tree volume factor) to `target`
// (0..1) over `seconds`. Zero time applies it at once; flag bit 0 then also stops the
// sound. With a ramp already running, flag bit 1 turns it back the other way instead.
// Returns the handle, 0 when it no longer resolves.
uint32_t SndAutoVolume(uint32_t handle, float target, float seconds, uint32_t flags) {
    if (target < 0.0f || target > 1.0f) {
        InvalidParameter(0x1880);
        InvalidParameter(0x1881);
        return 0;
    }
    r8::ApiSynthLock();
    hand::SoundInstance* instance = hand::GetSoundInstance(handle);
    if (!instance) {
        r8::ApiSynthUnlock();
        return 0;
    }
    const bool tree = (flags & kEffectWholeTree) != 0;
    auto applyNow = [&] {
        if (tree) {
            hand::SetTreeField128(instance, target);
            hand::QueueTreeVolumeUpdate(instance);
        } else {
            hand::SoundParams params{};
            params.field_0 = 0xDC;  // size member
            params.mask = hand::SoundParams::kVolume;
            params.volume = target;
            SndSetSoundParams(handle, &params);
        }
        if (flags & kEffectDoneResult) {
            r8::ApiSynthLock();
            if (hand::SoundInstance* again = hand::GetSoundInstance(handle)) r26::StopInstance(again, 1, 0, 0);
            r8::ApiSynthUnlock();
        }
    };
    if (seconds <= 0.0f) {
        if (hand::FindAttachment(instance, 2)) hand::RemoveAttachment(instance, 2);
        applyNow();
        r8::ApiSynthUnlock();
        return handle;
    }
    auto* ramp = reinterpret_cast<RampEffect*>(hand::FindAttachment(instance, 2));
    if (ramp && (flags & 2)) {
        // Reverse the running ramp.
        const float from = ramp->field_18;
        ramp->field_18 = ramp->target_1C;
        ramp->target_1C = from;
        ramp->step_14 = -ramp->step_14;
        r8::ApiSynthUnlock();
        return handle;
    }
    if (!ramp) {
        ramp = static_cast<RampEffect*>(hand::ClaimFreeRecord(g_effectPoolD, 64, sizeof(RampEffect)));
        if (!ramp) {
            applyNow();
            ErrorPrintf("%s(%d) : Insufficient effect resources.\n", "src/common/api.cpp", 0x18C9);
            r8::ApiSynthUnlock();
            return handle;
        }
        hand::AppendAttachment(instance, reinterpret_cast<hand::Attachment*>(ramp));
    }
    ramp->kindBits_0 |= 2;
    const float current = tree ? instance->field_128 : instance->volume_120;
    ramp->step_14 = (target - current) / (seconds * 240.0f);  // 240 updates per second
    ramp->field_18 = current;
    ramp->target_1C = target;
    ramp->flags_20 = flags;
    r8::ApiSynthUnlock();
    return handle;
}

// @func 0x006D59C4 snd_UnloadBank
// Unloads a bank. A native block bank ('klBS') is unloaded through the deferred path; with
// `wait` the call then polls (every ~5 ms) until the bank is gone. Other banks are unloaded
// at once under the synth lock. Returns 1 on success.
int32_t SndUnloadBankApi(SoundBank* bank, int32_t wait) {
    if (!bank || bank == reinterpret_cast<SoundBank*>(intptr_t(-1))) {
        InvalidParameter(0xD61);
        ErrorPrintf("%s(%d) : Attempt to unload invalid bank handle %x.\n", "src/common/api.cpp", 0xD68,
                    uint32_t(uintptr_t(bank)));
        return 0;
    }
    if (snd::IsSoundSystemReady()) {
        ErrorPrintf("snd_UnloadBank(): Banks cannot be loaded or unloaded when a bank relocation is in progress!\n");
        return 0;
    }
    if (Header(bank)->magic_0 == kBankMagic) {
        SndUnloadBankDeferred(bank);
        if (wait)
            while (!IsUnknownBank(bank)) small2::SleepMicroseconds(5333);
        return 1;
    }
    if (!r8::IsBankLoaded(bank)) {
        ErrorPrintf("%s(%d) : Attempt to unload unloaded bank handle %x.\n", "src/common/api.cpp", 0xD86,
                    uint32_t(uintptr_t(bank)));
        return 0;
    }
    r8::ApiSynthLock();
    SndUnloadBank(bank);
    r8::ApiSynthUnlock();
    return 1;
}

// @func 0x006E4150 SndUnloadAllBanks
// Unloads every loaded bank (waiting for each), then every bank still being unloaded.
void SndUnloadAllBanks() {
    while (r8::g_firstLoadedBank) SndUnloadBankApi(r8::g_firstLoadedBank, 1);
    while (g_bankList) SndUnloadBankDeferred(g_bankList);
}

// @func 0x006D586C SndStopAllSoundsInBank
// Stops every playing instance of every sound in the bank.
void SndStopAllSoundsInBank(SoundBank* bank, int32_t silence) {
    if (!bank) {
        InvalidParameter(0xD0E);
        return;
    }
    r8::ApiSynthLock();
    const auto* sounds = static_cast<const uint8_t*>(BankSoundTable(bank));
    for (int16_t i = 0; i < Header(bank)->soundCount_16; ++i)
        r26::StopAllInstancesOfSound(sounds + i * 12, silence, 0);  // 12-byte sound entries
    r8::ApiSynthUnlock();
}

namespace {
// Drops the effect attachment of `kind` unless it is marked to survive direct changes.
void DropEffectUnlessSticky(hand::SoundInstance* instance, uint32_t kind) {
    constexpr uint32_t kSticky = 0x20;
    if (hand::Attachment* a = hand::FindAttachment(instance, kind)) {
        const uint32_t flags = kind == 4 ? a->flags_24 : a->flags_20;
        if (!(flags & kSticky)) hand::RemoveAttachment(instance, kind);
    }
}
}  // namespace

// @func 0x006D5EE0 SndPlaySoundByIndexEx
uint32_t SndPlaySoundByIndexEx(SoundBank* bank, int16_t index, const hand::SoundParams* params,
                               uint32_t userData) {
    if (!bank || index < 0 || !params) {
        InvalidParameter(0xF48);
        return 0;  // NOTE: the original carries on unless its abort-on-error flag is clear
    }
    if (params->field_0 != 0xDC)  // the block's size member
        ErrorPrintf("%s(%d) : update to set size member.\n", "src/common/api.cpp", 0xF4E);
    r8::ApiSynthLock();
    if (Header(bank)->magic_0 != kBankMagic) {
        ErrorPrintf("%s(%d) : Unsupported bank format.\n", "src/common/api.cpp", 0xF56);
        r8::ApiSynthUnlock();
        return 0;
    }
    if (index >= Header(bank)->soundCount_16) {
        r8::ApiSynthUnlock();
        return 0;
    }
    // 12-byte sound entries: volume byte, group, default pan (degrees).
    const auto* entry = static_cast<const uint8_t*>(BankSoundTable(bank)) + index * 12;
    const float volume = small3::ControllerCurve(static_cast<int8_t>(entry[0]), 0);
    int16_t pan;
    std::memcpy(&pan, entry + 2, sizeof(pan));
    const uint32_t handle = PlayBankSound(bank, index, static_cast<int8_t>(entry[1]), volume,
                                          static_cast<uint32_t>(WrapDegrees(pan)), params, userData);
    r8::ApiSynthUnlock();
    return handle;
}

// @func 0x006D612C SndSetSoundParams
// Applies a parameter block to a playing sound and its children: effects driving the
// changed parameters are dropped and the matching voice updates are queued. Returns the
// handle, or 0 when it no longer resolves.
uint32_t SndSetSoundParams(uint32_t handle, const hand::SoundParams* params) {
    if (!params) {
        InvalidParameter(0x11E7);
        return 0;
    }
    if (params->field_0 != 0xDC)  // the block's size member
        ErrorPrintf("%s(%d) : update to set size member.\n", "src/common/api.cpp", 0x11ED);
    r8::ApiSynthLock();
    hand::SoundInstance* instance = hand::GetSoundInstance(handle);
    if (!instance) {
        r8::ApiSynthUnlock();
        return 0;
    }
    hand::ApplySoundParams(instance, params);
    const uint32_t mask = params->mask;
    if (mask & hand::SoundParams::kVolume) {
        DropEffectUnlessSticky(instance, 2);
        hand::QueueTreeVolumeUpdate(instance);
        if (instance->flags_4 & 0x10000) hand::QueueTreeUpdate(instance);
    }
    if (mask & (hand::SoundParams::kField12C | hand::SoundParams::kField13C)) {
        DropEffectUnlessSticky(instance, 4);
        hand::QueueTreeUpdate(instance);
    }
    if (mask & hand::SoundParams::kField144) {
        DropEffectUnlessSticky(instance, 8);
        hand::QueueTreePitchUpdate(instance);
    }
    if (mask & hand::SoundParams::kField154) {
        DropEffectUnlessSticky(instance, 0x10);
        hand::QueueTreePitchUpdate(instance);
    }
    if (mask & hand::SoundParams::kPositional) hand::QueueTreeUpdateD(instance);
    r8::ApiSynthUnlock();
    return handle;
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

SoundBank* g_bankList2 = nullptr;  // NOTE: 0x00F8E338, second chain searched by FindSoundByName

// @func 0x006E41EC FindSoundByName
// Looks a sound up by name (and its precomputed hash) in a bank's name directory, or in
// every loaded bank when `bank` is null. Returns the sound index and stores the bank that
// holds it in *outBank; -1 when not found (0 on a bad argument).
int32_t FindSoundByName(SoundBank* bank, const char* name, uint32_t hash, SoundBank** outBank) {
    if (!name || !outBank) {
        ErrorPrintf("%s(%d) : Invalid parameter.\n", "src/common/sndhand.cpp", 0x40A);
        return 0;
    }
    r8::ApiSynthLock();
    if (!bank) {
        for (SoundBank* head : {g_bankList, g_bankList2}) {
            for (SoundBank* b = head; b; b = static_cast<SoundBank*>(BankLoadedEntry(b))) {
                const int32_t found = FindSoundByName(b, name, hash, outBank);
                if (found > -1) {
                    *outBank = b;
                    r8::ApiSynthUnlock();
                    return found;
                }
            }
        }
        r8::ApiSynthUnlock();
        return -1;
    }
    BankHeader* header = Header(bank);
    // NOTE: the original returned with the lock still held for headers older than version 4.
    if (header->magic_0 != kBankMagic || !(header->flags_8 & 0x100) || header->soundCount_16 == 0 ||
        header->pad_4 < 4) {
        r8::ApiSynthUnlock();
        return -1;
    }
    auto* entries = static_cast<const SoundNameEntry*>(BankSection38Data(bank));
    auto* section = static_cast<const uint8_t*>(BankSection38(bank));
    const char* strings = reinterpret_cast<const char*>(section) +
                          reinterpret_cast<const SoundNameSection*>(section)->stringsOffset_C;
    const uint32_t bucket = hash % uint32_t(header->soundCount_16);
    for (int16_t i = entries[bucket].bucketHead_8; i != -1;) {
        if (entries[i].hash_4 == hash && std::strcmp(strings + entries[i].nameOffset_0, name) == 0) {
            *outBank = bank;
            r8::ApiSynthUnlock();
            return entries[i].sound_C;
        }
        i = entries[i].next_A;
    }
    r8::ApiSynthUnlock();
    return -1;
}

// @func 0x006E44D0 FindSoundByNameHashed
// FindSoundByName with the hash computed here: FNV-1 (32-bit prime, zero basis) over the
// name's signed bytes.
int32_t FindSoundByNameHashed(SoundBank* bank, const char* name, SoundBank** outBank) {
    uint32_t hash = 0;
    for (const char* p = name; *p; ++p) hash = (hash * 0x01000193u) ^ uint32_t(int32_t(int8_t(*p)));
    return FindSoundByName(bank, name, hash, outBank);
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

// @func 0x006D64AC SndGetStreamCount
// Number of streams (stream roots) playing in the sound's instance tree.
uint32_t SndGetStreamCount(uint32_t handle) {
    uint32_t count = 0;
    r8::ApiSynthLock();
    if (const hand::SoundInstance* instance = hand::GetSoundInstance(handle)) count = hand::CountStreamRoots(instance);
    r8::ApiSynthUnlock();
    return count;
}

// @func 0x006D6514 SndGetStreamHandle
// Handle of the sound's `index`-th stream (stream sounds only, handle type 5); 0 otherwise.
uint32_t SndGetStreamHandle(uint32_t handle, int16_t index) {
    if (index < 0) {
        InvalidParameter(0x132D);
        return 0;  // NOTE: the original traps here when the debug-break option is off
    }
    uint32_t result = 0;
    r8::ApiSynthLock();
    const hand::SoundInstance* instance = hand::GetSoundInstance(handle);
    if (instance && hand::HandleType(instance->handle_0) == 5) result = hand::FindStreamRoot(instance, index);
    r8::ApiSynthUnlock();
    return result;
}

// @func 0x006DBAC8 WrapDegrees
// NOTE: lives with the 3D positioning code in the original; kept here as a shared helper.
int16_t WrapDegrees(int16_t degrees) {
    int16_t r = static_cast<int16_t>(degrees % 360);
    return r < 0 ? static_cast<int16_t>(r + 360) : r;
}

namespace {
void EffectInvalidParameter(const char* file, int line) {
    ErrorPrintf("%s(%d) : Invalid parameter.\n", file, line);
}

// Angle travelled from `from` to `to` going up (or down when `reverse`), in [0, 360).
float WrappedDistance(float from, float to, bool reverse) {
    float d = reverse ? from - to : to - from;
    return d < 0.0f ? d + 360.0f : d;
}

// One ramp step: moves `value` by `step` without passing `target`. Returns false when the
// value already sits on the target.
bool StepTowards(float& value, float step, float target) {
    if (value < target) value = std::min(value + step, target);
    else if (value > target) value = std::max(value + step, target);
    else return false;
    return true;
}
}  // namespace

// Effect updates. Each returns 0 while running; once the value reaches its target the
// effect detaches itself and returns its "done" flag.

// @func 0x006D7680 UpdateAutoPan
int32_t UpdateAutoPan(void* slot, void* voice) {
    auto* fx = static_cast<AutoPanEffect*>(slot);
    auto* instance = static_cast<hand::SoundInstance*>(voice);
    if (!fx || !instance) {
        EffectInvalidParameter("src/common/autopan.cpp", 0x6A);
        return 0;
    }
    const bool reverse = fx->flags_24 & kEffectReverse;
    const float travelled = WrappedDistance(fx->start_18, fx->current_20, reverse);
    const float total = WrappedDistance(fx->start_18, fx->target_1C, reverse);
    if (travelled >= total) {
        hand::RemoveAttachment(instance, 4);
        return fx->flags_24 & kEffectDoneResult;
    }
    float angle = fx->current_20 + fx->step_14;
    if (angle >= 360.0f) angle -= 360.0f;
    if (angle < 0.0f) angle += 360.0f;
    fx->current_20 = angle;

    const int32_t pan = static_cast<int32_t>(angle);
    if (fx->flags_24 & kEffectWholeTree) {
        hand::SetTreeField138(instance, pan);
    } else {
        hand::SoundParams params{};
        params.mask = hand::SoundParams::kField12C;
        params.field_14 = pan;
        hand::ApplySoundParams(instance, &params);
    }
    hand::QueueTreeUpdate(instance);
    return 0;
}

// @func 0x006D7984 UpdateAutoPitchBend
int32_t UpdateAutoPitchBend(void* slot, void* voice) {
    auto* fx = static_cast<RampEffect*>(slot);
    auto* instance = static_cast<hand::SoundInstance*>(voice);
    if (!fx || !instance) {
        EffectInvalidParameter("src/common/autopb.cpp", 0x6B);
        return 0;
    }
    const bool tree = fx->flags_20 & kEffectWholeTree;
    float value = tree ? instance->field_160 : instance->field_154;
    if (!StepTowards(value, fx->step_14, fx->target_1C)) {
        hand::RemoveAttachment(instance, 0x10);
        return fx->flags_20 & kEffectDoneResult;
    }
    if (tree) {
        hand::SetTreeField160(instance, value);
    } else {
        hand::SoundParams params{};
        params.mask = hand::SoundParams::kField154;
        params.field_20 = value;
        hand::ApplySoundParams(instance, &params);
    }
    hand::QueueTreePitchUpdate(instance);
    return 0;
}

// @func 0x006D7BE4 UpdateAutoPitch
int32_t UpdateAutoPitch(void* slot, void* voice) {
    auto* fx = static_cast<RampEffect*>(slot);
    auto* instance = static_cast<hand::SoundInstance*>(voice);
    if (!fx || !instance) {
        EffectInvalidParameter("src/common/autoptch.cpp", 0x6B);
        return 0;
    }
    const bool tree = fx->flags_20 & kEffectWholeTree;
    float value = static_cast<float>(tree ? instance->field_150 : instance->field_144);
    // NOTE: the original also detaches kind 0x10 here, like the pitch-bend effect.
    if (!StepTowards(value, fx->step_14, fx->target_1C)) {
        hand::RemoveAttachment(instance, 0x10);
        return fx->flags_20 & kEffectDoneResult;
    }
    if (tree) {
        hand::SetTreeField150(instance, static_cast<int32_t>(value));
    } else {
        hand::SoundParams params{};
        params.mask = hand::SoundParams::kField144;
        params.field_1C = static_cast<int32_t>(value);
        hand::ApplySoundParams(instance, &params);
    }
    hand::QueueTreePitchUpdate(instance);
    return 0;
}

// @func 0x006D7E80 UpdateAutoVolume
int32_t UpdateAutoVolume(void* slot, void* voice) {
    auto* fx = static_cast<RampEffect*>(slot);
    auto* instance = static_cast<hand::SoundInstance*>(voice);
    if (!fx || !instance) {
        EffectInvalidParameter("src/common/autovol.cpp", 0x70);
        return 0;
    }
    const bool tree = fx->flags_20 & kEffectWholeTree;
    float value = tree ? instance->field_128 : instance->volume_120;
    if (!StepTowards(value, fx->step_14, fx->target_1C)) {
        hand::RemoveAttachment(instance, 2);
        return fx->flags_20 & kEffectDoneResult;
    }
    if (tree) {
        hand::SetTreeField128(instance, value);
    } else {
        hand::SoundParams params{};
        params.mask = hand::SoundParams::kVolume;
        params.volume = value;
        hand::ApplySoundParams(instance, &params);
    }
    hand::QueueTreeVolumeUpdate(instance);
    return 0;
}

// @func 0x006D7588 ResetEffectPoolA
void ResetEffectPoolA() { ResetPool(g_effectPoolA, UpdateAutoPan); }
// @func 0x006D78B0 ResetEffectPoolB
void ResetEffectPoolB() { ResetPool(g_effectPoolB, UpdateAutoPitchBend); }
// @func 0x006D7B10 ResetEffectPoolC
void ResetEffectPoolC() { ResetPool(g_effectPoolC, UpdateAutoPitch); }
// @func 0x006D7DAC ResetEffectPoolD
void ResetEffectPoolD() { ResetPool(g_effectPoolD, UpdateAutoVolume); }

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

int32_t g_apiSpeakerMode = 0;  // NOTE: 0x011AEF48

// @func 0x006D45E8 SndSetSpeakerMode
int32_t SndSetSpeakerMode(int32_t mode, const uint32_t* customAnglesDeg) {
    auto invalid = [](int line) { ErrorPrintf("%s(%d) : Invalid parameter.\n", "src/common/api.cpp", line); };
    if (mode == 6) {
        invalid(0x3B7);
        return g_apiSpeakerMode;
    }
    if (mode < 0 || mode > 4) {
        invalid(0x3BF);
        return g_apiSpeakerMode;
    }
    if (customAnglesDeg) {
        for (int i = 1; i <= 6; ++i) {
            if (customAnglesDeg[i] >= 360) {
                invalid(0x3CB);
                return g_apiSpeakerMode;
            }
        }
    }
    g_apiSpeakerMode = r16::SynthSetSpeakerMode(mode, customAnglesDeg);
    return g_apiSpeakerMode;
}

}  // namespace snd::api

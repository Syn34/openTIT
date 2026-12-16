// 989snd public API (src/common/api.cpp): parameter-checked queries and setters on
// sound banks, hardware channels and live sound instances, plus the init-parameter
// defaults and the four effect slot pools.
// Every entry point validates its arguments; a bad argument reports
// "src/common/api.cpp(<line>) : Invalid parameter." and returns a neutral value.
#pragma once

#include <cstdint>

#include "middleware/audio/SndBank.h"
namespace snd::hand { struct SoundParams; }

namespace snd::api {

constexpr uint32_t kBankMagic = 0x6B6C4253;  // 'klBS': native SCREAM block bank

// Bank header view used by the API queries (overlays SoundBank).
struct BankHeader {
    uint32_t magic_0;
    uint32_t pad_4;
    uint32_t flags_8;   // 0x100 = has sound names, 0x200 = has per-sound extra records
    uint8_t pad_C[0x16 - 0xC];
    int16_t soundCount_16;
};

// snd_Init parameters (0x70 bytes on PS3).
struct InitParams {
    int32_t field_0;      // 4
    int32_t field_4;      // 6
    int32_t field_8;      // 10
    float tickSeconds_C;  // 0.0084
    float frameSeconds_10;  // 1/60
    float frameSeconds_14;  // 1/60
    float scale_18;       // 1.0
    int32_t field_1C, field_20, field_24;
    uint8_t paramBlock_28[0x34];  // small3::ParamBlock
    int32_t field_5C;     // 0x400
    int32_t field_60;     // 0xC0
    int32_t field_64;     // 0x20
    int32_t field_68, field_6C;
    void SetDefaults();
};

// Wraps an angle in degrees into 0..359.
int16_t WrapDegrees(int16_t degrees);

// Global grain registers 1..64 (shared by all sounds; grains address them as -1..-64).
extern int8_t g_globalRegisters[64];  // 0x011B1458
int32_t GetGlobalRegister(int32_t reg);
void SetGlobalRegister(int32_t reg, int8_t value);
// Sets local register 1..4 of a live sound; returns the handle, or 0 if it is gone.
uint32_t SetLocalRegister(uint32_t handle, int32_t reg, int8_t value);

// Applies a parameter block to a playing sound tree; the handle, or 0 when stale.
uint32_t SndSetSoundParams(uint32_t handle, const hand::SoundParams* params);
// snd_PlaySoundByIndexEx: plays sound `index` of a native block bank with its default
// volume curve, group and pan, applying `params` (a 0xDC-byte block). Returns the handle,
// 0 on bad arguments, a foreign bank format or an index out of range.
uint32_t SndPlaySoundByIndexEx(SoundBank* bank, int16_t index, const hand::SoundParams* params,
                               uint32_t userData);
// Sound index of `name` in `bank` (or in any loaded bank when null); *outBank gets the bank.
// -1 when not found. The Hashed form computes the name's FNV-1 hash itself.
int32_t FindSoundByName(SoundBank* bank, const char* name, uint32_t hash, SoundBank** outBank);
int32_t FindSoundByNameHashed(SoundBank* bank, const char* name, SoundBank** outBank);
// Ramps a playing sound's volume to `target` over `seconds` (see SndAutoVolume flags).
uint32_t SndAutoPan(uint32_t handle, uint32_t targetDeg, float seconds, uint32_t flags);
uint32_t SndAutoVolume(uint32_t handle, float target, float seconds, uint32_t flags);
// Stops every playing instance of every sound in the bank.
// snd_UnloadBank: unloads a bank (waiting for a deferred unload when `wait` is set); 1 on success.
int32_t SndUnloadBankApi(SoundBank* bank, int32_t wait);
void SndUnloadAllBanks();
void SndStopAllSoundsInBank(SoundBank* bank, int32_t silence);
int32_t GetBankSoundCount(SoundBank* bank);
bool GetSoundName(SoundBank* bank, int16_t sound, char* out128);
int32_t GetSoundFlag(SoundBank* bank, int16_t sound);
int32_t GetSoundByte1(SoundBank* bank, int16_t sound);
void* GetSoundExtraRecord(SoundBank* bank, int16_t sound);

// Effect slot pools: 64 slots each, every slot carries its pool's update callback.
using EffectUpdateFn = int32_t (*)(void* slot, void* voice);
void ResetEffectPoolA();
void ResetEffectPoolB();
void ResetEffectPoolC();
void ResetEffectPoolD();

// Pause / resume voice groups (bit n = group n) and every active sound in them.
void PauseGroups(uint32_t groupMask);
void ContinueGroups(uint32_t groupMask);
// Validated front end of voice::SetGroupParam.
void SetGroupParam(int32_t group, int32_t value);
// Handle registered for synth voice-handle slot 0..8 (0 when none / invalid).
uint32_t GetVoiceHandle(uint32_t index);
// True when the sound's grain list contains a type-0x2D grain (native banks only).
bool SoundHasGrain2D(SoundBank* bank, int16_t sound);

uint32_t SndGetStreamCount(uint32_t handle);
uint32_t SndGetStreamHandle(uint32_t handle, int16_t index);

// snd_SetSpeakerMode: checks the mode (0..4) and the custom speaker azimuths 1..6 (< 360)
// and sets the synth's speaker mode. Returns the mode in effect.
int32_t SndSetSpeakerMode(int32_t mode, const uint32_t* customAnglesDeg);
extern int32_t g_apiSpeakerMode;  // NOTE: 0x011AEF48

}  // namespace snd::api

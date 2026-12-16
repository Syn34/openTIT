// brbVoice module data (src/common/boomrang): each DSP voice/bus carries a parameter block
// and a state block laid out by its module layout. A module is addressed by a 32-bit id:
// slot index (top byte), module GUID byte, 16-bit layout version. Writers reserve the
// parameter slot (marking it busy in the block's atomic header), fill it and then flag the
// slot as changed (small2::AtomicFlags10::MarkChannel).
#pragma once

#include <atomic>
#include <cstdint>

namespace snd::mod {

// BRB logger: severity 0 fatal .. 3 info; messages above the log level are dropped.
// Counts messages per severity and forwards the text to up to four listeners.
using LogListener = void (*)(const char* text, int32_t severity);
extern LogListener g_logListeners[4];  // NOTE: 0x011E2B34
extern int32_t g_logLevel;             // NOTE: 0x011DB890
extern int32_t g_logCounts[4];         // NOTE: 0x011DB880
int32_t BrbLog(int32_t severity, const char* fmt, ...);

struct ModuleLayout {
    uint8_t pad_0[8];
    char name_8[0x20];
    uint32_t paramOffsets_28[32];  // byte offset of each slot's data (+1 sentinel)
    uint32_t stateOffsets_A8[32];
    uint32_t paramIds_128[31];
    uint32_t stateIds_1A4[31];
    uint32_t sid_220;  // class id (top byte: class kind)
    uint8_t pad_224[0x20];
    uint32_t instance_244;
    // Per link slot: index of its link pair in the params prefix and the value stored there.
    // NOTE: entry 0 is this instance's own pair; slot count unknown.
    struct LinkSlot {
        uint32_t index;
        uint32_t value;
    } links_248[8];
};
struct ModuleVoice {
    uint8_t pad_0[0x10];
    uint32_t channel_10;  // top byte: output channel block
    uint32_t pad_14;
    ModuleLayout* layout_18;
    char name_1C[0x20];
};
// Block header: one 64-bit atomic word (bits 26..31: busy slot + 1, bits 32+: changed
// slots), followed by the module data.
struct ModuleHost {
    uint8_t pad_0[0x10];
    std::atomic<uint64_t>* params_10;
    std::atomic<uint64_t>* states_14;
    ModuleVoice* voice_18;
    uint32_t field_1C;
    ModuleHost* links_20[8];  // linked hosts per link slot (slot 1 at index 0); NOTE: count unknown
};

// brbVoice::FindModuleData: data of the module `id` (params or states), with its size in
// words minus one in *wordCount; null (after logging why) when the id does not match.
void* FindModuleData(ModuleHost* host, const uint32_t* id, uint32_t* wordCount, bool params);
// Reserves a module's parameter data for writing: 0 and *out = data, or -2 and *out = null.
int32_t ReserveModuleParams(ModuleHost* host, const uint32_t* id, void** out);
// Looks up a module's state data (read side): 0 and *out = data, or -2 and *out = null.
int32_t GetModuleStates(ModuleHost* host, const uint32_t* id, void** out);

// Flags a module slot as changed so the mixer picks the new parameters up.
void MarkModuleChanged(ModuleHost* host, uint32_t id);

// Module parameter setters of the synth's mix voices (snd_synth_interface.cpp).
// Module ids name the slot; where the original API name is known it is used, other
// modules are named by their layout GUID (NOTE: purpose inferred from the parameters).
extern ModuleHost* g_busHosts[16];      // NOTE: 0x00F8E8B8, per output bus
extern ModuleHost* g_masterHost;        // NOTE: 0x00F8E8F8
extern ModuleHost* g_headsetHost;       // NOTE: 0x00F8E8FC, master headset voice

// Per-bus modules.
void SetBusPreAmpGain(int32_t bus, float gain);                                   // C5E0
void SetBusEqBand(int32_t bus, int32_t band, int32_t type, float a, float b, float c);  // BA4C
void SetBusModule3158(int32_t bus, uint8_t a, int32_t unused, uint8_t b, uint8_t c, float d);
void SetBusDynamicsA(int32_t bus, float p0, float p1, float p2, float p3, float p4, float p5);  // EAF5 slot 3
void SetBusDynamicsB(int32_t bus, float p0, float p1, float p2, float p3, float p4, float p5);  // EAF5 slot 4
void SetBusModeCF11(int32_t bus, uint8_t mode);
void SetBusModule409F(int32_t bus, float a, float b);
void SetBusOscillator(int32_t bus, float a, float b);                             // 3992: {0, 2pi, a, b}
void SetBusFinalVolume(int32_t bus, float volume);                                // B58A

// Master voice modules.
void SetMasterModule030A(int32_t value, float f);
void SetMasterPreAmpGain(float gain);
void SetMasterModuleCA2B(float f, bool flag0, bool flag1);
void SetMasterEqBand(int32_t band, int32_t type, float a, float b, float c);
void SetMasterModule3158(uint8_t a, int32_t unused, uint8_t c, float d);
void SetMasterDynamicsA(float p0, float p1, float p2, float p3, float p4, float p5);  // EAF5 slot 5
void SetMasterDynamicsB(float p0, float p1, float p2, float p3, float p4, float p5);  // EAF5 slot 6
void SetMasterModeD5BB(uint8_t mode);
void SetMasterMixMatrix(const float* values24);                                    // A850
void SetupMasterUltraMaximizer(uint8_t a, uint8_t b);                              // B9BB slot 7
void SetMasterUltraMaximizerParamsA(float a, float b, float c);                    // 3117 slot 8
void SetMasterUltraMaximizerParamsB(float a, float b, float c);                    // 3117 slot 9
void SetMasterModeCF11(uint8_t mode);
void SetMasterModule409F(float a, float b);
void SetMasterOscillator(float a, float b);

// Master headset voice (logs and ignores calls before it exists).
void MasterHeadsetSetPreAmpGain(float gain);
void MasterHeadsetSetupUltraMaximizer(uint8_t a, uint8_t b);
void MasterHeadsetSetUltraMaximizerParams(float a, float b, float c);
void MasterHeadsetSetFinalVolume(float volume);

}  // namespace snd::mod

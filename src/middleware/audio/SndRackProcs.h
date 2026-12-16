// Native DSP procs for the Boomrang (brb) plugin classes the game ships embedded in the EBOOT
// (plugin packs at 0xE96700-0xEF0EC0, magic "BRBPLUG"). The originals are SPU programs
// (PluginClass::procA_228/procB_22C are SPU local-store entry points), so there is no PPU
// code to port; these implement each class's routing behaviour on the CPU.
#pragma once

#include <cstdint>

namespace snd::brb {

struct RackJob;

// Class SIDs of the embedded plugin classes (PluginClass::sid_220).
enum PluginSid : uint32_t {
    kSidMp3SamplerSurround = 0x00014A77,
    kSidMp3SamplerFatMono = 0x0001FCB9,
    kSidMp3SamplerFatStereo = 0x00015110,
    kSidSamplerFatMono = 0x0001E755,
    kSidSubmixFat = 0x0101C501,
    kSidAuxSinkMono = 0x02019B90,
    kSidLr1 = 0x02010322,
    kSidMasterStandard = 0x03013A8B,
    kSidMasterHeadset = 0x0301D0AF,
    kSidPremasterGroupSubmix = 0x0301D576,
    kSidOutputPrimary = 0x03015184,
    kSidOutputSecondary = 0x0301C970,
};

// Receives the final mix of an output class (Output Primary / Secondary).
using RackOutputSink = void (*)(bool secondary, const float* samples, uint32_t channels,
                                uint32_t frames);
void SetRackOutputSink(RackOutputSink sink);

// Binds every native proc below to its SID (RegisterNativeRackProc). Idempotent.
void RegisterBuiltInRackProcs();

// The individual procs (NativeRackProc signature).
void SubmixProc(RackJob& job, uint32_t packet, uint32_t frame);
void AuxSinkProc(RackJob& job, uint32_t packet, uint32_t frame);
void MasterProc(RackJob& job, uint32_t packet, uint32_t frame);
void OutputProc(RackJob& job, uint32_t packet, uint32_t frame);

}  // namespace snd::brb

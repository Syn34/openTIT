// The Boomrang plugin classes the game ships as SPU modules (four "scream" packs and the
// library's core pack), described natively. A class descriptor is the contract between the
// library and a DSP procedure: the parameter and state modules with their offsets, and the
// input / output ports. The procedures themselves were SPU programs; SndMixer.cpp has the
// CPU implementation of each class.
#pragma once

#include <cstdint>

namespace snd::r16 { struct SampleRegistry; }

namespace snd::brb {

struct PluginClass;

// Class SIDs (PluginClass::sid_220); the top byte is the rack the class belongs to.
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

// The class with this SID; null for an unknown one.
const PluginClass* NativePluginClass(uint32_t sid);

// Checks every class and adds it to the registry, as RegisterPluginPack did for the classes
// of a pack image. 0, or the first failure.
int32_t RegisterNativePlugins(r16::SampleRegistry* registry);

}  // namespace snd::brb

// See SndNativePlugins.h.
#include "middleware/audio/SndNativePlugins.h"

#include <array>
#include <cstring>
#include <initializer_list>

#include "middleware/audio/SndBrb.h"
#include "middleware/audio/SndRound16.h"

namespace snd::brb {

namespace {

// Port formats: channel map (bits 16..23, 0xFF = the speakers in use) and sample rate.
constexpr uint32_t kMono = 48000;
constexpr uint32_t kSurround51 = 0x000B0000u | 48000;
constexpr uint32_t kSpeakers = 0x00FF0000u | 48000;
constexpr uint32_t kNone = 0xFFFFFFFFu;  // synth classes take no input

// A module of a parameter or state block: id (slot index in the top byte, then the
// module's GUID) and byte offset. The parameter GUIDs the library writes:
//   149E0 PCM / ADPCM source   1CB8F MP3 source        17A7D pitch         16F1E envelope
//   11E0D distortion           16840 filter            1B58A send level    1D43C output mixer setup
//   13992 output mixer pan     1C5E0 pre-amp gain      1BA4C four-band EQ  13158 compressor switches
//   1EAF5 compressor           1B9BB / 13117 limiter   11CAF / 18881 reverb
struct Module {
    uint32_t id;
    uint32_t offset;
};
struct ClassSpec {
    const char* name;
    uint32_t sid;
    uint32_t voicesPerPacket;
    uint32_t input;
    std::initializer_list<uint32_t> outputs;
    uint32_t workAreaBytes;
    std::initializer_list<Module> params;
    uint32_t paramBytes;
    std::initializer_list<Module> states;
    uint32_t stateBytes;
};

const ClassSpec kClasses[] = {
    {"Mp3 Sampler Surround", kSidMp3SamplerSurround, 1, kNone, {kSurround51}, 45696,
     {
       {0x0001CB8F, 0x0}, {0x01017A7D, 0x34}, {0x02016F1E, 0x38}}, 0x80,
     {
       {0x00010001, 0x0}, {0x0101BB81, 0x230}}, 0x300},
    {"Mp3 Sampler Fat Stereo Multi", kSidMp3SamplerFatStereo, 2, kNone, {kSpeakers, kMono, kMono, kMono}, 12416,
     {
       {0x0001CB8F, 0x0}, {0x01017A7D, 0x34}, {0x02016F1E, 0x38}, {0x03011E0D, 0x7C}, {0x04016840, 0x88},
       {0x05016840, 0x98}, {0x06016840, 0xA8}, {0x07016840, 0xB8}, {0x08016840, 0xC8}, {0x0901B58A, 0xD8},
       {0x0A01B58A, 0xDC}, {0x0B01B58A, 0xE0}, {0x0C01D43C, 0xE4}, {0x0D013992, 0xF4}, {0x0E0180EB, 0x134},
       {0x0F0177A1, 0x138}, {0x1001BA83, 0x140}}, 0x180,
     {
       {0x0001FCB0, 0x0}, {0x0101BB81, 0x1E0}, {0x02015F95, 0x250}, {0x0301A6CF, 0x280}, {0x0401A6CF, 0x2E0},
       {0x0501A6CF, 0x340}, {0x0601A6CF, 0x3A0}, {0x0701A6CF, 0x400}, {0x0801C7C3, 0x460}, {0x0901C7C3, 0x470},
       {0x0A01C7C3, 0x480}, {0x0B01417B, 0x490}, {0x0C018F44, 0x6A0}}, 0x700},
    {"Sampler Fat Mono Multi", kSidSamplerFatMono, 4, kNone, {kSpeakers, kMono, kMono, kMono}, 0,
     {
       {0x000149E0, 0x0}, {0x01017A7D, 0x28}, {0x02016F1E, 0x2C}, {0x03011E0D, 0x70}, {0x04016840, 0x7C},
       {0x05016840, 0x8C}, {0x06016840, 0x9C}, {0x07016840, 0xAC}, {0x08016840, 0xBC}, {0x0901B58A, 0xCC},
       {0x0A01B58A, 0xD0}, {0x0B01B58A, 0xD4}, {0x0C01D43C, 0xD8}, {0x0D013992, 0xE8}, {0x0E0180EB, 0x128}}, 0x180,
     {
       {0x00011C4F, 0x0}, {0x0101BB81, 0xF0}, {0x02015F95, 0x160}, {0x0301A6CF, 0x190}, {0x0401A6CF, 0x1C0},
       {0x0501A6CF, 0x1F0}, {0x0601A6CF, 0x220}, {0x0701A6CF, 0x250}, {0x0801A1A4, 0x280}, {0x0901A1A4, 0x290},
       {0x0A01A1A4, 0x2A0}, {0x0B01FACB, 0x2B0}, {0x0C018F44, 0x300}}, 0x380},
    {"Mp3 Sampler Fat Mono Multi", kSidMp3SamplerFatMono, 4, kNone, {kSpeakers, kMono, kMono, kMono}, 6528,
     {
       {0x0001CB8F, 0x0}, {0x01017A7D, 0x34}, {0x02016F1E, 0x38}, {0x03011E0D, 0x7C}, {0x04016840, 0x88},
       {0x05016840, 0x98}, {0x06016840, 0xA8}, {0x07016840, 0xB8}, {0x08016840, 0xC8}, {0x0901B58A, 0xD8},
       {0x0A01B58A, 0xDC}, {0x0B01B58A, 0xE0}, {0x0C01D43C, 0xE4}, {0x0D013992, 0xF4}, {0x0E0180EB, 0x134}}, 0x180,
     {
       {0x0001FCB0, 0x0}, {0x0101BB81, 0x1E0}, {0x02015F95, 0x250}, {0x0301A6CF, 0x280}, {0x0401A6CF, 0x2B0},
       {0x0501A6CF, 0x2E0}, {0x0601A6CF, 0x310}, {0x0701A6CF, 0x340}, {0x0801A1A4, 0x370}, {0x0901A1A4, 0x380},
       {0x0A01A1A4, 0x390}, {0x0B01FACB, 0x3A0}, {0x0C018F44, 0x3F0}}, 0x480},
    {"Submix Fat Multi Multi", kSidSubmixFat, 1, kSurround51, {kSpeakers, kMono, kMono, kMono}, 0,
     {
       {0x03011E0D, 0x0}, {0x04016840, 0xC}, {0x05016840, 0x1C}, {0x06016840, 0x2C}, {0x07016840, 0x3C},
       {0x08016840, 0x4C}, {0x0901B58A, 0x5C}, {0x0A01B58A, 0x60}, {0x0B01B58A, 0x64}, {0x0C01D43C, 0x68},
       {0x0D013992, 0x78}, {0x0E0180EB, 0xB8}, {0x0F0177A1, 0xBC}, {0x1001BA83, 0xC4}}, 0x100,
     {
       {0x02015F95, 0x0}, {0x0301A6CF, 0x30}, {0x0401A6CF, 0x1B0}, {0x0501A6CF, 0x330}, {0x0601A6CF, 0x4B0},
       {0x0701A6CF, 0x630}, {0x0801C7C3, 0x7B0}, {0x0901C7C3, 0x7C0}, {0x0A01C7C3, 0x7D0}, {0x0B01417B, 0x7E0},
       {0x0C018F44, 0x9F0}}, 0xa80},
    {"Lr1", kSidLr1, 1, kMono, {kSpeakers, kMono, kMono, kMono}, 88064,
     {
       {0x00011CAF, 0x0}, {0x01018881, 0xC}, {0x020177A1, 0x40}, {0x0301B58A, 0x48}, {0x0401B58A, 0x4C},
       {0x0501B58A, 0x50}, {0x06016840, 0x54}, {0x0701D43C, 0x64}, {0x08013992, 0x74}}, 0x100,
     {
       {0x00013E18, 0x0}, {0x0101C7C3, 0x1340}, {0x0201C7C3, 0x1350}, {0x0301C7C3, 0x1360},
       {0x0401A6CF, 0x1370}, {0x05010A9B, 0x1430}}, 0x1580},
    {"Aux Sink Mono Mono", kSidAuxSinkMono, 4, kMono, {kMono}, 0,
     {
       {0x0001B58A, 0x0}}, 0x80,
     {
       {0x0001A1A4, 0x0}}, 0x80},
    {"Master Standard", kSidMasterStandard, 1, kSpeakers, {kSpeakers}, 40960,
     {
       {0x0001030A, 0x0}, {0x0101CA2B, 0x8}, {0x0201C5E0, 0x10}, {0x0301BA4C, 0x14}, {0x04013158, 0x54},
       {0x0501EAF5, 0x64}, {0x0601EAF5, 0x7C}, {0x0701B9BB, 0x94}, {0x08013117, 0x9C}, {0x09013117, 0xA8},
       {0x0A01CF11, 0xB4}, {0x0B01409F, 0xB8}, {0x0C01D43C, 0xC0}, {0x0D013992, 0xD0}, {0x0E0180EB, 0xE0},
       {0x1001D5BB, 0xE4}, {0x1101A850, 0xE8}, {0x1201FCE9, 0x148}, {0x1301FF63, 0x158}, {0x1401FF63, 0x164}}, 0x180,
     {
       {0x0001A9E7, 0x0}, {0x0101FE9F, 0x20}, {0x0201ACB9, 0x30}, {0x03017B55, 0x640}, {0x040171D7, 0x7C0},
       {0x0501CD58, 0x1850}, {0x06011C06, 0x1A10}, {0x0B01D187, 0x1A30}, {0x0C018F44, 0x1A80},
       {0x0E01F347, 0x1AD0}}, 0x1d00},
    {"Output Primary", kSidOutputPrimary, 1, kSpeakers, {}, 0,
     {
       {0x00013513, 0x0}}, 0x80,
     {
       {0x0001CAE3, 0x0}}, 0x80},
    {"Output Secondary", kSidOutputSecondary, 1, kMono, {}, 0,
     {
       {0x00013513, 0x0}}, 0x80,
     {
       {0x0001CAE3, 0x0}}, 0x80},
    {"Master Headset", kSidMasterHeadset, 1, kMono, {kMono}, 8192,
     {
       {0x0001B9BB, 0x0}, {0x01013117, 0x8}, {0x0201C5E0, 0x14}, {0x0D01B58A, 0x18}, {0x0E0180EB, 0x1C},
       {0x1201FCE9, 0x20}, {0x1301FF63, 0x30}, {0x1401FF63, 0x3C}}, 0x80,
     {
       {0x0001FE9F, 0x0}, {0x0101CD58, 0x10}, {0x0B01A1A4, 0x1E0}, {0x0C018F44, 0x1E0}, {0x0E01F347, 0x200}}, 0x400},
    {"Premaster Group Submix", kSidPremasterGroupSubmix, 1, kSpeakers, {kSpeakers, kSpeakers, kMono}, 8192,
     {
       {0x0001C5E0, 0x0}, {0x0101BA4C, 0x4}, {0x02013158, 0x44}, {0x0301EAF5, 0x54}, {0x0401EAF5, 0x6C},
       {0x0A01CF11, 0x84}, {0x0B01409F, 0x88}, {0x0C01D43C, 0x90}, {0x0D013992, 0xA0}, {0x0E0180EB, 0xB0},
       {0x0F0177A1, 0xB4}, {0x1001B58A, 0xBC}, {0x1201FCE9, 0xC0}, {0x1301FF63, 0xD0}, {0x1401FF63, 0xDC}}, 0x100,
     {
       {0x0001FE9F, 0x0}, {0x0101ACB9, 0x10}, {0x02017B55, 0x620}, {0x0A011C06, 0x7A0}, {0x0B01D187, 0x7C0},
       {0x0C018F44, 0x810}, {0x0D01C7C3, 0x860}, {0x0E01F347, 0x870}}, 0xa80},
};
constexpr size_t kClassCount = sizeof(kClasses) / sizeof(kClasses[0]);

// Module table of a descriptor: every slot without a module gets the offset of the next
// one (the block's size after the last), which is what the class check asks for.
void FillModules(std::initializer_list<Module> modules, uint32_t blockBytes, uint32_t (&ids)[31],
                 uint32_t (&offsets)[32]) {
    offsets[31] = blockBytes;
    for (const Module& m : modules) {
        ids[m.id >> 24] = m.id;
        offsets[m.id >> 24] = m.offset;
    }
    for (int slot = 30; slot >= 0; --slot)
        if (ids[slot] == 0) offsets[slot] = offsets[slot + 1];
}

std::array<PluginClass, kClassCount> BuildClasses() {
    std::array<PluginClass, kClassCount> classes{};
    for (size_t i = 0; i < kClassCount; ++i) {
        const ClassSpec& spec = kClasses[i];
        PluginClass& cls = classes[i];
        std::strncpy(cls.name_8, spec.name, sizeof(cls.name_8) - 1);
        cls.sid_220 = spec.sid;
        cls.procA_228 = cls.procB_22C = 1;  // NOTE: SPU entry points; only checked for being set
        cls.voicesPerJob_230 = spec.voicesPerPacket;
        cls.paramModuleCount_234 = static_cast<uint32_t>(spec.params.size());
        cls.stateModuleCount_238 = static_cast<uint32_t>(spec.states.size());
        FillModules(spec.params, spec.paramBytes, cls.paramIds_128, cls.paramOffsets_28);
        FillModules(spec.states, spec.stateBytes, cls.stateIds_1A4, cls.stateOffsets_A8);

        // Port 0 is the input; the pair index of a port is its place among the used ones.
        int32_t pair = 0;
        cls.ports_248[0] = {-1, 0};
        if (spec.input != kNone) cls.ports_248[0] = {pair++, spec.input};
        int port = 1;
        for (uint32_t format : spec.outputs) cls.ports_248[port++] = {pair++, format};
        for (; port < 5; ++port) cls.ports_248[port] = {-1, 0};
        cls.busPortCount_244 = static_cast<uint32_t>(pair);
        cls.defaultWorkAreaSize_270 = spec.workAreaBytes;
        cls.version_280 = kPluginVersion;
    }
    return classes;
}

const std::array<PluginClass, kClassCount>& Classes() {
    static const std::array<PluginClass, kClassCount> s_classes = BuildClasses();
    return s_classes;
}

}  // namespace

const PluginClass* NativePluginClass(uint32_t sid) {
    for (const PluginClass& cls : Classes())
        if (cls.sid_220 == sid) return &cls;
    return nullptr;
}

int32_t RegisterNativePlugins(r16::SampleRegistry* registry) {
    for (const PluginClass& cls : Classes()) {
        if (registry->classes_0.Find(cls.sid_220) >= 0) continue;
        int32_t slot = 0;
        int32_t result = CheckPluginClass(&cls);
        if (result >= 0) result = RegisterPluginClass(&registry->classes_0, &cls, &slot);
        if (result < 0) return result;
        registry->packImage_C90[slot] = nullptr;  // no SPU image behind it
        registry->packBytes_E90[slot] = 0;
        registry->classOffset_1090[slot] = 0;
    }
    return 0;
}

}  // namespace snd::brb

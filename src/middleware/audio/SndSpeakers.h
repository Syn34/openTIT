// brbSpeakers: the speaker-layout object of the Boomrang mixer (0xAE0 bytes). It holds the
// azimuth of every output slot for the six supported speaker setups, the pan spans between
// neighbouring speakers, and the channel maps that route a source's channels onto slots.
#pragma once

#include <cstdint>

namespace snd::spk {

// Output slots: 0 centre, 1 front left, 2 surround left, 3 back left, 4 back right,
// 5 surround right, 6 front right, 7 LFE. NOTE: names inferred from the default angles.
constexpr int kAngleSlots = 7;
constexpr int kLayoutCount = 6;
constexpr int kChannelMapCount = 22;

// Mixer layouts selected by SetSpeakerMode (index into a bank).
enum Layout : uint32_t {
    kStereo = 0,       // slots 1,6
    kThree = 1,        // slots 0,2,5 (NOTE: mask 0x25 in the original)
    kQuad = 2,         // slots 1,2,5,6
    kFive = 3,         // slots 0,1,2,5,6
    kSeven = 4,        // slots 0..6
    kSixSides = 5,     // slots 1..6
};

struct LayoutAngles {
    float angle_0[8];        // radians, clockwise from centre
    float spanNext_20[8];    // arc to the next active speaker
    float spanPrev_40[8];    // arc from the previous active speaker
    float invSpanNext_60[8];
    float invSpanPrev_80[8];
};
static_assert(sizeof(LayoutAngles) == 0xA0);

// How the channels of a source with a given format land on output slots.
struct ChannelMap {
    uint32_t channelCount_0;   // including LFE
    uint32_t mainChannels_4;   // without LFE
    uint32_t slotMask_8;       // bit per slot, mirrored into bits 31..24
    uint32_t format_C;
    uint8_t channelToSlot_10[8];
    uint8_t slotToChannel_18[8];
};
static_assert(sizeof(ChannelMap) == 0x20);

struct Speakers {
    uint32_t mode_0;                 // 1, 3, 0xB or 0xD for 2/4/6/8 speakers
    LayoutAngles* active_4;          // the bank in use (bankA_A0 or bankB_460)
    uint32_t magic_8;                // 0xBEEFBEEF once initialised
    uint32_t user_C;
    Speakers* self_10;
    // 0xC bytes on the PS3; sized so that the channel maps line up with r16::OutputRouting.
    uint8_t pad_14[sizeof(void*) == 8 ? 8 : 0xC];
    float gains_20[32];
    LayoutAngles bankA_A0[kLayoutCount];
    LayoutAngles bankB_460[kLayoutCount];
    ChannelMap channelMaps_820[kChannelMapCount];

    LayoutAngles* InactiveBank() { return active_4 == bankA_A0 ? bankB_460 : bankA_A0; }
};
// 0xAE0 bytes on the PS3 (32-bit pointers).

// Builds channel map `format` (0..6: 1..7 channels, 7..13: the same plus LFE,
// 14..21: 1..8 discrete channels).
extern uint32_t g_maxSpeakers;  // NOTE: 0x00F8EC78, set by InitSpeakers

void BuildChannelMap(Speakers* speakers, uint32_t format);
// Fills the angles and pan spans of one layout into the inactive bank. `customAngles`
// (7 floats) replaces the defaults when given.
void BuildLayoutAngles(Speakers* speakers, uint32_t layout, const float* customAngles);
// Rebuilds all layouts for `speakerCount` (2, 4, 6 or 8) and makes them active.
// Returns 0, or -1 for an unsupported count.
int32_t SetSpeakerMode(Speakers* speakers, uint32_t speakerCount, const float* customAngles);
int32_t InitSpeakers(Speakers* speakers, uint32_t maxSpeakers, uint32_t user);

// The mixer's speaker object (0x011DAB80; r16::g_outputRouting is the gain-lookup view of
// the same block).
Speakers& GlobalSpeakers();
// Selects the speaker setup by its mode code (1, 3, 0xB, 0xD = 2/4/6/8 speakers); -1 for
// an unknown code.
int32_t SetSpeakerModeByCode(uint32_t mode, const float* customAngles);

}  // namespace snd::spk

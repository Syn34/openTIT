#include "SndSpeakers.h"

#include <cstddef>
#include <cstring>

#include "SndModules.h"
#include "SndRound16.h"

namespace snd::spk {

namespace {

constexpr float kTwoPi = 6.2831854820251465f;
constexpr float kDeg45 = 0.7853981852531433f, kDeg77 = 1.3526301383972168f,
                kDeg110 = 1.919862151145935f, kDeg150 = 2.6179938316345215f,
                kDeg210 = 3.665191411972046f, kDeg250 = 4.363323211669922f,
                kDeg282 = 4.93055534362793f, kDeg315 = 5.497786998748779f;

struct LayoutDefaults {
    uint32_t mask;
    float angle[kAngleSlots];
};

// NOTE: table at 0x0070F808 (inline literals of BuildLayoutAngles).
constexpr LayoutDefaults kLayouts[kLayoutCount] = {
    {0x42, {0, kDeg77, 0, 0, 0, 0, kDeg282}},
    {0x25, {0, 0, kDeg110, 0, 0, kDeg250, 0}},
    {0x66, {0, kDeg45, kDeg110, 0, 0, kDeg250, kDeg315}},
    {0x67, {0, kDeg45, kDeg110, 0, 0, kDeg250, kDeg315}},
    {0x7F, {0, kDeg45, kDeg110, kDeg150, kDeg210, kDeg250, kDeg315}},
    {0x7E, {0, kDeg45, kDeg110, kDeg150, kDeg210, kDeg250, kDeg315}},
};

// Main-channel slot assignment for 1..7 channels (index = count - 1).
constexpr uint8_t kSlotsByCount[7][7] = {
    {0}, {1, 6}, {0, 1, 6}, {1, 2, 5, 6}, {0, 1, 2, 5, 6}, {1, 2, 3, 4, 5, 6},
    {0, 1, 2, 3, 4, 5, 6},
};
constexpr uint8_t kLfeSlot = 7;

uint32_t ModeForSpeakerCount(uint32_t count) {
    switch (count) {
        case 2: return 1;
        case 4: return 3;
        case 6: return 0xB;
        case 8: return 0xD;
        default: return 0;
    }
}

void LinkSpeakers(LayoutAngles& out, uint32_t from, uint32_t to) {
    float span = out.angle_0[to] - out.angle_0[from];
    if (from > to) span += kTwoPi;  // wrapping round past centre
    const float inv = 1.0f / span;
    // NOTE: inside its loop the original offsets the "next" stores by the current slot as
    // well (an addressing slip); the wrap-around link at the end uses the plain index.
    out.spanNext_20[from] = span;
    out.invSpanNext_60[from] = inv;
    out.spanPrev_40[to] = span;
    out.invSpanPrev_80[to] = inv;
}

void RebuildLayouts(Speakers* speakers, const float* customAngles) {
    for (uint32_t layout = 0; layout < kLayoutCount; ++layout)
        BuildLayoutAngles(speakers, layout, customAngles);
    speakers->active_4 = speakers->InactiveBank();
}

}  // namespace

// @func 0x0070F548 brbSpeakers::BuildChannelMap
void BuildChannelMap(Speakers* speakers, uint32_t format) {
    ChannelMap& map = speakers->channelMaps_820[format];
    for (uint8_t i = 0; i < 8; ++i) {
        map.channelToSlot_10[i] = i;
        map.slotToChannel_18[i] = i;
    }
    if (format >= 14) {  // discrete: channel n plays on slot n
        const uint32_t count = format - 13;
        map.mainChannels_4 = count;
        map.channelCount_0 = count;
        map.slotMask_8 = (1u << count) - 1;
        map.format_C = format;
        return;
    }
    uint32_t mask = 0;
    uint32_t lfe = 0;
    uint32_t mainCount = format + 1;
    if (format >= 7) {  // main channels followed by an LFE channel
        mainCount = format - 6;
        lfe = 1;
        map.slotToChannel_18[kLfeSlot] = static_cast<uint8_t>(mainCount);
        map.channelToSlot_10[mainCount] = kLfeSlot;
        mask = 1u << kLfeSlot;
    }
    const uint8_t* slots = kSlotsByCount[mainCount - 1];
    for (uint32_t ch = 0; ch < mainCount; ++ch) {
        map.channelToSlot_10[ch] = slots[ch];
        map.slotToChannel_18[slots[ch]] = static_cast<uint8_t>(ch);
        mask |= 1u << slots[ch];
    }
    for (uint32_t bit = 0; bit < 8; ++bit)
        if (mask & (1u << bit)) mask |= 1u << (31 - bit);
    map.channelCount_0 = mainCount + lfe;
    map.mainChannels_4 = mainCount;
    map.slotMask_8 = mask;
    map.format_C = format;
}

// @func 0x0070F838 brbSpeakers::BuildLayoutAngles
void BuildLayoutAngles(Speakers* speakers, uint32_t layout, const float* customAngles) {
    LayoutAngles& out = speakers->InactiveBank()[layout];
    if (layout >= kLayoutCount) return;
    const LayoutDefaults& def = kLayouts[layout];
    for (int slot = 0; slot < kAngleSlots; ++slot)
        out.angle_0[slot] = customAngles ? customAngles[slot] : def.angle[slot];

    // Link each active speaker to the next one round the circle.
    int first = -1, prev = -1;
    for (int slot = 0; slot < kAngleSlots; ++slot) {
        if (!(def.mask & (1u << slot))) continue;
        if (prev != -1) LinkSpeakers(out, prev, slot);
        if (first == -1) first = slot;
        prev = slot;
    }
    if (prev != -1) LinkSpeakers(out, prev, first);
}

// @func 0x0070FD8C brbSpeakers::SetSpeakerMode
int32_t SetSpeakerMode(Speakers* speakers, uint32_t speakerCount, const float* customAngles) {
    if (g_maxSpeakers < speakerCount) return -1;
    const uint32_t mode = ModeForSpeakerCount(speakerCount);
    if (mode == 0) {
        mod::BrbLog(1, "brbSpeakers::SetSpeakerMode() Invalid speaker count: %d.", speakerCount);
        return -1;
    }
    speakers->mode_0 = mode;
    RebuildLayouts(speakers, customAngles);
    return 0;
}

// @func 0x0070FEF0 brbSpeakers::Init
int32_t InitSpeakers(Speakers* speakers, uint32_t maxSpeakers, uint32_t user) {
    std::memset(speakers, 0, sizeof(Speakers));
    speakers->self_10 = speakers;
    g_maxSpeakers = maxSpeakers;
    const uint32_t mode = ModeForSpeakerCount(maxSpeakers);
    if (mode == 0) {
        mod::BrbLog(1, "brbSpeakers::SetSpeakerMode() Invalid speaker count: %d.", maxSpeakers);
    } else {
        speakers->mode_0 = mode;
        RebuildLayouts(speakers, nullptr);
    }
    for (uint32_t format = 0; format < kChannelMapCount; ++format)
        BuildChannelMap(speakers, format);
    for (float& gain : speakers->gains_20) gain = 1.0f;
    speakers->user_C = user;
    speakers->magic_8 = 0xBEEFBEEF;
    return 0;
}

uint32_t g_maxSpeakers = 0;  // NOTE: 0x00F8EC78

static_assert(offsetof(Speakers, channelMaps_820) == offsetof(r16::OutputRouting, routings_820) &&
                  offsetof(Speakers, active_4) == offsetof(r16::OutputRouting, gainTables_4),
              "two views of one block");

Speakers& GlobalSpeakers() {
    // NOTE: one block, two views; the routing view is the one the port allocates.
    return *reinterpret_cast<Speakers*>(&r16::g_outputRouting);
}

// @func 0x0070CE94 SetSpeakerModeByCode
int32_t SetSpeakerModeByCode(uint32_t mode, const float* customAngles) {
    uint32_t count;
    switch (mode) {
        case 1: count = 2; break;
        case 3: count = 4; break;
        case 0xB: count = 6; break;
        case 0xD: count = 8; break;
        default: return -1;
    }
    return SetSpeakerMode(&GlobalSpeakers(), count, customAngles);
}

}  // namespace snd::spk

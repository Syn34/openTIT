#include <array>
#include "middleware/audio/SndSmall2.h"
#include "middleware/audio/SndRound13.h"
#include "middleware/audio/SndLog.h"
#include "middleware/audio/SndSession.h"

#include <cfenv>
#include <cmath>
#include <cstring>

#include "middleware/audio/SndHandles.h"
#include "middleware/audio/SndModules.h"
#include "middleware/audio/SndSettings.h"
#include "platform/Platform.h"

namespace snd::small2 {

static uint32_t g_pairF8DB38[2] = {0, 0};
static bool g_ready = false, g_busy = false;
static r13::Stream* g_context = nullptr;

// @func 0x0070CE84 GetFrameCount
uint32_t GetFrameCount() { return brb::g_brb.proc.frame_54; }

// @func 0x006D9E14 ResetPairF8DB38
void ResetPairF8DB38() { g_pairF8DB38[0] = g_pairF8DB38[1] = 0; }

BussPreset g_bussPresets[256] = {};
namespace {
int32_t ApplyMasterPreset(const void* data, uint32_t, const char*) {
    return settings::ApplyMasterSettings(static_cast<const RecordHeader*>(data));
}
int32_t ApplyBusPreset(const void* data, uint32_t arg, const char*) {
    return settings::ApplyBusSettings(static_cast<const RecordHeader*>(data), static_cast<int32_t>(arg));
}
int32_t ApplyReverbPreset(const void* data, uint32_t arg, const char* name) {
    return settings::ApplyLr1Preset(static_cast<const RecordHeader*>(data), static_cast<int32_t>(arg), name);
}
uint32_t g_bfgVersion = 0;  // NOTE: 0x00F8DB40
}  // namespace
BussPresetType g_bussPresetTypes[4] = {
    {0, "MasterSpeakerBuss", 0, ApplyMasterPreset},
    {1, "MasterHeadsetBuss", 0, ApplyHeadsetMasterPreset},
    {2, "PreMasterSubmixBuss", 0, ApplyBusPreset},
    {3, "ReverbBuss", 0, ApplyReverbPreset},
};

// @func 0x006D99EC BfgInitialize
int32_t BfgInitialize(const uint8_t* data, uint32_t size) {
    constexpr uint32_t kVersion = 3;
    g_pairF8DB38[1] = 0;
    const uint32_t versionHash = Crc32OfString("Version");
    const uint32_t presetsHash = Crc32OfString("BussPresets");
    const uint32_t presetHash = Crc32OfString("Preset");
    const uint32_t nameHash = Crc32OfString("Name");
    const uint32_t brbHash = Crc32OfString("BRB");
    (void)Crc32OfString("NGS");  // the other platform's data group
    for (BussPresetType& type : g_bussPresetTypes) type.nameHash_8 = Crc32OfString(type.name_4);

    auto recordName = [](const RecordHeader* r) { return r->Word(); };
    const uint8_t* block = data ? ValidateBxl2Block(data, size) : nullptr;
    if (!block) {
        ErrorPrintf("snd_bfgInitialize(): Failed to process DOM tree. Invalid buss config data file.\n");
        return 0;
    }
    const RecordHeader* root = FindRecordType1(block);
    if (!root || recordName(root) != presetsHash) return 0;
    const RecordHeader* version = FirstChildType3(root);
    if (!version || recordName(version) != versionHash) return 0;
    g_bfgVersion = version->Word(1);
    if (g_bfgVersion > kVersion) {
        ErrorPrintf("Buss configuration data is version %d, but this version of the runtime only supports version %d "
                    "through %d!\nPlease update runtimes, or re-export buss config data with a previous version.\n",
                    g_bfgVersion, kVersion, kVersion);
        return 0;
    }
    if (g_bfgVersion < kVersion) {
        ErrorPrintf("Buss configuration data is version %d, but this version of the runtime only supports version %d "
                    "through %d!\nPlease re-export buss config data with a newer tool version.\n",
                    g_bfgVersion, kVersion, kVersion);
        return 0;
    }

    for (const RecordHeader* group = FirstChildGroup(root); group; group = NextSiblingGroup(group)) {
        if (g_pairF8DB38[1] >= 256 || recordName(group) != presetHash) break;
        const RecordHeader* nameGroup = FirstChildGroup(group);
        if (!nameGroup || recordName(nameGroup) != nameHash) break;
        const RecordHeader* nameValue = FirstChildType4(nameGroup);
        if (!nameValue) break;
        const char* name = reinterpret_cast<const char*>(nameValue) + 4;
        const RecordHeader* platform = NextSiblingGroup(nameGroup);
        while (platform && recordName(platform) != brbHash) platform = NextSiblingGroup(platform);
        if (!platform) continue;
        BussPreset& preset = g_bussPresets[g_pairF8DB38[1]];
        preset.data_0 = FirstChildGroup(platform);
        preset.name_8 = name;
        preset.nameHash_4 = Crc32OfString(name);
        preset.type_C = 0xFFFFFFFFu;
        if (preset.data_0) {
            const uint32_t typeHash = recordName(static_cast<const RecordHeader*>(preset.data_0));
            for (const BussPresetType& type : g_bussPresetTypes)
                if (type.nameHash_8 == typeHash) preset.type_C = type.typeId_0;
        }
        ++g_pairF8DB38[1];
    }
    g_pairF8DB38[0] = 1;
    return 1;
}

// @func 0x006D9E30 ApplyBussPreset
int32_t ApplyBussPreset(const char* name, uint32_t arg) {
    if (!g_pairF8DB38[0]) return 0;
    const uint32_t hash = Crc32OfString(name);
    for (uint32_t i = 0; i < g_pairF8DB38[1]; ++i) {
        const BussPreset& preset = g_bussPresets[i];
        if (preset.nameHash_4 != hash) continue;
        if (!preset.data_0) {
            ErrorPrintf("snd_bfgApplyBussPresetByIndex(): No data for preset '%s' on this platform.\n",
                             preset.name_8);
            return 0;
        }
        for (const BussPresetType& type : g_bussPresetTypes)
            if (type.typeId_0 == preset.type_C && type.apply_C) return type.apply_C(preset.data_0, arg, preset.name_8);
        return 0;
    }
    return 0;
}

namespace {
float RecordFloat(const RecordHeader* record) {
    const uint32_t bits = record->Word();
    float f;
    std::memcpy(&f, &bits, sizeof f);
    return f;
}
// Value of the first type-4 record of `group`.
const RecordHeader* GroupValue(const RecordHeader* group) { return FirstChildType4(group); }
}  // namespace

// @func 0x006DA77C ApplyHeadsetMasterPreset
// Buss preset handler for the headset master chain. The preset is a run of groups:
// final volume, pre-amp gain, then a group holding the ultra-maximizer setup (two enable
// flags followed by its three parameters).
int32_t ApplyHeadsetMasterPreset(const void* data, uint32_t, const char*) {
    const auto* finalVolumeGroup = FirstChildGroup(static_cast<const RecordHeader*>(data));
    const float finalVolume = RecordFloat(GroupValue(finalVolumeGroup));
    const auto* preAmpGroup = NextSiblingGroup(finalVolumeGroup);
    const float preAmp = RecordFloat(GroupValue(preAmpGroup));

    const auto* enableA = FirstChildGroup(NextSiblingGroup(preAmpGroup));
    const bool a = GroupValue(enableA)->Word() != 0;
    const auto* enableB = NextSiblingGroup(enableA);
    const bool b = GroupValue(enableB)->Word() != 0;
    const auto* param0 = NextSiblingGroup(enableB);
    const auto* param1 = NextSiblingGroup(param0);
    const auto* param2 = NextSiblingGroup(param1);

    mod::MasterHeadsetSetPreAmpGain(preAmp);
    mod::MasterHeadsetSetupUltraMaximizer(a, b);
    mod::MasterHeadsetSetUltraMaximizerParams(RecordFloat(GroupValue(param0)), RecordFloat(GroupValue(param1)),
                                              RecordFloat(GroupValue(param2)));
    mod::MasterHeadsetSetFinalVolume(finalVolume);
    return 1;
}

// @func 0x006D7468 SndBfgApplyBussPreset
int32_t SndBfgApplyBussPreset(const char* name, uint32_t arg) {
    if (!name) {
        ErrorPrintf("%s(%d) : Invalid parameter.\n", "src/common/api.cpp", 0x1D97);
        return 0;  // NOTE: the original carries on unless its error flag (0x00F8DAD8) is set
    }
    return ApplyBussPreset(name, arg);
}

// @func 0x006F4604 IsReadyAndNotBusy
bool IsReadyAndNotBusy() { return g_ready && !g_busy; }
void SetReadyFlags(bool ready, bool busy) {
    g_ready = ready;
    g_busy = busy;
}

// @func 0x006FEA98 GetContextSub1EE8
midi::MidiClock* GetContextSub1EE8() { return g_context ? &g_context->midiClock_1EE8 : nullptr; }
void SetContext(r13::Stream* stream) { g_context = stream; }
void ClearContextIf(const void* ctx) {
    if (g_context == ctx) g_context = nullptr;
}

// The C runtime's floating-point environment routines (fegetenv / fesetenv /
// feraiseexcept). The PPU environment word is the FPSCR; on PC only its rounding field
// (low two bits: nearest, zero, +inf, -inf) and the five exception flags are modelled.
static const int kRoundingModes[4] = {FE_TONEAREST, FE_TOWARDZERO, FE_UPWARD, FE_DOWNWARD};

// @func 0x00706BDC ReadFpStatus
int ReadFpStatus(uint32_t* out) {
    int mode = std::fegetround();
    uint32_t bits = 0;
    for (uint32_t i = 0; i < 4; ++i)
        if (kRoundingModes[i] == mode) bits = i;
    *out = bits;
    return 0;
}

// @func 0x00706800 WriteFpStatus
int WriteFpStatus(const uint32_t* env) {
    std::fesetround(kRoundingModes[*env & 3]);
    return 0;
}

// The original provokes each requested exception with a division chosen to raise it
// (0/0, 1/0, 1e300/1e-300, 1e-300/1e300, 2/3).
// @func 0x007067C4 RaiseFpExceptions
int RaiseFpExceptions(uint32_t mask) {
    int excepts = 0;
    if (mask & kFpInvalid) excepts |= FE_INVALID;
    if (mask & kFpDivByZero) excepts |= FE_DIVBYZERO;
    if (mask & kFpOverflow) excepts |= FE_OVERFLOW;
    if (mask & kFpUnderflow) excepts |= FE_UNDERFLOW;
    if (mask & kFpInexact) excepts |= FE_INEXACT;
    return std::feraiseexcept(excepts);
}

// @func 0x00703CF0 SleepMicroseconds
int SleepMicroseconds(uint32_t usec) {
    plat::SleepUsec(usec);
    return 0;
}

// @func 0x0070FEC4 StateBlockAE0::Clear
void StateBlockAE0::Clear() { std::memset(bytes, 0, sizeof bytes); }
// @func 0x007036B0 FindTerminatorOrTail
hand::SoundInstance* FindTerminatorOrTail(hand::SoundInstance* first) {
    hand::SoundInstance* last = nullptr;
    for (hand::SoundInstance* o = first; o; o = o->parent_228) {
        last = o;
        if (hand::HandleType(o->handle_0) == kChainKindTerminator) break;
    }
    return last;
}

// @func 0x007036E4 FindLastBeforeTerminator
hand::SoundInstance* FindLastBeforeTerminator(hand::SoundInstance* first) {
    hand::SoundInstance* last = nullptr;
    for (hand::SoundInstance* o = first; o && hand::HandleType(o->handle_0) != kChainKindTerminator;
         o = o->parent_228)
        last = o;
    return last;
}

// @func 0x00703CB8 StreamRequestOwner::Configure
void StreamRequestOwner::Configure(int32_t mode, int32_t, int32_t param) {
    StreamRequest* r = request_20;
    r->field_2C = mode;
    r->field_34 = param;
    r->field_38 = mode ? -4 : 1;
    r->field_28 = -1;
}

// @func 0x0070DC88 AtomicState20::SetActive
void AtomicState20::SetActive(bool active) {
    uint32_t cur = word_20.load();
    uint32_t next;
    do {
        next = (cur & ~3u) | (active ? 1u : 0u);
    } while (!word_20.compare_exchange_weak(cur, next));
}

// @func 0x0070F0A4 Timeout4C::Expired
bool Timeout4C::Expired() const {
    if (start_4C == -1) return false;
    uint32_t start = static_cast<uint32_t>(start_4C);
    return now_5C >= start && now_5C - start > limit_58;
}

// If the pending bit (0x8) is set it is consumed; otherwise the acknowledged bit (0x10) is set.
// @func 0x00710754 AtomicFlags10::Acknowledge
void AtomicFlags10::Acknowledge() {
    uint64_t cur = flags_10->load();
    uint64_t next;
    do {
        next = (cur & 8) ? (cur & ~uint64_t(8)) : (cur | 0x10);
    } while (!flags_10->compare_exchange_weak(cur, next));
}

// @func 0x006F76A0 StreamBlock::Release
void StreamBlock::Release() {
    field_54 = 0;
    field_238 = 0;
    if (allocated_240) {
        allocated_240 = 0;
        byte_245 = 0;
        ++g_releasedBlockCount;
    }
}
uint32_t g_releasedBlockCount = 0;

// @func 0x00704EC0 FlagEntryTable::Reset
// Clears the header counters and every entry's second word and flags (the first word of
// each entry is left alone).
void FlagEntryTable::Reset() {
    field_4 = field_8 = field_C = field_10 = 0;
    for (Entry& e : entries_14) {
        e.field_4 = 0;
        e.flagA_8 = 0;
        e.flagB_9 = 0;
    }
}

// @func 0x00704F78 FlagEntryTable::Init
void FlagEntryTable::Init(uint32_t owner) {
    *this = FlagEntryTable{};
    field_0 = owner;
}

// @func 0x00705368 FlagEntryTable::ClearFlagA
int FlagEntryTable::ClearFlagA(int index) {
    Entry& e = entries_14[index];
    if (!e.flagA_8) return -1;
    e.flagA_8 = 0;
    return 0;
}
// @func 0x007053D0 FlagEntryTable::ClearFlagB
int FlagEntryTable::ClearFlagB(int index) {
    Entry& e = entries_14[index];
    if (!e.flagB_9) return -1;
    e.flagB_9 = 0;
    return 0;
}

// @func 0x00710198 PairLookup::Fetch
void PairLookup::Fetch(uint32_t out[2]) const {
    const Pair& p = table_10[owner_18->sub_18->index_248].pair;
    out[0] = p.a;
    out[1] = p.b;
}

// @func 0x00716ED8 RefRequest::Complete
void RefRequest::Complete(uint32_t result, uint32_t, uint32_t extra) {
    shared_20->pending_4.fetch_sub(1);
    result_28 = result;
    extra_30 = extra;
    done_34 = 1;
}

// @func 0x006FDAD4 Cursor64::Reset
int Cursor64::Reset() {
    if (active_C) value_0 = value_8 = value_10 = value_18 = 0;
    return 0;
}

static ChannelBlock g_channelBlocks[kChannelBlockCount];
// @func 0x0070CE44 GetChannelBlock
int GetChannelBlock(uint32_t index, ChannelBlock** out) {
    if (!out) return -1;
    *out = nullptr;
    if (index >= kChannelBlockCount) return -1;
    *out = &g_channelBlocks[index];
    return 0;
}

// Waits until the busy bit (0x2) is clear, sets it and returns the previous bit 0.
// @func 0x0070DE14 AtomicState20::AcquireBusy
bool AtomicState20::AcquireBusy() {
    uint32_t cur = word_20.load();
    for (;;) {
        if (cur & 2) {
            cur = word_20.load();
            continue;
        }
        if (word_20.compare_exchange_weak(cur, cur | 2)) return (cur & 1) != 0;
    }
}

// Marks the channel named by the high byte of the request's header as pending
// (bit 32+n) and clears the six status bits 0xFC000000.
// @func 0x00710B40 AtomicFlags10::MarkChannel
int AtomicFlags10::MarkChannel(const uint32_t* header) {
    uint64_t bit = uint64_t(1) << (32 + (*header >> 24));
    uint64_t cur = flags_10->load();
    while (!flags_10->compare_exchange_weak(cur, (cur | bit) & ~uint64_t(0xFC000000))) {
    }
    return 0;
}

// Marks every channel in the mask as pending (bits 32+) and clears the six status bits.
// @func 0x00710BF0 AtomicFlags10::MarkChannels
int AtomicFlags10::MarkChannels(int32_t channelMask) {
    const uint64_t bits = channelMask == -1 ? 0xFFFFFFFF00000000ull : uint64_t(uint32_t(channelMask)) << 32;
    uint64_t cur = flags_10->load();
    while (!flags_10->compare_exchange_weak(cur, (cur | bits) & ~uint64_t(0xFC000000))) {
    }
    return 0;
}

// @func 0x00715560 QueueState::Reset
int QueueState::Reset() {
    *this = QueueState{};
    return 0;
}

static uint64_t g_reservedChannelMask = 0;
// @func 0x006D99A4 IsChannelFree
bool IsChannelFree(int channel) {
    if (channel < 0 || channel > 63) return false;
    return (g_reservedChannelMask & (uint64_t(1) << channel)) == 0;
}
void SetChannelReserved(int channel, bool reserved) {
    if (reserved)
        g_reservedChannelMask |= uint64_t(1) << channel;
    else
        g_reservedChannelMask &= ~(uint64_t(1) << channel);
}

// @func 0x006E75E4 ChildOwner::HasKind4Child
bool ChildOwner::HasKind4Child() const {
    for (const Child* c = first_22C; c; c = c->next_230)
        if (((c->header_0 >> 24) & 0x1F) == 4) return true;
    return false;
}

// @func 0x006DC208 FindChunk
const Chunk* FindChunk(const Chunk* chunk, uint32_t tag) {
    if (!chunk) return nullptr;
    for (; chunk->tag; chunk = reinterpret_cast<const Chunk*>(reinterpret_cast<const uint8_t*>(chunk) + chunk->size))
        if (chunk->tag == tag) return chunk;
    return nullptr;
}

static FreeStack g_freeStacks[kFreeStackCount];
FreeStack& GetFreeStack(int pool) { return g_freeStacks[pool]; }
// @func 0x006EFE44 PopFree
uint32_t PopFree(int pool) {
    FreeStack& s = g_freeStacks[pool];
    if (s.count == 0) return 0;
    return s.items[--s.count];
}

// @func 0x007040E0 IsSupportedFormat
bool IsSupportedFormat(uint8_t format) { return format == 1 || format == 2 || format == 4 || format == 6; }

// @func 0x007147FC CommandQueue::Write
void CommandQueue::Write(uint32_t a, uint32_t b, uint64_t p0, uint64_t p1) {
    Command& c = blocks_40[block_60][index_58];
    dirty_70 = 1;
    c.param0 = p0;
    c.param1 = p1;
    c.serial = serial_5C;
    c.a = a;
    c.b = b;
}

uint32_t g_defaultTriTag = 0;  // 0x011D8BDC
// @func 0x007084E8 TriQuad::Init
void TriQuad::Init() {
    for (Quad& q : quads) q = {0, 0, 0, g_defaultTriTag};
}

// Records: {u8 type, u8, u16 length}; the stride is the length rounded up to 4 bytes.
// @func 0x0070AC74 FindRecordType1
const RecordHeader* FindRecordType1(const uint8_t* block) {
    const uint8_t* p = block + 8;
    for (;;) {
        const RecordHeader* r = reinterpret_cast<const RecordHeader*>(p);
        if (r->type == 1) return r;
        if (r->type == 0xA) return nullptr;  // end marker
        p += ((r->Length() - 1) & ~3u) + 4;
    }
}

namespace {
const RecordHeader* NextRecord(const RecordHeader* r) {
    return reinterpret_cast<const RecordHeader*>(reinterpret_cast<const uint8_t*>(r) +
                                                 ((r->Length() - 1) & ~3u) + 4);
}
}  // namespace

// @func 0x0070ACC4 NextSiblingRecord
const RecordHeader* NextSiblingRecord(const RecordHeader* record) {
    int depth = record->type == 1 ? 1 : 0;
    for (const RecordHeader* r = NextRecord(record);; r = NextRecord(r)) {
        if (r->type == 0xA) return nullptr;
        if (r->type == 2) {
            if (depth <= 0) return nullptr;  // closes the enclosing group
            --depth;
            continue;
        }
        if (depth == 0) return r;
        if (r->type == 1) ++depth;
    }
}

// @func 0x0070ABC8 ValidateBxl2Block
const uint8_t* ValidateBxl2Block(const uint8_t* data, uint32_t size) {
    if (data[size - 4] != 0xA || data == nullptr) return nullptr;
    if (data[0] != 'B' || data[1] != 'X' || data[2] != 'L' || data[3] != '2') return nullptr;
    // NOTE: the original also runs a block check hook (0x0070AF58) that always passes.
    return data;
}

// @func 0x0070AF60 Crc32
uint32_t Crc32(const uint8_t* data, uint32_t length, uint32_t crc) {
    static const auto table = [] {
        std::array<uint32_t, 256> t{};
        for (uint32_t i = 0; i < 256; ++i) {
            uint32_t c = i;
            for (int k = 0; k < 8; ++k) c = (c & 1) ? 0xEDB88320u ^ (c >> 1) : c >> 1;
            t[i] = c;
        }
        return t;
    }();
    if (!data) return 0;
    crc = ~crc;
    for (uint32_t i = 0; i < length; ++i) crc = table[(crc ^ data[i]) & 0xFF] ^ (crc >> 8);
    return ~crc;
}

// @func 0x0070B0F4 Crc32OfString
uint32_t Crc32OfString(const char* text) {
    return Crc32(reinterpret_cast<const uint8_t*>(text), static_cast<uint32_t>(std::strlen(text)), 0);
}

// @func 0x0070ADD8 NextSiblingGroup
const RecordHeader* NextSiblingGroup(const RecordHeader* record) {
    const RecordHeader* r = NextSiblingRecord(record);
    while (r && r->type != 1) r = NextSiblingRecord(r);
    return r;
}

namespace {
const RecordHeader* FirstChildOfType(const RecordHeader* group, uint8_t type) {
    const RecordHeader* r = nullptr;
    if (group->type == 1) {
        const auto* first = reinterpret_cast<const RecordHeader*>(reinterpret_cast<const uint8_t*>(group) + 8);
        if (first->type != 2) r = first;  // an immediate close means no children
    }
    while (r && r->type != type) r = NextSiblingRecord(r);
    return r;
}
}  // namespace

// @func 0x0070AD6C FirstChildGroup
const RecordHeader* FirstChildGroup(const RecordHeader* group) { return FirstChildOfType(group, 1); }
// @func 0x0070AE18 FirstChildType3
const RecordHeader* FirstChildType3(const RecordHeader* group) { return FirstChildOfType(group, 3); }
// @func 0x0070AE84 FirstChildType4
const RecordHeader* FirstChildType4(const RecordHeader* group) { return FirstChildOfType(group, 4); }

// @func 0x007160E4 BitSet::Init
int BitSet::Init(uint32_t bitCount) {
    uint32_t words = (bitCount + 31) / 32;
    for (uint32_t i = 0; i < words; ++i) bits_C[i] = 0;
    count_0 = bitCount;
    words_4 = words;
    field_8 = 0;
    return 0;
}

// Expands an 11-bit two's-complement value (0..2047) to the full 16-bit range.
// @func 0x006E2A00 Expand11BitSigned
int32_t Expand11BitSigned(int32_t v) {
    int32_t scaled = v * 32767;
    if (v < 0x400) return scaled / 1023;
    return (scaled - 32767 * 1024) / 1024 - 32767;
}

// Quarter-wave table: trunc(32767 * cos(i * pi / 1024)), i = 0..512.
static const int16_t* CosTable() {
    static int16_t table[0x201];
    static bool built = false;
    if (!built) {
        for (int i = 0; i <= 0x200; ++i)
            table[i] = static_cast<int16_t>(32767.0 * std::cos(i * 3.14159265358979323846 / 1024.0));
        built = true;
    }
    return table;
}
// @func 0x006E2908 FixedCos
int32_t FixedCos(int32_t /*unused*/, int32_t angle) {
    const int16_t* t = CosTable();
    if (angle <= 0x200) return t[angle];
    if (angle <= 0x400) return -t[0x400 - angle];
    if (angle <= 0x600) return -t[angle - 0x400];
    return t[0x800 - angle];
}

// Additive lagged generator over 250 16-bit words (taps 250/103, R250 style).
// The console's program holds the 250 start values as data; any well mixed
// ones do. They must not be zero: the generator would only return zeros then
// and every random choice in a sound would always come out the same.
struct R250Table {
    uint16_t values[250];
    R250Table() {
        uint32_t state = 0x2545F491u;
        for (uint16_t& value : values) {
            // One step of splitmix32 (public domain).
            state += 0x9E3779B9u;
            uint32_t z = state;
            z = (z ^ (z >> 16)) * 0x85EBCA6Bu;
            z = (z ^ (z >> 13)) * 0xC2B2AE35u;
            value = static_cast<uint16_t>((z ^ (z >> 16)) >> 8);
        }
    }
};
static R250Table g_r250Table;
static uint16_t (&g_r250)[250] = g_r250Table.values;
static int16_t g_r250Index = 0;
uint16_t* R250State() { return g_r250; }
// @func 0x006E4574 R250Next
uint16_t R250Next() {
    int i = g_r250Index;
    int j = i >= 147 ? i - 147 : i + 103;
    uint16_t v = g_r250[i] ^ g_r250[j];
    g_r250[i] = v;
    g_r250Index = static_cast<int16_t>(i >= 249 ? 0 : i + 1);
    return v;
}

uint32_t g_voiceBitCount = 0;  // 0x011D86A4
// @func 0x006E7584 VoiceBitmap::Any
bool VoiceBitmap::Any() const {
    int words = static_cast<int>(g_voiceBitCount + 31) / 32;
    for (int i = 0; i < words; ++i)
        if (bits_14[i]) return true;
    return false;
}

}  // namespace snd::small2

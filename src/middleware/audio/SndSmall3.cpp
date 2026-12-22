#include "middleware/audio/SndSmall3.h"

#include <cstring>

namespace snd::small3 {

// @func 0x006E2898 HashNameFnv1
uint32_t HashNameFnv1(const char* name, uint32_t seed) {
    uint32_t h = seed;
    for (const unsigned char* p = reinterpret_cast<const unsigned char*>(name); *p; ++p)
        h = (h * 16777619u) ^ *p;
    return h;
}

// @func 0x0070507C ClaimRing::TryClaimWrite
int32_t ClaimRing::TryClaimWrite() {
    int32_t fill = Pending();
    if (static_cast<uint32_t>(fill) >= capacity) return -1;
    Slot& s = slots[writeIndex];
    if (s.readClaimed || s.writeClaimed) return -1;
    s.writeClaimed = 1;
    return static_cast<int32_t>(writeIndex);
}

// @func 0x007050E4 ClaimRing::TryClaimRead
int32_t ClaimRing::TryClaimRead() {
    int32_t fill = Pending();
    if (fill == 0) return -1;
    Slot& s = slots[readIndex];
    if (s.readClaimed || s.writeClaimed) return -1;
    s.readClaimed = 1;
    return static_cast<int32_t>(readIndex);
}

// @func 0x00705274 ClaimRing::CountWriteClaimedPending
uint32_t ClaimRing::CountWriteClaimedPending() const {
    uint32_t n = 0;
    uint32_t idx = readIndex;
    for (int32_t i = 0; i < Pending(); ++i) {
        if (slots[idx].writeClaimed) ++n;
        if (++idx >= capacity) idx = 0;
    }
    return n;
}

// @func 0x007052EC ClaimRing::CountReadClaimedFree
uint32_t ClaimRing::CountReadClaimedFree() const {
    uint32_t n = 0;
    uint32_t idx = writeIndex;
    int32_t freeSlots = static_cast<int32_t>(capacity) - Pending();
    for (int32_t i = 0; i < freeSlots; ++i) {
        if (slots[idx].readClaimed) ++n;
        if (++idx >= capacity) idx = 0;
    }
    return n;
}

// @func 0x00705148 ClaimRing::FirstReadyFromRead
int32_t ClaimRing::FirstReadyFromRead() const {
    if (Pending() <= 0) return -1;
    int32_t i = static_cast<int32_t>(readIndex);
    do {
        if (!slots[i].readClaimed && slots[i].writeClaimed) return i;
        if (++i >= static_cast<int32_t>(capacity)) i = 0;
    } while (i != static_cast<int32_t>(writeIndex));
    return -1;
}

// @func 0x007051D0 ClaimRing::NextReadyAfter
int32_t ClaimRing::NextReadyAfter(int32_t index) const {
    int32_t i = index + 1;
    if (i >= static_cast<int32_t>(capacity)) i = 0;
    while (i != static_cast<int32_t>(writeIndex)) {
        if (!slots[i].readClaimed && slots[i].writeClaimed) return i;
        if (++i >= static_cast<int32_t>(capacity)) i = 0;
    }
    return -1;
}

// NOTE: like the original, inserting in the middle does not update the neighbour's
// back link (callers only insert at the ends in practice).
// @func 0x0070D8D0 NodeList::InsertBefore
void NodeList::InsertBefore(ListNode* node, ListNode* pos) {
    ++count;
    if (!head && !tail) {
        head = tail = node;
        node->prev = node->next = nullptr;
    } else if (pos == head) {
        node->prev = nullptr;
        node->next = pos;
        pos->prev = node;
        head = node;
    } else {
        node->next = pos;
        node->prev = pos->prev;
        pos->prev = node;
    }
}

// @func 0x0070DB90 NodeList::Contains
bool NodeList::Contains(const ListNode* node) const {
    if (!node) return false;
    while (node->prev) node = node->prev;
    return node == head;
}

// @func 0x0070D940 NodeList::InsertAfter
void NodeList::InsertAfter(ListNode* node, ListNode* pos) {
    ++count;
    if (!head && !tail) {
        head = tail = node;
        node->prev = node->next = nullptr;
    } else if (pos == tail) {
        node->prev = pos;
        node->next = nullptr;
        pos->next = node;
        tail = node;
    } else {
        node->prev = pos;
        node->next = pos->next;
        pos->next = node;
    }
}

// @func 0x0070DAF8 NodeList::Remove
void NodeList::Remove(ListNode* node) {
    --count;
    if (head == tail) {
        node->prev = node->next = nullptr;
        head = tail = nullptr;
    } else if (node == head) {
        ListNode* next = node->next;
        next->prev = nullptr;
        node->prev = node->next = nullptr;
        head = next;
    } else if (node == tail) {
        ListNode* prev = node->prev;
        prev->next = nullptr;
        node->prev = node->next = nullptr;
        tail = prev;
    } else {
        node->prev->next = node->next;
        node->next->prev = node->prev;
        node->prev = node->next = nullptr;
    }
}

// @func 0x006E2980 TriangleLfo
int32_t TriangleLfo(void* /*unused*/, int32_t phase) {
    if (phase < 0x200) return phase * 32767 / 512;                       // rising 0 -> peak
    if (phase < 0x600) return 32767 - (phase - 0x200) * 2 * 32767 / 1024;  // falling to trough
    return (phase - 0x600) * 32767 / 512 - 32767;                        // rising back to 0
}

// @func 0x0070412C StreamFormatFor
int32_t StreamFormatFor(uint8_t codec, int32_t channels) {
    switch (codec) {
    case 1:
        return channels == 1 ? 1 : -1;
    case 2:
    case 3:
    case 4:
        return channels == 1 ? 0 : -1;
    case 6:
        if (channels == 1) return 2;
        if (channels == 2) return 3;
        return 4;
    default:
        return -1;
    }
}

// @func 0x006EE0BC ParamBlock::SetDefaults
void ParamBlock::SetDefaults() {
    *this = ParamBlock{};
    volume = 100;
    priority = -1;
    enabled = 1;
    pan = 0x80;
    range = 0x20;
}

// @func 0x006DC004 CopyVoiceStatus
void CopyVoiceStatus(const VoiceSettings& in, VoiceStatus& out) {
    out.f0 = in.f8;
    out.w4 = in.wC;
    out.f8 = in.f10;
    out.wC = in.w14;
    out.f10 = in.f18;
    out.f14 = in.f1C;
    out.f18 = in.f20;
    out.w1C = in.w24;
    out.active = in.handle_28 != 0;
    out.f24 = in.f2C;
    out.w28 = in.w30;
}

static IdRecord* g_registeredIds[8];  // 0x00F8E540

void SetRegisteredId(int slot, IdRecord* record) { g_registeredIds[slot] = record; }

// @func 0x006E7A84 FindRegisteredId
IdRecord* FindRegisteredId(int32_t id) {
    for (IdRecord* r : g_registeredIds)
        if (r && r->id == id) return r;
    return nullptr;
}

static const uint32_t g_rateFilterTable[1] = {};  // NOTE: shared table at 0x00F10980

// @func 0x007161F8 RateSetup::Init
int32_t RateSetup::Init(uint32_t in, uint32_t out) {
    inRate = in;
    outRate = out;
    invInRate = 1.0f / static_cast<float>(in);
    invOutRate = 1.0f / static_cast<float>(out);
    ratio = invOutRate * static_cast<float>(in);
    inBytes = in * 4;
    table_1C = g_rateFilterTable;
    return 0;
}

// @func 0x006F6914 InitOpenParams
int32_t InitOpenParams(OpenParams* p) {
    if (!p || p->size != static_cast<int32_t>(sizeof(OpenParams))) return -7;
    *p = OpenParams{};
    p->size = sizeof(OpenParams);
    p->field_4 = 0x65;
    p->field_8 = -1;
    p->bufferSize = 0x800;
    p->field_1C = 8;
    return 0;
}

// @func 0x006DBF70 CopyVoiceStatusChecked
void CopyVoiceStatusChecked(const VoiceParams& in, VoiceStatus& out) {
    constexpr float kUnset = 4294967296.0f;
    out.f0 = in.f8;
    out.w4 = in.wC;
    out.f8 = in.f10;
    out.wC = in.w14;
    out.f10 = in.level_18;
    bool limitUnset = in.limit_1C == kUnset;
    out.f14 = limitUnset ? in.level_18 : 0.0f;
    out.f18 = limitUnset ? 1.0f : in.limit_1C;
    out.w1C = in.w20;
    out.active = in.level_18 == kUnset;
    out.f24 = in.f24;
    out.w28 = in.w28;
}

// @func 0x006F8848 FormatCache::MatchOrAdopt
bool FormatCache::MatchOrAdopt(const FormatDescriptor& d) {
    if (tag_585[0] == 0) {
        std::memcpy(tag_585, d.tag, 4);
        word_580 = d.word_58;
        return true;
    }
    return std::memcmp(tag_585, d.tag, 4) == 0 && word_580 == d.word_58;
}

static BitmapPool g_soundBlockPool;
BitmapPool& SoundBlockPool() { return g_soundBlockPool; }

// @func 0x007007C8 BitmapPool::Allocate
void* BitmapPool::Allocate() {
    for (uint32_t i = 0; i < count; ++i) {
        uint32_t bit = 1u << i;
        if (!(mask & bit)) {
            mask |= bit;
            ++allocs;
            return base + i * stride;
        }
    }
    return nullptr;
}

// @func 0x00714848 StreamPass::Restart
void StreamPass::Restart() {
    position_68 = 0;
    ended_70 = 0;
    ++passCount_58;
    ++restartCount_5C;
}

// @func 0x007154A0 TickClock::Init
int32_t TickClock::Init(uint32_t callback, uint32_t user, uint32_t ticksPerPeriod, uint32_t ticks,
                        uint32_t frequency) {
    callback_3C = callback;
    user_38 = user;
    ticksPerPeriod_34 = ticksPerPeriod;
    ticks_30 = ticks;
    frequency_14 = frequency;
    elapsed_28 = 0;
    active = 1;
    tickUsec_20 = static_cast<double>(ticks) * 1e6 / static_cast<double>(frequency);
    periodUsec_18 = static_cast<double>(ticksPerPeriod) * tickUsec_20;
    return 0;
}

// @func 0x006DBA20 ControllerCurve
float ControllerCurve(int8_t value, int8_t curve) {
    float v = static_cast<float>(value);
    if (v < 0.0f) v = 0.0f;
    if (v > 127.0f) v = 127.0f;
    if (curve == 2) return v * v / 16129.0f;
    if (curve == 1) return 1.0f - (127.0f - v) * (127.0f - v) / 16129.0f;
    return v / 127.0f;
}

// @func 0x00706A70 FastLog2
float FastLog2(float x) {
    uint32_t bits;
    std::memcpy(&bits, &x, sizeof bits);
    int32_t exponent = static_cast<int32_t>((bits >> 23) & 0xFF) - 127;
    bits -= static_cast<uint32_t>(exponent) << 23;  // mantissa scaled into [1, 2)
    float m;
    std::memcpy(&m, &bits, sizeof m);
    float t = m - 1.0f;
    float t4 = (t * t) * (t * t);
    float lo = t * 0.47868481f - 0.72116590f;
    lo = t * lo + 1.44268990f;
    float hi = t * -0.00931050f + 0.05206469f;
    hi = t * hi - 0.13753124f;
    hi = t * hi + 0.24187370f;
    hi = t * hi - 0.34730548f;
    return t * lo + t4 * hi + static_cast<float>(exponent);
}

}  // namespace snd::small3

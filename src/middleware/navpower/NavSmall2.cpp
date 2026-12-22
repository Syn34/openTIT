#include "middleware/navpower/NavSmall2.h"
#include "middleware/navpower/NavArea.h"
#include "middleware/navpower/NavSmall3.h"
#include "middleware/navpower/NavMover.h"

#include <cstring>

#include "platform/Platform.h"

namespace navpower::small2 {

// Global debug/config state reachable from the NavPower system singleton.
// NOTE: the original reached these through several pointers; flattened here.
struct SystemConfig {
    const Context* current = nullptr;
};
static SystemConfig g_config;
static Context g_defaultContext;  // 0x011ADD14
uint32_t g_defaultTag = 0;

// @func 0x00A73F10 PtrArray::At
void* PtrArray::At(int index) const { return data[index]; }

// @func 0x00615704 BoundedPtrList::Get
void* BoundedPtrList::Get(int index) const {
    if (index < 0 || index >= count_68) return nullptr;
    return data_64[index];
}

// @func 0x00A73F28 IndirectSlotTable::Resolve
uint32_t IndirectSlotTable::Resolve(int index) const {
    uint32_t** slot = slots_18[index];
    return slot ? **slot : 0;
}

// @func 0x0065B094 RingNode::SetValueOnRing
void RingNode::SetValueOnRing(uint32_t value) {
    RingNode* node = this;
    do {
        node->value_10 = value;
        node = node->next_14;
    } while (node != this);
}

// @func 0x006A1D4C CopyVec3
void CopyVec3(Vec3& dst, const Vec3& src) { dst = src; }

// @func 0x0067C3DC EightCounts::Init
void EightCounts::Init() {
    field_0 = 0;
    for (uint8_t& c : counts) c = 8;
}

// @func 0x0066DA54 Offset30::AddOffset
void Offset30::AddOffset(const Vec3& d) {
    offset_30.x += d.x;
    offset_30.y += d.y;
    offset_30.z += d.z;
}

// @func 0x00677FC8 GetHandleId
int32_t GetHandleId(HandleTarget* const* handle) {
    if (!handle || !*handle) return -1;
    return (*handle)->id_8;
}

// @func 0x0067C40C BitMask14::SetBit
void BitMask14::SetBit(int bit, bool on) {
    if (on)
        bits_14 |= 1u << bit;
    else
        bits_14 &= ~(1u << bit);
}

void SetCurrentContext(const Context* context) { g_config.current = context; }
const Context& CurrentContext() { return g_config.current ? *g_config.current : g_defaultContext; }
// @func 0x0067A224 GetCurrentContextWord
uint32_t GetCurrentContextWord() { return CurrentContext().word_4; }
// @func 0x0067A868 GetCurrentContextValue
float GetCurrentContextValue() { return CurrentContext().value_0; }

static int CompareFloats(float a, float b) {
    if (a > b) return 1;
    if (a < b) return -1;
    return 0;
}
// @func 0x0066BCD8 CompareByPointeeX
int CompareByPointeeX(const void* a, const void* b) {
    return CompareFloats((*static_cast<Vec3* const*>(a))->x, (*static_cast<Vec3* const*>(b))->x);
}
// @func 0x0066C384 CompareByPointeeY
int CompareByPointeeY(const void* a, const void* b) {
    return CompareFloats((*static_cast<Vec3* const*>(a))->y, (*static_cast<Vec3* const*>(b))->y);
}
// @func 0x0066C354 CompareByPointeeZ
int CompareByPointeeZ(const void* a, const void* b) {
    return CompareFloats((*static_cast<Vec3* const*>(a))->z, (*static_cast<Vec3* const*>(b))->z);
}
// @func 0x0067475C CompareByScore
int CompareByScore(const Scored10* a, const Scored10* b) { return CompareFloats(a->score_10, b->score_10); }

// @func 0x0067A2C4 ByteSwap32InPlace
void ByteSwap32InPlace(uint8_t* bytes) {
    uint8_t t = bytes[0];
    bytes[0] = bytes[3];
    bytes[3] = t;
    t = bytes[1];
    bytes[1] = bytes[2];
    bytes[2] = t;
}

Vec3 g_initialPosition = {0, 0, 0};  // 0x011AD0C8
// @func 0x00627E24 TrackedPoint::Init
void TrackedPoint::Init() {
    flag_20 = 0;
    pos = g_initialPosition;
    field_C = field_10 = 0;
    field_18 = 0;
}

// @func 0x0066BD08 CopyRecordPayload
RecordPayload CopyRecordPayload(const Record* const* src) {
    const Record& r = **src;
    return {r.field_10, r.field_14, r.field_18, r.field_1C, r.field_20, r.field_24};
}

// @func 0x00686CB0 RampValue
float RampValue(float x, float lo, float hi, float scale) {
    if (x <= lo) return 0.0f;
    if (x >= hi) return scale;
    return scale * ((x - lo) / (hi - lo));
}

// @func 0x0061500C SlotIterator::Advance
void SlotIterator::Advance() {
    do {
        ++index_4;
    } while (index_4 < container_0->count_1C && !container_0->slots_20[index_4]);
}

// @func 0x0067A7D8 ByteSwapWordInPlace
// @func 0x0067A820 ByteSwapWordInPlace
void ByteSwapWordInPlace(uint32_t* word) {
    uint32_t v = *word;
    *word = (v >> 24) | ((v >> 8) & 0xFF00) | ((v << 8) & 0xFF0000) | (v << 24);
}

// @func 0x0069DBE0 WeightedLink::IsActive
bool WeightedLink::IsActive() const { return link_18 && *link_18 && weight_0 > 0.0f; }


// @func 0x006C2554 GetPositionOrDefault
Vec3 GetPositionOrDefault(const Positioned14* p) { return p ? p->pos_14 : small::g_defaultVector; }

// Time base runs at 80 MHz on the original hardware (see Stopwatch).
// @func 0x0067FF98 ElapsedMicroseconds
uint32_t ElapsedMicroseconds(const small::Stopwatch& sw) {
    uint64_t total = sw.elapsed;
    if (sw.running) {
        uint64_t now;
        do {
            now = plat::GetTimeBase();
        } while (now == 0);
        total += now - sw.start;
    }
    return static_cast<uint32_t>(total / 80);
}

// @func 0x0065713C CountKind1Edges
int CountKind1Edges(const area::Area& area) {
    int n = 0;
    const area::Area::Edge* edges = area.Edges();
    for (uint32_t i = 0; i < area.EdgeCount(); ++i)
        if (((edges[i].pad_10[0] >> 13) & 3) == 1) ++n;
    return n;
}

void (*g_navFree)(void* block) = nullptr;
// Blocks from the aligned allocator store the distance back to the real allocation in
// the word 8 bytes before the user pointer.
// @func 0x00A798B8 AlignedFree
void AlignedFree(void* /*allocator*/, void* p) {
    uint8_t* user = static_cast<uint8_t*>(p);
    uint32_t back;
    std::memcpy(&back, user - 8, sizeof back);
    if (g_navFree) g_navFree(user - back);
}

// Moves the point at +0x10 back by the displacement from 'from' to 'to'.
// @func 0x0066E120 ExpandBox
Box ExpandBox(float margin, const Box& b) {
    return {{b.min.x - margin, b.min.y - margin, b.min.z - margin},
            {b.max.x + margin, b.max.y + margin, b.max.z + margin}};
}

// @func 0x00686BC0 MakeSegmentInfo
SegmentInfo MakeSegmentInfo(const SegmentSource& src) {
    SegmentInfo info;
    info.field_0 = src.field_48;
    info.field_4 = src.field_4C;
    info.field_8 = src.field_F8;
    info.field_C = src.field_80;
    info.hasLength_10 = src.length_40 > 0.0f;
    info.length_14 = src.length_40;
    info.value_18 = src.value_44;
    info.field_1C = 0.0f;
    return info;
}

// @func 0x00A7A798 IndexMap::Init
void IndexMap::Init(int32_t* const* storage, int32_t count) {
    storage_0 = storage;
    count_4 = count;
    for (int32_t i = 0; i < count; ++i) (*storage)[i] = -1;
}

// @func 0x00A7B6A0 KeyTable::Init
void KeyTable::Init() {
    entries_0 = static_cast<Entry*>(small3::GetMapAllocator()->Allocate(16 * sizeof(Entry)));
    flags_4 = 0;
    lastIndex_8 = 15;
    if (entries_0) Clear();
}

// Open addressing with linear probing; the mask is lastIndex_8 (capacity - 1).
// @func 0x00A7B2D8 KeyTable::Find
uint32_t KeyTable::Find(int32_t key) const {
    const uint32_t mask = static_cast<uint32_t>(lastIndex_8);
    uint32_t i = (static_cast<uint32_t>(key) >> 4) * 0x9E3779B1u & mask;
    while (entries_0[i].key != -1) {
        if (entries_0[i].key == key) return i;
        i = (i + 1) & mask;
    }
    return mask + 1;
}

// @func 0x00A7B728 KeyTable::RemoveAt
void KeyTable::RemoveAt(uint32_t index) {
    const uint32_t mask = static_cast<uint32_t>(lastIndex_8);
    --flags_4;
    entries_0[index].key = -1;
    uint32_t hole = index;
    for (uint32_t j = (index + 1) & mask; entries_0[j].key != -1; j = (j + 1) & mask) {
        const uint32_t home = (static_cast<uint32_t>(entries_0[j].key) >> 4) * 0x9E3779B1u & mask;
        // The entry may fill the hole unless its home slot lies cyclically in (hole, j].
        const bool homeBetween = hole <= j ? (home > hole && home <= j) : (home > hole || home <= j);
        if (homeBetween) continue;
        entries_0[hole] = entries_0[j];
        entries_0[j].key = -1;
        hole = j;
    }
}

// @func 0x00A7B650 KeyTable::Clear
void KeyTable::Clear() {
    for (int32_t i = 0; i <= lastIndex_8; ++i) entries_0[i].key = -1;
    flags_4 &= 0x80000000u;  // keep only the "storage not owned" bit
}

// @func 0x006152DC BoundedPtrList::IndexOf
int BoundedPtrList::IndexOf(const void* p) const {
    for (int i = 0; i < count_68; ++i)
        if (data_64[i] == p) return i;
    return 0;  // NOTE: the original also reports a miss as 0
}

// @func 0x0065725C EdgeAdjacency
void EdgeAdjacency(const area::Area& area, int a, int b, bool* isNext, bool* isPrev) {
    const int n = static_cast<int>(area.EdgeCount());
    int d = ((b - a) + n) % n;
    *isNext = d == 1;
    *isPrev = d == n - 1;
}

}  // namespace navpower::small2

namespace navpower {
// @func 0x006A5E50 Mover::CanEnterArea
bool Mover::CanEnterArea(const area::Area* area) { return behaviours_2F4.active_18->CanEnterArea(area); }
// @func 0x006A5E98 Mover::OnAreaChanged
void Mover::OnAreaChanged(const small::Vec3& oldPos, const void* oldArea, const small::Vec3& newPos,
                          const area::Area* newArea, const small::Vec3& edgeDir) {
    behaviours_2F4.active_18->OnAreaChanged(oldPos, oldArea, newPos, newArea, edgeDir);
}
// @func 0x006A5EDC Mover::OnEdgeBlocked
void Mover::OnEdgeBlocked(const small::Vec3& outward) { behaviours_2F4.active_18->OnEdgeBlocked(outward); }
// @func 0x006A5F20 Mover::OnCornerStop
void Mover::OnCornerStop(const small::Vec3& a, const small::Vec3& b) { behaviours_2F4.active_18->OnCornerStop(a, b); }
}  // namespace navpower

namespace navpower::small2 {

static SystemService* g_systemService = nullptr;
void SetSystemService(SystemService* service) { g_systemService = service; }
// NOTE: same item as api::RunSystemAsyncQueue (0x0067C444, tagged there): the "service" is the
// system's async simulator and slot 3 its RunQueued.
void CallSystemServiceSlot3() { g_systemService->Slot3(); }
// @func 0x0067C4DC CallSystemServiceSlot9
void CallSystemServiceSlot9(void* arg) { g_systemService->Slot9(arg); }

}  // namespace navpower::small2

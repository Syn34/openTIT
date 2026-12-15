#include "middleware/navpower/NavSmall3.h"
#include "middleware/navpower/NavMover.h"
#include "middleware/navpower/NavSmall2.h"

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstdarg>
#include <cstring>
#include <utility>

#include "crt/libc/Libc.h"

namespace navpower::small3 {

// @func 0x00638C10 CallSlot1IfPresent
// @func 0x006B130C CallSlot1IfPresent
// @func 0x0067C52C CallSlot1IfPresent
// NOTE: 0x0067C52C's item also holds a static initializer of a 0x18-byte record at
// 0x011ADD6C ({0, 0, 0, false, 0, 3}).
void CallSlot1IfPresent(VirtualObject* obj) {
    if (obj) obj->Slot1();
}

// @func 0x0067B368 CallSlot2IfPresent
// @func 0x0067B3B4 CallSlot2IfPresent
// @func 0x0067B400 CallSlot2IfPresent
void CallSlot2IfPresent(VirtualObject* obj) {
    if (obj) obj->Slot2();
}

// @func 0x0067C498 SelfCallback::Invoke
void SelfCallback::Invoke() {
    if (callback_1C) callback_1C(this);
}

// @func 0x006CB5B8 QueryHook::Query
void QueryHook::Query(uint32_t* out) const {
    if (handler_60)
        handler_60(user_6C, out);
    else
        *out = 0;
}

}  // namespace navpower::small3

namespace navpower {
// @func 0x006A5DE0 Mover::NotifyTarget
void Mover::NotifyTarget(void* target) {
    if (behaviours_2F4.walker_4) behaviours_2F4.walker_4->SetTarget(target);
}
}  // namespace navpower

namespace navpower::small3 {

// @func 0x0065B0C0 ReplaceableNode::ReplaceIn
void ReplaceableNode::ReplaceIn(NodeRefArray& refs) {
    for (int i = 0; i < refs.count; ++i) {
        NodeRefPair& pair = refs.items[i];
        if (pair.a == this) pair.a = replacement_14;
        if (pair.b == this) pair.b = replacement_14;
    }
}

static void Unlink(PoolNode*& head, PoolNode* node) {
    if (head == node) head = node->next;
    if (node->prev) node->prev->next = node->next;
    if (node->next) node->next->prev = node->prev;
}

// @func 0x0065AFC0 NodeListA::Release
void NodeListA::Release(PoolNode* node, uint32_t* nodeFlags) {
    Unlink(head, node);
    *nodeFlags |= 0x04000000u;
    node->next = pool_C->freeList_10;
    pool_C->freeList_10 = node;
}

// @func 0x0065B028 NodeListB::Release
void NodeListB::Release(PoolNode* node, uint32_t* nodeFlags) {
    Unlink(head_4, node);
    *nodeFlags |= 0x10u;
    node->next = pool_10->freeList_10;
    pool_10->freeList_10 = node;
}

// @func 0x006576C0 ChainOwner::Remove
void ChainOwner::Remove(ChainItem* item) {
    if (!head_8 || !item) return;
    if (head_8 == item) {
        head_8 = item->next_28;
        return;
    }
    for (ChainItem* it = head_8; it->next_28; it = it->next_28) {
        if (it->next_28 == item) {
            it->next_28 = item->next_28;
            return;
        }
    }
}

// @func 0x006570D4 Polygon::IndexOfNeighbour
int Polygon::IndexOfNeighbour(const Polygon* other) const {
    for (int i = 0; i < Count(); ++i)
        if (vertices_38[i].neighbour == other) return i;
    return -1;
}

// @func 0x00657910 Polygon::CountLinkedKind1
// Edges of kind 1 that actually lead to a neighbour.
int Polygon::CountLinkedKind1() const {
    int n = 0;
    for (int i = 0; i < Count(); ++i) {
        const Vertex& v = vertices_38[i];
        if (((v.flags >> 13) & 3) == 1 && v.neighbour) ++n;
    }
    return n;
}

// @func 0x00657730 Polygon::Translate
void Polygon::Translate(const Vec3& d) {
    centre_10 = {centre_10.x + d.x, centre_10.y + d.y, centre_10.z + d.z};
    for (int i = 0; i < Count(); ++i) {
        Vec3& p = vertices_38[i].position;
        p = {p.x + d.x, p.y + d.y, p.z + d.z};
    }
}

// @func 0x00642A14 ConvertSample
void ConvertSample(SampleOut& out, const SampleIn& in, float weight) {
    for (int i = 0; i < 4; ++i) out.w[i] = in.w[i];
    out.tag = in.tag;
    out.weight = weight;
    out.centi14 = static_cast<int32_t>(in.f14 * 100.0f);
    out.centi18 = static_cast<int32_t>(in.f18 * 100.0f);
}

// @func 0x0066B48C OwnedRecord::Init
void OwnedRecord::Init(void* ownerPtr) {
    *this = OwnedRecord{};
    owner = ownerPtr;
}

// @func 0x0066E0B4 TransformByRows
Vec3 TransformByRows(const Mat34& m, const Vec3& v) {
    Vec3 r;
    r.x = v.x * m.m[0][0] + v.y * m.m[1][0] + v.z * m.m[2][0];
    r.y = v.x * m.m[0][1] + v.y * m.m[1][1] + v.z * m.m[2][1];
    r.z = v.x * m.m[0][2] + v.y * m.m[1][2] + v.z * m.m[2][2];
    return r;
}

// @func 0x00A7B9BC PackLanes
void PackLanes(LanePack& out, const LaneQuad& a, const LaneQuad& b) {
    LaneQuad xyz = a;
    xyz.v[3] = 0.0f;
    out.a0 = xyz;
    out.a1 = xyz;
    out.b0 = b;
    out.b1 = b;
    out.zero = LaneQuad{};
}

// @func 0x0067A710 TextSink::WriteString
void TextSink::WriteString(const char* text) { Write(text, static_cast<int>(crt::StrLen(text))); }

// @func 0x00657B08 FindEdgeTo
PolygonEdgeRef FindEdgeTo(const Polygon* polygon, const Polygon* neighbour) {
    int index = polygon->IndexOfNeighbour(neighbour);
    if (index < 0) return {nullptr, -1};
    return {polygon, index};
}

// @func 0x00657B80 OppositeEdge
PolygonEdgeRef OppositeEdge(const PolygonEdgeRef& edge) {
    const Polygon* other = edge.polygon->vertices_38[edge.index].neighbour;
    if (!other) return {nullptr, -1};
    return FindEdgeTo(other, edge.polygon);
}

// NOTE: the item also holds the static initializer of an empty ListHead at 0x011AE1F4.
// @func 0x00683AC8 BlockStack::Pop
void BlockStack::Pop() {
    if (depth_14 == 0) return;
    --depth_14;
    SizedBlock* top = blocks_10[depth_14];
    cursor_C = reinterpret_cast<uint8_t*>(top) + top->size + 0xC;
}

// @func 0x00644B3C VersionedKey::Set
void VersionedKey::Set(const uint8_t key[3]) {
    if (std::memcmp(key, key_38, 3) == 0) return;
    std::memcpy(key_38, key, 3);
    keyVersion_3C = ++version_0;
}

// @func 0x0066D3D0 BuildAffine
void BuildAffine(Mat44& out, const Vec3& x, const Vec3& y, const Vec3& z, const Vec3& t) {
    const Vec3* rows[4] = {&x, &y, &z, &t};
    for (int i = 0; i < 4; ++i) {
        out.m[i][0] = rows[i]->x;
        out.m[i][1] = rows[i]->y;
        out.m[i][2] = rows[i]->z;
        out.m[i][3] = 0.0f;
    }
    out.m[3][3] = 1.0f;
}

// @func 0x00615050 SectionCursor::Reset
void SectionCursor::Reset() {
    items = nullptr;
    itemCount = 0;
    position = 0;
    if (index >= table->count) return;
    Section* section = table->entries[index]->section;
    if (!section || section->itemCount <= 0) return;
    items = reinterpret_cast<uint8_t*>(section) + 0x14;
    itemCount = section->itemCount;
}

// @func 0x006572B8 SlotArray::AllSlotsLive
bool SlotArray::AllSlotsLive() const {
    for (int i = 0; i < count_1C; ++i)
        if (!data_18[i] || !*data_18[i]) return false;
    return true;
}

// @func 0x0066D798 TransformPoint
Vec3 TransformPoint(const Mat44& m, const Vec3& p) {
    Vec3 r;
    r.x = p.x * m.m[0][0] + p.y * m.m[1][0] + p.z * m.m[2][0] + m.m[3][0];
    r.y = p.x * m.m[0][1] + p.y * m.m[1][1] + p.z * m.m[2][1] + m.m[3][1];
    r.z = p.x * m.m[0][2] + p.y * m.m[1][2] + p.z * m.m[2][2] + m.m[3][2];
    return r;
}

static const Vec3 kZeroVec3{0.0f, 0.0f, 0.0f};  // 0x011ADABC

Vec3 Placed::WorldPosition() const {
    const Vec3& off = attachment_14C ? attachment_14C->offset_10 : kZeroVec3;
    return {pos_14.x + off.x, pos_14.y + off.y, pos_14.z + off.z};
}
// @func 0x0068F5EC PlacedRef4::UpdatePosition
void PlacedRef4::UpdatePosition() { position_8 = object_4->WorldPosition(); }
// @func 0x00A78FFC WorldPositionOf
Vec3 WorldPositionOf(const PlacedHolder4& h) { return h.object_4->WorldPosition(); }
// @func 0x00A78C0C WorldPositionOf
Vec3 WorldPositionOf(const PlacedHolder8& h) { return h.object_8->WorldPosition(); }

// @func 0x0069DB58 DampedHeading
Vec3 DampedHeading(const AgentHandle& h) {
    if (!h.agent_18 || !*h.agent_18) return kZeroVec3;
    const HeadingAgent& a = **h.agent_18;
    float k = a.speedScale_2BC * 0.75f;
    return {a.heading_440.x * k, a.heading_440.y * k, a.heading_440.z * k};
}

// @func 0x006BB360 ControlledPosition::SetPosition
void ControlledPosition::SetPosition(const Vec3& p) {
    if (controller_14)
        controller_14->SetPosition(p);
    else
        position_48 = p;
}

// @func 0x006CB61C PositionSource::Position
Vec3 PositionSource::Position() const {
    Vec3 out;
    if (query_68)
        query_68(&out, user_6C);
    else
        out = position_10;
    return out;
}

// @func 0x006681C4 PointInBox
bool PointInBox(const Vec3& p, const Aabb& box) {
    return box.min.x <= p.x && box.max.x >= p.x && box.min.y <= p.y && box.max.y >= p.y &&
           box.min.z <= p.z && p.z <= box.max.z;
}

// NOTE: the item also holds the static initializer of an empty ListHead at 0x011ADCB8.
// @func 0x00675244 PendingList::AnyPending
bool PendingList::AnyPending() const {
    for (int i = 0; i < count_8; ++i)
        if (data_4[i].object && !data_4[i].done) return true;
    return false;
}

// @func 0x0067A2F0 SwapEndian3x32
void SwapEndian3x32(uint8_t bytes[12]) {
    for (int w = 0; w < 12; w += 4) {
        std::swap(bytes[w], bytes[w + 3]);
        std::swap(bytes[w + 1], bytes[w + 2]);
    }
}

// @func 0x00686D00 DebugColorFromFlags
Rgba DebugColorFromFlags(uint32_t flags) {
    float level = (flags & 8) ? 0.5f : 1.0f;
    return {(flags & 1) ? level : 0.0f, (flags & 2) ? level : 0.0f, (flags & 4) ? level : 0.0f, 1.0f};
}

// @func 0x00A7B250 PairHashMap::Find
uint32_t PairHashMap::Find(int32_t key, int32_t value) const {
    uint32_t i = (static_cast<uint32_t>(key) >> 4) * 0x9E3779B1u & mask;
    while (buckets[i].key != -1) {
        if (buckets[i].key == key && buckets[i].value == value) return i;
        i = (i + 1) & mask;
    }
    return mask + 1;
}

// @func 0x00A7B8A0 PairHashMap::Remove
int32_t PairHashMap::Remove(int32_t key, int32_t value) {
    const uint32_t index = Find(key, value);
    if (index > mask) return 1;
    // NOTE: same storage layout as small2::KeyTable (entries, count, mask).
    reinterpret_cast<small2::KeyTable*>(this)->RemoveAt(index);
    return 0;
}

static BlockAllocator* g_mapAllocator = nullptr;  // global object at 0x011DF31C
void SetMapAllocator(BlockAllocator* allocator) { g_mapAllocator = allocator; }
BlockAllocator* GetMapAllocator() { return g_mapAllocator; }

// @func 0x00A7B1C8 PairHashMap::ReleaseStorage
void PairHashMap::ReleaseStorage() {
    if (field_4 < 0) return;
    g_mapAllocator->Free(buckets, static_cast<int>(mask * sizeof(Bucket) + sizeof(Bucket)));
}

// @func 0x0066D340 QuatMultiply
QuatWxyz QuatMultiply(const QuatWxyz& a, const QuatWxyz& b) {
    return {a.w * b.w - a.x * b.x - a.y * b.y - a.z * b.z,
            a.w * b.x + a.x * b.w + a.y * b.z - a.z * b.y,
            a.w * b.y + a.y * b.w + a.z * b.x - a.x * b.z,
            a.w * b.z + a.z * b.w + a.x * b.y - a.y * b.x};
}

static const QuatWxyz kIdentityQuat{1.0f, 0.0f, 0.0f, 0.0f};  // 0x011ADA80

// @func 0x0066D924 QuatNormalize
void QuatNormalize(QuatWxyz& q) {
    float len = std::sqrt(q.w * q.w + q.x * q.x + q.y * q.y + q.z * q.z);
    if (len > 0.0f) {
        q = {q.w / len, q.x / len, q.y / len, q.z / len};
    } else {
        q = kIdentityQuat;
    }
}

// @func 0x006BA888 DeferringBehaviour::Position
Vec3 DeferringBehaviour::Position() const {
    return override_14 ? override_14->Position() : position_18;
}

// @func 0x006BA920 DeferringBehaviour::QueryMode
void DeferringBehaviour::QueryMode(int32_t* out) const {
    if (override_14)
        override_14->QueryMode(out);
    else if (owner_C->urgency_BC > 0.0f)
        *out = 2;
}

}  // namespace navpower::small3

namespace navpower {
// @func 0x006A60B0 Mover::IsFast
bool Mover::IsFast() const {
    if (behaviours_2F4.moveInDirection_8) return behaviours_2F4.moveInDirection_8->IsFast();
    return speed_2D8 > 2.0f;
}

static const small::Vec3 kNoGoalPoint{0.0f, 0.0f, 0.0f};  // NOTE: global at 0x011AE7BC

// @func 0x006A21E8 Mover::SyncTimerWhenOverlapping
void Mover::SyncTimerWhenOverlapping(Mover& other) {
    const small::Vec3 a = behaviours_2F4.active_18->Position();
    const small::Vec3 b = other.behaviours_2F4.active_18->Position();
    const float dx = a.x - b.x, dy = a.y - b.y, dz = a.z - b.z;
    const float dist = std::sqrt(dx * dx + dy * dy + dz * dz);
    auto extent = [](const replay::MoverTune* t) {
        return t->radius_8.radius + t->radius_8.outerCushion + t->radius_8.innerCushion;
    };
    if (extent(activeTune_2F0) + extent(other.activeTune_2F0) <= dist) return;
    float shared;
    if (behaviours_2F4.mode_0 == kMoverModeNormal && other.behaviours_2F4.mode_0 == kMoverModeNormal)
        shared = std::max(timer_2C8, other.timer_2C8);
    else
        shared = small::GetSystemTimeScale();
    timer_2C8 = shared;
    other.timer_2C8 = shared;
}

// @func 0x006A6164 Mover::GetGoal
bool Mover::GetGoal(small3::GoalInfo* out) const {
    if (out) {
        out->field_0 = 0;
        out->field_4 = 0;
        out->point = kNoGoalPoint;
    }
    return behaviours_2F4.active_18 ? behaviours_2F4.active_18->GetGoal(out) : false;
}
}  // namespace navpower

namespace navpower::small3 {

static float DistSq(const Vec3& a, const Vec3& b) {
    float dx = a.x - b.x, dy = a.y - b.y, dz = a.z - b.z;
    return dx * dx + dy * dy + dz * dz;
}

// @func 0x0066DD84 SegmentsCoincide
bool SegmentsCoincide(const Segment& a, const Segment& b, float tolerance) {
    float t2 = tolerance * tolerance;
    return DistSq(a.p0, b.p0) <= t2 && DistSq(a.p1, b.p1) <= t2;
}

// @func 0x0068A828 TransformHolder::TransformAt
void TransformHolder::TransformAt(const Vec3& origin, Mat44& out) const {
    out = transform_90;
    out.m[3][0] = origin.x;
    out.m[3][1] = origin.y;
    out.m[3][2] = origin.z;
}

// @func 0x0066D9B4 TranslateLocal
void TranslateLocal(Mat44& m, const Vec3& v) {
    for (int c = 0; c < 4; ++c) m.m[3][c] += v.x * m.m[0][c] + v.y * m.m[1][c] + v.z * m.m[2][c];
}

// @func 0x0066DCE0 DistanceSqToBox
float DistanceSqToBox(const Vec3& p, const Aabb& box) {
    auto clamp = [](float v, float lo, float hi) { return std::min(std::max(v, lo), hi); };
    Vec3 q{clamp(p.x, box.min.x, box.max.x), clamp(p.y, box.min.y, box.max.y),
           clamp(p.z, box.min.z, box.max.z)};
    return DistSq(p, q);
}

void PtrVector::RemoveAll(void* value) {
    int out = 0;
    for (int i = 0; i < count; ++i)
        if (data[i] != value) data[out++] = data[i];
    count = out;
}

int32_t g_registeredA = 0;  // bodies registered with navigator modules (see sap::SpaceNavigators)
static int32_t g_registeredB = 0;
int32_t RegisteredCountA() { return g_registeredA; }
int32_t RegisteredCountB() { return g_registeredB; }

void PtrVector::PushBack(void* value) {
    if (count == capacity) {
        const int32_t grown = capacity == 0 ? 1 : capacity * 2;
        auto** storage = static_cast<void**>(r8::Memory().Allocate(uint32_t(grown) * sizeof(void*), category));
        for (int32_t i = 0; i < count; ++i) storage[i] = data[i];
        r8::Memory().Free(data);
        data = storage;
        capacity = grown;
    }
    data[count++] = value;
}

// @func 0x006CAB48 RegistryA::Register
void RegistryA::Register(void* item) {
    items_18.PushBack(item);
    ++g_registeredA;
}

// @func 0x006CA350 RegistryA::Unregister
void RegistryA::Unregister(void* item) {
    items_18.RemoveAll(item);
    --g_registeredA;
}

// @func 0x006CA97C RegistryB::Register
void RegistryB::Register(void* item) {
    items_8.PushBack(item);
    ++g_registeredB;
}

// @func 0x006CA4B8 RegistryB::Unregister
void RegistryB::Unregister(void* item) {
    items_8.RemoveAll(item);
    --g_registeredB;
}

static std::mutex* g_systemLock = nullptr;
void SetSystemLock(std::mutex* lock) { g_systemLock = lock; }
std::mutex* GetSystemLock() { return g_systemLock; }

// @func 0x0062DFF4 SharedRef::Assign
// @func 0x0062E210 SharedRef::Assign
// @func 0x00678F68 SharedRef::Assign
void SharedRef::Assign(const SharedRef& src) {
    if (g_systemLock) g_systemLock->lock();
    object = src.object;
    if (object) object->refsAndFlags += 0x100;
    if (g_systemLock) g_systemLock->unlock();
}

bool PassesFilter(const Filterable& o, int32_t mode, uint32_t exclusion, uint32_t inclusion) {
    if (o.flags_28 & 0x20000000u) {
        bool any = (exclusion & o.excludeBits_2E) != 0;
        bool all = (exclusion & ~static_cast<uint32_t>(o.excludeBits_2E)) == 0;
        if (mode == 0 ? any : all) return false;
    }
    if (o.includeBits_24 == 0) return true;
    return (inclusion & o.includeBits_24) != 0;
}

// @func 0x006C259C FilterOwner::Accepts
bool FilterOwner::Accepts(const Filterable& o) const {
    return PassesFilter(o, filter_4C.mode, filter_4C.exclusion, filter_4C.inclusion);
}

// @func 0x00686C18 AgentAccepts
bool AgentAccepts(const Filterable& o, const QueryAgent& agent) {
    return PassesFilter(o, agent.mode_48, agent.exclusion_4C, agent.inclusion_F8);
}

// @func 0x00610094 FartherEndpoint
Vec3 FartherEndpoint(const EndpointPair& e, const Vec3& from) {
    return std::sqrt(DistSq(e.a_64, from)) < std::sqrt(DistSq(e.b_70, from)) ? e.b_70 : e.a_64;
}

// @func 0x0066A2E0 ClosestPointOnSegment
Vec3 ClosestPointOnSegment(const Segment& s, const Vec3& q) {
    Vec3 d{s.p1.x - s.p0.x, s.p1.y - s.p0.y, s.p1.z - s.p0.z};
    float lenSq = d.x * d.x + d.y * d.y + d.z * d.z + 1.0842022e-19f;  // avoids 0/0
    float t = (d.x * (q.x - s.p0.x) + d.y * (q.y - s.p0.y) + d.z * (q.z - s.p0.z)) / lenSq;
    t = std::min(std::max(t, 0.0f), 1.0f);
    return {s.p0.x + d.x * t, s.p0.y + d.y * t, s.p0.z + d.z * t};
}

// @func 0x0066E470 DistanceToBox
float DistanceToBox(const Vec3& p, const Aabb& box) { return std::sqrt(DistanceSqToBox(p, box)); }

// @func 0x0062D1B4 CountedRef::Assign
void CountedRef::Assign(const CountedRef& src) {
    if (g_systemLock) g_systemLock->lock();
    object = src.object;
    if (object) object->refsAndFlags += 1;
    tag = src.tag;
    if (g_systemLock) g_systemLock->unlock();
}

// @func 0x0062E164 IsRefLive
bool IsRefLive(const SharedRef& ref) {
    if (g_systemLock) g_systemLock->lock();
    bool live = ref.object && ref.object->field_0 != 0;
    if (g_systemLock) g_systemLock->unlock();
    return live;
}

// @func 0x00A7B908 CharRange::Equals
bool CharRange::Equals(const char* s) const {
    const char* p = begin;
    for (; p < end; ++p, ++s)
        if (*s == 0 || *p != *s) return false;
    return p == end && *s == 0;
}

// @func 0x0067A434 LogPrintf
void LogPrintf(const char* fmt, ...) {
    char buffer[1024];
    va_list args;
    va_start(args, fmt);
    crt::VSPrintf(buffer, fmt, args);
    va_end(args);
    crt::Printf("%s", buffer);  // original passed the buffer as the format
}

}  // namespace navpower::small3

namespace navpower::small3 {

// @func 0x0066DA88 BuildTransform
void BuildTransform(Mat44& out, const QuatWxyz& q, const Vec3& t) {
    const float xx = 2.0f * q.x * q.x, yy = 2.0f * q.y * q.y, zz = 2.0f * q.z * q.z;
    const float xy = 2.0f * q.x * q.y, xz = 2.0f * q.x * q.z, yz = 2.0f * q.y * q.z;
    const float wx = 2.0f * q.w * q.x, wy = 2.0f * q.w * q.y, wz = 2.0f * q.w * q.z;
    // Rows are the rotated axes; row 3 is the translation (points transform as p * M).
    out.m[0][0] = 1.0f - (yy + zz);
    out.m[0][1] = xy + wz;
    out.m[0][2] = xz - wy;
    out.m[0][3] = 0.0f;
    out.m[1][0] = xy - wz;
    out.m[1][1] = 1.0f - (xx + zz);
    out.m[1][2] = yz + wx;
    out.m[1][3] = 0.0f;
    out.m[2][0] = xz + wy;
    out.m[2][1] = yz - wx;
    out.m[2][2] = 1.0f - (xx + yy);
    out.m[2][3] = 0.0f;
    out.m[3][0] = t.x;
    out.m[3][1] = t.y;
    out.m[3][2] = t.z;
    out.m[3][3] = 1.0f;
}

// @func 0x0066E518 TransformAabb
Aabb TransformAabb(const Aabb& box, const Mat44& m) {
    // NOTE: the original seeds the result from a runtime "empty box" global (0x011ADA80);
    // an inverted infinite box is the equivalent.
    Aabb out{{FLT_MAX, FLT_MAX, FLT_MAX}, {-FLT_MAX, -FLT_MAX, -FLT_MAX}};
    for (int corner = 0; corner < 8; ++corner) {
        const Vec3 p{(corner & 4) ? box.max.x : box.min.x, (corner & 2) ? box.max.y : box.min.y,
                     (corner & 1) ? box.max.z : box.min.z};
        const Vec3 q = TransformPoint(m, p);
        out.min = {std::min(out.min.x, q.x), std::min(out.min.y, q.y), std::min(out.min.z, q.z)};
        out.max = {std::max(out.max.x, q.x), std::max(out.max.y, q.y), std::max(out.max.z, q.z)};
    }
    return out;
}

}  // namespace navpower::small3

namespace navpower::small3 {

// @func 0x00668250 BuildBoxPlanes
void BuildBoxPlanes(const Aabb& box, const Mat44& m, PlaneEq out[6]) {
    const Vec3 lo = TransformPoint(m, box.min);
    const Vec3 hi = TransformPoint(m, box.max);
    // Two planes per box axis, both facing into the box: n.p >= d inside.
    for (int axis = 0; axis < 3; ++axis) {
        const Vec3 n{m.m[axis][0], m.m[axis][1], m.m[axis][2]};
        out[axis * 2] = {n, n.x * lo.x + n.y * lo.y + n.z * lo.z};
        out[axis * 2 + 1] = {{-n.x, -n.y, -n.z}, -(n.x * hi.x + n.y * hi.y + n.z * hi.z)};
    }
}

}  // namespace navpower::small3

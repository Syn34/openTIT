// NavPower helpers. See NavRound13.h.
#include "middleware/navpower/NavRound13.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "middleware/navpower/NavAsync.h"
#include "middleware/navpower/NavMemory.h"
#include "middleware/navpower/NavRound8.h"

namespace navpower::r13 {

// @func 0x0066BD48 OwnedBlock::Release
void OwnedBlock::Release() {
    if (owned_8) r8::Memory().Free(data_0);
    owned_8 = false;
    data_0 = nullptr;
    size_4 = 0;
}

// @func 0x006CD908 RecordBuffer40::Reserve
void RecordBuffer40::Reserve(int32_t count) {
    if (capacity_8 >= count) return;
    r8::Memory().Free(data_0);
    data_0 = r8::Memory().Allocate(static_cast<uint32_t>(count) * 40, r8::g_quadCategory);
    capacity_8 = count;
}

// @func 0x0067D6EC DestroyIfSet
void DestroyIfSet(Destroyable* object) {
    if (object) object->Destroy();
}

// @func 0x0065C958 RingOwner::AllEntriesNonNegative
bool RingOwner::AllEntriesNonNegative() const {
    const RingNode* node = head_8;
    do {
        if (node->entry_8->state_18 < 0) return false;
        node = node->next_14;
    } while (node != head_8);
    return true;
}

// @func 0x0066B524 Sub2COwner::Payload
uint8_t* Sub2COwner::Payload() const { return sub_2C->payload_24; }

// @func 0x00677F64 ClearWord
void ClearWord(uint32_t* word) { *word = 0; }

constexpr int32_t kCustomLinkMode = 3;

// @func 0x006A62A8 Mover::SetCustomLinkRot
void CustomLinkMover::SetCustomLinkRot(const small::Vec4& rot) {
    if (mode_2F4 == kCustomLinkMode && behavior_300->IsInCustomLink()) {
        behavior_300->SetCustomLinkRot(rot);
        return;
    }
    async::ReportError("SetCustomLinkRot() ignored (called while not in custom link mode)\n");
}

// @func 0x006A6358 Mover::SetCustomLinkPos
void CustomLinkMover::SetCustomLinkPos(const small::Vec3& pos) {
    if (mode_2F4 == kCustomLinkMode && behavior_300->IsInCustomLink()) {
        behavior_300->SetCustomLinkPos(pos);
        return;
    }
    async::ReportError("SetCustomLinkPos() ignored (called while not in custom link mode)\n");
}

// @func 0x00676BC4 HeapBufferPair::Release
void HeapBufferPair::Release() {
    second_10.Release();
    first_0.Release();
}

// @func 0x00683B50 CopyInNativeOrder
void CopyInNativeOrder(const SwappableRecord18* src, SwappableRecord18* dst) {
    *dst = *src;
    if (!src->header.nativeOrder_0) dst->header.ToggleByteOrder();
}

namespace {
using small::Vec3;
Vec3 Sub(const Vec3& a, const Vec3& b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
float Dot(const Vec3& a, const Vec3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
Vec3 Cross(const Vec3& a, const Vec3& b) {
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}
float SqDistToSegment(const Vec3& p, const Vec3& a, const Vec3& b) {
    constexpr float kEpsilon = 1.0842022e-19f;  // 2^-63
    const Vec3 ab = Sub(b, a);
    float t = Dot(Sub(p, a), ab) / (Dot(ab, ab) + kEpsilon);
    t = t < 0.0f ? 0.0f : (t > 1.0f ? 1.0f : t);
    const Vec3 d = Sub(p, {a.x + ab.x * t, a.y + ab.y * t, a.z + ab.z * t});
    return Dot(d, d);
}
}  // namespace

// @func 0x0066A21C DistancePointToSegment
float DistancePointToSegment(const Vec3& p, const Vec3& a, const Vec3& b) { return std::sqrt(SqDistToSegment(p, a, b)); }

// @func 0x0066A388 SqDistancePointToSegment
float SqDistancePointToSegment(const Vec3& p, const Segment& seg) { return SqDistToSegment(p, seg.a, seg.b); }

// @func 0x0066A44C DistancePointToSegment2
float DistancePointToSegment(const Vec3& p, const Segment& seg) { return std::sqrt(SqDistToSegment(p, seg.a, seg.b)); }

// @func 0x00A79F48 ClosestPointOnSegmentClassified
int32_t ClosestPointOnSegmentClassified(const Vec3& p, const Vec3& a, const Vec3& b, Vec3* out) {
    const Vec3 ab = Sub(b, a);
    const float num = Dot(Sub(p, a), ab);
    const float den = Dot(ab, ab);
    if (num <= 0.0f) {
        *out = a;
        return 8;
    }
    if (num >= den) {
        *out = b;
        return 4;
    }
    const float t = num / den;
    *out = {a.x + ab.x * t, a.y + ab.y * t, a.z + ab.z * t};
    return 0;
}

// @func 0x00667E5C InsideAllPlanes
bool InsideAllPlanes(const Vec3& p, const Plane* planes, int32_t count, float tolerance) {
    for (int32_t i = 0; i < count; ++i)
        if (Dot(p, planes[i].normal) - planes[i].d < -tolerance) return false;
    return true;
}

// @func 0x00A796E8 AreaPolygon::ComputeNormal
Vec3 AreaPolygon::ComputeNormal() const {
    const uint32_t k = (packed_2C >> 24) & 0x7F;
    const Vec3& v0 = vertices_3C[0].pos;
    const Vec3 n = Cross(Sub(vertices_3C[1].pos, v0), Sub(vertices_3C[k].pos, v0));
    const float len = std::sqrt(Dot(n, n));
    const float inv = len - 1.0842022e-19f >= 0.0f ? 1.0f / len : 0.0f;
    return {n.x * inv, n.y * inv, n.z * inv};
}

// @func 0x00657C34 AreaPolygon::Transform
void AreaPolygon::Transform(const small3::Mat44& m) {
    center_10 = small3::TransformPoint(m, center_10);
    const uint32_t count = vertexCount_28 & 0x7F;
    for (uint32_t i = 0; i < count; ++i) vertices_3C[i].pos = small3::TransformPoint(m, vertices_3C[i].pos);
}

// @func 0x00624E84 ChildChainOwner::Delete
void ChildChainOwner::Delete(ChildChainOwner* owner) {
    if (!owner) return;
    while (ChainChild* child = owner->first_14) {
        owner->first_14 = child->next_14;
        child->Destroy();
    }
    owner->buffer_4.Release();
    r8::Memory().Free(owner);
}

// @func 0x0070902C HeapBufferTriple::Release
void HeapBufferTriple::Release() {
    third_20.Release();
    second_10.Release();
    first_0.Release();
}

// @func 0x0066D81C AxisDirection
Vec3 AxisDirection(uint32_t index) {
    switch (index) {
    case 0: return {1.0f, 0.0f, 0.0f};
    case 1: return {0.0f, 1.0f, 0.0f};
    case 3: return {-1.0f, 0.0f, 0.0f};
    case 4: return {0.0f, -1.0f, 0.0f};
    case 5: return {0.0f, 0.0f, -1.0f};
    default: return {0.0f, 0.0f, 1.0f};
    }
}

// @func 0x0066807C SegmentInsidePlanes
bool SegmentInsidePlanes(const Vec3& a, const Vec3& b, const Plane* planes, int32_t count, int32_t skipIndex) {
    constexpr float kEpsilon = 1.0842022e-19f;
    float enter = 0.0f, exit = 1.0f;
    for (int32_t i = 0; i < count; ++i) {
        if (i == skipIndex) continue;
        const Plane& pl = planes[i];
        const float da = Dot(pl.normal, a);
        const float denom = Dot(pl.normal, b) - da;
        if (std::fabs(denom) > kEpsilon) {
            const float t = (pl.d - da) / denom;
            if (denom > 0.0f) enter = std::max(enter, t);
            else exit = std::min(exit, t);
            if (enter > exit) return false;
        } else if (pl.d > da) {
            return false;  // parallel and outside
        }
    }
    return true;
}

uint32_t g_wordArrayCategory = 0;

// NOTE: the original object keeps BufferOwnerF2C2C0's vtable.
// @func 0x00665538 CopiedWordArray::CopiedWordArray
// @func 0x00665B98 CopiedWordArray::CopiedWordArray
CopiedWordArray::CopiedWordArray(const WordArray& src) : category_10(g_wordArrayCategory), flag_14(0) {
    buffer_4 = {};
    auto* words = static_cast<uint32_t*>(r8::Memory().Allocate(static_cast<uint32_t>(src.count) * 4, category_10));
    buffer_4.data = words;
    buffer_4.count = buffer_4.capacity = static_cast<uint32_t>(src.count);
    for (int32_t i = 0; i < src.count; ++i) words[i] = src.words[i];
}

// @func 0x00657198 ReframeAroundAxis
Vec3 ReframeAroundAxis(const Vec3& v, const Vec3& axis, const Vec3& c, const Vec3& d) {
    const float along = Dot(v, axis);
    const float across = Dot(v, Cross(axis, c));
    const Vec3 side = Cross(axis, d);
    return {axis.x * along + side.x * across, axis.y * along + side.y * across, axis.z * along + side.z * across};
}

// @func 0x0069DDC4 CooldownState::Tick
void CooldownState::Tick(float dt) {
    if (timerA_0 > 0.0f) timerA_0 = std::max(0.0f, timerA_0 - dt);
    if (timerB_4 > 0.0f) timerB_4 = std::max(0.0f, timerB_4 - dt);
    if (!holder_18 || !holder_18->mover_0) return;
    const MoverRef& m = *holder_18->mover_0;
    const Vec3 v{m.speedScale_2BC * m.velocity_440.x, m.speedScale_2BC * m.velocity_440.y,
                 m.speedScale_2BC * m.velocity_440.z};
    speed_C = std::sqrt(Dot(v, v));
}

// @func 0x006B4BC0 BufferPairF2C740::~BufferPairF2C740
// @func 0x006B4C80 BufferPairF2C740::~BufferPairF2C740  (deleting destructor)
BufferPairF2C740::~BufferPairF2C740() {
    second_14.Release();
    first_4.Release();
}

// @func 0x00707120 TwinBufferOwners::~TwinBufferOwners
// Runs the member destructors (each releases its heap array).
TwinBufferOwners::~TwinBufferOwners() = default;

// @func 0x00628640 BufferAndBlockF2C138::~BufferAndBlockF2C138  (deleting destructor)
BufferAndBlockF2C138::~BufferAndBlockF2C138() {
    if (block_24) {
        r8::Memory().Free(block_24);
        block_24 = nullptr;
    }
    buffer_4.Release();
}

// @func 0x00684634 BufferAndBlockF2C568::~BufferAndBlockF2C568  (deleting destructor)
BufferAndBlockF2C568::~BufferAndBlockF2C568() {
    if (block_20) {
        r8::Memory().Free(block_20);
        block_20 = nullptr;
    }
    buffer_4.Release();
}

// @func 0x00644A60 ParamCache::Update
void ParamCache::Update(const ParamKey& key) {
    const bool same = std::memcmp(key.words, cached_14.words, sizeof key.words) == 0 &&
                      key.flag_10 == cached_14.flag_10 && key.values_14[0] == cached_14.values_14[0] &&
                      key.values_14[1] == cached_14.values_14[1] && key.values_14[2] == cached_14.values_14[2];
    if (same) return;
    cached_14 = key;
    keySerial_34 = ++serial_0;
}

AllocFn g_alignedAllocFn = nullptr;
int32_t g_alignedAllocUser = 0;

// @func 0x00A797DC AlignedAlloc
void* AlignedAlloc(uint32_t size, uint32_t flags) {
    uint32_t alignment = 1u << (flags & 31);
    if (alignment < 8) alignment = 8;
    auto* raw = static_cast<uint8_t*>(g_alignedAllocFn(static_cast<int32_t>(alignment + size), g_alignedAllocUser));
    if (!raw) return nullptr;
    const uintptr_t aligned = (reinterpret_cast<uintptr_t>(raw) & ~uintptr_t(alignment - 1)) + alignment;
    auto* block = reinterpret_cast<uint8_t*>(aligned);
    reinterpret_cast<uint32_t*>(block)[-1] = size;
    reinterpret_cast<uint32_t*>(block)[-2] = static_cast<uint32_t>(block - raw);
    if (flags & 0x40) std::memset(block, 0, size);
    return block;
}

}  // namespace navpower::r13

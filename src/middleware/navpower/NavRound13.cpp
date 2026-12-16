// NavPower helpers. See NavRound13.h.
#include "middleware/navpower/NavRound13.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <new>

#include "middleware/navpower/NavAsync.h"
#include "middleware/navpower/NavMemory.h"
#include "middleware/navpower/NavMover.h"
#include "middleware/navpower/NavRound8.h"
#include "middleware/navpower/NavSmall2.h"
#include "middleware/navpower/NavSweepPrune.h"
#include "middleware/navpower/NavRound23.h"
#include "middleware/navpower/NavTune.h"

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


// @func 0x0066B524 Sub2COwner::Payload
uint8_t* Sub2COwner::Payload() const { return sub_2C->payload_24; }

// @func 0x00677F64 ClearWord
void ClearWord(uint32_t* word) { *word = 0; }

}  // namespace navpower::r13

namespace navpower {

// @func 0x006A62A8 Mover::ApplyCustomLinkRot
void Mover::ApplyCustomLinkRot(const small::Vec4& rot) {
    if (behaviours_2F4.mode_0 == kMoverModeCustomLink && behaviours_2F4.jumping_C->IsInCustomLink()) {
        behaviours_2F4.jumping_C->SetCustomLinkRot(rot);
        return;
    }
    async::ReportError("SetCustomLinkRot() ignored (called while not in custom link mode)\n");
}

// @func 0x006A6358 Mover::ApplyCustomLinkPos
void Mover::ApplyCustomLinkPos(const small::Vec3& pos) {
    if (behaviours_2F4.mode_0 == kMoverModeCustomLink && behaviours_2F4.jumping_C->IsInCustomLink()) {
        behaviours_2F4.jumping_C->SetCustomLinkPos(pos);
        return;
    }
    async::ReportError("SetCustomLinkPos() ignored (called while not in custom link mode)\n");
}

// @func 0x006A6F90 Mover::ApplySwapToDefaultJump
// Without an explicit speed the jump keeps the mover's current speed when the tune asks
// for it, otherwise the behaviour picks its own.
void Mover::ApplySwapToDefaultJump(const float* initialSpeed) {
    if (behaviours_2F4.mode_0 != kMoverModeCustomLink || !behaviours_2F4.jumping_C->IsInCustomLink()) {
        async::ReportError("SwapToDefaultJump() ignored (called while not in custom link mode)\n");
        return;
    }
    float speed;
    if (initialSpeed) {
        speed = tune::ClampTuneValue(*initialSpeed, small2::GetCurrentContextValue() * 0.1f, r13::g_maxDefaultJumpSpeed,
                                     "Mover::SwapToDefaultJump() pInitialSpeed");
        behaviours_2F4.jumping_C->SwapToDefaultJump(&speed);
    } else if (agent_138.tune_4->keepSpeedWhenSwapToDefault_94) {
        const small::Vec3& v = velocity_440;
        speed = std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z);
        behaviours_2F4.jumping_C->SwapToDefaultJump(&speed);
    } else {
        behaviours_2F4.jumping_C->SwapToDefaultJump(nullptr);
    }
}

// @func 0x006A5F64 Mover::GetPos
small::Vec3 MoverGetPos(const Mover* mover) {
    if (!mover) return small::g_defaultVector;
    if (mover->behaviours_2F4.mode_0 == kMoverModeCustomLink && mover->agent_138.repulsor_60) return mover->agent_138.repulsor_60->position_10;
    if (mover->behaviours_2F4.mode_0 == kMoverModePuppet) return mover->behaviours_2F4.puppet_14->Position();
    return mover->agent_138.point_10.position_4;
}

// @func 0x006A625C Mover::TryGetLinkedPosition
// @func 0x006A6254 Mover::TryGetLinkedPosition  (this-adjusting thunk, -8)
bool Mover::TryGetLinkedPosition(small::Vec3* out) const {
    if (behaviours_2F4.mode_0 == kMoverModePuppet) return false;
    // Same test as LinkedPosition::TryGetPosition (0x006D074C) on the agent's surface point.
    const r23::SurfacePoint& point = agent_138.point_10;
    if (!point.area_10 || !point.area_10->target_0) return false;
    *out = point.normal_14;
    return true;
}

}  // namespace navpower

namespace navpower::r13 {

float g_maxDefaultJumpSpeed = 3.4e38f;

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
    const uint32_t k = (shape_2C >> 24) & 0x7F;
    const Vec3& v0 = vertices_38[0].position;
    const Vec3 n = Cross(Sub(vertices_38[1].position, v0), Sub(vertices_38[k].position, v0));
    const float len = std::sqrt(Dot(n, n));
    const float inv = len - 1.0842022e-19f >= 0.0f ? 1.0f / len : 0.0f;
    return {n.x * inv, n.y * inv, n.z * inv};
}

// @func 0x00657C34 AreaPolygon::Transform
void AreaPolygon::Transform(const small3::Mat44& m) {
    centre_10 = small3::TransformPoint(m, centre_10);
    for (int i = 0; i < Count(); ++i) vertices_38[i].position = small3::TransformPoint(m, vertices_38[i].position);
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
    auto* areas = static_cast<const area::Area**>(
        r8::Memory().Allocate(static_cast<uint32_t>(src.count) * sizeof(const area::Area*), category_10));
    buffer_4.data = areas;
    buffer_4.count = buffer_4.capacity = static_cast<uint32_t>(src.count);
    for (int32_t i = 0; i < src.count; ++i) areas[i] = src.areas[i];
}

// @func 0x00669D14 FarthestPointFromLine
int32_t FarthestPointFromLine(const Vec3* points, int32_t count) {
    const Vec3& origin = points[0];
    Vec3 dir = Sub(points[1], origin);
    const float len = std::sqrt(Dot(dir, dir));
    const float inv = len - 1.0842022e-19f >= 0.0f ? 1.0f / len : 0.0f;
    dir = {dir.x * inv, dir.y * inv, dir.z * inv};
    float best = -3.40282347e38f;
    int32_t bestIndex = 0;
    for (int32_t i = 2; i < count; ++i) {
        const Vec3 rel = Sub(points[i], origin);
        const float t = Dot(rel, dir);
        const Vec3 off = Sub(rel, {dir.x * t, dir.y * t, dir.z * t});
        const float d2 = Dot(off, off);
        if (d2 > best) {
            best = d2;
            bestIndex = i;
        }
    }
    return bestIndex;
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

// @func 0x006B4BC0 MoverReplayMaps::~MoverReplayMaps
// @func 0x006B4C80 MoverReplayMaps::~MoverReplayMaps  (deleting destructor)
MoverReplayMaps::~MoverReplayMaps() {
    repulsors_14.Clear();
    movers_4.Clear();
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

// @func 0x00A76EE0 OwnedBlockArray::~OwnedBlockArray
OwnedBlockArray::~OwnedBlockArray() {
    auto* entries = static_cast<Entry*>(entries_4.data);
    for (int32_t i = static_cast<int32_t>(entries_4.count) - 1; i >= 0; --i)
        if (entries[i].block) r8::Memory().Free(entries[i].block);
    entries_4.Release();
}

namespace {
char* DuplicateText(const char* text) {
    if (!text) return nullptr;
    const size_t size = std::strlen(text) + 1;
    auto* copy = static_cast<char*>(r8::Memory().Allocate(static_cast<uint32_t>(size), small2::g_defaultTag));
    std::memcpy(copy, text, size);
    return copy;
}
}  // namespace

// @func 0x00A76D40 OwnedBlockArray::Reserve
void OwnedBlockArray::Reserve(uint32_t capacity) {
    auto* grown = static_cast<Entry*>(r8::Memory().Allocate(capacity * sizeof(Entry), small2::g_defaultTag));
    auto* entries = static_cast<Entry*>(entries_4.data);
    for (uint32_t i = 0; i < entries_4.count; ++i) {
        grown[i] = {DuplicateText(static_cast<const char*>(entries[i].block)), entries[i].time};
        if (entries[i].block) r8::Memory().Free(entries[i].block);
    }
    r8::Memory().Free(entries_4.data);
    entries_4.data = grown;
    entries_4.capacity = capacity;
}

// @func 0x00A76FE0 OwnedBlockArray::PushBack
void OwnedBlockArray::PushBack(const Entry& entry) {
    const Entry copy{DuplicateText(static_cast<const char*>(entry.block)), entry.time};
    if (entries_4.count == entries_4.capacity) Reserve(entries_4.capacity ? entries_4.capacity * 2 : 1);
    static_cast<Entry*>(entries_4.data)[entries_4.count++] = copy;
}

// @func 0x0067B970 OwnedBlockArray::Warn
void OwnedBlockArray::Warn(const char* text) {
    std::printf("NavPower Warning: %s", text);
    if (entries_4.count >= 20) return;
    const float time = small::g_navSystem ? small::g_navSystem->timeScale_1C : 0.0f;
    char* copy = DuplicateText(text);
    PushBack({copy, time});
    if (copy) r8::Memory().Free(copy);
}

// @func 0x00657A80 AreaPolygon::FarthestVertexFromLine
int32_t AreaPolygon::FarthestVertexFromLine() const {
    const int32_t count = Count();
    small::Vec3 points[128];
    const Vertex* vertices = vertices_38;  // the vertex list runs past the declared array
    for (int32_t i = 0; i < count; ++i) points[i] = vertices[i].position;
    return FarthestPointFromLine(points, count);
}

// @func 0x00670F98 PlaneRegion::Excludes
bool PlaneRegion::Excludes(const small::Vec3& p, float tolerance) const {
    return enabled_0 && !InsideAllPlanes(p, planes_14, 3, tolerance);
}

// @func 0x00627C2C IsSupportedResourceVersion
bool IsSupportedResourceVersion(bool foreignOrder, const r8::SwappableHeader2& header) {
    r8::SwappableHeader2 copy = header;
    if (foreignOrder) copy.ToggleByteOrder();
    return copy.field_4 == 0x25 || copy.field_4 == 0x26;
}


// @func 0x00A78CBC VirtualOriginBehavior::TransformAtOrigin
// @func 0x00A79140 VirtualOriginBehavior::TransformAtOrigin
void VirtualOriginBehavior::TransformAtOrigin(small3::Mat44& out) const {
    const small::Vec3 origin = Origin();
    agent_4->contact_7C.TransformAt(origin, out);
}

// @func 0x00A7910C AgentRuleBehavior::Accepts
bool AgentRuleBehavior::Accepts(const small3::Filterable& o) const {
    return small3::AgentAccepts(o, *holder_4->agent_4);
}

// @func 0x006C0358 EnsureLazyPair
void EnsureLazyPair(LazyPairOwner* owner) {
    if (!owner || owner->pair_60) return;
    void* storage = r8::Memory().Allocate(sizeof(LazyPairF2C950), r8::g_quadCategory);
    owner->pair_60 = new (storage) LazyPairF2C950();
}

}  // namespace navpower::r13

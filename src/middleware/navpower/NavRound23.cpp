#include "middleware/navpower/NavRound23.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <new>
#include <utility>

#include "middleware/navpower/NavRound22.h"
#include "middleware/navpower/NavMover.h"
#include "middleware/navpower/NavAsync.h"
#include "middleware/navpower/NavSmall2.h"
#include "middleware/navpower/NavRound8.h"
#include "middleware/navpower/NavRound13.h"
#include "middleware/navpower/NavArea.h"
#include "middleware/navpower/NavLocked.h"
#include "middleware/navpower/NavReplay.h"

namespace navpower::r23 {

namespace {
constexpr float kDegToRad = 3.14159265f / 180.0f;
float Dot(const Vec3& a, const Vec3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
}  // namespace

// @func 0x0063778C ClearSlot
void ClearSlot(uint32_t* slot) { *slot = 0; }

// @func 0x0066E2C8 QuatFromAxisAngle
small3::QuatWxyz QuatFromAxisAngle(float angle, const Vec3& axis) {
    const float half = angle * 0.5f;
    const float s = std::sin(half);
    return {std::cos(half), axis.x * s, axis.y * s, axis.z * s};
}

// @func 0x0068AA1C SurfaceContact::DirectionAtAngle
Vec3 SurfaceContact::DirectionAtAngle() const {
    const float c = std::cos(angle_C), s = std::sin(angle_C);
    const Vec3 a = Row(0), b = Row(1);
    return {a.x * c + b.x * s, a.y * c + b.y * s, a.z * c + b.z * s};
}

// @func 0x0068ABD8 SurfaceContact::EffectiveUp
Vec3 SurfaceContact::EffectiveUp() const {
    Vec3 up;
    r22::GetSystemReferenceVector(&up);
    if (settings_4->alwaysUseUp_EC && !ignoreSlopeOverride_8D) return up;
    const Vec3 row2 = Row(2);
    if (Dot(row2, up) > std::cos(settings_4->maxSlopeDegrees_E8 * kDegToRad)) return up;
    return row2;
}

// @func 0x0068AAD8 SurfaceContact::ScaledEffectiveUp
Vec3 SurfaceContact::ScaledEffectiveUp() const {
    const Vec3 up = EffectiveUp();
    return {up.x * scale_10, up.y * scale_10, up.z * scale_10};
}

Vec3 MotionState::RotateToWorld(const Vec4& v) const {
    return {rotation[0].x * v.x + rotation[1].x * v.y + rotation[2].x * v.z,
            rotation[0].y * v.x + rotation[1].y * v.y + rotation[2].y * v.z,
            rotation[0].z * v.x + rotation[1].z * v.y + rotation[2].z * v.z};
}

// @func 0x00A7BB40 MotionState::WarpToPosition
void MotionState::WarpToPosition(const Vec4& position) {
    deltaAngle_90 = {0, 0, 0, 0};
    translation_30 = position;
    const Vec3 offset = RotateToWorld(centerOfMassLocal_80);
    const Vec4 com = {position.x + offset.x, position.y + offset.y, position.z + offset.z, 0.0f};
    rotation0_60 = rotation1_70;
    centerOfMass0_40 = {com.x, com.y, com.z, centerOfMass0_40.w};  // keeps the step start time
    centerOfMass1_50 = com;                                         // w cleared
}

// @func 0x00A7BBF8 MotionState::SetCenterOfMassLocal
void MotionState::SetCenterOfMassLocal(const Vec4& local) {
    const Vec4 delta = {local.x - centerOfMassLocal_80.x, local.y - centerOfMassLocal_80.y,
                        local.z - centerOfMassLocal_80.z, 0.0f};
    centerOfMassLocal_80 = local;
    const Vec3 shift = RotateToWorld(delta);
    centerOfMass0_40.x += shift.x; centerOfMass0_40.y += shift.y; centerOfMass0_40.z += shift.z;
    centerOfMass1_50.x += shift.x; centerOfMass1_50.y += shift.y; centerOfMass1_50.z += shift.z;
}

namespace {
// Rotation matrix columns of the unit quaternion q (x, y, z, w).
void QuatToColumns(const Vec4& q, Vec4 (&cols)[3]) {
    const float x2 = q.x + q.x, y2 = q.y + q.y, z2 = q.z + q.z;
    const float xx = q.x * x2, yy = q.y * y2, zz = q.z * z2;
    const float xy = q.x * y2, xz = q.x * z2, yz = q.y * z2;
    const float wx = q.w * x2, wy = q.w * y2, wz = q.w * z2;
    cols[0] = {1.0f - (yy + zz), xy + wz, xz - wy, 0.0f};
    cols[1] = {xy - wz, 1.0f - (xx + zz), yz + wx, 0.0f};
    cols[2] = {xz + wy, yz - wx, 1.0f - (xx + yy), 0.0f};
}
// Unit quaternion (x, y, z, w) of a rotation given by its columns.
Vec4 ColumnsToQuat(const Vec4 (&c)[3]) {
    const float trace = c[0].x + c[1].y + c[2].z;
    Vec4 q;
    if (trace > 0.0f) {
        const float s = std::sqrt(trace + 1.0f) * 2.0f;
        q = {(c[1].z - c[2].y) / s, (c[2].x - c[0].z) / s, (c[0].y - c[1].x) / s, 0.25f * s};
    } else if (c[0].x > c[1].y && c[0].x > c[2].z) {
        const float s = std::sqrt(1.0f + c[0].x - c[1].y - c[2].z) * 2.0f;
        q = {0.25f * s, (c[1].x + c[0].y) / s, (c[2].x + c[0].z) / s, (c[1].z - c[2].y) / s};
    } else if (c[1].y > c[2].z) {
        const float s = std::sqrt(1.0f + c[1].y - c[0].x - c[2].z) * 2.0f;
        q = {(c[1].x + c[0].y) / s, 0.25f * s, (c[2].y + c[1].z) / s, (c[2].x - c[0].z) / s};
    } else {
        const float s = std::sqrt(1.0f + c[2].z - c[0].x - c[1].y) * 2.0f;
        q = {(c[2].x + c[0].z) / s, (c[2].y + c[1].z) / s, 0.25f * s, (c[0].y - c[1].x) / s};
    }
    return q;
}
}  // namespace

// Shared tail of the warp functions: start and end of the step both become the current
// pose; the swept centre is recomputed from the transform.
void MotionState::CollapseStep(const Vec4& rotation) {
    rotation0_60 = rotation;
    rotation1_70 = rotation;
    const Vec3 offset = RotateToWorld(centerOfMassLocal_80);
    const Vec4 com = {translation_30.x + offset.x, translation_30.y + offset.y,
                      translation_30.z + offset.z, 0.0f};
    centerOfMass0_40 = {com.x, com.y, com.z, centerOfMass0_40.w};
    centerOfMass1_50 = com;
}

// @func 0x00A7BA08 MotionState::WarpToTransform
void MotionState::WarpToTransform(const Vec4& position, const Vec4& rotation) {
    deltaAngle_90 = {0, 0, 0, 0};
    QuatToColumns(rotation, this->rotation);
    translation_30 = position;
    CollapseStep(rotation);
}

// @func 0x00A7BE00 MotionState::WarpToRotation
void MotionState::WarpToRotation(const Vec4& rotation) {
    deltaAngle_90 = {0, 0, 0, 0};
    QuatToColumns(rotation, this->rotation);
    CollapseStep(rotation);
}

// @func 0x00A7BCB4 MotionState::WarpToMatrix
void MotionState::WarpToMatrix(const Vec4 (&transform)[4]) {
    deltaAngle_90 = {0, 0, 0, 0};
    const Vec4 cols[3] = {transform[0], transform[1], transform[2]};
    const Vec4 q = ColumnsToQuat(cols);
    rotation[0] = transform[0];
    rotation[1] = transform[1];
    rotation[2] = transform[2];
    translation_30 = transform[3];
    CollapseStep(q);
}

// @func 0x0066E178 QuatBlend::Init
void QuatBlend::Init(const Vec4& from, const Vec4& to) {
    from_0 = from;
    float cosAngle = from.x * to.x + from.y * to.y + from.z * to.z + from.w * to.w;
    if (cosAngle >= 0.0f) {
        to_10 = to;
    } else {
        to_10 = {-to.x, -to.y, -to.z, -to.w};
        cosAngle = -cosAngle;
    }
    cosAngle = std::fmax(-1.0f, std::fmin(1.0f, cosAngle));
    angle_20 = std::acos(cosAngle);
    const float s = std::sin(angle_20);
    linear_28 = false;
    if (s > 1.0842022e-19f) {
        invSin_24 = 1.0f / s;
    } else {
        linear_28 = true;
    }
}

// @func 0x0066EC70 QuatBlend::Evaluate
Vec4 QuatBlend::Evaluate(float t) const {
    float a, b;
    if (linear_28) {
        a = 1.0f - t;
        b = t;
    } else {
        a = std::sin((1.0f - t) * angle_20) * invSin_24;
        b = std::sin(t * angle_20) * invSin_24;
    }
    const Vec4 q = {a * from_0.x + b * to_10.x, a * from_0.y + b * to_10.y, a * from_0.z + b * to_10.z,
                    a * from_0.w + b * to_10.w};
    const float len = std::sqrt(q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w);
    if (!(len > 0.0f)) return {1.0f, 0.0f, 0.0f, 0.0f};  // NOTE: identity at 0x011ADA80
    return {q.x / len, q.y / len, q.z / len, q.w / len};
}

// @func 0x0060FF28 EdgeCrossing::MapToOppositeEdge
Vec3 EdgeCrossing::MapToOppositeEdge(const Vec3& p) const {
    auto distToSegment = [](const Vec3& q, const Vec3& a, const Vec3& b) {
        const Vec3 d = {b.x - a.x, b.y - a.y, b.z - a.z};
        const float len2 = Dot(d, d);
        float t = len2 > 0.0f ? ((q.x - a.x) * d.x + (q.y - a.y) * d.y + (q.z - a.z) * d.z) / len2 : 0.0f;
        t = std::fmax(0.0f, std::fmin(1.0f, t));
        const Vec3 c = {a.x + d.x * t - q.x, a.y + d.y * t - q.y, a.z + d.z * t - q.z};
        return std::sqrt(Dot(c, c));
    };
    const bool nearFirst = distToSegment(p, nearA_64, nearB_70) < distToSegment(p, farA_7C, farB_88);
    const Vec3& srcA = nearFirst ? nearA_64 : farA_7C;
    const Vec3& srcB = nearFirst ? nearB_70 : farB_88;
    const Vec3& dstA = nearFirst ? farA_7C : nearA_64;
    const Vec3& dstB = nearFirst ? farB_88 : nearB_70;
    // Fraction along the source edge (unclamped; 0 for a degenerate edge).
    const Vec3 d = {srcB.x - srcA.x, srcB.y - srcA.y, srcB.z - srcA.z};
    const float len = std::sqrt(Dot(d, d));
    float t = 0.0f;
    if (len > 1.0842022e-19f) {
        const Vec3 rel = {p.x - srcA.x, p.y - srcA.y, p.z - srcA.z};
        t = Dot(d, rel) / (len * len);
    }
    return {dstA.x + t * (dstB.x - dstA.x), dstA.y + t * (dstB.y - dstA.y), dstA.z + t * (dstB.z - dstA.z)};
}

// @func 0x0067A9F0 ByteSwapBox
void ByteSwapBox(uint32_t (&words)[6]) {
    for (uint32_t& w : words)
        w = (w >> 24) | ((w >> 8) & 0xFF00u) | ((w << 8) & 0xFF0000u) | (w << 24);
}

// @func 0x0066DB54 InvertRigidTransform
void InvertRigidTransform(small3::Mat44& m) {
    std::swap(m.m[0][1], m.m[1][0]);
    std::swap(m.m[0][2], m.m[2][0]);
    std::swap(m.m[1][2], m.m[2][1]);
    const float tx = m.m[3][0], ty = m.m[3][1], tz = m.m[3][2];
    for (int c = 0; c < 3; ++c) m.m[3][c] = -(tx * m.m[0][c] + ty * m.m[1][c] + tz * m.m[2][c]);
}

// @func 0x00683C64 BlockReader::Open
void BlockReader::Open(uint32_t* header, bool assumeNative) {
    header_0 = header;
    cursor_C = reinterpret_cast<uint8_t*>(header);
    fields_10[0] = fields_10[1] = fields_10[2] = 0;
    category_1C = small2::g_defaultTag;
    if (!assumeNative && header[0] == 0) {
        nativeOrder_8 = 0;
        header[0] = 0xFFFFFFFFu;  // now native
    } else {
        nativeOrder_8 = 1;
    }
    for (int i = 1; i <= 3; ++i) {
        cursor_C += 4;
        if (nativeOrder_8 != 1) {
            uint32_t& w = header[i];
            w = (w >> 24) | ((w >> 8) & 0xFF00u) | ((w << 8) & 0xFF0000u) | (w << 24);
        }
    }
    cursor_C += 0xC;
    end_4 = reinterpret_cast<uint8_t*>(header) + header[2] + 0x18;
}

// @func 0x006791C8 UpdateGroups::Update
void UpdateGroups::Update(float dt) {
    if (paused_10) return;
    for (int32_t g = 0; g < count_4; ++g) {
        UpdatableGroup* group = groups_0[g];
        for (int32_t i = 0; i < group->memberCount_C0; ++i)
            if (Updatable* u = group->members_BC[i]) u->PreUpdate(dt);
        for (int32_t i = 0; i < group->memberCount_C0; ++i)
            if (Updatable* u = group->members_BC[i]) u->PostUpdate(dt);
    }
}

// @func 0x0066E360 BuildTransformFromEuler
void BuildTransformFromEuler(small3::Mat44& out, const Vec3& euler, const Vec3& translation) {
    const float cp = std::cos(euler.y), sp = std::sin(euler.y);
    const float cy = std::cos(euler.z), sy = std::sin(euler.z);
    out.m[0][0] = cp * cy; out.m[0][1] = cp * sy; out.m[0][2] = -sp; out.m[0][3] = 0.0f;
    out.m[1][0] = -sy;     out.m[1][1] = cy;      out.m[1][2] = 0.0f; out.m[1][3] = 0.0f;
    out.m[2][0] = sp * cy; out.m[2][1] = sp * sy; out.m[2][2] = cp;  out.m[2][3] = 0.0f;
    out.m[3][0] = translation.x; out.m[3][1] = translation.y; out.m[3][2] = translation.z;
    out.m[3][3] = 1.0f;
}

// @func 0x00663380 InsertDiagonal
void InsertDiagonal(spatial::TrackingRecordList& list, HalfEdge* from, HalfEdge* to, HalfEdge** outA,
                    HalfEdge** outB) {
    HalfEdge* a = list.Add();
    *outA = a;
    HalfEdge* b = list.Add();
    *outB = b;
    a->twin_C = b;
    a->head_8 = to->head_8;
    a->prev_14 = from;
    a->next_18 = to->next_18;
    a->face_1C = nullptr;
    a->flags_48 &= 0x000FFFFFu;
    b->twin_C = a;
    b->head_8 = from->head_8;
    b->prev_14 = to;
    b->next_18 = from->next_18;
    b->face_1C = nullptr;
    b->flags_48 &= 0x000FFFFFu;
    a->prev_14->next_18 = a;
    a->next_18->prev_14 = a;
    b->prev_14->next_18 = b;
    b->next_18->prev_14 = b;
}

// @func 0x0060E684 LinkSystem::DestroyLink
void LinkSystem::DestroyLink(LinkHalf* half) {
    LinkHalf* partner = half->partner_24;
    if (half->registered_38) listener_4020->OnLinkHalfRemoved(half);
    if (partner->registered_38) listener_4020->OnLinkHalfRemoved(partner);
    half->owner_20->Remove(reinterpret_cast<small3::ChainItem*>(half));
    partner->owner_20->Remove(reinterpret_cast<small3::ChainItem*>(partner));
    half->Destroy();
    partner->Destroy();
}

template <typename Entry>
void RefTable<Entry>::ReleaseAll() {
    for (int32_t i = count_4 - 1; i >= 0; --i) data_0[i].Ref().Release();
    count_4 = 0;
    if (data_0) r8::Memory().Free(data_0);
    data_0 = nullptr;
    capacity_8 = 0;
}

// @func 0x0067EA60 ResourceRefTables::~ResourceRefTables
// @func 0x0067E8AC ResourceRefTables::~ResourceRefTables  (deleting destructor)
ResourceRefTables::~ResourceRefTables() {
    if (pairs_4) {
        pairs_4->ReleaseAll();
        r8::Memory().Free(pairs_4);
    }
    pairs_4 = nullptr;
    singles_8.ReleaseAll();
}

// @func 0x00A71550 KeyedMinHeap::Push
void KeyedMinHeap::Push(uint32_t value, uint32_t key) {
    slots.PushBack({{value, key}});
    for (int32_t i = slots.count - 1, parent = i / 2; parent != 0; i = parent, parent = i / 2) {
        if (!(slots.data[parent].w[1] > slots.data[i].w[1])) break;
        std::swap(slots.data[parent], slots.data[i]);
    }
}

void ReleaseWeakProxy(WeakProxy* proxy) {
    if (--proxy->holders_4 != 0) return;
    if (proxy->target_0) {
        proxy->target_0->proxy_0 = nullptr;
        proxy->target_0 = nullptr;
    }
    r8::Memory().Free(proxy);
}

WeakProxy* AcquireWeakProxy(WeakTarget* target) {
    WeakProxy* proxy = target->proxy_0;
    if (!proxy) {
        proxy = static_cast<WeakProxy*>(r8::Memory().Allocate(sizeof(WeakProxy), r13::g_wordArrayCategory));
        target->proxy_0 = proxy;
        proxy->target_0 = target;
        proxy->holders_4 = 0;
    }
    ++proxy->holders_4;
    return proxy;
}

uint32_t g_staleTargetStamp = 0xFFFFFFFFu;

void TargetPair::Set(TrackedTarget& target, const Vec3& point, WeakTarget* object) {
    if (target.stamp_10 != g_staleTargetStamp) {
        const Vec3 d = {point.x - target.point_0.x, point.y - target.point_0.y, point.z - target.point_0.z};
        const WeakTarget* current = target.object_C ? target.object_C->target_0 : nullptr;
        if (Dot(d, d) <= 1.0842022e-19f && current == object) return;
    }
    target.point_0 = point;
    if (!target.object_C || target.object_C->target_0 != object) {
        if (target.object_C) ReleaseWeakProxy(target.object_C);
        target.object_C = object ? AcquireWeakProxy(object) : nullptr;
    }
    target.stamp_10 = ++version_0;
}

// @func 0x006482E8 TargetPair::SetSecond
void TargetPair::SetSecond(const Vec3& point, WeakTarget* object) { Set(second_54, point, object); }

// @func 0x0064849C TargetPair::SetFirst
void TargetPair::SetFirst(const Vec3& point, WeakTarget* object) { Set(first_40, point, object); }

// @func 0x00A6A6F8 KeyValueList::Set
void KeyValueList::Set(uint32_t key, uint32_t value) {
    for (int32_t i = 0; i < pairs.count; ++i) {
        if (pairs.data[i].w[0] == key) {
            pairs.data[i].w[1] = value;
            return;
        }
    }
    pairs.PushBack({{key, value}});
}

// @func 0x0066A9A4 ComponentSet::DestroyAll
void ComponentSet::DestroyAll() {
    for (Component*& c : slots_0) {
        if (c) c->Destroy();
        c = nullptr;
    }
}

// @func 0x0066AC74 ComponentSet::Broadcast
void ComponentSet::Broadcast(void* arg) {
    for (Component* c : slots_0)
        if (c) c->Notify(arg);
}

// @func 0x0066AE68 ComponentSet::Start
bool ComponentSet::Start() {
    if (state_20 != 0 && state_20 != 2) return false;
    state_20 = 1;
    for (Component* c : slots_0)
        if (c) c->Start();
    return true;
}

// @func 0x0066B074 ComponentSet::Stop
void ComponentSet::Stop() {
    if (state_20 != 1) return;
    state_20 = 2;
    for (int i = 7; i >= 0; --i)
        if (slots_0[i]) slots_0[i]->Stop();
}

// @func 0x0066B264 ComponentSet::Update
void ComponentSet::Update() {
    if (state_20 != 1) return;
    for (Component* c : slots_0)
        if (c) c->Update();
}

// @func 0x00627A20 FindPlaneExitEdge
void FindPlaneExitEdge(const area::Area& area, const Plane& plane, spatial::AreaEdgeRef* outEdge,
                       Vec3* outPoint) {
    const int32_t n = static_cast<int32_t>(area.EdgeCount());
    if (n > 0) {
        float prevDot = Dot(plane.normal, area.Corner(0));
        bool prevBelow = prevDot < plane.offset;
        for (int32_t i = 0; i < n; ++i) {
            const Vec3& next = area.Corner(static_cast<uint32_t>((i + 1) % n));
            const float nextDot = Dot(plane.normal, next);
            const bool nextBelow = plane.offset > nextDot;
            if (!prevBelow && nextBelow) {
                outEdge->area = &area;
                outEdge->edge = i;
                const float delta = nextDot - prevDot;
                if (delta / std::fabs(nextDot + 1.0842022e-19f) >= -5.9604645e-6f) {
                    *outEdge = {nullptr, -1};  // edge runs along the plane
                    return;
                }
                const Vec3& cur = area.Corner(static_cast<uint32_t>(i));
                const float t = (plane.offset - prevDot) / delta;
                *outPoint = {cur.x + t * (next.x - cur.x), cur.y + t * (next.y - cur.y),
                             cur.z + t * (next.z - cur.z)};
                return;
            }
            prevDot = nextDot;
            prevBelow = nextBelow;
        }
    }
    *outEdge = {nullptr, -1};
}

uint32_t g_behaviourCategory = 0;

// @func 0x0068E6C8 WalkerBehavior::WalkerBehavior
WalkerBehavior::WalkerBehavior(const uint8_t* start, WalkerOwner* owner) : owner_4(owner) {
    Vec3 startPos;
    std::memcpy(&startPos, start + 0x30, sizeof(startPos));
    startPos_8 = startPos;
    const Vec3 def = small::g_defaultVector;
    field_20 = field_30 = field_3C = field_4C = def;
    field_158 = field_170 = field_17C = field_188 = def;
    list_5C.category = list_244.category = list_254.category = g_behaviourCategory;
    list_2B4.category = list_2C4.category = g_behaviourCategory;
    range_9C.Init();
    if (owner_4->link_60) owner_4->link_60->field_70 = 0;
}

// @func 0x0068EA70 NewWalkerBehavior
WalkerBehavior* NewWalkerBehavior(const uint8_t* start, WalkerOwner* owner) {
    void* mem = r8::Memory().Allocate(sizeof(WalkerBehavior), g_behaviourCategory);
    return new (mem) WalkerBehavior(start, owner);
}

// @func 0x0066EEB8 QuatFromMatrix
small3::QuatWxyz QuatFromMatrix(const small3::Mat44& mat) {
    const auto& m = mat.m;
    const float trace = m[0][0] + m[1][1] + m[2][2];
    small3::QuatWxyz q;
    if (m[0][0] < trace && m[1][1] < trace && m[2][2] < trace) {
        const float w = 0.5f * std::sqrt(trace + 1.0f);
        const float s = 4.0f * w;
        q = {w, (m[1][2] - m[2][1]) / s, (m[2][0] - m[0][2]) / s, (m[0][1] - m[1][0]) / s};
    } else if (m[0][0] > m[1][1] && m[0][0] > m[2][2]) {
        const float x = std::sqrt(m[0][0] * 0.5f + (1.0f - trace) * 0.25f);
        const float s = 4.0f * x;
        q = {(m[1][2] - m[2][1]) / s, x, (m[0][1] + m[1][0]) / s, (m[0][2] + m[2][0]) / s};
    } else if (m[1][1] > m[2][2]) {
        const float y = std::sqrt(m[1][1] * 0.5f + (1.0f - trace) * 0.25f);
        const float s = 4.0f * y;
        q = {(m[2][0] - m[0][2]) / s, (m[0][1] + m[1][0]) / s, y, (m[1][2] + m[2][1]) / s};
    } else {
        const float z = std::sqrt(m[2][2] * 0.5f + (1.0f - trace) * 0.25f);
        const float s = 4.0f * z;
        q = {(m[0][1] - m[1][0]) / s, (m[0][2] + m[2][0]) / s, (m[1][2] + m[2][1]) / s, z};
    }
    const float len = std::sqrt(q.w * q.w + q.x * q.x + q.y * q.y + q.z * q.z);
    if (!(len > 0.0f)) return {1.0f, 0.0f, 0.0f, 0.0f};  // NOTE: identity at 0x011ADA80
    return {q.w / len, q.x / len, q.y / len, q.z / len};
}

// @func 0x006BA740 NewPuppetBehavior
PuppetBehavior* NewPuppetBehavior(const small3::Mat44& start, BehaviourContext* context) {
    auto* b = new (r8::Memory().Allocate(sizeof(PuppetBehavior), g_behaviourCategory)) PuppetBehavior();
    b->position_C = {start.m[3][0], start.m[3][1], start.m[3][2]};
    b->agent_8 = context->agent_4;
    b->context_4 = context;
    b->rotation_18 = QuatFromMatrix(start);
    Vec3 p;
    b->linkedPos_28 = b->agent_8->linked_10.TryGetPosition(&p) ? p : Vec3{0, 0, 0};
    return b;
}

// @func 0x006BE968 NewJumpingBehavior
JumpingBehavior* NewJumpingBehavior(const small3::Mat44& start, BehaviourContext* context) {
    auto* b = new (r8::Memory().Allocate(sizeof(JumpingBehavior), g_behaviourCategory)) JumpingBehavior();
    b->context_8 = context;
    b->agentState_4 = context->agent_4->state_88;
    b->rotation_78 = QuatFromMatrix(start);
    b->position_60 = {start.m[3][0], start.m[3][1], start.m[3][2]};
    return b;
}

// @func 0x0068ACD4 BuildAreaFrame
void BuildAreaFrame(const area::Area& area, small3::Mat44& out) {
    auto normalized = [](const Vec3& v) {
        const float len = std::sqrt(Dot(v, v));
        const float inv = len - 1.0842022e-19f >= 0.0f ? 1.0f / len : 0.0f;
        return Vec3{v.x * inv, v.y * inv, v.z * inv};
    };
    auto sub = [](const Vec3& a, const Vec3& b) { return Vec3{a.x - b.x, a.y - b.y, a.z - b.z}; };
    auto cross = [](const Vec3& a, const Vec3& b) {
        return Vec3{a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
    };
    const Vec3& c0 = area.Corner(0);
    const Vec3 x = normalized(sub(area.Corner(1 % area.EdgeCount()), c0));
    const Vec3 y = normalized(cross(sub(area.Corner(1), c0), sub(area.Corner(area.NormalVertex()), c0)));
    const Vec3 z = cross(y, x);
    small3::BuildAffine(out, x, y, z, Vec3{0, 0, 0});
}

namespace {
Vec3 NormalizedOrZero(const Vec3& v) {
    const float len = std::sqrt(Dot(v, v));
    const float inv = len - 1.0842022e-19f >= 0.0f ? 1.0f / len : 0.0f;
    return {v.x * inv, v.y * inv, v.z * inv};
}
Vec3 Cross(const Vec3& a, const Vec3& b) {
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}
}  // namespace

// @func 0x0068B848 SurfaceContact::UpdateOrientation
void SurfaceContact::UpdateOrientation() {
    const Vec3 dir = DirectionAtAngle();
    const Vec3 up = EffectiveUp();
    const Vec3 side = NormalizedOrZero(Cross(up, dir));
    const Vec3 forward = NormalizedOrZero(Cross(side, up));
    small3::BuildAffine(orientation_90, forward, side, up, small::g_defaultVector);
    if (!blending_8C) return;
    const float t = std::fmin(std::fmax(blendTime_84 / blendDuration_88, 0.0f), 1.0f);
    const small3::QuatWxyz target = QuatFromMatrix(orientation_90);
    QuatBlend blend;
    // The blend works on raw 4-float quaternions (w first here).
    blend.Init({previousRotation_74.w, previousRotation_74.x, previousRotation_74.y, previousRotation_74.z},
               {target.w, target.x, target.y, target.z});
    const Vec4 r = blend.Evaluate(t);
    small3::BuildTransform(orientation_90, small3::QuatWxyz{r.x, r.y, r.z, r.w}, Vec3{0, 0, 0});
}

// @func 0x0068C0B0 SurfaceContact::FaceDirection
void SurfaceContact::FaceDirection(const Vec3& dirIn) {
    Vec3 dir = dirIn;
    const Vec3 row2 = Row(2);
    Vec3 up;
    r22::GetSystemReferenceVector(&up);
    const bool flat = (settings_4->alwaysUseUp_EC && !ignoreSlopeOverride_8D) ||
                      Dot(row2, up) > std::cos(settings_4->maxSlopeDegrees_E8 * kDegToRad);
    if (flat) {
        // Project the direction into the surface along the reference vector.
        const float k = Dot(row2, up);
        if (k < 0.99902344f && std::fabs(k) >= 1.0842022e-19f) {
            const float t = Dot(row2, dir) / k;
            dir = NormalizedOrZero({dir.x - up.x * t, dir.y - up.y * t, dir.z - up.z * t});
        }
    }
    angle_C = std::atan2(Dot(dir, Row(1)), Dot(dir, Row(0)));
    UpdateOrientation();
}

// @func 0x0068C2C8 SurfaceContact::FaceDirectionCopy
void SurfaceContact::FaceDirectionCopy(Vec3 dir) { FaceDirection(dir); }

// @func 0x0068BF90 SurfaceContact::SetArea
void SurfaceContact::SetArea(const area::Area* area) {
    if (!area) return;
    const Vec3 world = small3::TransformPoint(frame_1C, {std::cos(angle_C), std::sin(angle_C), 0.0f});
    BuildAreaFrame(*area, frame_1C);
    ignoreSlopeOverride_8D = static_cast<uint8_t>(area->ids_30 >> 31);
    angle_C = std::atan2(Dot(world, Row(1)), Dot(world, Row(0)));
    UpdateOrientation();
}

TrackedItemRegistry g_trackedItems;

// @func 0x00667F44 TrackedItem::Detach
void TrackedItem::Detach() {
    r18::PooledList* list = g_trackedItems.list_10;
    r18::PooledList::Node* node = node_44;
    if (node != list->sentinel_8) {
        // NOTE: the list count is left as it is, as in the original.
        node->next_8->prev_4 = node->prev_4;
        node->prev_4->next_8 = node->next_8;
        *reinterpret_cast<void**>(node) = list->pool_0->freeList_10;  // free-list link
        list->pool_0->freeList_10 = node;
    }
    node_44 = list->sentinel_8;
    if (ref_0.block) refs::DropReference(ref_0.block);
    ref_0.block = nullptr;
}

// @func 0x0066867C FreeTrackedItem
void FreeTrackedItem(TrackedItem* item) {
    if (!item) return;
    item->Detach();
    *reinterpret_cast<void**>(item) = g_trackedItems.itemPool_C->freeList_10;  // free-list link
    g_trackedItems.itemPool_C->freeList_10 = item;
}

// @func 0x0068CFA4 GroundProbe::SetOffsetAlong
void GroundProbe::SetOffsetAlong(const Vec3& p, const Vec3& origin, const Vec3& axis) {
    const float d = (p.x - origin.x) * axis.x + (p.y - origin.y) * axis.y + (p.z - origin.z) * axis.z;
    offset_10 = {axis.x * d, axis.y * d, axis.z * d};
    if (mode_0 != 1) return;
    FreeTrackedItem(item_1C);
    field_8 = 0;
    mode_0 = 0;
    item_1C = nullptr;
}

// @func 0x0068C92C GroundProbe::ReleaseItem
void GroundProbe::ReleaseItem() {
    FreeTrackedItem(item_1C);
    item_1C = nullptr;
}

// @func 0x006BA55C PuppetBehavior::SetTransform
void PuppetBehavior::SetTransform(const small3::Mat44& m) {
    position_C = {m.m[3][0], m.m[3][1], m.m[3][2]};
    rotation_18 = QuatFromMatrix(m);
}

// @func 0x00A77EF8 AgentBehaviour4::SetTarget
// @func 0x00A78B6C AgentBehaviour4::SetTarget
// @func 0x00A790A4 AgentBehaviour4::SetTarget
void AgentBehaviour4::SetTarget(const Vec3& point, WeakTarget* object) {
    agent_4->targets_64->SetFirst(point, object);
}

// @func 0x00A78C90 AgentBehaviour8::SetTarget
void AgentBehaviour8::SetTarget(const Vec3& point, WeakTarget* object) {
    agent_8->targets_64->SetFirst(point, object);
}

UpdateGroups* g_spaceGroups = nullptr;

// @func 0x0067BA78 CoreSystemSimulate
void CoreSystemSimulate(float simTime) {
    api::NavLock lock;
    replay::LogCoreSystemSimulate(simTime);
    // NOTE: system +0x1C (modelled as NavSystem::timeScale_1C) accumulates simulated time here.
    small::g_navSystem->timeScale_1C += simTime;
    g_spaceGroups->Update(simTime);
}

// @func 0x0066C190 SwapTreeBlockByteOrder
void SwapTreeBlockByteOrder(uint8_t* block) {
    auto word = [](uint8_t* p) { return reinterpret_cast<uint32_t*>(p); };
    ByteSwapBox(*reinterpret_cast<uint32_t(*)[6]>(block));
    small2::ByteSwapWordInPlace(word(block + 0x18));
    uint8_t* p = block + 0x1C;
    uint8_t* const end = p + *word(block + 0x18);
    while (p < end) {
        small2::ByteSwapWordInPlace(word(p));
        if (static_cast<int32_t>(*word(p)) < 0) {
            p += 4;
            continue;
        }
        small2::ByteSwap32InPlace(p + 4);
        small2::ByteSwap32InPlace(p + 8);
        p += 12;
    }
}

// @func 0x006585CC SwapAreaByteOrder
void SwapAreaByteOrder(area::Area* a) {
    small3::SwapEndian3x32(reinterpret_cast<uint8_t*>(&a->center_10));
    small2::ByteSwap32InPlace(reinterpret_cast<uint8_t*>(&a->radius_1C));
    for (uint32_t* w : {&a->pad_20, &a->includeBits_24, &a->flags_28, &a->shape_2C, &a->ids_30, &a->layer_34})
        small2::ByteSwapWordInPlace(w);
    // Edge records: link word, corner, two flag words (see area::Area::Edge).
    auto* edges = const_cast<area::Area::Edge*>(a->Edges());
    for (uint32_t i = 0; i < a->EdgeCount(); ++i) {
        small2::ByteSwapWordInPlace(&edges[i].link_0);
        small3::SwapEndian3x32(reinterpret_cast<uint8_t*>(&edges[i].corner_4));
        small2::ByteSwapWordInPlace(&edges[i].pad_10[0]);
        small2::ByteSwapWordInPlace(&edges[i].pad_10[1]);
    }
}

// @func 0x0061562C GraphFileHeader::SwapByteOrder
void GraphFileHeader::SwapByteOrder() {
    for (uint32_t& w : words_0) small2::ByteSwapWordInPlace(&w);
    for (float& f : values_10) small2::ByteSwap32InPlace(reinterpret_cast<uint8_t*>(&f));
    ByteSwapBox(bounds_24);
    small2::ByteSwapWordInPlace(&field_3C);
}

// @func 0x006A6AF0 ToLocalLinkSpec
void ToLocalLinkSpec(const api::Space& space, const ClientLinkSpec& in, LocalLinkSpec* out) {
    refs::ObjectWithBlock* object = in.object_0 ? *in.object_0 : nullptr;
    out->object_0.SetObject(object);
    out->rawObject_4 = object;
    out->start_8 = small3::TransformPoint(space.toWorld_3C, in.start_4);
    out->end_14 = small3::TransformPoint(space.toWorld_3C, in.end_10);
    // NOTE: AreaRef keeps the area's space as given here (the original passes the space).
    const auto* areaSpace = reinterpret_cast<const area::Space*>(&space);
    out->startArea_20.Set(areaSpace, in.startArea_1C ? *in.startArea_1C : nullptr);
    out->endArea_28.Set(areaSpace, in.endArea_20 ? *in.endArea_20 : nullptr);
}

// @func 0x0068C308 EffectiveUpForArea
Vec3 EffectiveUpForArea(const area::Area& area, const SlopeSettings& settings) {
    const Vec3& c0 = area.Corner(0);
    const Vec3& c1 = area.Corner(1);
    const Vec3& cn = area.Corner(area.NormalVertex());
    const Vec3 normal = NormalizedOrZero(Cross({c1.x - c0.x, c1.y - c0.y, c1.z - c0.z},
                                               {cn.x - c0.x, cn.y - c0.y, cn.z - c0.z}));
    Vec3 up;
    r22::GetSystemReferenceVector(&up);
    if (settings.alwaysUseUp_EC && !(area.ids_30 & 0x80000000u)) return up;
    if (Dot(normal, up) > std::cos(settings.maxSlopeDegrees_E8 * kDegToRad)) return up;
    return normal;
}

// @func 0x006BF084 JumpingBehavior::~JumpingBehavior
// @func 0x006BE78C JumpingBehavior::~JumpingBehavior  (deleting destructor)
JumpingBehavior::~JumpingBehavior() {
    if (owned_A0) owned_A0->Destroy();
    owned_A0 = nullptr;
    if (item_AC) FreeTrackedItem(item_AC);
    item_AC = nullptr;
    if (weak_A8) ReleaseWeakProxy(weak_A8);
    weak_A8 = nullptr;
    if (ref_A4.block) refs::DropReference(ref_A4.block);
    ref_A4.block = nullptr;
}

// @func 0x006D08D0 SurfacePoint::Set
void SurfacePoint::Set(const Vec3& point, area::Area* area) {
    if (!area) {
        position_4 = point;
        return;
    }
    Vec3 p = spatial::ClosestPointOnArea(*area, point, nullptr);
    const Vec3& c0 = area->Corner(0);
    const Vec3& c1 = area->Corner(1);
    const Vec3& cn = area->Corner(area->NormalVertex());
    normal_14 = NormalizedOrZero(Cross({c1.x - c0.x, c1.y - c0.y, c1.z - c0.z},
                                       {cn.x - c0.x, cn.y - c0.y, cn.z - c0.z}));
    const float d = Dot({p.x - area->center_10.x, p.y - area->center_10.y, p.z - area->center_10.z}, normal_14);
    position_4 = {p.x - normal_14.x * d, p.y - normal_14.y * d, p.z - normal_14.z * d};
    // NOTE: the area record's first word is its weak proxy slot.
    WeakProxy* proxy = AcquireWeakProxy(reinterpret_cast<WeakTarget*>(area));
    if (area_10 && area_10 != proxy) ReleaseWeakProxy(area_10);
    if (area_10 == proxy) --proxy->holders_4;  // already held: keep a single reference
    area_10 = proxy;
    field_28 = 0;
}

// @func 0x00A71360 KeyedMinHeap::UpdateKey
// @func 0x00A73380 KeyedMinHeap::UpdateKey
void KeyedMinHeap::UpdateKey(spatial::PodWords<2>* entry, uint32_t key) {
    entry->w[1] = key;
    auto* d = slots.data;
    const uint32_t n = static_cast<uint32_t>(slots.count);
    uint32_t i = static_cast<uint32_t>(entry - d);
    if (i > 1 && key < d[i / 2].w[1]) {
        for (; i / 2 != 0 && d[i].w[1] < d[i / 2].w[1]; i /= 2) std::swap(d[i], d[i / 2]);
        return;
    }
    for (;;) {
        uint32_t child = 2 * i;
        if (child >= n) return;
        if (child + 1 < n && !(d[child].w[1] < d[child + 1].w[1])) child += 1;
        if (!(d[child].w[1] < d[i].w[1])) return;
        std::swap(d[i], d[child]);
        i = child;
    }
}

// @func 0x0068535C RefNodeRingOwner::Remove
void RefNodeRingOwner::Remove(const refs::RefPtr& ref) {
    RefNode* const sentinel = ring_24.sentinel_8;
    for (RefNode* node = sentinel->next_50; node != sentinel; node = node->next_50) {
        if (node->ref_48.block != ref.block) continue;
        if (node->ref_48.block) refs::DropReference(node->ref_48.block);
        node->ref_48.block = nullptr;
        node->prev_54->next_50 = node->next_50;
        node->next_50->prev_54 = node->prev_54;
        *reinterpret_cast<void**>(node) = ring_24.pool_0->freeList_10;  // free-list link
        ring_24.pool_0->freeList_10 = node;
        return;
    }
}

IdBlockTable* g_replayObjects = nullptr;

// @func 0x006419F4 FindReplayObject
refs::RefTarget* FindReplayObject(int32_t id) {
    if (!g_replayObjects) return nullptr;
    for (int32_t i = 0; i < g_replayObjects->count; ++i) {
        const IdBlockTable::Entry& e = g_replayObjects->entries[i];
        if (e.id != id) continue;
        refs::RefBlock* block = e.block;
        if (!block) return nullptr;
        block->refsAndFlags_4 += refs::RefBlock::kCountUnit;
        refs::RefTarget* object = block->object_0;
        refs::DropReference(block);
        return object;
    }
    return nullptr;
}

// @func 0x0062D25C ClosestPointOnAreaRef
Vec3 ClosestPointOnAreaRef(const spaces::AreaRef& ref, const Vec3& worldPoint, ClosestPointInfo* info) {
    api::NavLock lock;
    const auto* area = ref.proxy ? static_cast<const area::Area*>(ref.proxy->target) : nullptr;
    if (!area) return small2::g_initialPosition;
    const Vec3 local = small3::TransformPoint(ref.space->toLocal_7C, worldPoint);
    int32_t edge = -1;
    const Vec3 closest = spatial::ClosestPointOnArea(*area, local, &edge);
    if (info) {
        info->edge_4 = edge;
        info->onEdge_0 = edge != -1;
    }
    return small3::TransformPoint(ref.space->toWorld_3C, closest);
}

// @func 0x0067C024 QuatFromForwardUp
small3::QuatWxyz QuatFromForwardUp(const Vec3& forwardIn, const Vec3& upIn) {
    const Vec3 forward = NormalizedOrZero(forwardIn);
    const Vec3 up0 = NormalizedOrZero(upIn);
    const Vec3 side = NormalizedOrZero(Cross(forward, up0));
    const Vec3 up = NormalizedOrZero(Cross(side, forward));
    small3::Mat44 m;
    small3::BuildAffine(m, forward, side, up, small::g_defaultVector);
    return QuatFromMatrix(m);
}

SimulationScheduler* g_simScheduler = nullptr;

// @func 0x0067C1F4 SystemSimulate
void SystemSimulate(float simTime) {
    {
        api::NavLock lock;
        replay::LogSystemSimulate(simTime);
        if (g_simScheduler->RunsAsync())
            g_simScheduler->Submit(refs::NewValueHandle(simTime));
        else
            CoreSystemSimulate(simTime);
    }
    g_simScheduler->AfterSubmit();
    g_simScheduler->Kick();
}

float FastAtan2(float y, float x) {
    constexpr float kQuarterPi = 0.785398185f;
    const float absY = std::fabs(y) + 1.0842022e-19f;
    float angle;
    if (x >= 0.0f)
        angle = (1.0f - (x - absY) / (x + absY)) * kQuarterPi;
    else
        angle = (3.0f - (x + absY) / (absY - x)) * kQuarterPi;
    return y < 0.0f ? -angle : angle;
}

// @func 0x006CE64C AngleWindowTowards
bool AngleWindowTowards(AngleWindow* out, const Vec3& point, const Vec3& a, const Vec3& b, const Vec3& origin,
                        TouchFlag* touched) {
    constexpr float kPi = 3.14159274f;
    if (touched) touched->touched_4 = 1;
    const Vec3 d = {point.x - origin.x, point.y - origin.y, point.z - origin.z};
    const float len2 = Dot(d, d);
    if (len2 < 9.53674316e-7f) {
        *out = {kPi, -kPi};
        return true;
    }
    const float len = std::sqrt(len2);
    const Vec3 n = {d.x / len, d.y / len, d.z / len};
    const float angle = FastAtan2(Dot(n, a), -Dot(n, b));
    *out = {angle + kPi, angle};
    return true;
}

// @func 0x006CE804 AnglesOfSegment
AngleWindow AnglesOfSegment(const Vec3& p, const Vec3& q, const Vec3& origin, const Vec3& a, const Vec3& b) {
    const Vec3 dp = {p.x - origin.x, p.y - origin.y, p.z - origin.z};
    const Vec3 dq = {q.x - origin.x, q.y - origin.y, q.z - origin.z};
    return {FastAtan2(Dot(dp, b), Dot(dp, a)), FastAtan2(Dot(dq, b), Dot(dq, a))};
}

// @func 0x006158B8 AssignEdgeCosts
void AssignEdgeCosts(small3::Polygon& polygon) {
    auto costClass = [](const small3::Polygon& p) {
        uint32_t shape;
        std::memcpy(&shape, p.field_2C, sizeof(shape));  // shape word at +0x2C
        return static_cast<int32_t>((shape >> 20) & 0xF);
    };
    const float scale = 1000.0f / small2::GetCurrentContextValue();
    const int32_t ownClass = costClass(polygon);
    for (int32_t i = 0; i < polygon.Count(); ++i) {
        const small3::Polygon* neighbour = polygon.vertices_38[i].neighbour;
        if (!neighbour) continue;
        const small3::PolygonEdgeRef opposite = small3::OppositeEdge({&polygon, i});
        if (!opposite.polygon) continue;
        const Vec3 d = {polygon.centre_10.x - neighbour->centre_10.x, polygon.centre_10.y - neighbour->centre_10.y,
                        polygon.centre_10.z - neighbour->centre_10.z};
        const float classes = static_cast<float>(ownClass + costClass(*neighbour));
        const auto cost = static_cast<uint32_t>(static_cast<int64_t>(std::sqrt(Dot(d, d)) * scale * 0.5f * classes + 1.0f));
        polygon.vertices_38[i].field_14 = cost;
        const_cast<small3::Polygon*>(opposite.polygon)->vertices_38[opposite.index].field_14 = cost;
    }
}

// @func 0x00615CF0 StitchOpenEdge
void StitchOpenEdge(const small3::PolygonEdgeRef& edge) {
    auto* polygon = const_cast<small3::Polygon*>(edge.polygon);
    if (polygon->vertices_38[edge.index].neighbour) return;
    small3::PolygonEdgeRef ref = {polygon, edge.index + 1 < polygon->Count() ? edge.index + 1 : 0};
    for (small3::PolygonEdgeRef opp = small3::OppositeEdge(ref); opp.polygon; opp = small3::OppositeEdge(ref)) {
        if (opp.polygon == polygon) return;  // went all the way round
        ref.polygon = opp.polygon;
        ref.index = opp.index + 1 < opp.polygon->Count() ? opp.index + 1 : 0;
    }
    auto* other = const_cast<small3::Polygon*>(ref.polygon);
    if (!other || other == polygon || !(other->header_28 & 0x80000000u)) return;
    const Vec3& start = polygon->vertices_38[edge.index].position;
    const Vec3& otherEnd = other->vertices_38[(ref.index + 1) % other->Count()].position;
    if (start.x != otherEnd.x || start.y != otherEnd.y || start.z != otherEnd.z) return;
    polygon->vertices_38[edge.index].neighbour = other;
    other->vertices_38[ref.index].neighbour = polygon;
}

namespace {
Vec3 AreaNormal(const area::Area& area) {
    const Vec3& c0 = area.Corner(0);
    const Vec3& c1 = area.Corner(1);
    const Vec3& cn = area.Corner(area.NormalVertex());
    return NormalizedOrZero(Cross({c1.x - c0.x, c1.y - c0.y, c1.z - c0.z}, {cn.x - c0.x, cn.y - c0.y, cn.z - c0.z}));
}
}  // namespace

// @func 0x0061CD3C RayHitsArea
bool RayHitsArea(const area::Area& area, const Vec3& origin, const Vec3& dir, float* maxT,
                 const area::Area** hitArea) {
    const Vec3 n = AreaNormal(area);
    const float denom = Dot(n, dir) * *maxT;
    if (std::fabs(denom) < 1.0842022e-19f) return false;
    const Vec3& c0 = area.Corner(0);
    const float f = Dot(n, {c0.x - origin.x, c0.y - origin.y, c0.z - origin.z}) / denom;
    if (f < 0.0f || f > 1.0f) return false;
    const float t = *maxT * f;
    const Vec3 hit = {origin.x + dir.x * t, origin.y + dir.y * t, origin.z + dir.z * t};
    if (!spatial::PointInAreaPrism(hit, area, n, small2::GetCurrentContextValue() * 1.0e-4f)) return false;
    *maxT = t;
    *hitArea = &area;
    return true;
}

// @func 0x00669160 PolygonCentroid
Vec3 PolygonCentroid(const Vec3* points, int32_t count) {
    if (count == 0) return small::g_defaultVector;
    if (count > 2) {
        const Vec3& p0 = points[0];
        Vec3 sum = {0, 0, 0};
        float total = 0.0f;
        for (int32_t i = 1; i + 1 < count; ++i) {
            const Vec3& a = points[i];
            const Vec3& b = points[i + 1];
            const float w = std::sqrt(Dot(Cross({a.x - p0.x, a.y - p0.y, a.z - p0.z}, {b.x - p0.x, b.y - p0.y, b.z - p0.z}),
                                          Cross({a.x - p0.x, a.y - p0.y, a.z - p0.z}, {b.x - p0.x, b.y - p0.y, b.z - p0.z})));
            sum.x += (p0.x + a.x + b.x) / 3.0f * w;
            sum.y += (p0.y + a.y + b.y) / 3.0f * w;
            sum.z += (p0.z + a.z + b.z) / 3.0f * w;
            total += w;
        }
        if (total > 1.0842022e-19f) return {sum.x / total, sum.y / total, sum.z / total};
    }
    Vec3 sum = {0, 0, 0};
    for (int32_t i = 0; i < count; ++i) {
        sum.x += points[i].x;
        sum.y += points[i].y;
        sum.z += points[i].z;
    }
    const float n = static_cast<float>(count);
    return {sum.x / n, sum.y / n, sum.z / n};
}

// @func 0x0066DE20 AxisFrame
small3::Mat44 AxisFrame(uint32_t index) {
    static const small3::Mat44 kFrames[6] = {
        {{{0, 1, 0, 0}, {0, 0, 1, 0}, {1, 0, 0, 0}, {0, 0, 0, 1}}},
        {{{0, 0, 1, 0}, {1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 0, 1}}},
        {{{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}, {0, 0, 0, 1}}},
        {{{0, 0, 1, 0}, {0, 1, 0, 0}, {-1, -0.0f, -0.0f, 0}, {0, 0, 0, 1}}},
        {{{1, 0, 0, 0}, {0, 0, 1, 0}, {-0.0f, -1, -0.0f, 0}, {0, 0, 0, 1}}},
        {{{0, 1, 0, 0}, {1, 0, 0, 0}, {-0.0f, -0.0f, -1, 0}, {0, 0, 0, 1}}},
    };
    if (index <= 5) return kFrames[index];
    return {{{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}, {0, 0, 0, 1}}};
}

// @func 0x006634AC SplitFace
spatial::OwnedRecord* SplitFace(spatial::TrackingRecordList& mesh, HalfEdge* from, HalfEdge* to, HalfEdge** outA,
                                HalfEdge** outB) {
    spatial::OwnedRecord* oldFace = from->face_10;
    oldFace->owner_8 = from;  // the old face now starts at `from`
    InsertDiagonal(mesh, from, to, outA, outB);
    (*outA)->flags_48 |= 0x4000u;
    (*outB)->flags_48 |= 0x4000u;
    (*outA)->face_10 = oldFace;
    // NOTE: the same mesh object also holds the face list.
    spatial::OwnedRecord* face = reinterpret_cast<spatial::OwnedRecordList&>(mesh).Add(*outB);
    face->vector_10 = oldFace->vector_10;
    face->field_20 = oldFace->field_20;
    face->field_C = oldFace->field_C;
    HalfEdge* e = *outB;
    do {
        e->face_10 = face;
        e = e->prev_14;
    } while (e != *outB);
    return face;
}

// @func 0x0067A920 ContextFrame
small3::Mat44 ContextFrame(const Vec3& offset) {
    small3::Mat44 m = AxisFrame(small2::GetCurrentContextWord());
    m.m[3][0] += offset.x;
    m.m[3][1] += offset.y;
    m.m[3][2] += offset.z;
    return m;
}

// @func 0x0066B5EC AxisContextOwner::SetContext
void AxisContextOwner::SetContext(const AxisContext& context) {
    *context_4 = context;
    vectors_28->up_0 = r13::AxisDirection(context.axisIndex_4);
    if (context.axisIndex_4 != 2) {
        const small3::Mat44 frame = AxisFrame(small2::GetCurrentContextWord());
        vectors_28->forward_C = {frame.m[0][0], frame.m[0][1], frame.m[0][2]};
    }
    components_8->Update();
}

// @func 0x00647868 TargetPair::ResolveFirst
bool TargetPair::ResolveFirst() {
    if (first_40.stamp_10 == g_staleTargetStamp) return false;
    auto areaOf = [](const WeakProxy* p) { return p ? reinterpret_cast<const area::Area*>(p->target_0) : nullptr; };
    const area::Area* area = nullptr;
    const bool upToDate = graphStamp_10 <= resolvedStamp_78 && filterStamp_34 <= resolvedStamp_78 &&
                          first_40.stamp_10 <= resolvedStamp_78;
    if (upToDate) {
        if (areaOf(resolvedArea_74)) return true;
        area = spatial::FindClosestAreaInLayer(*graphs_8, first_40.point_0, layer_C, &filter_14);
    } else {
        // NOTE: the target object, when it is an area, is used directly if it is on our layer.
        area = areaOf(first_40.object_C);
        if (!area || area->PlanLayer() != layer_C)
            area = spatial::FindClosestAreaInLayer(*graphs_8, first_40.point_0, layer_C, &filter_14);
    }
    if (!area) return false;
    const Vec3 p = spatial::ClosestPointOnArea(*area, first_40.point_0, nullptr);
    const uint32_t v = ++version_0;
    resolvedStamp_78 = v;
    const Vec3 d = {resolvedPoint_68.x - p.x, resolvedPoint_68.y - p.y, resolvedPoint_68.z - p.z};
    if (pointStamp_7C == g_staleTargetStamp || Dot(d, d) > 1.0842022e-19f) {
        resolvedPoint_68 = p;
        pointStamp_7C = v;
    }
    if (areaStamp_80 == g_staleTargetStamp || areaOf(resolvedArea_74) != area) {
        if (!resolvedArea_74 || areaOf(resolvedArea_74) != area) {
            if (resolvedArea_74) ReleaseWeakProxy(resolvedArea_74);
            // NOTE: an area record's first word is its weak proxy slot.
            resolvedArea_74 = AcquireWeakProxy(reinterpret_cast<WeakTarget*>(const_cast<area::Area*>(area)));
        }
        areaStamp_80 = v;
    }
    return true;
}

// @func 0x00647C38 TargetPair::ResolvedFirstPoint
const Vec3* TargetPair::ResolvedFirstPoint() {
    return ResolveFirst() ? &resolvedPoint_68 : &small::g_defaultVector;
}

// @func 0x00647BE0 TargetPair::ResolvedFirstArea
const void* TargetPair::ResolvedFirstArea() {
    if (!ResolveFirst()) return nullptr;
    return resolvedArea_74 ? resolvedArea_74->target_0 : nullptr;
}

// @func 0x006C296C NavigatorGoal::GoalArea
const void* NavigatorGoal::GoalArea() { return targets_B0.ResolvedFirstArea(); }

// @func 0x006C299C NavigatorGoal::GoalPoint
Vec3 NavigatorGoal::GoalPoint() { return *targets_B0.ResolvedFirstPoint(); }

// @func 0x006C349C NavigatorGoal::GoalAreaNormal
bool NavigatorGoal::GoalAreaNormal(Vec3* out) {
    const auto* area = static_cast<const area::Area*>(GoalArea());
    if (!area) return false;
    *out = AreaNormal(*area);
    return true;
}

// @func 0x006C1CC0 NavigatorGetPos
Vec3 NavigatorGetPos(NavigatorGoal* navigator) {
    api::NavLock lock;
    replay::LogNavigatorGetPos(navigator->replayId_C);
    return small3::TransformPoint(navigator->space_8->toWorld_3C, navigator->GoalPoint());
}

// @func 0x006C1E14 NavigatorGetArea
spaces::AreaRef* NavigatorGetArea(spaces::AreaRef* out, NavigatorGoal* navigator) {
    api::NavLock lock;
    replay::LogNavigatorGetArea(navigator->replayId_C);
    const area::Space* space = navigator->space_8;
    auto* area = const_cast<void*>(navigator->GoalArea());
    spaces::AreaRef ref;
    ref.Set(space, static_cast<spaces::Trackable*>(area));
    ref.space = space;
    out->Assign(ref);
    ref.Release();
    return out;
}

ShutdownCallbacks* g_shutdownCallbacks = nullptr;

// NOTE: the recorded range of 0x00674978 begins with a four-instruction static-destructor
// thunk of the replay TU (it branches to that TU's initialiser body at 0x00674834); the
// routine proper starts at 0x00674988.
// @func 0x00674978 ShutdownCallbacks::Run
void ShutdownCallbacks::Run() {
    if (owner_10) {
        if (owner_10->object) owner_10->object->Destroy();
        r8::Memory().Free(owner_10);
    }
    owner_10 = nullptr;
    if (count_4 > 1)
        std::sort(entries_0, entries_0 + count_4,
                  [](const Entry& a, const Entry& b) { return a.priority_10 < b.priority_10; });
    for (int32_t i = 0; i < count_4; ++i) entries_0[i].callback_8();
}

// @func 0x00674AB8 RunShutdownCallbacks
void RunShutdownCallbacks() {
    if (g_shutdownCallbacks) g_shutdownCallbacks->Run();
}

ComponentSet* g_systemComponents = nullptr;
r22::OwnedObjectList* g_systemObjects = nullptr;
refs::RefPtr* g_defaultSpaceHandle = nullptr;

// @func 0x0067BE20 SystemStop
void SystemStop() {
    api::NavLock lock;
    if (g_systemComponents->state_20 != 1) {
        async::ReportError("SystemStop() called without the system running. Ignoring.\n");
        return;
    }
    g_simScheduler->AfterSubmit();
    if (g_systemObjects && reinterpret_cast<const small3::PendingList*>(g_systemObjects)->AnyPending())
        g_systemObjects->RemoveFirstUnkept();  // NOTE: same list viewed as PendingList
    RunShutdownCallbacks();
    g_systemComponents->Stop();
    api::ReleaseHandle(g_defaultSpaceHandle);
}

// @func 0x00674AD8 ShutdownCallbacks::Release
void ShutdownCallbacks::Release() {
    if (buffer_18) {
        buffer_18->count_4 = 0;
        if (buffer_18->data_0) r8::Memory().Free(buffer_18->data_0);
        buffer_18->data_0 = nullptr;
        buffer_18->capacity_8 = 0;
        r8::Memory().Free(buffer_18);
    }
    buffer_18 = nullptr;
    if (owner_10) {
        if (owner_10->object) owner_10->object->Destroy();
        r8::Memory().Free(owner_10);
    }
    owner_10 = nullptr;
    count_4 = 0;
    if (entries_0) r8::Memory().Free(entries_0);
    entries_0 = nullptr;
    capacity_8 = 0;
}

// @func 0x00674C20 DestroyShutdownCallbacks
void DestroyShutdownCallbacks(ShutdownCallbacks* callbacks) {
    if (!callbacks) return;
    callbacks->Release();
    r8::Memory().Free(callbacks);
}

// @func 0x006844BC MoverRegistry::MeasureDeviation
void MoverRegistry::MeasureDeviation(const MoverPositionList& records) {
    float maxDistance = 0.0f;
    for (int32_t i = 0; i < records.count_4; ++i) {
        const MoverPositionRecord& rec = records.records_0[i];
        for (int32_t m = 0; m < moverCount_C; ++m) {
            Mover* mover = movers_8[m];
            if (mover->replayId_140 != rec.replayId_0) continue;
            if (!mover) break;
            const Vec3 p = mover->behaviour_30C->Position();
            const Vec3 d = {p.x - rec.position_4.x, p.y - rec.position_4.y, p.z - rec.position_4.z};
            maxDistance = std::fmax(maxDistance, std::sqrt(Dot(d, d)));
            break;
        }
    }
    maxDeviation_34 = maxDistance;
}

// @func 0x0065F8CC CollectConnected
void CollectConnected(LinkedNode* start, uint32_t stamp, HeapArray<LinkedNode*>& out) {
    HeapArray<LinkedNode*> stack;
    stack.category = 2;  // NOTE: allocation category 2, as in the original
    stack.PushBack(start);
    while (stack.count != 0) {
        LinkedNode* node = stack.data[--stack.count];
        node->visitStamp_4 = stamp;
        out.PushBack(node);
        for (int32_t i = 0; i < node->linkCount_1C; ++i) {
            LinkedNode* next = node->links_18[i].node;
            if (next->visitStamp_4 != stamp) stack.PushBack(next);
        }
    }
    if (stack.data) r8::Memory().Free(stack.data);
}

}  // namespace navpower::r23

namespace navpower::refs {
// @func 0x00A77378 TrackedHandleF2C458::Simulate
void TrackedHandleF2C458::Simulate() { r23::CoreSystemSimulate(value_8); }
}  // namespace navpower::refs

namespace navpower {
// @func 0x0069E23C Mover::IsNearStartInModeOne
bool Mover::IsNearStartInModeOne() {
    if (mode_2F4 != 1) return false;
    const float radius = activeTune_2F0->radius_8.radius;
    // NOTE: in mode 1 the +0x2F8 object is a behaviour; slot 29 is called on it.
    if (!reinterpret_cast<MoverBehaviour*>(listener_2F8)->IsInCustomLink()) return false;
    const small::Vec3 p = behaviour_30C->Position();
    const float dx = startPos_320.x - p.x, dy = startPos_320.y - p.y, dz = startPos_320.z - p.z;
    const float limit = radius * 15.0f;
    return dx * dx + dy * dy + dz * dz <= limit * limit;
}
}  // namespace navpower

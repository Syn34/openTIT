#include "middleware/navpower/NavRound23.h"

#include <cmath>
#include <cstring>
#include <new>
#include <utility>

#include "middleware/navpower/NavRound22.h"
#include "middleware/navpower/NavSmall2.h"
#include "middleware/navpower/NavRound8.h"
#include "middleware/navpower/NavRound13.h"
#include "middleware/navpower/NavArea.h"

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

// @func 0x0068AA1C PlanarArc::DirectionAtAngle
Vec3 PlanarArc::DirectionAtAngle() const {
    const float c = std::cos(angle_C), s = std::sin(angle_C);
    return {axisA_1C.x * c + axisB_2C.x * s, axisA_1C.y * c + axisB_2C.y * s,
            axisA_1C.z * c + axisB_2C.z * s};
}

// @func 0x0068ABD8 SurfaceContact::EffectiveUp
Vec3 SurfaceContact::EffectiveUp() const {
    Vec3 up;
    r22::GetSystemReferenceVector(&up);
    if (settings_4->alwaysUseUp_EC && !ignoreSlopeOverride_8D) return up;
    if (Dot(normal_3C, up) > std::cos(settings_4->maxSlopeDegrees_E8 * kDegToRad)) return up;
    return normal_3C;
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

}  // namespace navpower::r23

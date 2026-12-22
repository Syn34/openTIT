#include "middleware/navpower/NavSweepPrune.h"
#include "middleware/navpower/NavRound22.h"
#include "middleware/navpower/NavRound23.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <new>
#include <utility>
#include <vector>

#include "middleware/navpower/NavRound22.h"
#include "middleware/navpower/NavMover.h"
#include "middleware/navpower/NavUtil.h"
#include "middleware/navpower/NavAsync.h"
#include "middleware/navpower/NavSmall2.h"
#include "middleware/navpower/NavRound8.h"
#include "middleware/navpower/NavRound26.h"
#include "middleware/navpower/NavRound13.h"
#include "middleware/navpower/NavArea.h"
#include "middleware/navpower/NavLocked.h"
#include "middleware/navpower/NavReplay.h"
#include "middleware/navpower/NavAreaReplay.h"
#include "middleware/navpower/NavTune.h"
#include "middleware/navpower/NavEdgeWalk.h"

namespace navpower::r23 {

namespace {
constexpr float kDegToRad = 3.14159265f / 180.0f;
float Dot(const Vec3& a, const Vec3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
Vec3 NormalizedOrZero(const Vec3& v);
Vec3 Cross(const Vec3& a, const Vec3& b);
}  // namespace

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
    blocks_10 = {};
    blocks_10.category = small2::g_defaultTag;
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

// @func 0x00683DE0 BlockReader::PushBlock
BlockReader::BlockHeader* BlockReader::PushBlock() {
    auto* header = reinterpret_cast<BlockHeader*>(cursor_C);
    for (uint32_t* word : {&header->type_0, &header->size_4, &header->pointers64_8}) {
        if (nativeOrder_8 != 1) small2::ByteSwapWordInPlace(word);
        cursor_C += 4;
    }
    if (blocks_10.count == blocks_10.capacity) {
        const int32_t capacity = blocks_10.capacity ? blocks_10.capacity * 2 : 1;
        auto* grown = static_cast<BlockHeader**>(
            r8::Memory().Allocate(sizeof(BlockHeader*) * uint32_t(capacity), blocks_10.category));
        for (int32_t i = 0; i < blocks_10.count; ++i) grown[i] = blocks_10.data[i];
        if (blocks_10.data) r8::Memory().Free(blocks_10.data);
        blocks_10.data = grown;
        blocks_10.capacity = capacity;
    }
    blocks_10.data[blocks_10.count++] = header;
    return header;
}

// @func 0x00683AC8 BlockReader::Pop
void BlockReader::Pop() {
    if (blocks_10.count == 0) return;
    const BlockHeader* top = blocks_10.data[--blocks_10.count];
    cursor_C = reinterpret_cast<uint8_t*>(const_cast<BlockHeader*>(top)) + sizeof(BlockHeader) + top->size_4;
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
void InsertDiagonal(spatial::HalfEdgeMesh& list, HalfEdge* from, HalfEdge* to, HalfEdge** outA,
                    HalfEdge** outB) {
    HalfEdge* a = list.AddEdge();
    *outA = a;
    HalfEdge* b = list.AddEdge();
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

// @func 0x006576C0 UnchainLinkHalf
void UnchainLinkHalf(area::Area& area, LinkHalf* half) {
    if (!area.links_8 || !half) return;
    if (area.links_8 == half) {
        area.links_8 = half->next_28;
        return;
    }
    for (LinkHalf* it = area.links_8; it->next_28; it = it->next_28) {
        if (it->next_28 == half) {
            it->next_28 = half->next_28;
            return;
        }
    }
}

// @func 0x0060E684 DestroyLink
void DestroyLink(spatial::SpaceGraphs& layer, LinkHalf* half) {
    r23::LinkListener* listener = layer.searchWorkspace_4020;
    LinkHalf* partner = half->partner_24;
    if (half->registered_38) listener->OnLinkHalfRemoved(half);
    if (partner->registered_38) listener->OnLinkHalfRemoved(partner);
    UnchainLinkHalf(*half->owner_20, half);
    UnchainLinkHalf(*partner->owner_20, partner);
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
void KeyedMinHeap::Push(const area::Area* area, uint32_t key) {
    slots.PushBack({area, key});
    for (int32_t i = slots.count - 1, parent = i / 2; parent != 0; i = parent, parent = i / 2) {
        if (!(slots.data[parent].key > slots.data[i].key)) break;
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

// @func 0x00A74E48 PushWeakProxy
void PushWeakProxy(spatial::PodArray<WeakProxy*>& list, WeakProxy* const& proxy) {
    WeakProxy* held = proxy;  // taken before the storage can move
    if (held) ++held->holders_4;
    list.PushBack(held);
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
float g_targetPairDefault = 0.0f;
const uint8_t g_defaultTargetFlags[3] = {0, 0, 0};

// @func 0x00644878 TargetPair::TargetPair
TargetPair::TargetPair(navpower::Space* space, uint32_t layer, const replay::PathSpec& spec, const uint8_t flags[3])
    : version_0(g_staleTargetStamp),
      space_4(space),
      graphs_8(space->PlanLayers()),
      layer_C(layer),
      graphStamp_10(g_staleTargetStamp),
      pathSpec_14(spec),
      filterStamp_34(g_staleTargetStamp),
      flags_38{flags[0], flags[1], flags[2]},
      stamp_3C(g_staleTargetStamp),
      first_40{small::g_defaultVector, nullptr, g_staleTargetStamp},
      second_54{small::g_defaultVector, nullptr, g_staleTargetStamp},
      resolvedPoint_68(small::g_defaultVector),
      resolvedArea_74(nullptr),
      resolvedStamp_78(g_staleTargetStamp),
      pointStamp_7C(g_staleTargetStamp),
      areaStamp_80(g_staleTargetStamp),
      resolvedSecondPoint_84(small::g_defaultVector),
      resolvedSecondArea_90(nullptr),
      secondStamp_94(g_staleTargetStamp),
      pathStamp_D8(g_staleTargetStamp),
      markersStamp_EC(0),
      cornersStamp_100(0),
      cornerMax_104(2),
      cornerDistance_108(g_targetPairDefault),
      cornerEveryBoundary_10C(0),
      cornerIncludeStart_10D(0),
      pathGraphVersion_110(0) {
    list_98.category = pathAreas_A8.category = pathSteps_B8.category = r13::g_wordArrayCategory;
    pathLinks_C8.category = markers_DC.category = corners_F0.category = r13::g_wordArrayCategory;
}

// @func 0x00649004 TargetPair::~TargetPair
TargetPair::~TargetPair() {
    corners_F0.Release();
    markers_DC.Release();
    // Path links and steps hold counted link references (dropped last entry first).
    for (int32_t i = pathLinks_C8.count - 1; i >= 0; --i) {
        if (refs::RefBlock* block = pathLinks_C8.data[i].link_0) refs::DropReference(block);
        pathLinks_C8.data[i].link_0 = nullptr;
    }
    pathLinks_C8.Release();
    for (int32_t i = pathSteps_B8.count - 1; i >= 0; --i) {
        if (refs::RefBlock* block = pathSteps_B8.data[i].link_28) refs::DropReference(block);
        pathSteps_B8.data[i].link_28 = nullptr;
    }
    pathSteps_B8.Release();
    // Each path area also counts a user in a sequence word.
    // NOTE: view of the path area record: the counter word sits at +0x28.
    struct PathAreaRecord {
        uint8_t pad_0[0x28];
        util::SequenceWord users_28;
    };
    for (int32_t i = pathAreas_A8.count - 1; i >= 0; --i) {
        WeakProxy* proxy = pathAreas_A8.data[i];
        if (!proxy) continue;
        if (proxy->target_0) reinterpret_cast<PathAreaRecord*>(proxy->target_0)->users_28.Decrement();
        ReleaseWeakProxy(proxy);
        pathAreas_A8.data[i] = nullptr;
    }
    pathAreas_A8.Release();
    list_98.Release();
    for (WeakProxy** proxy : {&resolvedSecondArea_90, &resolvedArea_74, &second_54.object_C, &first_40.object_C}) {
        if (*proxy) ReleaseWeakProxy(*proxy);
        *proxy = nullptr;
    }
}

// @func 0x00644B3C TargetPair::SetFlags
void TargetPair::SetFlags(const uint8_t flags[3]) {
    if (std::memcmp(flags, flags_38, 3) == 0) return;
    std::memcpy(flags_38, flags, 3);
    stamp_3C = ++version_0;
}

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
WalkerBehavior::WalkerBehavior(const uint8_t* start, BehaviourAgent* agent) : agent_4(agent) {
    Vec3 startPos;
    std::memcpy(&startPos, start + 0x30, sizeof(startPos));
    startPos_8 = startPos;
    const Vec3 def = small::g_defaultVector;
    field_20 = field_30 = field_3C = field_4C = def;
    field_158 = field_170 = field_17C = field_188 = def;
    list_5C.category = blockedHeadings_244.category = headingSamples_254.category = g_behaviourCategory;
    coneRecords_2B4.category = probeRecords_2C4.category = g_behaviourCategory;
    range_9C.Init();
    if (agent_4->repulsor_60) agent_4->repulsor_60->field_70 = 0;
}

// @func 0x00690A80 WalkerBehavior::~WalkerBehavior
// @func 0x00690F34 WalkerBehavior::~WalkerBehavior (deleting destructor)
WalkerBehavior::~WalkerBehavior() {
    BehaviourAgent& agent = *agent_4;
    if (agent.repulsor_60) agent.repulsor_60->field_70 = 0;
    SurfaceContact& contact = agent.contact_7C;
    switch (agent.facing_6C) {
        case kFaceDirectionOfTravel: contact.FaceDirectionOfTravel(); break;
        case kFaceStrictlyDirectionOfTravel: contact.FaceStrictlyDirectionOfTravel(); break;
        case kFaceTargetPos: contact.FacePoint(agent.facingPoint_70); break;
        case kFaceDirection: contact.FaceFixedDirection(agent.facingPoint_70); break;
        default: break;
    }
    delete frames_58;
    frames_58 = nullptr;
    list_5C.Release();
    if (buffer_264) r8::Memory().Free(buffer_264);
    buffer_264 = nullptr;
    probeRecords_2C4.Release();
    coneRecords_2B4.Release();
    headingSamples_254.Release();
    blockedHeadings_244.Release();
    obstacles_110.Release();
    for (WalkerSlot* slot : {&slotB_E0, &slotA_B8}) {
        if (slot->proxy_20) ReleaseWeakProxy(slot->proxy_20);
        slot->proxy_20 = nullptr;
        if (slot->ref_1C.block) slot->ref_1C.Release();
    }
}
void WalkerBehavior::operator delete(void* p) { r8::Memory().Free(p); }

// @func 0x0068DDCC WalkerBehavior::SetState
void WalkerBehavior::SetState(int32_t state) {
    BehaviourAgent& agent = *agent_4;
    SurfaceContact& contact = agent.contact_7C;
    if (agent.facing_6C == kFaceDirectionOfTravel || agent.facing_6C == kFaceStrictlyDirectionOfTravel) {
        switch (state) {
            case 1: {
                static const small3::Mat44 kIdentity{{{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}, {0, 0, 0, 1}}};
                const small3::Mat44& frame = frames_58 ? frames_58->frames_BE8[frames_58->current_1368] : kIdentity;
                contact.FacePoint(small3::TransformPoint(frame, field_30));
                velocity_14 = {0, 0, 0};
                break;
            }
            case 2:
                if (agent.facing_6C == kFaceDirectionOfTravel)
                    contact.FaceDirectionOfTravel();
                else
                    contact.FaceStrictlyDirectionOfTravel();
                break;
            case 3: {
                Vec3 dir;
                const bool circular = agent.tune_4->useCircularApproach_B4 && !range_9C.enabled_8 &&
                                      range_9C.checkFacing_A && !flag_240;
                if (circular) {
                    dir = field_88;
                } else {
                    small3::Mat44 m;
                    contact.TransformAt(Position(), m);
                    dir = {m.m[0][0], m.m[0][1], m.m[0][2]};
                }
                contact.FaceFixedDirection(dir);
                break;
            }
            default: break;
        }
    }

    if (state_120 == 4) flags_13C[0] = flags_13C[1] = 0;
    if (state == 4) {
        contact.FaceFixedDirection(field_88);
    } else if (state == 2) {
        flag_151 = 1;
        flag_164 = 0;
        field_154 = 0.0f;
        if (state_120 != 2 && state_120 != 3) {
            flag_150 = 1;
            travelled_214 = 0.0f;
        }
    }
    field_21C = 0.0f;
    flag_240 = 0;
    field_220 = 0.0f;
    field_224 = -1.0f;
    field_228 = {0, 0, 0};
    state_120 = state;
    field_234 = 0.0f;
    field_238 = 0.0f;
    field_23C = -1.0f;
}

// @func 0x0068E080 WalkerBehavior::BeginArrival
void WalkerBehavior::BeginArrival() {
    flags_128[0] = 1;
    flags_128[1] = 0;
    flag_164 = 1;
    SetState(3);
}

bool WalkerBehavior::FacingNeedsArrival(const Vec3& heading) const {
    const BehaviourAgent& agent = *agent_4;
    const float speed = std::sqrt(Dot(velocity_14, velocity_14));
    const float slow = agent.tune_4->speed_0 * agent.SpeedScale() * agent.FollowSpeedScale() * 0.1f;
    if (slow >= speed) return false;
    const Vec3 forward = agent.contact_7C.DirectionAtAngle();
    const float cosine = std::clamp(Dot(heading, forward), -1.0f, 1.0f);
    return std::acos(cosine) > agent.tune_4->whenMovingAngle_C4 * kDegToRad;
}
void WalkerBehavior::QueueFacingAfterTurn(int32_t kind, const Vec3& value) {
    flags_13C[0] = 0;
    flags_13C[1] = 1;
    facingAfterTurn_140 = kind;
    facingAfterTurnValue_144 = value;
}
void WalkerBehavior::DeferFacingUntilArrived(int32_t kind, const Vec3& value) {
    flags_128[0] = flags_128[1] = 1;
    facingAfterArrival_12C = kind;
    facingAfterArrivalValue_130 = value;
    if (state_120 != 3) SetState(3);
}

void WalkerBehavior::OrientAlongTravel(bool strict) {
    const int32_t kind = strict ? kFaceStrictlyDirectionOfTravel : kFaceDirectionOfTravel;
    if (state_120 == 4) {
        flags_13C[0] = 0;
        flags_13C[1] = 1;
        facingAfterTurn_140 = kind;
        return;
    }
    // Heading towards the walker's local target (field_30, placed through its frame).
    static const small3::Mat44 kIdentity{{{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}, {0, 0, 0, 1}}};
    const small3::Mat44& frame = frames_58 ? frames_58->frames_BE8[frames_58->current_1368] : kIdentity;
    const Vec3 target = small3::TransformPoint(frame, field_30);
    const Vec3 pos = Position();
    Vec3 d{target.x - pos.x, target.y - pos.y, target.z - pos.z};
    const float len = std::sqrt(Dot(d, d));
    const float inv = len >= 1.0842022e-19f ? 1.0f / len : 0.0f;
    d = {d.x * inv, d.y * inv, d.z * inv};
    if (state_120 == 2 && FacingNeedsArrival(d)) {
        flags_128[0] = flags_128[1] = 1;
        facingAfterArrival_12C = kind;
        SetState(3);
        return;
    }
    SurfaceContact& contact = agent_4->contact_7C;
    if (strict)
        contact.FaceStrictlyDirectionOfTravel();
    else
        contact.FaceDirectionOfTravel();
}

// @func 0x00698F58 WalkerBehavior::OrientInDirectionOfTravel
void WalkerBehavior::OrientInDirectionOfTravel() { OrientAlongTravel(false); }

// @func 0x00699A34 WalkerBehavior::OrientStrictlyInDirectionOfTravel
void WalkerBehavior::OrientStrictlyInDirectionOfTravel() { OrientAlongTravel(true); }

// @func 0x00699718 WalkerBehavior::OrientTowardsTargetPos
void WalkerBehavior::OrientTowardsTargetPos(const Vec3& point) {
    if (state_120 == 4) return QueueFacingAfterTurn(kFaceTargetPos, point);
    const Vec3 pos = Position();
    Vec3 d{point.x - pos.x, point.y - pos.y, point.z - pos.z};
    const float len = std::sqrt(Dot(d, d));
    const float inv = len >= 1.0842022e-19f ? 1.0f / len : 0.0f;
    d = {d.x * inv, d.y * inv, d.z * inv};
    if (state_120 == 2 && FacingNeedsArrival(d)) return DeferFacingUntilArrived(kFaceTargetPos, point);
    agent_4->contact_7C.FacePoint(point);
}

// @func 0x006913F8 WalkerBehavior::OrientInDirection
void WalkerBehavior::OrientInDirection(const Vec3& dir) {
    if (state_120 == 4) return QueueFacingAfterTurn(kFaceDirection, dir);
    if (state_120 == 2 && FacingNeedsArrival(dir)) return DeferFacingUntilArrived(kFaceDirection, dir);
    agent_4->contact_7C.FaceFixedDirection(dir);
}

// @func 0x006906F4 WalkerBehavior::TakeClientMotion
void WalkerBehavior::TakeClientMotion(const Vec3& velocity, const Vec3& heading) {
    BehaviourAgent& agent = *agent_4;
    velocity_14 = velocity;
    agent.contact_7C.FaceDirectionCopy(heading);
    startPos_8 = agent.point_10.position_4;
    if (agent.tune_4->startStopAcc_1C * (1.0f / 30.0f) >= std::sqrt(Dot(velocity_14, velocity_14)))
        velocity_14 = {0, 0, 0};
    Vec3 offset = small::g_defaultVector;
    if (GroundProbe* probe = agent.probe_14C) {
        const WeakProxy* area = agent.point_10.area_10;
        probe->Probe(agent.PlanLayer(), area ? reinterpret_cast<const area::Area*>(area->target_0) : nullptr,
                     agent.point_10.position_4, agent.contact_7C.EffectiveUp());
        if (agent_4->probe_14C) offset = agent_4->probe_14C->offset_10;
    }
    const Vec3& pos = agent_4->point_10.position_4;
    startPos_8 = {pos.x + offset.x, pos.y + offset.y, pos.z + offset.z};

    delete frames_58;
    frames_58 = nullptr;
    list_5C.Release();
    field_6C = field_78 = pos;
    // NOTE: the original stores uninitialised values as the pending facings here.
    flags_128[0] = flags_128[1] = 0;
    facingAfterArrival_12C = facingAfterTurn_140 = 0;
    facingAfterArrivalValue_130 = facingAfterTurnValue_144 = {0, 0, 0};
    flags_13C[0] = flags_13C[1] = 0;
    SetState(std::sqrt(Dot(velocity_14, velocity_14)) == 0.0f ? 0 : 3);
}

// @func 0x00696724 WalkerBehavior::TargetFrame
// NOTE: the original also evaluates the contact transform first and discards it.
void WalkerBehavior::TargetFrame(small3::Mat44& out) const {
    const FrameHistory& window = *frames_58;
    const int32_t last = static_cast<int32_t>(window.records_BB8.buffer_4.count) - 1;
    const auto* area = static_cast<const area::Area* const*>(window.records_BB8.buffer_4.data)[last];
    const Vec3& v0 = area->Corner(0);
    const Vec3& v1 = area->Corner(1);
    const Vec3& vk = area->Corner(area->NormalVertex());
    const Vec3 normal = NormalizedOrZero(Cross({v1.x - v0.x, v1.y - v0.y, v1.z - v0.z},
                                               {vk.x - v0.x, vk.y - v0.y, vk.z - v0.z}));
    // Arrival direction in the window's unfolded space of that area, flattened.
    const small3::Mat44& toLocal = window.frames_FA8[last];
    small3::Mat34 rows;
    for (int r = 0; r < 3; ++r)
        for (int c = 0; c < 4; ++c) rows.m[r][c] = toLocal.m[r][c];
    Vec3 forward = small3::TransformByRows(rows, NormalizedOrZero(field_88));
    const float along = Dot(forward, normal);
    forward = NormalizedOrZero({forward.x - normal.x * along, forward.y - normal.y * along,
                                forward.z - normal.z * along});
    const Vec3 side = NormalizedOrZero(Cross(normal, forward));
    small3::BuildAffine(out, forward, side, normal, field_30);
}

// @func 0x00694764 FirstObstacleAlongRay
// NOTE: the "no hit" distance is a NavPower runtime global (0x011AE4F0 + 4); the port uses
// the same value as RayCircleEntry's miss distance.
float FirstObstacleAlongRay(const Vec3& origin, const Vec3& dir, float radius, const SteeringObstacleList& list) {
    const float length = std::sqrt(Dot(dir, dir));
    const Vec3 d = NormalizedOrZero(dir);
    const float start = Dot(d, origin);
    float best = r18::g_rayMissDistance;
    for (int32_t i = 0; i < list.count_4; ++i) {
        const SteeringObstacle& o = list.data_0[i];
        if (!(Dot(d, o.position_0) > start)) continue;  // behind
        const float reach = o.radii_18[0] + o.radii_18[1] + o.radii_18[2] + radius;
        const float t = r18::RayCircleEntry(origin, d, o.position_0, reach);
        if (!(t < best)) continue;
        if (length * 0.25f > std::sqrt(Dot(o.velocity_C, o.velocity_C))) {
            best = t;
            continue;
        }
        const Vec3 hit{origin.x + d.x * t, origin.y + d.y * t, origin.z + d.z * t};
        const Vec3 toCentre = NormalizedOrZero({o.position_0.x - hit.x, o.position_0.y - hit.y, o.position_0.z - hit.z});
        if (Dot(d, toCentre) > 0.7f) best = t;
    }
    return best;
}

// @func 0x0068E220 WalkerBehavior::CanEnterArea
bool WalkerBehavior::CanEnterArea(const area::Area* area) {
    int32_t count = 0;
    const spatial::PodArray<const area::Area*>* path = agent_4->targets_64->UpdatedAreaPath(&count);
    if (!path) return false;
    if (count > 1 && path->data[1] == area) {
        if (!frames_58) return true;
        return frames_58->cursorIndex_1370 + 1 < static_cast<int32_t>(frames_58->cursorList_136C->buffer_4.count);
    }
    const replay::MoverTune& tune = *agent_4->tune_4;
    if (!tune.allowDetour_B0) return false;
    if (!small3::AgentAccepts(*reinterpret_cast<const small3::Filterable*>(area),
                              *reinterpret_cast<const small3::QueryAgent*>(&tune)))
        return false;
    const spatial::RegionFilter filter{tune.obstacleMode_48, tune.obstacleBlockageFlags_4C, tune.areaUsageFlags_F8, 0};
    const area::Area* goal = path->data[count - 1];
    return spatial::IsAreaReachableFromArea(*agent_4->space_0->PlanLayers(), area, goal, &filter);
}

// @func 0x00690414 WalkerBehavior::OnEdgeBlocked
void WalkerBehavior::OnEdgeBlocked(const Vec3& outward) {
    const float into = Dot(outward, velocity_14);
    if (!(into > 0.0f)) return;
    velocity_14 = {velocity_14.x - outward.x * into, velocity_14.y - outward.y * into,
                   velocity_14.z - outward.z * into};
    if (!agent_4->tune_4->enableUTurn_D8) return;
    const float speed = std::sqrt(Dot(velocity_14, velocity_14));
    if (small2::GetCurrentContextValue() * 0.001f > speed && state_120 == 2) {
        RefreshFrames(false);
        BeginArrival();
    }
}

// @func 0x0068E3BC WalkerBehavior::RefreshFrames
void WalkerBehavior::RefreshFrames(bool force) {
    TargetPair* route = agent_4->targets_64;
    int32_t count = 0;
    const spatial::PodArray<const area::Area*>* path = route->UpdatedAreaPath(&count);
    const uint32_t pathStamp = route->pathStamp_D8;
    if (!path) {
        delete frames_58;
        frames_58 = nullptr;
        field_11C = 0;
        return;
    }
    if (!force && field_11C >= pathStamp) return;
    delete frames_58;
    frames_58 = new FrameHistory(*path, 0, count - 1);
    field_11C = pathStamp;
}

// @func 0x0068E53C WalkerBehavior::Stop
void WalkerBehavior::Stop(const replay::StopSpec& spec) {
    RefreshFrames(false);
    if (spec.stopImmediately) {
        velocity_14 = {0.0f, 0.0f, 0.0f};
        flag_124 = 1;
        const Vec3 here = Position();
        small3::Mat44 frame;
        agent_4->contact_7C.TransformAt(here, frame);
        agent_4->contact_7C.FaceFixedDirection({frame.m[0][0], frame.m[0][1], frame.m[0][2]});
        SetState(0);
        return;
    }
    if (state_120 == 1 || state_120 == 2) SetState(3);
    if (spec.stopRequested) {
        flag_84 = 0;
        flag_152 = 0;
        if (state_120 == 4) SetState(3);
    }
}

// @func 0x0068EA70 NewWalkerBehavior
WalkerBehavior* NewWalkerBehavior(const uint8_t* start, BehaviourAgent* agent) {
    void* mem = r8::Memory().Allocate(sizeof(WalkerBehavior), g_behaviourCategory);
    return new (mem) WalkerBehavior(start, agent);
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
    // The agent's own surface position (context + 0x10), not the second word's.
    const auto& linked = reinterpret_cast<const AgentBlock*>(context)->linked_10;
    b->linkedPos_28 = linked.TryGetPosition(&p) ? p : Vec3{0, 0, 0};
    return b;
}

// @func 0x006BE968 NewJumpingBehavior
JumpingBehavior* NewJumpingBehavior(const small3::Mat44& start, BehaviourContext* context) {
    auto* b = new (r8::Memory().Allocate(sizeof(JumpingBehavior), g_behaviourCategory)) JumpingBehavior();
    // NOTE: the context is the mover's agent block (BehaviourAgent); its second word is the
    // mover tune, whose JumperTune block sits at +0x88.
    b->agent_8 = reinterpret_cast<BehaviourAgent*>(context);
    b->jumperTune_4 = reinterpret_cast<const JumperTune*>(context->agent_4->state_88);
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

// @func 0x0068B5D0 SurfaceContact::HeadingAngleFrom
float SurfaceContact::HeadingAngleFrom(const Vec3& dir) const {
    const Vec3 up = EffectiveUp();
    const Vec3 side = NormalizedOrZero(Cross(up, dir));
    const Vec3 inPlane = NormalizedOrZero(Cross(side, Row(2)));
    const float dirAngle = std::atan2(Dot(inPlane, Row(1)), Dot(inPlane, Row(0)));
    constexpr float kTwoPi = 6.2831855f, kPi = 3.1415927f;
    float d = (angle_C - dirAngle) / kTwoPi;
    d = (d - std::floor(d)) * kTwoPi;
    return d <= kPi ? d : d - kTwoPi;
}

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

// @func 0x0068A7E0 SurfaceContact::FaceDirectionOfTravel
void SurfaceContact::FaceDirectionOfTravel() { facingMode_8 = kFaceDirectionOfTravel; }

// @func 0x0068A7EC SurfaceContact::FaceStrictlyDirectionOfTravel
void SurfaceContact::FaceStrictlyDirectionOfTravel() { facingMode_8 = kFaceStrictlyDirectionOfTravel; }

// @func 0x0068A7F8 SurfaceContact::FacePoint
void SurfaceContact::FacePoint(const Vec3& point) {
    settled_14 = 0;
    facingMode_8 = kFaceTargetPos;
    facingPoint_5C = point;
}

// @func 0x0068A9EC SurfaceContact::FaceFixedDirection
void SurfaceContact::FaceFixedDirection(const Vec3& dir) {
    settled_14 = 0;
    facingMode_8 = kFaceDirection;
    facingDir_68 = dir;
}

// @func 0x0068A828 SurfaceContact::TransformAt
void SurfaceContact::TransformAt(const Vec3& origin, small3::Mat44& out) const {
    out = orientation_90;
    out.m[3][0] = origin.x;
    out.m[3][1] = origin.y;
    out.m[3][2] = origin.z;
}

// @func 0x0068BF90 SurfaceContact::SetArea
void SurfaceContact::SetArea(const area::Area* area) {
    if (!area) return;
    const Vec3 world = small3::TransformPoint(frame_1C, {std::cos(angle_C), std::sin(angle_C), 0.0f});
    BuildAreaFrame(*area, frame_1C);
    ignoreSlopeOverride_8D = static_cast<uint8_t>(area->ids_30 >> 31);
    angle_C = std::atan2(Dot(world, Row(1)), Dot(world, Row(0)));
    UpdateOrientation();
}

// @func 0x0068C4B0 SurfaceContact::CrossOntoArea
void SurfaceContact::CrossOntoArea(const area::Area& from, const area::Area& to, const Vec3& hingeAxis) {
    small3::Mat44 oldFrame, newFrame;
    BuildAreaFrame(from, oldFrame);
    BuildAreaFrame(to, newFrame);
    ignoreSlopeOverride_8D = static_cast<uint8_t>(to.ids_30 >> 31);

    auto areaNormal = [](const area::Area& a) {
        const Vec3& c0 = a.Corner(0);
        const Vec3& c1 = a.Corner(1);
        const Vec3& cn = a.Corner(a.NormalVertex());
        return NormalizedOrZero(Cross({c1.x - c0.x, c1.y - c0.y, c1.z - c0.z},
                                      {cn.x - c0.x, cn.y - c0.y, cn.z - c0.z}));
    };

    // Rotate the world heading about the hinge from the old surface into the new one.
    const Vec3 world = small3::TransformPoint(oldFrame, {std::cos(angle_C), std::sin(angle_C), 0.0f});
    const Vec3 oldUp{oldFrame.m[2][0], oldFrame.m[2][1], oldFrame.m[2][2]};
    const Vec3 newNormal = areaNormal(to);
    const Vec3 heading = r13::ReframeAroundAxis(world, hingeAxis, oldUp, newNormal);
    angle_C = std::atan2(Dot(heading, Vec3{newFrame.m[1][0], newFrame.m[1][1], newFrame.m[1][2]}),
                         Dot(heading, Vec3{newFrame.m[0][0], newFrame.m[0][1], newFrame.m[0][2]}));
    frame_1C = newFrame;

    // Blend time proportional to the angle between the surface normals.
    const float cosAngle = std::fmin(std::fmax(Dot(areaNormal(from), newNormal), -1.0f), 1.0f);
    const float duration = settings_4->normalBlendSeconds_F0 * (std::acos(cosAngle) / 3.1415927f);
    const bool startBlend = blending_8C ? (blendDuration_88 - blendTime_84 < duration) : duration > 0.01f;
    if (startBlend) {
        blendDuration_88 = duration;
        previousRotation_74 = QuatFromMatrix(orientation_90);
        blending_8C = 1;
        blendTime_84 = 0.0f;
    }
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

// @func 0x00668FD4 TrackedItemRegistry::Init
void TrackedItemRegistry::Init() {
    collision_0 = nullptr;
    spaceCollision_4 = nullptr;
    flag_8 = 0;
    itemPool_C = nullptr;
    list_10 = nullptr;
    field_14 = 0;
    itemPool_C = static_cast<spatial::NodePool*>(r8::Memory().Allocate(sizeof(spatial::NodePool), r8::g_rangeCategory));
    // 0x48-byte items on the PS3.
    *itemPool_C = spatial::NodePool{sizeof(TrackedItem), 100, r8::g_rangeCategory, nullptr, nullptr, 0};
    auto* list = static_cast<r18::PooledList*>(r8::Memory().Allocate(sizeof(r18::PooledList), r8::g_rangeCategory));
    list->Init();
    list_10 = list;
}

// @func 0x00668C88 TrackedItem::Init
void TrackedItem::Init(refs::ObjectWithBlock* owner, const Vec3& from, const Vec3& to, const Vec3& anchor,
                       uint64_t userData) {
    ref_0.block = nullptr;
    ref_0.InitFromObject(owner);
    rayFrom_4 = from;
    rayTo_10 = to;
    anchor_1C = anchor;
    userData_28 = userData;
    done_30 = hit_31 = 0;
    hit_34 = to;
    id_40 = g_trackedItems.field_14++;
    // Link at the front of the registry list.
    r18::PooledList* list = g_trackedItems.list_10;
    auto* node = static_cast<r18::PooledList::Node*>(list->pool_0->Take());
    r18::PooledList::Node* sentinel = list->sentinel_8;
    node->prev_4 = sentinel;
    node->next_8 = sentinel->next_8;
    node->value_0 = reinterpret_cast<r18::PooledItem*>(this);
    sentinel->next_8->prev_4 = node;
    sentinel->next_8 = node;
    node_44 = node;
}

// @func 0x00668ED8 NewTrackedItem
TrackedItem* NewTrackedItem(refs::ObjectWithBlock* owner, const Vec3& from, const Vec3& to, const Vec3& anchor,
                            uint64_t userData) {
    auto* item = static_cast<TrackedItem*>(g_trackedItems.itemPool_C->Take());
    item->Init(owner, from, to, anchor, userData);
    return item;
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
    ReleaseIfHeld();
}

bool g_groundProbesEnabled = true;

// @func 0x00668ADC SpaceRaycast
bool SpaceRaycast(const navpower::Space& space, const ProbeClient* client, const Vec3& from, Vec3* to) {
    const Vec3 worldFrom = small3::TransformPoint(space.toWorld_3C, from);
    Vec3 worldTo = small3::TransformPoint(space.toWorld_3C, *to);
    bool hit = false;
    if (g_trackedItems.spaceCollision_4)
        hit = g_trackedItems.spaceCollision_4->Raycast(client, worldFrom, &worldTo, space.userData_38);
    else if (g_trackedItems.collision_0)
        hit = g_trackedItems.collision_0->Raycast(client, worldFrom, &worldTo);
    *to = small3::TransformPoint(space.transform_7C, worldTo);
    return hit;
}

// @func 0x0068C96C ProbeGroundHeight
bool ProbeGroundHeight(const area::PlanLayer* layer, const area::Area* area, const ProbeClient* client,
                       const Vec3& pos, const Vec3& up, float* height) {
    if (!g_groundProbesEnabled) return false;
    const float reach = layer ? layer->height_10 : small2::GetCurrentContextValue();
    float graphExtent = 0.0f;
    if (layer && area)
        if (const area::Graph* graph = layer->slots_20[area->GraphIndex()]) graphExtent = graph->header_10->height_14 * 4.0f;
    const navpower::Space& space = *layer->space_0;  // NOTE: the original also assumes a layer here

    auto along = [&](float d) { return Vec3{pos.x + up.x * d, pos.y + up.y * d, pos.z + up.z * d}; };
    auto heightOf = [&](const Vec3& p) {
        return (p.x - pos.x) * up.x + (p.y - pos.y) * up.y + (p.z - pos.z) * up.z;
    };

    // Straight down from a little above the agent's position.
    const Vec3 start = along(reach * 0.75f);
    Vec3 end = along(-(reach + graphExtent));
    if (SpaceRaycast(space, client, start, &end)) {
        *height = heightOf(end);
        return true;
    }
    // Retry from higher up: cast up to find the ceiling, then down from there.
    Vec3 top = along(reach * 4.0f);
    SpaceRaycast(space, client, pos, &top);
    Vec3 bottom = along(-reach * 4.0f);
    if (!SpaceRaycast(space, client, top, &bottom)) return false;
    *height = heightOf(bottom);
    return true;
}

// @func 0x0068D394 GroundProbe::Probe
void GroundProbe::Probe(const area::PlanLayer* layer, const area::Area* area, const Vec3& pos, const Vec3& up) {
    if (!layer) return;
    float height = 0.0f;
    if (MeasureHeight(layer, area, pos, up, &height)) offset_10 = {up.x * height, up.y * height, up.z * height};
    ReleaseIfHeld();
}

// @func 0x0068D510 GroundProbe::Update
void GroundProbe::Update(float dt, const area::PlanLayer* layer, const area::Area* area, const Vec3& pos,
                         const Vec3& up) {
    timer_8 -= dt;
    if (timer_8 > 0.0f) return;
    // Spread the probes of different movers over time.
    timer_8 = interval_4 + interval_4 * 0.2f * (static_cast<float>(replayId_20 % 10) / 10.0f);
    auto dot = [](const Vec3& a, const Vec3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; };
    float height = 0.0f;
    if (MeasureHeight(layer, area, pos, up, &height)) {
        const Vec3 ground{pos.x + up.x * height, pos.y + up.y * height, pos.z + up.z * height};
        const Vec3 current{pos.x + offset_10.x, pos.y + offset_10.y, pos.z + offset_10.z};
        verticalSpeed_C = dot(up, {ground.x - current.x, ground.y - current.y, ground.z - current.z}) / timer_8;
    } else {
        verticalSpeed_C = dot(offset_10, up) / -10.0f;  // nothing below: drift back to the agent
    }
}

// @func 0x0068D0B8 GroundProbe::UpdateAsync
void GroundProbe::UpdateAsync(float dt, const area::PlanLayer* layer, const Vec3& pos, const Vec3& up) {
    if (!g_groundProbesEnabled) return;
    auto dot = [](const Vec3& a, const Vec3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; };
    if (mode_0 == 0) {
        timer_8 -= dt;
        if (timer_8 > 0.0f) return;
        if (!item_1C) {
            // Ray through the agent, the layer's probe height above and below it.
            const float reach = layer ? layer->height_10 : small2::GetCurrentContextValue();
            const Vec3 from{pos.x + up.x * reach, pos.y + up.y * reach, pos.z + up.z * reach};
            const Vec3 to{pos.x - up.x * reach, pos.y - up.y * reach, pos.z - up.z * reach};
            auto* owner = layer ? reinterpret_cast<refs::ObjectWithBlock*>(const_cast<Space*>(layer->space_0)) : nullptr;
            item_1C = NewTrackedItem(owner, from, to, pos, (uint64_t(client_28.word_0) << 32) | client_28.word_4);
        }
        verticalSpeed_C = 0;
        mode_0 = 1;
        return;
    }
    if (mode_0 != 1) return;
    TrackedItem* item = item_1C;
    if (!item || !item->done_30) return;
    timer_8 = interval_4 + interval_4 * 0.2f * (static_cast<float>(replayId_20 % 10) / 10.0f);
    if (item->hit_31) {
        const Vec3 current{item->anchor_1C.x + offset_10.x, item->anchor_1C.y + offset_10.y, item->anchor_1C.z + offset_10.z};
        const Vec3 d{item->hit_34.x - current.x, item->hit_34.y - current.y, item->hit_34.z - current.z};
        verticalSpeed_C = dot(d, up) / timer_8;
    } else {
        verticalSpeed_C = dot(offset_10, up) / -10.0f;  // nothing below: drift back to the agent
    }
    FreeTrackedItem(item);
    mode_0 = 0;
    item_1C = nullptr;
}

// @func 0x0068D774 GroundProbe::Step
void GroundProbe::Step(float dt, const area::PlanLayer* layer, const area::Area* area, const Vec3& pos,
                       const Vec3& up) {
    if (small2::GetSystemSub38Byte8())
        UpdateAsync(dt, layer, pos, up);
    else
        Update(dt, layer, area, pos, up);
    // (The upper bound is a static-init copy of FLT_MAX, 0x011AE414 + 0xC.)
    const float moveTime = std::clamp(std::min(dt, timer_8), 0.0f, std::numeric_limits<float>::max());
    const float rise = moveTime * verticalSpeed_C;
    offset_10 = {offset_10.x + up.x * rise, offset_10.y + up.y * rise, offset_10.z + up.z * rise};
    // Sideways part of the offset: pull it back towards the vertical.
    const float along = offset_10.x * up.x + offset_10.y * up.y + offset_10.z * up.z;
    const Vec3 side{offset_10.x - up.x * along, offset_10.y - up.y * along, offset_10.z - up.z * along};
    const float sideLength = std::sqrt(side.x * side.x + side.y * side.y + side.z * side.z);
    const float pull = std::clamp(dt * small2::GetCurrentContextValue(), -sideLength, sideLength);
    const float k = sideLength > 1.0842022e-19f ? -pull / sideLength : 0.0f;
    offset_10 = {offset_10.x + side.x * k, offset_10.y + side.y * k, offset_10.z + side.z * k};
}

// @func 0x0068CC70 GroundProbe::MeasureHeight
bool GroundProbe::MeasureHeight(const area::PlanLayer* layer, const area::Area* area, const Vec3& pos, const Vec3& up,
                                float* height) {
    if (small2::IsSystemCounterSet()) {  // replay playback: take the recorded result
        GroundProbeRecord record;
        if (!ReadGroundProbeRecord(&record) || record.replayId != replayId_20) return false;
        *height = record.height;
        return record.collided;
    }
    const ProbeClient client = client_28;
    const bool collided = ProbeGroundHeight(layer, area, &client, pos, up, height);
    replay::LogMoverGroundProbe(replayId_20, collided, *height);
    return collided;
}

void GroundProbe::ReleaseIfHeld() {
    if (mode_0 != 1) return;
    FreeTrackedItem(item_1C);
    timer_8 = 0;
    mode_0 = 0;
    item_1C = nullptr;
}

const area::PlanLayer* BehaviourAgent::PlanLayer() const {
    const uint32_t layer = tune_4->planLayer_3C;
    return layer < 32 ? space_0->PlanLayers()->layers_8[layer] : nullptr;
}

void BehaviourAgent::PlaceAt(const Vec3& pos, const Vec3& forward, area::Area* area) {
    point_10.Set(pos, area);
    targets_64->SetFirst(pos, reinterpret_cast<WeakTarget*>(area));  // areas are weak targets
    contact_7C.SetArea(area);
    contact_7C.FaceDirectionCopy(forward);
}

float g_deferringDefault = 0.0f;

namespace {
Vec3 StartPosition(const small3::Mat44& m) { return {m.m[3][0], m.m[3][1], m.m[3][2]}; }
Vec3 StartForward(const small3::Mat44& m) { return {m.m[0][0], m.m[0][1], m.m[0][2]}; }
}  // namespace

// @func 0x006BAE1C DeferringBehaviorObject::DeferringBehaviorObject
DeferringBehaviorObject::DeferringBehaviorObject(const small3::Mat44& start, area::Area* area,
                                                 BehaviourAgent* agent, bool snapToStart)
    : agent_8(agent),
      tune_C(agent->tune_4),
      velocity_18(small::g_defaultVector),
      position_24(StartPosition(start)),
      startPosition_30(StartPosition(start)),
      timeSincePushed_3C(g_deferringDefault),
      vector_48(small::g_defaultVector) {
    list_5C.category = g_behaviourCategory;
    agent->PlaceAt(position_24, StartForward(start), area);
    GroundProbe* probe = agent->probe_14C;
    if (!probe) return;
    const area::PlanLayer* layer = agent->PlanLayer();
    const Vec3 up = agent->contact_7C.EffectiveUp();
    if (snapToStart)
        probe->SetOffsetAlong(position_24, agent->point_10.position_4, up);
    else
        probe->Probe(layer, area, agent->point_10.position_4, up);
}

// @func 0x006BC808 DeferringBehaviorObject::~DeferringBehaviorObject
// @func 0x006BCA1C DeferringBehaviorObject::~DeferringBehaviorObject  (deleting destructor)
DeferringBehaviorObject::~DeferringBehaviorObject() {
    delete returner_14;  // virtual destructor
    returner_14 = nullptr;
    if (owned_10) owned_10->Destroy();
    owned_10 = nullptr;
    for (int32_t i = list_5C.count - 1; i >= 0; --i)
        if (list_5C.data[i].ref.block) list_5C.data[i].ref.Release();
    list_5C.Release();
}

// @func 0x006BB0A8 NewDeferringBehavior
DeferringBehaviorObject* NewDeferringBehavior(const small3::Mat44& start, area::Area* area,
                                              BehaviourAgent* agent, bool snapToStart) {
    void* mem = r8::Memory().Allocate(sizeof(DeferringBehaviorObject), g_behaviourCategory);
    return new (mem) DeferringBehaviorObject(start, area, agent, snapToStart);
}

// @func 0x006BF26C MoveInDirectionBehaviorObject::MoveInDirectionBehaviorObject
MoveInDirectionBehaviorObject::MoveInDirectionBehaviorObject(const small3::Mat44& start, area::Area* area,
                                                             BehaviourAgent* agent)
    : agent_4(agent),
      direction_8(small::g_defaultVector),
      vector_18(small::g_defaultVector),
      vector_2C(small::g_defaultVector) {
    flags_24.Clear();
    agent->PlaceAt(StartPosition(start), StartForward(start), area);
    if (GroundProbe* probe = agent->probe_14C)
        probe->Probe(agent->PlanLayer(), area, agent->point_10.position_4, agent->contact_7C.EffectiveUp());
}

// @func 0x006BF464 NewMoveInDirectionBehavior
MoveInDirectionBehaviorObject* NewMoveInDirectionBehavior(const small3::Mat44& start, area::Area* area,
                                                          BehaviourAgent* agent) {
    void* mem = r8::Memory().Allocate(sizeof(MoveInDirectionBehaviorObject), g_behaviourCategory);
    return new (mem) MoveInDirectionBehaviorObject(start, area, agent);
}

// TODO(0x006B55E0 DecodeMoverRecord)
bool DecodeMoverRecord(uint16_t, uint32_t, replay::ReplaySource*, void*) { return false; }

// @func 0x006B3C48 DestroyMoverReplayObjects
void DestroyMoverReplayObjects(r13::MoverReplayMaps& maps) {
    for (int32_t i = 0; i < maps.movers_4.count; ++i) DestroyMover(static_cast<Mover*>(maps.movers_4.data[i].object));
    maps.movers_4.Clear();
    for (int32_t i = 0; i < maps.repulsors_14.count; ++i)
        api::DestroyRepulsor(static_cast<api::Repulsor*>(maps.repulsors_14.data[i].object));
    maps.repulsors_14.Clear();
}

namespace {
// @func 0x006B4A4C StopMoverReplay
void StopMoverReplay() { DestroyMoverReplayObjects(*api::System().parts_8->Movers()->replayObjects_1C); }
// NOTE: the original registers NavigatorSettings::DestroyAll (0x006C7704) directly; it
// reads the navigator module from the system itself.
void StopNavigatorReplay() { api::System().parts_8->Navigators()->DestroyAll(); }
}  // namespace

// @func 0x006B4D6C CreateMoverReplayModule
r13::MoverReplayMaps* CreateMoverReplayModule(ShutdownCallbacks* player) {
    void* mem = r8::Memory().Allocate(sizeof(r13::MoverReplayMaps), r8::g_listCategory);
    auto* maps = new (mem) r13::MoverReplayMaps();
    maps->movers_4.category = maps->repulsors_14.category = r8::g_listCategory;
    player->RegisterDecoder(replay::kCategoryMover, DecodeMoverRecord, StopMoverReplay, small::GetMoverCommandName,
                            1.0f);
    return maps;
}

// @func 0x006C54B8 RegisterNavigatorReplayDecoder
bool RegisterNavigatorReplayDecoder() {
    return g_shutdownCallbacks->RegisterDecoder(replay::kCategoryNavigator, DecodeNavigatorRecord, StopNavigatorReplay,
                                                nullptr, 1.0f);
}

}  // namespace navpower::r23

namespace navpower::api {
// @func 0x006CA2D8 NavigatorSettings::Start
void NavigatorSettings::Start() {
    r23::RegisterNavigatorReplayDecoder();
    constraintSolver_2C = false;
    field_14 = nextNavigatorId_18 = field_1C = field_20 = 0;
    navigatorCount_24 = repulsorCount_28 = 0;
    replay::g_navigatorReplayIds = &navigators_34;
    replay::g_repulsorReplayIds = &repulsors_44;
    replay::g_linkReservationReplayIds = &ownedObjects_54;
}

// @func 0x006842C4 MoverSettings::Start
void MoverSettings::Start() {
    replayObjects_1C = r23::CreateMoverReplayModule(r23::g_shutdownCallbacks);
    replay::g_moverReplayIds = &replayObjects_1C->movers_4;
    field_2C = field_14 = field_18 = 0;
    moverCount_24 = 0;
    distributedSteeringUpdates_28 = false;
    forceSnapToNavgraph_29 = false;
}
}  // namespace navpower::api

namespace navpower::r23 {

namespace {
template <typename T>
void DestroyBehaviour(T* behaviour) {
    if (!behaviour) return;
    behaviour->~T();
    r8::Memory().Free(behaviour);
}
}  // namespace

// @func 0x006A7454 BehaviourSlots::SetMode
void BehaviourSlots::SetMode(int32_t mode, const small3::Mat44& start, area::Area* area, BehaviourAgent* agent) {
    if (active_18) {
        switch (mode_0) {
            case kWalker: DestroyBehaviour(walker_4); break;
            case kMoveInDirection: DestroyBehaviour(moveInDirection_8); break;
            case kJumping: DestroyBehaviour(jumping_C); break;
            case kDeferring: DestroyBehaviour(deferring_10); break;
            case kPuppet: DestroyBehaviour(puppet_14); break;
            default: break;
        }
    }
    mode_0 = mode;
    walker_4 = nullptr;
    moveInDirection_8 = nullptr;
    jumping_C = nullptr;
    deferring_10 = nullptr;
    puppet_14 = nullptr;
    active_18 = nullptr;
    // NOTE: every behaviour gets the same agent object; the older headers model it as
    // separate views (WalkerOwner, BehaviourContext).
    switch (mode) {
        case kWalker:
            active_18 = walker_4 =
                NewWalkerBehavior(reinterpret_cast<const uint8_t*>(&start), agent);
            break;
        case kMoveInDirection: active_18 = moveInDirection_8 = NewMoveInDirectionBehavior(start, area, agent); break;
        case kJumping:
            active_18 = jumping_C = NewJumpingBehavior(start, reinterpret_cast<BehaviourContext*>(agent));
            break;
        case kDeferring: active_18 = deferring_10 = NewDeferringBehavior(start, area, agent, false); break;
        case kPuppet:
            active_18 = puppet_14 = NewPuppetBehavior(start, reinterpret_cast<BehaviourContext*>(agent));
            break;
        default: break;
    }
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
void SwapAreaByteOrder(area::DiskArea* a) {
    small3::SwapEndian3x32(reinterpret_cast<uint8_t*>(a->center_10));
    small2::ByteSwap32InPlace(reinterpret_cast<uint8_t*>(&a->radius_1C));
    for (uint32_t* w : {&a->pad_20, &a->includeBits_24, &a->flags_28, &a->shape_2C, &a->ids_30, &a->layer_34})
        small2::ByteSwapWordInPlace(w);
    // Edge records: link word, corner, two flag words (see area::DiskEdge).
    auto* edges = reinterpret_cast<area::DiskEdge*>(a + 1);
    for (uint32_t i = 0; i < a->EdgeCount(); ++i) {
        small2::ByteSwapWordInPlace(&edges[i].link_0);
        small3::SwapEndian3x32(reinterpret_cast<uint8_t*>(edges[i].corner_4));
        small2::ByteSwapWordInPlace(&edges[i].flags_10[0]);
        small2::ByteSwapWordInPlace(&edges[i].flags_10[1]);
    }
}

}  // namespace navpower::r23

// @func 0x0061562C GraphHeader::SwapByteOrder
void navpower::area::GraphHeader::SwapByteOrder() {
    for (uint32_t* w : {&version_0, &planLayer_4, &staticAreaBytes_8, &blockBytes_C, &field_3C})
        small2::ByteSwapWordInPlace(w);
    for (float* f : {&buildScale_10, &height_14, &radius_18, &stepHeight_1C, &agentHeight_20, &boundsMin_24.x,
                     &boundsMin_24.y, &boundsMin_24.z, &boundsMax_30.x, &boundsMax_30.y, &boundsMax_30.z})
        small2::ByteSwap32InPlace(reinterpret_cast<uint8_t*>(f));
}

namespace navpower::r23 {

// @func 0x006A6AF0 ToLocalLinkSpec
void ToLocalLinkSpec(const api::Space& space, const ClientLinkSpec& in, LocalLinkSpec* out) {
    refs::ObjectWithBlock* object = in.object_0 ? *in.object_0 : nullptr;
    out->object_0.SetObject(object);
    out->rawObject_4 = object;
    out->start_8 = small3::TransformPoint(space.toWorld_3C, in.start_4);
    out->end_14 = small3::TransformPoint(space.toWorld_3C, in.end_10);
    const Space* areaSpace = &space;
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

namespace {
Vec4 ToVec4(const small3::QuatWxyz& q) { return {q.w, q.x, q.y, q.z}; }
small3::QuatWxyz ToQuat(const Vec4& v) { return {v.x, v.y, v.z, v.w}; }
Vec3 Row(const small3::Mat44& m, int r) { return {m.m[r][0], m.m[r][1], m.m[r][2]}; }
Vec3 Scaled(const Vec3& v, float s) { return {v.x * s, v.y * s, v.z * s}; }
Vec3 Added(const Vec3& a, const Vec3& b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
Vec3 Minus(const Vec3& a, const Vec3& b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
float Dot3(const Vec3& a, const Vec3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
Vec3 Cross3(const Vec3& a, const Vec3& b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
constexpr float kTinyLength = 1.0842022e-19f;  // 0x20000000
}  // namespace

// NOTE: word of the runtime settings block at 0x011AEA78 + 0xC (bss; set elsewhere).
float g_jumpDefaultDuration = 0.0f;

void JumpingBehavior::CurrentTransform(small3::Mat44* out) const { small3::BuildTransform(*out, rotation_78, position_60); }

// @func 0x00A78EBC JumpingBehavior::SetCustomLinkMode
void JumpingBehavior::SetCustomLinkMode(bool on) { waiting_9D = flag_9E = on; }

// @func 0x006BDA70 JumpingBehavior::Slot20
void JumpingBehavior::Slot20() {}

// @func 0x006BDE0C JumpingBehavior::ComputeArc
void JumpingBehavior::ComputeArc(const small3::Mat44& from, const small3::Mat44& to, const float* speed) {
    defaultSpeed_4C = jumperTune_4->jumpSpeed_0 * agent_8->SpeedScale();
    speed_48 = speed ? std::fabs(*speed) : defaultSpeed_4C;
    const float v = speed_48;

    // Horizontal (straight-line) velocity and flight time.
    Vec3 velocity = small::g_defaultVector;
    if (!(v > kTinyLength)) {
        duration_50 = g_jumpDefaultDuration;
    } else {
        const Vec3 delta = Minus(Row(to, 3), Row(from, 3));
        const float dist = std::sqrt(Dot3(delta, delta));
        if (!(dist > kTinyLength)) {
            duration_50 = 0.001f;
        } else {
            duration_50 = dist / v;
            velocity = Scaled(delta, 1.0f / duration_50);
        }
    }

    // Vertical launch speed: the arc fraction of the speed, limited so that the agent does not
    // climb against an end that faces down (forward axis below -0.1 along up).
    float lift = jumperTune_4->arcFraction_4 * 4.0f * v;
    Vec3 up;
    r22::GetSystemReferenceVector(&up);
    if (Dot3(up, Row(from, 2)) < -0.1f) lift = std::min(lift, -Dot3(velocity, up));
    if (Dot3(up, Row(to, 2)) < -0.1f) lift = std::min(lift, Dot3(velocity, up));

    velocity_88 = Added(velocity, Scaled(up, lift));
    gravity_5C = -2.0f * lift / duration_50;
    turnTime_54 = std::min(0.25f, duration_50 * 0.5f);
    flightTime_58 = duration_50 - turnTime_54;
}

// @func 0x006BEA74 JumpingBehavior::StartJump
void JumpingBehavior::StartJump(const small3::Mat44& from, const small3::Mat44& to, bool waiting,
                                refs::ObjectWithBlock* link, WeakTarget* target, const float* speed,
                                bool probeLanding) {
    link_A4.SetObject(link);  // NOTE: the original re-points the slot inline, without the lock
    if (!target_A8 || target_A8->target_0 != target) {
        if (target_A8) ReleaseWeakProxy(target_A8);
        target_A8 = target ? AcquireWeakProxy(target) : nullptr;
    }

    rotation_78 = QuatFromMatrix(from);
    targetRotation_38 = QuatFromMatrix(to);
    targetPos_6C = Row(to, 3);

    if (probeLanding) {
        // Probe for the ground along the target's forward axis, one layer height either side
        // of the landing point; Update moves the target onto the hit.
        const area::PlanLayer* layer = agent_8->PlanLayer();
        float reach = small2::GetCurrentContextValue();
        if (layer) reach = layer->height_10;
        const Vec3 axis = Scaled(Row(to, 2), reach);
        landingProbe_AC = NewTrackedItem(reinterpret_cast<refs::ObjectWithBlock*>(const_cast<navpower::Space*>(agent_8->space_0)),
                                         Added(targetPos_6C, axis), Minus(targetPos_6C, axis), targetPos_6C,
                                         agent_8->tune_4->CollisionUserData());
    }
    agent_8->targets_64->SetFirst(targetPos_6C, target);
    ComputeArc(from, to, speed);

    // Turning phase: from the start rotation to one facing along the jump (forward = the
    // horizontal part of the start-to-target direction, up = the start's up axis).
    const Vec3 startUp = Row(from, 1);
    const Vec3 delta = Minus(targetPos_6C, Row(from, 3));
    Vec3 side = Cross3(delta, startUp);
    const float len = std::sqrt(Dot3(side, side));
    side = Scaled(side, len - kTinyLength >= 0.0f ? 1.0f / len : 0.0f);
    const Vec3 forward = Cross3(startUp, side);
    small3::Mat44 facing;
    small3::BuildAffine(facing, side, startUp, forward, small::g_defaultVector);
    blend_C.Init(ToVec4(rotation_78), ToVec4(QuatFromMatrix(facing)));
    waiting_9D = waiting;

    if (!reservation_A0) {
        void* storage = r8::Memory().Allocate(sizeof(r22::LinkReservation), r8::g_quadCategory);
        reservation_A0 = new (storage) r22::LinkReservation(link, true);
    }
}

// @func 0x006BDB18 JumpingBehavior::Restart
void JumpingBehavior::Restart(const float* speed) {
    small3::Mat44 from, to;
    CurrentTransform(&from);
    small3::BuildTransform(to, targetRotation_38, targetPos_6C);
    waiting_9D = flag_9E = 0;
    refs::ObjectWithBlock* link = link_A4.block ? reinterpret_cast<refs::ObjectWithBlock*>(link_A4.block->object_0) : nullptr;
    WeakTarget* target = target_A8 ? target_A8->target_0 : nullptr;
    StartJump(from, to, false, link, target, speed, false);
    elapsed_94 = 0;
    phase_98 = 0;
    skipFrame_9C = 0;
}

// @func 0x006BE070 JumpingBehavior::Update
void JumpingBehavior::Update(float dt) {
    // Time runs faster or slower when the agent's speed scale changed since the start.
    const float timeScale =
        defaultSpeed_4C > kTinyLength ? jumperTune_4->jumpSpeed_0 * agent_8->SpeedScale() / defaultSpeed_4C : 1.0f;

    if (landingProbe_AC && landingProbe_AC->done_30) {
        if (landingProbe_AC->hit_31) {
            // Land on the probed ground: shift the target and re-plan the remaining arc,
            // keeping at least the current speed towards the target.
            small3::Mat44 from, to;
            CurrentTransform(&from);
            const Vec3 toTarget = Minus(targetPos_6C, Row(from, 3));
            const float len = std::sqrt(Dot3(toTarget, toTarget));
            const Vec3 dir = Scaled(toTarget, len - kTinyLength >= 0.0f ? 1.0f / len : 0.0f);
            float newSpeed = Dot3(dir, velocity_88);
            if (newSpeed < speed_48) newSpeed = speed_48;
            targetPos_6C = Added(targetPos_6C, Minus(landingProbe_AC->hit_34, landingProbe_AC->anchor_1C));
            small3::BuildTransform(to, targetRotation_38, targetPos_6C);
            ComputeArc(from, to, &newSpeed);
            agent_8->targets_64->SetFirst(targetPos_6C, target_A8 ? target_A8->target_0 : nullptr);
        }
        FreeTrackedItem(landingProbe_AC);
        landingProbe_AC = nullptr;
    }
    if (waiting_9D) return;
    if (skipFrame_9C) {
        skipFrame_9C = 0;
        return;
    }
    if (phase_98 == 2) return;

    float step = timeScale * dt;
    elapsed_94 += step;
    if (phase_98 == 0) {
        rotation_78 = ToQuat(blend_C.Evaluate(elapsed_94 / turnTime_54));
        if (elapsed_94 > turnTime_54) {
            blend_C.Init(ToVec4(rotation_78), ToVec4(targetRotation_38));
            phase_98 = 1;
        }
    } else if (phase_98 == 1) {
        rotation_78 = ToQuat(blend_C.Evaluate((elapsed_94 - turnTime_54) / flightTime_58));
        if (elapsed_94 > duration_50) {
            step -= elapsed_94 - duration_50;  // stop exactly at the end of the flight
            phase_98 = 2;
        }
    }

    // Ten explicit Euler sub-steps under gravity.
    Vec3 up;
    r22::GetSystemReferenceVector(&up);
    const float h = step / 10.0f;
    for (int i = 0; i < 10; ++i) {
        velocity_88 = Added(velocity_88, Scaled(up, gravity_5C * h));
        position_60 = Added(position_60, Scaled(velocity_88, h));
    }
}

// @func 0x006BF084 JumpingBehavior::~JumpingBehavior
// @func 0x006BE78C JumpingBehavior::~JumpingBehavior  (deleting destructor)
JumpingBehavior::~JumpingBehavior() {
    delete reservation_A0;
    reservation_A0 = nullptr;
    if (landingProbe_AC) FreeTrackedItem(landingProbe_AC);
    landingProbe_AC = nullptr;
    if (target_A8) ReleaseWeakProxy(target_A8);
    target_A8 = nullptr;
    if (link_A4.block) refs::DropReference(link_A4.block);
    link_A4.block = nullptr;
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
    edgeMode_28 = 0;
}

namespace {
// Appends a pointer to a surface point's scratch array (capacity 1, then doubling).
void PushPointer(SurfacePoint::Array& array, const void* value) {
    if (array.count == array.capacity) {
        const int32_t capacity = array.capacity ? array.capacity * 2 : 1;
        auto* grown = static_cast<const void**>(
            r8::Memory().Allocate(static_cast<uint32_t>(capacity * sizeof(void*)), array.category));
        if (array.count > 0) std::memcpy(grown, array.data, array.count * sizeof(void*));
        r8::Memory().Free(array.data);
        array.data = grown;
        array.capacity = capacity;
    }
    static_cast<const void**>(array.data)[array.count++] = value;
}
void ClearArray(SurfacePoint::Array& array) {
    array.count = 0;
    r8::Memory().Free(array.data);
    array.capacity = 0;
    array.data = nullptr;
}
}  // namespace

namespace {
Vec3 Sub(const Vec3& a, const Vec3& b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
bool Contains(const SurfacePoint::Array& array, const void* value) {
    const auto* items = static_cast<const void* const*>(array.data);
    return std::find(items, items + array.count, value) != items + array.count;
}
void PushUnique(SurfacePoint::Array& array, const void* value) {
    if (!Contains(array, value)) PushPointer(array, value);
}
const area::Area* NeighbourAcross(const area::Area* area, int32_t edge) {
    return area->Edges()[edge].link_0;
}
Vec3 AreaNormal(const area::Area* area) {
    return reinterpret_cast<const r13::AreaPolygon*>(area)->ComputeNormal();
}
small3::PolygonEdgeRef OppositeAreaEdge(const area::Area* area, int32_t edge) {
    return small3::OppositeEdge({reinterpret_cast<const small3::Polygon*>(area), edge});
}
const void* EdgeKey(const area::Area* area, int32_t edge) { return area ? &area->Edges()[edge] : nullptr; }
int32_t Wrap(int32_t index, const area::Area* area) {
    const int32_t count = static_cast<int32_t>(area->EdgeCount());
    if (index < 0) return count - 1;
    return index >= count ? 0 : index;
}
}  // namespace

const area::Area* SurfacePoint::CurrentArea() const {
    return area_10 ? reinterpret_cast<const area::Area*>(area_10->target_0) : nullptr;
}

void SurfacePoint::BindArea(const area::Area* area) {
    // NOTE: the area record's first word is its weak proxy slot.
    WeakProxy* proxy = area ? AcquireWeakProxy(reinterpret_cast<WeakTarget*>(const_cast<area::Area*>(area))) : nullptr;
    if (area_10 && area_10 != proxy) ReleaseWeakProxy(area_10);
    if (proxy && area_10 == proxy) --proxy->holders_4;  // already held: keep a single reference
    area_10 = proxy;
}

// @func 0x006D0C24 SurfacePoint::EnterArea
void SurfacePoint::EnterArea(const area::Area* area, const Vec3& edgeDir) {
    const void* oldArea = area_10 ? area_10->target_0 : nullptr;
    const Vec3 oldPos = position_4;
    BindArea(area);
    if (area) normal_14 = AreaNormal(area);

    // Snap onto the crossed edge as the new area sees it, then onto the new area's plane.
    const small3::PolygonEdgeRef edge = OppositeAreaEdge(edgeArea_20, field_24);
    if (edge.polygon) {
        const auto* other = reinterpret_cast<const area::Area*>(edge.polygon);
        const Vec3& a = other->Corner(static_cast<uint32_t>(edge.index));
        const Vec3& b = other->Corner(static_cast<uint32_t>(Wrap(edge.index + 1, other)));
        const Vec3 ab = Sub(b, a);
        float t = Dot(Sub(position_4, a), ab) / (Dot(ab, ab) + 1.0842022e-19f);
        t = std::clamp(t, 0.0f, 1.0f);
        position_4 = Added(a, Scaled(ab, t));
    }
    if (area) {
        const float height = Dot(Sub(position_4, area->center_10), normal_14);
        position_4 = Sub(position_4, Scaled(normal_14, height));
    }
    if (owner_4C) static_cast<Mover*>(owner_4C)->OnAreaChanged(oldPos, oldArea, position_4, area, edgeDir);
}

bool SurfacePoint::CanCross(const area::Area* neighbour) {
    if (!neighbour || Contains(first_2C, neighbour)) return false;
    if (areaFilter) {
        return small3::PassesFilter(*reinterpret_cast<const small3::Filterable*>(neighbour), areaFilter->obstacleMode,
                                    areaFilter->obstacleBlockageFlags, areaFilter->areaUsageFlags);
    }
    return owner_4C && static_cast<Mover*>(owner_4C)->CanEnterArea(neighbour);
}

void SurfacePoint::CrossInto(Vec3& velocity, const area::Area* neighbour, const Vec3& edgeDir) {
    velocity = r13::ReframeAroundAxis(velocity, edgeDir, normal_14, AreaNormal(neighbour));
    EnterArea(neighbour, edgeDir);
    PushUnique(first_2C, neighbour);
}

// Free movement inside the current area until the displacement is used up or an edge is hit.
float SurfacePoint::SlideFree(Vec3& velocity, float dt, const Vec3& displacement, float speed) {
    Vec3 hit{};
    edgewalk::EdgeRef exit{edgeArea_20, field_24};
    if (!edgewalk::FindExitEdge(position_4, displacement, CurrentArea(), normal_14, hit, exit)) {
        position_4 = Added(position_4, displacement);
        return 0.0f;
    }
    edgeArea_20 = exit.area;
    field_24 = exit.edge;
    const float travelled = std::sqrt(Dot(Sub(hit, position_4), Sub(hit, position_4)));
    position_4 = hit;
    const float timeLeft = (speed * dt - travelled) / speed;

    const Vec3 dir = NormalizedOrZero(Sub(edgeArea_20->Corner(static_cast<uint32_t>(Wrap(field_24 + 1, edgeArea_20))),
                                          edgeArea_20->Corner(static_cast<uint32_t>(field_24))));
    const void* edgeKey = EdgeKey(edgeArea_20, field_24);
    // An edge already slid along in this slide is not crossed again.
    if (!Contains(second_3C, edgeKey)) {
        const area::Area* neighbour = NeighbourAcross(edgeArea_20, field_24);
        if (CanCross(neighbour)) {
            CrossInto(velocity, neighbour, dir);
            return timeLeft;
        }
    }
    // Blocked: keep only the velocity along the edge and slide along it from now on.
    velocity = Scaled(dir, Dot(dir, velocity));
    PushUnique(second_3C, edgeKey);
    edgeMode_28 = 1;
    return timeLeft;
}

float SurfacePoint::TurnCorner(Vec3& velocity, float dt, const Vec3& edgeDir, float along, float toCorner,
                               bool forward) {
    const area::Area* area = edgeArea_20;
    const int32_t corner = forward ? Wrap(field_24 + 1, area) : field_24;
    position_4 = area->Corner(static_cast<uint32_t>(corner));
    field_24 = Wrap(field_24 + (forward ? 1 : -1), area);

    const area::Area* neighbour = NeighbourAcross(area, field_24);
    const bool cross = CanCross(neighbour);
    const Vec3 next = Sub(area->Corner(static_cast<uint32_t>(Wrap(field_24 + 1, area))),
                          area->Corner(static_cast<uint32_t>(field_24)));
    if (Dot(next, edgeDir) < 0.0f) {
        // The border folds back: stop in the corner on the previous edge.
        field_24 = Wrap(field_24 + (forward ? -1 : 1), area);
        velocity = {};
        if (owner_4C) {
            if (forward)
                static_cast<Mover*>(owner_4C)->OnCornerStop(Scaled(edgeDir, -1.0f), next);
            else
                static_cast<Mover*>(owner_4C)->OnCornerStop(edgeDir, Scaled(next, -1.0f));
        }
        return 0.0f;
    }
    PushUnique(second_3C, EdgeKey(area, field_24));
    if (cross) {
        CrossInto(velocity, neighbour, NormalizedOrZero(next));
        // Keep sliding along the same edge, now seen from the new area.
        const small3::PolygonEdgeRef opposite = OppositeAreaEdge(edgeArea_20, field_24);
        edgeArea_20 = reinterpret_cast<const area::Area*>(opposite.polygon);
        field_24 = opposite.index;
        PushUnique(second_3C, EdgeKey(edgeArea_20, field_24));
    }
    if (forward ? toCorner < 0.0f : toCorner > 0.0f) return dt;
    return dt * (along - toCorner) / along;
}

// Movement while blocked against edge edgeArea_20/field_24.
float SurfacePoint::SlideAlongEdge(Vec3& velocity, float dt, const Vec3& displacement, float speed) {
    const Vec3& a = edgeArea_20->Corner(static_cast<uint32_t>(field_24));
    const Vec3& b = edgeArea_20->Corner(static_cast<uint32_t>(Wrap(field_24 + 1, edgeArea_20)));
    const Vec3 dir = NormalizedOrZero(Sub(b, a));
    const Vec3 outward = NormalizedOrZero(Cross(dir, normal_14));
    if (Dot(displacement, outward) < -1e-4f * speed) {
        edgeMode_28 = 0;  // moving away from the edge: free movement again
        return dt;
    }
    const area::Area* neighbour = NeighbourAcross(edgeArea_20, field_24);
    if (CanCross(neighbour)) {
        CrossInto(velocity, neighbour, dir);
        edgeMode_28 = 0;
        return dt;
    }
    if (owner_4C) static_cast<Mover*>(owner_4C)->OnEdgeBlocked(outward);
    velocity = Scaled(dir, Dot(dir, velocity));
    if (std::sqrt(Dot(velocity, velocity)) < 1e-10f) {
        velocity = {};
        return 0.0f;
    }
    const float along = Dot(displacement, dir);
    if (along > 0.0f) {
        const float toB = Dot(Sub(b, position_4), dir);
        if (along < toB && toB > 0.0f) {
            position_4 = Added(position_4, Scaled(dir, along));
            return 0.0f;
        }
        return TurnCorner(velocity, dt, dir, along, toB, true);
    }
    const float toA = Dot(Sub(a, position_4), dir);
    if (along > toA && toA < 0.0f) {
        position_4 = Added(position_4, Scaled(dir, along));
        return 0.0f;
    }
    return TurnCorner(velocity, dt, dir, along, toA, false);
}

// @func 0x006D10A8 SurfacePoint::SlideStep
float SurfacePoint::SlideStep(Vec3& velocity, float dt) {
    const Vec3 displacement = Scaled(velocity, dt);
    const float speed = std::sqrt(Dot(velocity, velocity));
    if (edgeMode_28 == 0) return SlideFree(velocity, dt, displacement, speed);
    return SlideAlongEdge(velocity, dt, displacement, speed);
}

// @func 0x006D2ED4 SurfacePoint::Slide
void SurfacePoint::Slide(const Vec3& velocity, float dt) {
    ClearArray(first_2C);
    ClearArray(second_3C);
    PushPointer(first_2C, area_10 ? area_10->target_0 : nullptr);
    if (edgeMode_28 == 1)
        PushPointer(second_3C, edgeArea_20 ? &edgeArea_20->Edges()[field_24] : nullptr);

    Vec3 v = velocity;
    for (int step = 0; step < 10 && dt > 0.0f; ++step) {
        const float along = Dot(v, normal_14);
        v = {v.x - normal_14.x * along, v.y - normal_14.y * along, v.z - normal_14.z * along};
        if (std::sqrt(Dot(v, v)) < 1e-10f) return;
        dt = SlideStep(v, dt);
    }
}

// @func 0x00A71360 KeyedMinHeap::UpdateKey
// @func 0x00A73380 KeyedMinHeap::UpdateKey
void KeyedMinHeap::UpdateKey(KeyedMinHeapSlot* entry, uint32_t key) {
    entry->key = key;
    auto* d = slots.data;
    const uint32_t n = static_cast<uint32_t>(slots.count);
    uint32_t i = static_cast<uint32_t>(entry - d);
    if (i > 1 && key < d[i / 2].key) {
        for (; i / 2 != 0 && d[i].key < d[i / 2].key; i /= 2) std::swap(d[i], d[i / 2]);
        return;
    }
    for (;;) {
        uint32_t child = 2 * i;
        if (child >= n) return;
        if (child + 1 < n && !(d[child].key < d[child + 1].key)) child += 1;
        if (!(d[child].key < d[i].key)) return;
        std::swap(d[i], d[child]);
        i = child;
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
    const Vec3 local = small3::TransformPoint(ref.space->transform_7C, worldPoint);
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

// @func 0x0067C1F4 SystemSimulate
void SystemSimulate(float simTime) {
    {
        api::NavLock lock;
        replay::LogSystemSimulate(simTime);
        if (api::System().asyncSim_40->IsSimulating())
            api::System().asyncSim_40->Queue(refs::NewValueHandle(simTime));
        else
            CoreSystemSimulate(simTime);
    }
    api::System().asyncSim_40->RunQueued();
    api::System().asyncSim_40->InvokeCompletionCallback();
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
        return static_cast<int32_t>((p.shape_2C >> 20) & 0xF);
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

// @func 0x006BFCD4 MoveInDirectionBehaviorObject::MoveInDirection
void MoveInDirectionBehaviorObject::MoveInDirection(const small::Vec3& dir, float speed,
                                                    const replay::MoveInDirectionSpec& spec) {
    flags_24.a = spec.stopWhenBlocked;
    flags_24.b = spec.blockedIgnoresCushions;
    flags_24.c = spec.pushableByConstraintSolver;
    const WeakProxy* proxy = agent_4->point_10.area_10;
    const auto* area = proxy ? reinterpret_cast<const area::Area*>(proxy->target_0) : nullptr;
    // NOTE: the original always had an area here (it read the corners unchecked).
    const Vec3 n = area ? AreaNormal(*area) : Vec3{};
    const float along = Dot(n, dir);
    direction_8 = NormalizedOrZero({dir.x - n.x * along, dir.y - n.y * along, dir.z - n.z * along});
    speed_14 = speed;
}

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
spatial::OwnedRecord* SplitFace(spatial::HalfEdgeMesh& mesh, HalfEdge* from, HalfEdge* to, HalfEdge** outA,
                                HalfEdge** outB) {
    spatial::OwnedRecord* oldFace = from->face_10;
    oldFace->owner_8 = from;  // the old face now starts at `from`
    InsertDiagonal(mesh, from, to, outA, outB);
    (*outA)->flags_48 |= 0x4000u;
    (*outB)->flags_48 |= 0x4000u;
    (*outA)->face_10 = oldFace;
    spatial::OwnedRecord* face = mesh.AddFace(*outB);
    face->vector_10 = oldFace->vector_10;
    face->sourceObstacles_20 = oldFace->sourceObstacles_20;
    face->sourceArea_C = oldFace->sourceArea_C;
    HalfEdge* e = *outB;
    do {
        e->face_10 = face;
        e = e->prev_14;
    } while (e != *outB);
    return face;
}

namespace {
const Vec3& HeadPoint(const HalfEdge* e) { return static_cast<const spatial::PointNode*>(e->head_8)->point_8; }
// Which side of `normal` the turn a -> b lies on.
float Turn(const Vec3& a, const Vec3& b, const Vec3& normal) { return Dot(normal, Cross(a, b)); }
// Whether `edge` is one of the half-edges into or out of `vertex`.
bool TouchesVertex(const HalfEdge* edge, const spatial::PointNode* vertex) {
    const HalfEdge* first = vertex->edge_14;
    if (!first) return false;
    if (edge == first) return true;
    const HalfEdge* e = first;
    bool toTwin = true;
    for (;;) {
        e = toTwin ? e->twin_C : e->prev_14;
        toTwin = !toTwin;
        if (e == first) return false;
        if (e == edge) return true;
    }
}
}  // namespace

// @func 0x006639AC DiagonalInCorner
bool DiagonalInCorner(const HalfEdge* corner, const Vec3& point, const Vec3& normal) {
    const Vec3& v = HeadPoint(corner);
    const Vec3& prev = HeadPoint(corner->prev_14);
    const Vec3& next = HeadPoint(corner->next_18);
    const Vec3 toNext = Sub(next, v), toPrev = Sub(prev, v), toPoint = Sub(point, v);
    if (Turn(toNext, toPrev, normal) >= 0.0f) {
        // Convex corner.
        if (Turn(toPrev, toPoint, normal) > 0.0f) return true;
        return Turn(Sub(next, point), Sub(v, point), normal) > 0.0f;
    }
    // Reflex corner.
    if (!(Turn(toNext, toPoint, normal) >= 0.0f)) return false;
    return !(Turn(Sub(prev, point), Sub(v, point), normal) >= 0.0f);
}

// @func 0x0066368C DiagonalCrossesFace
bool DiagonalCrossesFace(const HalfEdge* a, const HalfEdge* b, const Vec3& normal) {
    const auto* va = static_cast<const spatial::PointNode*>(a->head_8);
    const auto* vb = static_cast<const spatial::PointNode*>(b->head_8);
    const Vec3& p = va->point_8;
    const Vec3& q = vb->point_8;
    const HalfEdge* edge = a;
    do {
        if (!TouchesVertex(edge, va) && !TouchesVertex(edge, vb)) {
            const Vec3& s0 = HeadPoint(edge);
            const Vec3& s1 = HeadPoint(edge->twin_C);
            const Vec3 along = Sub(s1, s0);
            // p and q on different sides of the edge, and the edge's ends on different sides of pq.
            const bool pLeft = Turn(Sub(p, s0), along, normal) > 0.0f;
            const bool qLeft = Turn(along, Sub(q, s0), normal) > 0.0f;
            if (pLeft != qLeft) {
                const Vec3 diagonal = Sub(q, p);
                const bool s0Left = Turn(Sub(s0, p), diagonal, normal) > 0.0f;
                const bool s1Left = Turn(diagonal, Sub(s1, p), normal) > 0.0f;
                if (s0Left != s1Left) return true;
            }
        }
        edge = edge->prev_14;
    } while (edge != a);
    return false;
}

// @func 0x00663C4C IsValidDiagonal
bool IsValidDiagonal(const HalfEdge* a, const HalfEdge* b, const Vec3& normal) {
    const Vec3& target = HeadPoint(b);
    auto same = [](const Vec3& u, const Vec3& v) { return u.x == v.x && u.y == v.y && u.z == v.z; };
    if (same(HeadPoint(a->twin_C), target) || same(HeadPoint(a->next_18), target)) return false;
    if (!DiagonalInCorner(a, target, normal)) return false;
    if (!DiagonalInCorner(b, HeadPoint(a), normal)) return false;
    return !DiagonalCrossesFace(a, b, normal);
}

// @func 0x00663DE0 FindDiagonalPartner
HalfEdge* FindDiagonalPartner(HalfEdge* corner, const Vec3& normal) {
    constexpr uint32_t kNoDiagonal = 0x10000000u;  // vertex flag bit 28
    HalfEdge* const before = corner->prev_14;
    if (before == corner || before->prev_14 == corner || before->prev_14->prev_14 == corner) return nullptr;
    HalfEdge* const after = corner->next_18;

    // The inward bisector at the corner and, across it, the line through the corner.
    auto unit = [](const Vec3& v) {
        const float len = std::sqrt(Dot(v, v));
        const float inv = len - 1.0842022e-19f >= 0.0f ? 1.0f / len : 0.0f;
        return Vec3{v.x * inv, v.y * inv, v.z * inv};
    };
    const Vec3& v = HeadPoint(corner);
    const Vec3 fromTail = unit(Sub(v, HeadPoint(corner->twin_C)));
    const Vec3 fromNext = unit(Sub(v, HeadPoint(after)));
    const Vec3 bisector = {fromTail.x + fromNext.x, fromTail.y + fromNext.y, fromTail.z + fromNext.z};
    const Vec3 ahead = unit(Cross(normal, bisector));
    const float level = Dot(ahead, v);

    HalfEdge* start = before->prev_14;
    while (start != after && !(Dot(ahead, HeadPoint(start)) > level)) start = start->prev_14;

    auto usable = [&](HalfEdge* c) {
        return !(static_cast<const spatial::PointNode*>(c->head_8)->flags_18 & kNoDiagonal) &&
               IsValidDiagonal(corner, c, normal);
    };
    for (HalfEdge* c = start;;) {
        if (usable(c)) return c;
        c = c->prev_14;
        if (c == after) break;
    }
    for (HalfEdge* c = start;;) {
        if (usable(c)) return c;
        c = c->next_18;
        if (c == before) break;
    }
    return nullptr;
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

bool TargetPair::CachedPathValid(const area::Area* firstArea, const area::Area* secondArea) const {
    if (graphStamp_10 > pathStamp_D8 || filterStamp_34 > pathStamp_D8 || stamp_3C > pathStamp_D8)
        return false;
    if (pathAreas_A8.count == 0) return false;
    auto areaOf = [](const WeakProxy* p) { return p ? reinterpret_cast<const area::Area*>(p->target_0) : nullptr; };
    const area::Area* pathStart = areaOf(pathAreas_A8.data[0]);
    const area::Area* pathEnd = areaOf(pathAreas_A8.data[pathAreas_A8.count - 1]);
    if (!firstArea || pathStart != firstArea || pathEnd != secondArea) return false;
    // The layer's graph set must not have changed since the path was built.
    const spatial::SpaceGraphs* layer = spatial::GraphsOfLayer(*graphs_8, layer_C);
    uint64_t version;
    std::memcpy(&version, layer->index_4024.version_1C, sizeof(version));
    if (pathGraphVersion_110 != version) return false;
    // Every link taken must still be enabled (bit 31), not disabled (bits 28/29), and of a
    // kind the filter allows. NOTE: link object view (+0x2C flags, +0x30 owner).
    struct LinkOwner {
        uint8_t pad_0[0x2C];
        uint32_t kinds_2C;
    };
    struct Link {
        uint8_t pad_0[0x2C];
        uint32_t flags_2C;
        const LinkOwner* owner_30;
    };
    const uint32_t linkMask = reinterpret_cast<const spatial::RegionFilter*>(&filter_14)->linkMask_C;
    for (int32_t i = 0; i < pathLinks_C8.count; ++i) {
        const refs::RefBlock* block = pathLinks_C8.data[i].link_0;
        const auto* link = block ? reinterpret_cast<const Link*>(block->object_0) : nullptr;
        if (!link) return false;
        if (!(link->flags_2C & 0x80000000u) || (link->flags_2C & 0x30000000u)) return false;
        if (!(link->owner_30->kinds_2C & linkMask)) return false;
    }
    return true;
}

// @func 0x00647C98 TargetPair::ResolveSecond
bool TargetPair::ResolveSecond() {
    if (second_54.stamp_10 == g_staleTargetStamp || !ResolveFirst()) return false;
    auto areaOf = [](const WeakProxy* p) { return p ? reinterpret_cast<const area::Area*>(p->target_0) : nullptr; };
    const area::Area* firstArea = areaOf(resolvedArea_74);
    const auto* filter = reinterpret_cast<const spatial::RegionFilter*>(&filter_14);

    const area::Area* area = nullptr;
    Vec3 point{};
    bool resolved = false;
    if (second_54.stamp_10 > secondStamp_94) {
        // The target changed: prefer its own area when it can be reached.
        area = areaOf(second_54.object_C);
        if (area && spatial::IsAreaReachableFromArea(*graphs_8, firstArea, area, filter)) {
            point = spatial::ClosestPointOnArea(*area, second_54.point_0, nullptr);
            resolved = true;
        }
    } else {
        area = areaOf(resolvedSecondArea_90);
        if (area) {
            if (CachedPathValid(firstArea, area)) return true;
            if (spatial::IsAreaReachableFromArea(*graphs_8, firstArea, area, filter)) {
                point = resolvedSecondPoint_84;
                resolved = true;
            }
        }
    }
    if (!resolved) {
        area = spatial::FindClosestReachableArea(*graphs_8, second_54.point_0, firstArea, filter);
        if (area) point = spatial::ClosestPointOnArea(*area, second_54.point_0, nullptr);
    }
    if (!area) return false;

    if (secondStamp_94 != g_staleTargetStamp) {
        const Vec3 d = {resolvedSecondPoint_84.x - point.x, resolvedSecondPoint_84.y - point.y,
                        resolvedSecondPoint_84.z - point.z};
        if (Dot(d, d) <= 1.0842022e-19f && areaOf(resolvedSecondArea_90) == area) return true;
    }
    resolvedSecondPoint_84 = point;
    if (areaOf(resolvedSecondArea_90) != area) {
        if (resolvedSecondArea_90) ReleaseWeakProxy(resolvedSecondArea_90);
        resolvedSecondArea_90 = AcquireWeakProxy(reinterpret_cast<WeakTarget*>(const_cast<area::Area*>(area)));
    }
    secondStamp_94 = ++version_0;
    return true;
}

// @func 0x00648288 TargetPair::ResolvedSecondPoint
const Vec3* TargetPair::ResolvedSecondPoint() {
    return ResolveSecond() ? &resolvedSecondPoint_84 : &small::g_defaultVector;
}

// @func 0x00648230 TargetPair::ResolvedSecondArea
const void* TargetPair::ResolvedSecondArea() {
    if (!ResolveSecond()) return nullptr;
    return resolvedSecondArea_90 ? resolvedSecondArea_90->target_0 : nullptr;
}

// @func 0x006C29EC NavigatorGoal::SetTargetPos
void NavigatorGoal::SetTargetPos(const Vec3& pos, WeakTarget* object) {
    requestedTarget_38 = pos;
    targets_B0.SetSecond(pos, object);
    resolvedTarget_2C = *targets_B0.ResolvedSecondPoint();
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

bool g_recordNavigatorTrails = false;

// @func 0x006C324C NavigatorGoal::NavigatorGoal
NavigatorGoal::NavigatorGoal(navpower::Space* space, const Vec3& pos, const replay::NavigatorTune& tune)
    : position_14(pos),
      requestedPos_20(pos),
      resolvedTarget_2C(pos),
      requestedTarget_38(pos),
      previousPos_44{},
      velocity_50{},
      tune_5C(tune),
      body_A8(nullptr),
      targets_B0(space, tune.planLayer, tune.pathSpec, g_defaultTargetFlags) {
    space_8 = space;
    wedges_1C8.category = r8::g_quadCategory;
    replayId_C = api::System().parts_8->Navigators()->nextNavigatorId_18++;
    tune::ValidateNavigatorTune(&tune_5C);
    const uint8_t flags[3] = {1, 1, 0};
    targets_B0.SetFlags(flags);
    SetBodyEnabled(true);
    targets_B0.SetFirst(requestedPos_20, nullptr);
    position_14 = *targets_B0.ResolvedFirstPoint();
    if (body_A8) body_A8->SetPosition(position_14);
}

// @func 0x006C4948 NavigatorGoal::~NavigatorGoal
// @func 0x006C4840 NavigatorGoal::~NavigatorGoal  (deleting destructor)
NavigatorGoal::~NavigatorGoal() {
    SetBodyEnabled(false);
    if (trail_1E4) r8::Memory().Free(trail_1E4);
    trail_1E4 = nullptr;
    wedges_1C8.Release();
    // targets_B0 is destroyed by the member destructor.
    if (buffer_10) r8::Memory().Free(buffer_10);
}

void NavigatorGoal::operator delete(void* p) { r8::Memory().Free(p); }

// @func 0x006C2760 NavigatorGoal::SetBodyEnabled
void NavigatorGoal::SetBodyEnabled(bool enable) {
    if (!enable) {
        delete body_A8;
        body_A8 = nullptr;
        return;
    }
    if (body_A8) return;
    const float halfCushion = tune_5C.radiusCushion * 0.5f;
    void* mem = r8::Memory().Allocate(sizeof(sap::Body), r8::g_quadCategory);
    // NOTE: the original passes the tune word at +0x30 as the identity flags and +0x34 as the
    // blockage flags (the tune's field names may be swapped).
    body_A8 = ::new (mem) sap::Body(const_cast<area::Space*>(space_8), position_14, small::g_defaultVector,
                                    Vec3{tune_5C.radius, halfCushion, halfCushion}, tune_5C.detectionRadius,
                                    tune_5C.repulsorBlockageFlags, tune_5C.repulsorIdentityFlags, nullptr);
    body_A8->bulk_34 = tune_5C.bulk;
    // The navigator answers for the body: always active, moved and positioned by it.
    body_A8->state_60 = [](void* user, uint32_t* out) { small::ReportBusy(user, reinterpret_cast<int*>(out)); };
    body_A8->move_64 = [](void* user, const Vec3& velocity, float dt) {
        static_cast<NavigatorGoal*>(user)->Move(velocity, dt);
    };
    body_A8->position_68 = [](Vec3* out, void* user) { *out = static_cast<NavigatorGoal*>(user)->position_14; };
    body_A8->user_6C = this;
}

// @func 0x006C2A74 NavigatorGoal::Move
void NavigatorGoal::Move(const Vec3& velocity, float dt) {
    // NOTE: the original also returns early for a null navigator.
    position_14 = {position_14.x + dt * velocity.x, position_14.y + dt * velocity.y, position_14.z + dt * velocity.z};
    if (body_A8) body_A8->SetPosition(position_14);
    targets_B0.SetFirst(position_14, nullptr);
}

// @func 0x006C2C9C NavigatorGoal::SetPos
void NavigatorGoal::SetPos(const Vec3& pos) {
    requestedPos_20 = pos;
    targets_B0.SetFirst(pos, nullptr);
    position_14 = *targets_B0.ResolvedFirstPoint();
    if (body_A8) body_A8->SetPosition(position_14);
    if (trail_1E4) trail_1E4->Add(position_14);
}

// @func 0x006C2D84 NavigatorGoal::UpdateVelocity
void NavigatorGoal::UpdateVelocity(float dt) {
    if (dt == 0.0f) return;
    if (g_recordNavigatorTrails) {
        if (!trail_1E4) {
            void* mem = r8::Memory().Allocate(sizeof(r22::PositionTrail), r8::g_quadCategory);
            trail_1E4 = new (mem) r22::PositionTrail();
        }
    } else if (trail_1E4) {
        r8::Memory().Free(trail_1E4);
        trail_1E4 = nullptr;
    }
    constexpr float kMinStep = 1.0842022e-19f;  // 2^-63
    if (dt > kMinStep)
        velocity_50 = {(position_14.x - previousPos_44.x) / dt, (position_14.y - previousPos_44.y) / dt,
                       (position_14.z - previousPos_44.z) / dt};
    else
        velocity_50 = small::g_defaultVector;
    previousPos_44 = position_14;
    if (body_A8) body_A8->velocity_1C = velocity_50;
}

// @func 0x006C1CC0 NavigatorGetPos
Vec3 NavigatorGetPos(NavigatorGoal* navigator) {
    api::NavLock lock;
    replay::LogNavigatorGetPos(navigator->replayId_C);
    return small3::TransformPoint(navigator->space_8->toWorld_3C, navigator->GoalPoint());
}

// @func 0x006C0BE4 NavigatorSetPos
void NavigatorSetPos(NavigatorGoal* navigator, const Vec3& worldPos, const spaces::AreaRef* area) {
    api::NavLock lock;
    const area::Space* space = navigator->space_8;
    replay::LogNavigatorSetPos(navigator->replayId_C, &worldPos, reinterpret_cast<const area::AreaHandle*>(area));
    const void* target = area && area->proxy ? area->proxy->target : nullptr;
    if (target && area->space != space)
        async::ReportError("Navigator::SetPos() called with an area from a different space than the navigator is in\n");
    navigator->SetPos(small3::TransformPoint(space->transform_7C, worldPos));
}

// @func 0x006C1154 NavigatorEnableRepulsor
void NavigatorEnableRepulsor(NavigatorGoal* navigator, bool enable) {
    api::NavLock lock;
    navigator->SetBodyEnabled(enable);
    replay::LogNavigatorEnableRepulsor(navigator->replayId_C, enable);
}

// @func 0x006C293C NavigatorGoal::PointAlongPath
bool NavigatorGoal::PointAlongPath(const replay::PosAlongPathSpec& spec, TargetPair::PathSample& out) {
    return targets_B0.PointAlongPath(spec.distAlongPath, spec.stopAtLink, out);
}

// @func 0x006C19C4 NavigatorCalculatePathDistanceToGoal
float NavigatorCalculatePathDistanceToGoal(NavigatorGoal* navigator) {
    api::NavLock lock;
    replay::LogNavigatorCalculatePathDistanceToGoal(navigator->replayId_C);
    return navigator->targets_B0.PathLength();
}

// @func 0x006C1FC0 NavigatorCalculateNextNCorners
int32_t NavigatorCalculateNextNCorners(NavigatorGoal* navigator, const replay::CalculateCornersSpec* spec,
                                       int32_t maxNumCorners, r26::WorldCorner* outCorners) {
    api::NavLock lock;
    replay::LogNavigatorCalculateNextNCorners(navigator->replayId_C, spec, maxNumCorners);
    CornerRequest request{};
    request.maxCorners_0 = maxNumCorners;
    request.maxDistance_4 = spec->pathDistThreshold;
    request.everyAreaBoundary_8 = spec->addCornersAtEveryAreaBoundary;
    request.includeStart_9 = 0;
    const spatial::PodArray<r26::LocalCorner>* corners = navigator->targets_B0.NextCorners(request);
    if (!corners) return 0;
    for (int32_t i = 0; i < corners->count; ++i)
        r26::CornerToWorld(&outCorners[i], corners->data[i], *navigator->space_8);
    return corners->count;
}

// @func 0x006C174C NavigatorGetPosAlongPath
// NOTE: with profiling enabled the original also times this call into a profiler slot.
bool NavigatorGetPosAlongPath(NavigatorGoal* navigator, const replay::PosAlongPathSpec* spec, PosAlongPathResult* out) {
    api::NavLock lock;
    replay::LogNavigatorGetPosAlongPath(navigator->replayId_C, spec);
    const area::Space* space = navigator->space_8;
    TargetPair::PathSample sample{small::g_defaultVector, 0, nullptr, nullptr, 0.0f, small::g_defaultVector};
    const bool reached = navigator->PointAlongPath(*spec, sample);
    out->position_0 = small3::TransformPoint(space->toWorld_3C, sample.position_0);
    out->kind_C = sample.kind_C == 1 ? 1 : (sample.kind_C == 2 ? 2 : 0);
    out->distance_20 = sample.distance_18;
    out->oneWayLink_18 = false;
    out->direction_24 = small3::TransformPoint(space->toWorld_3C, sample.direction_1C);  // NOTE: as a point, as in the original
    if (out->kind_C != 1) {
        out->area_10.Set(space, sample.area_10);
        api::ReleaseHandle(&out->link_1C);
    } else {
        const r26::CornerLink* link = sample.link_14;
        out->link_1C.SetObject(link ? link->object_30 : nullptr);
        if (link) out->oneWayLink_18 = ((link->flags_2C >> 27) & 3) == 1;
        out->area_10.Clear();
    }
    return reached;
}

// @func 0x006C0AA4 NavigatorSetGoalPos
void NavigatorSetGoalPos(NavigatorGoal* navigator, const Vec3& worldPos, const spaces::AreaRef* area) {
    api::NavLock lock;
    const area::Space* space = navigator->space_8;
    replay::LogNavigatorSetGoalPos(navigator->replayId_C, &worldPos, reinterpret_cast<const area::AreaHandle*>(area));
    void* target = area && area->proxy ? area->proxy->target : nullptr;
    if (target && area->space != space) {
        async::ReportError(
            "Navigator::SetGoalPos() called with an area from a different space than the navigator is in\n");
        target = nullptr;
    }
    navigator->SetTargetPos(small3::TransformPoint(space->transform_7C, worldPos), static_cast<WeakTarget*>(target));
}

// @func 0x006C4510 NavigatorGoal::PosInDirection
bool NavigatorGoal::PosInDirection(const Vec3& localDir, float distance, Vec3* outPos, bool* outBlocked,
                                   const void** outArea) {
    SurfacePoint point;
    point.areaFilter = &tune_5C.pathSpec;
    point.first_2C.category = point.second_3C.category = r8::g_quadCategory;
    point.Set(position_14, static_cast<area::Area*>(const_cast<void*>(targets_B0.ResolvedFirstArea())));
    const bool onArea = point.area_10 && point.area_10->target_0;
    if (onArea) {
        const float len = std::sqrt(Dot(localDir, localDir));
        const float inv = len > 1.0842022e-19f ? 1.0f / len : 0.0f;
        point.Slide(Scaled(localDir, inv), distance);
        *outPos = point.position_4;
        *outBlocked = point.edgeMode_28 == 1;
        *outArea = point.area_10 ? point.area_10->target_0 : nullptr;
    }
    ClearArray(point.second_3C);
    ClearArray(point.first_2C);
    if (point.area_10) ReleaseWeakProxy(point.area_10);
    return onArea;
}

// @func 0x006C35B0 NavigatorGoal::SteeringUp
Vec3 NavigatorGoal::SteeringUp(const area::Area* area) const {
    Vec3 worldUp;
    r22::GetSystemReferenceVector(&worldUp);
    if (!area) return worldUp;
    // NOTE: ids_30's sign bit marks the area kind that tune field_44 keeps on world up.
    if (static_cast<int32_t>(area->ids_30) >= 0 && tune_5C.field_44) return worldUp;
    const Vec3& c0 = area->Corner(0);
    const Vec3& c1 = area->Corner(1);
    const Vec3& cn = area->Corner(area->NormalVertex());
    const Vec3 normal = NormalizedOrZero(Cross(Sub(c1, c0), Sub(cn, c0)));
    const float cosLimit = std::cos(tune_5C.field_40 * 0.017453292f);
    return Dot(normal, worldUp) > cosLimit ? worldUp : normal;
}

namespace {
// Wraps an angle in degrees into [-180, 180].
float WrapDegrees(float deg) {
    if (deg < -180.0f) return deg + 360.0f;
    if (deg > 180.0f) return deg - 360.0f;
    return deg;
}
FreeWedge NormalizedWedge(FreeWedge w) {
    w.fromDegrees = WrapDegrees(w.fromDegrees);
    w.toDegrees = WrapDegrees(w.toDegrees);
    if (w.fromDegrees > w.toDegrees) w.toDegrees += 360.0f;
    return w;
}
}  // namespace

// @func 0x006C39D4 NavigatorGoal::CollisionFreeWedges
int32_t NavigatorGoal::CollisionFreeWedges(float speed, const Vec3& zeroDir, int32_t maxWedges, FreeWedge* wedges,
                                           bool ignoreGoalCampers) {
    if (maxWedges == 0 || !body_A8) return 0;
    const auto* area = static_cast<const area::Area*>(targets_B0.ResolvedFirstArea());
    if (!area) return 0;
    constexpr FreeWedge kAllAround{-180.0f, 180.0f};

    const Vec3 up = SteeringUp(area);
    zeroAngleDir_1D8 = NormalizedOrZero(Sub(zeroDir, Scaled(up, Dot(zeroDir, up))));

    RvoBody self{};
    self.position_0 = position_14;
    self.velocity_C = {speed, 0.0f, 0.0f};  // NOTE: the original passes the speed this way
    self.radii_18[0] = tune_5C.radius;
    self.radii_18[1] = self.radii_18[2] = tune_5C.radiusCushion * 0.5f;
    self.moverId_24 = static_cast<int32_t>(replayId_C);

    // Bodies overlapping ours that block us.
    const Vec3 toGoal = Sub(resolvedTarget_2C, position_14);
    const float goalDistSq = Dot(toGoal, toGoal);
    std::vector<RvoBody> bodies;
    const spatial::PodArray<sap::Box*>& overlaps = body_A8->box_54->overlaps_18;
    for (int32_t i = 0; i < overlaps.count; ++i) {
        const sap::Body& other = *overlaps.data[i]->owner_28;
        if ((body_A8->identityFlags_40 & other.blockageFlags_44) == 0 || &other == body_A8) continue;
        if (ignoreGoalCampers) {
            const Vec3 d = Sub(position_14, other.position_10);
            if (Dot(d, d) > goalDistSq) continue;
            const Vec3 g = Sub(other.position_10, resolvedTarget_2C);
            const float camp = other.radius_28 * 0.5f;
            if (Dot(g, g) <= camp * camp) continue;
        }
        if (tune_5C.ignoreUpsideDownNeighbors && other.handle_58) {
            // NOTE: the port's body handle is its mover.
            Vec3 otherUp;
            if (static_cast<const Mover*>(other.handle_58)->TryGetLinkedPosition(&otherUp) &&
                Dot(up, otherUp) < -0.70710677f)
                continue;
        }
        bodies.push_back(RvoBody{other.position_10, other.velocity_1C,
                                 {other.radius_28, other.outerCushion_2C, other.innerCushion_30},
                                 static_cast<int32_t>(other.id_74)});
    }
    if (bodies.empty()) {
        wedges[0] = kAllAround;
        return 1;
    }

    spatial::PodArray<HeadingArc> blocked;
    blocked.category = r8::g_quadCategory;
    const RvoBodyList others{bodies.data(), static_cast<int32_t>(bodies.size())};
    BuildVelocityObstacles(self, up, zeroAngleDir_1D8, tune_5C.detectionRadius, tune_5C.detectionHeight, others,
                           blocked, nullptr);
    const int32_t arcCount = blocked.count;
    int32_t result;
    if (arcCount == 0) {
        wedges[0] = kAllAround;
        result = 1;
    } else if (arcCount == 1 && blocked.data[0].to_0 - blocked.data[0].from_4 >= 6.2831855f) {
        result = 0;  // every heading is blocked
    } else if (arcCount == 1 && blocked.data[0].to_0 - blocked.data[0].from_4 <= 0.0009765625f) {
        wedges[0] = kAllAround;
        result = 1;
    } else {
        // The free wedges are the gaps between consecutive blocked arcs; the first wraps
        // from the last arc round to the first.
        constexpr float kRadToDeg = 57.29578f;
        std::vector<FreeWedge> gaps(static_cast<size_t>(arcCount));
        for (int32_t i = 0; i < arcCount; ++i) {
            const HeadingArc& before = blocked.data[(i + arcCount - 1) % arcCount];
            gaps[size_t(i)] = {before.to_0 * kRadToDeg, blocked.data[i].from_4 * kRadToDeg};
        }
        gaps[0] = NormalizedWedge(gaps[0]);
        if (arcCount > 1) gaps[1] = NormalizedWedge(gaps[1]);
        result = std::min(arcCount, maxWedges);
        if (arcCount > 1 && result > 1 && gaps[0].fromDegrees > gaps[1].fromDegrees) {
            // Keep the wedges sorted: the wrapping one goes last.
            for (int32_t i = 0; i < result - 1; ++i) wedges[i] = gaps[size_t(i + 1)];
            wedges[result - 1] = gaps[0];
        } else {
            for (int32_t i = 0; i < result; ++i) wedges[i] = gaps[size_t(i)];
        }
    }
    blocked.Release();
    return result;
}

// @func 0x006C1230 NavigatorCalculateCollisionFreeWedges
int32_t NavigatorCalculateCollisionFreeWedges(NavigatorGoal* navigator, float speed, const Vec3& dirOfZeroAngle,
                                              int32_t maxNumWedges, FreeWedge* wedges,
                                              const replay::NavWedgeSpec* spec) {
    api::NavLock lock;
    replay::LogCalculateCollisionFreeWedges(navigator->replayId_C, speed, &dirOfZeroAngle, maxNumWedges, spec);
    const Vec3 localDir = small3::TransformByRows(navigator->space_8->Rotation(), dirOfZeroAngle);
    const int32_t count =
        navigator->CollisionFreeWedges(speed, localDir, maxNumWedges, wedges, spec->ignoreGoalCampers);
    spatial::PodArray<FreeWedge>& kept = navigator->wedges_1C8;
    kept.count = 0;
    kept.Reserve(count);
    for (int32_t i = 0; i < count; ++i) kept.PushBack(wedges[i]);
    return count;
}

// @func 0x006C15AC NavigatorGetPosInDirection
bool NavigatorGetPosInDirection(NavigatorGoal* navigator, const Vec3& dir, float distance, PosInDirectionResult* out) {
    api::NavLock lock;
    replay::LogNavigatorGetPosInDirection(navigator->replayId_C, &dir, distance);
    const area::Space* space = navigator->space_8;
    const Vec3 localDir = small3::TransformByRows(space->Rotation(), dir);
    Vec3 pos;
    bool blocked = false;
    const void* area = nullptr;
    if (!navigator->PosInDirection(localDir, distance, &pos, &blocked, &area)) return false;
    out->position_0 = small3::TransformPoint(space->toWorld_3C, pos);
    out->blocked_C = blocked;
    out->area_10.Set(space, static_cast<spaces::Trackable*>(const_cast<void*>(area)));
    return true;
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
        delete owner_10->object;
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
    api::System().asyncSim_40->RunQueued();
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
        delete owner_10->object;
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

// @func 0x00674C74 ShutdownCallbacks::RegisterDecoder
bool ShutdownCallbacks::RegisterDecoder(uint32_t category, DecodeFn decode, void (*onStop)(),
                                        const char* (*commandName)(uint32_t), float priority) {
    for (int32_t i = 0; i < count_4; ++i)
        if (entries_0[i].category_0 == category) return false;
    if (count_4 == capacity_8) {
        const int32_t grown = capacity_8 == 0 ? 1 : capacity_8 * 2;
        auto* storage = static_cast<Entry*>(r8::Memory().Allocate(grown * sizeof(Entry), category_C));
        for (int32_t i = 0; i < count_4; ++i) storage[i] = entries_0[i];
        r8::Memory().Free(entries_0);
        entries_0 = storage;
        capacity_8 = grown;
    }
    entries_0[count_4++] = {category, decode, onStop, commandName, priority};
    return true;
}

// @func 0x00674F38 ShutdownCallbacks::ReadRecord
bool ShutdownCallbacks::ReadRecord(uint32_t category, uint16_t type, void* out) {
    OwnerSlot& cursor = *owner_10;
    cursor.saved_18 = cursor.header_4;
    cursor.object->SavePosition();
    cursor.object->BeginRecord();
    replay::RecordHeader& h = cursor.header_4;
    cursor.current_14 = cursor.object->ReadHeader(&h.category, &h.type, &h.data, &h.time) ? &h : nullptr;
    const replay::RecordHeader* record = cursor.current_14;
    if (!record) return false;
    if (record->category != category || record->type != type) {
        // Not the record the caller expects: leave it for whoever asks for it.
        cursor.header_4 = cursor.saved_18;
        cursor.object->RestorePosition();
        return false;
    }
    if (buffer_18) {
        const FilterEntry* begin = buffer_18->data_0;
        const FilterEntry* end = begin + buffer_18->count_4;
        const bool allowed = std::any_of(begin, end, [&](const FilterEntry& f) {
            return f.category == record->category && f.type == record->type;
        });
        if (!allowed) return false;
    }
    for (int32_t i = 0; i < count_4; ++i)
        if (entries_0[i].category_0 == record->category)
            return entries_0[i].decode_4(record->type, record->data, cursor.object, out);
    return false;
}

// @func 0x006B2A7C ReadGroundProbeRecord
bool ReadGroundProbeRecord(GroundProbeRecord* out) {
    return g_shutdownCallbacks->ReadRecord(replay::kCategoryMover, 0x2C, out);
}

// @func 0x006B2A3C PlayMoverReplayPosRecords
bool PlayMoverReplayPosRecords() {
    return g_shutdownCallbacks->ReadRecord(replay::kCategoryMover, 0x2E, nullptr);
}

// @func 0x00684B98 MoverRegistry::RemoveMover
void MoverRegistry::RemoveMover(const Mover* mover) {
    auto removeAll = [mover](Mover** data, int32_t& count) {
        count = static_cast<int32_t>(std::remove(data, data + count, mover) - data);
    };
    removeAll(movers_8.data, movers_8.count);
    removeAll(lists_20->first_4.movers.data, lists_20->first_4.movers.count);
    removeAll(lists_20->second_18.movers.data, lists_20->second_18.movers.count);
    --api::System().parts_8->Movers()->moverCount_24;
}

namespace {
// NOTE: debug switch at 0x011AE200 +0x2C (writers not ported): colour movers by replay id.
bool g_colorMoversByReplayId = false;
constexpr float kMinMoverStep = 0.0033333334f;  // 1/300 s
constexpr float kMaxMoverStep = 0.05f;

template <typename Fn>
void ForEachMover(Mover** data, int32_t count, Fn fn) {
    for (int32_t i = 0; i < count; ++i) fn(*data[i]);
}
void ColorMoversByReplayId(Mover** data, int32_t count) {
    if (!g_colorMoversByReplayId) return;
    ForEachMover(data, count, [](Mover& m) {
        const small3::Rgba c = small3::DebugColorFromFlags(m.replayId_140);
        m.overrideColor_44C[0] = c.r;
        m.overrideColor_44C[1] = c.g;
        m.overrideColor_44C[2] = c.b;
        m.overrideColor_44C[3] = c.a;
    });
}
}  // namespace

// @func 0x00684D68 MoverRegistry::StepAll
void MoverRegistry::StepAll(float dt) {
    ColorMoversByReplayId(movers_8.data, movers_8.count);
    if (dt == 0.0f) ForEachMover(movers_8.data, movers_8.count, [dt](Mover& m) { m.PrepareStep(dt); });
    pending_1C += dt;
    while (pending_1C >= kMinMoverStep) {
        const float step = std::min(pending_1C, kMaxMoverStep);
        ForEachMover(movers_8.data, movers_8.count, [step](Mover& m) { m.PrepareStep(step); });
        ForEachMover(movers_8.data, movers_8.count, [step](Mover& m) { m.Step(step); });
        pending_1C -= step;
    }
}

// @func 0x00684FF0 MoverRegistry::StepDistributed
void MoverRegistry::StepDistributed(float dt) {
    if (movers_8.count == 0) return;
    ColorMoversByReplayId(movers_8.data, movers_8.count);
    if (dt == 0.0f) ForEachMover(movers_8.data, movers_8.count, [dt](Mover& m) { m.PrepareStep(dt); });
    pending_1C += dt;
    lists_20->first_4.pending += dt;
    lists_20->second_18.pending += dt;
    if (pending_1C < kMinMoverStep) return;

    MoverList& half = lists_20->Turn();
    for (;;) {
        if (half.pending >= kMinMoverStep) {
            const float step = std::min(half.pending, kMaxMoverStep);
            ForEachMover(half.movers.data, half.movers.count, [step](Mover& m) { m.PrepareStep(step); });
            half.pending -= step;
            if (pending_1C >= kMinMoverStep) continue;
            // NOTE: falls through to one more movement step with the remainder.
        } else if (pending_1C < kMinMoverStep) {
            break;
        }
        const float step = std::min(pending_1C, kMaxMoverStep);
        ForEachMover(movers_8.data, movers_8.count, [step](Mover& m) { m.Step(step); });
        pending_1C -= step;
    }
    lists_20->turn_0 = lists_20->turn_0 + 1 > 1 ? 0 : lists_20->turn_0 + 1;
}

// @func 0x0068532C MoverRegistry::Update
void MoverRegistry::Update(float dt) {
    lastDt_18 = dt;
    if (api::System().parts_8->Movers()->distributedSteeringUpdates_28)
        StepDistributed(dt);
    else
        StepAll(dt);
}

// @func 0x006844BC MoverRegistry::MeasureDeviation
void MoverRegistry::MeasureDeviation(const MoverPositionList& records) {
    float maxDistance = 0.0f;
    for (int32_t i = 0; i < records.count_4; ++i) {
        const MoverPositionRecord& rec = records.records_0[i];
        for (int32_t m = 0; m < movers_8.count; ++m) {
            Mover* mover = movers_8.data[m];
            if (mover->replayId_140 != rec.replayId_0) continue;
            if (!mover) break;
            const Vec3 p = mover->behaviours_2F4.active_18->Position();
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

// @func 0x006902B0 BrakingBody::BrakingAcceleration
Vec3 BrakingBody::BrakingAcceleration(float dt) const {
    Vec3 v = velocity_14;
    if (frames_58) {
        const small3::Mat44& f = frames_58->frames_FA8[frames_58->current_1368];
        small3::Mat34 rows;
        for (int r = 0; r < 3; ++r)
            for (int c = 0; c < 4; ++c) rows.m[r][c] = f.m[r][c];
        v = small3::TransformByRows(rows, v);
    }
    const float speed = std::sqrt(Dot(v, v));
    if (!(speed > 1.0842022e-19f)) return small::g_defaultVector;
    const float decel = small::ClampToRatio(settings_4->limits_4->maxDeceleration_1C, speed, dt);
    return {-(v.x / speed) * decel, -(v.y / speed) * decel, -(v.z / speed) * decel};
}

// @func 0x0065CF64 ShapeSnapshot::Capture
void ShapeSnapshot::Capture(const obstacles::Obstacle& source, float value) {
    count_CC = 0;
    sourceId_0 = source.id_C;
    const float tolerance = r18::SmallTolerance();
    const Vec3 centre = source.Bounds().centre;
    tolerance_4 = std::fmax(tolerance, util::TicksToSeconds(std::sqrt(Dot(centre, centre))));
    value_8 = value;
    const r30::ClipPlane* planes = nullptr;
    int32_t count = 0;
    source.Planes(&planes, &count);
    for (int32_t i = 0; i < count && count_CC < 12; ++i)
        points_C[count_CC++] = {planes[i].normal.x, planes[i].normal.y, planes[i].normal.z, planes[i].offset};
}

// @func 0x006C0E54 CreateNavigator
NavigatorGoal* CreateNavigator(const spaces::SharedRef& space, const Vec3& worldPos, const replay::NavigatorTune* tune) {
    api::NavLock lock;
    api::NavigatorSettings* settings = api::System().parts_8->Navigators();
    replay::LogCreateNavigator(reinterpret_cast<replay::SpaceHandle>(&space), settings->nextNavigatorId_18, &worldPos,
                               tune);
    auto* spaceObj = const_cast<navpower::Space*>(spaces::SpaceOf(space));
    if (!spaceObj) {
        ++settings->nextNavigatorId_18;  // the id is used up all the same
        return nullptr;
    }
    const Vec3 local = small3::TransformPoint(spaceObj->transform_7C, worldPos);
    void* mem = r8::Memory().Allocate(sizeof(NavigatorGoal), r8::g_quadCategory);
    auto* navigator = ::new (mem) NavigatorGoal(spaceObj, local, *tune);
    // NOTE: the navigator module of the space is used as its navigator registry.
    reinterpret_cast<small3::RegistryB*>(spaceObj->Module(navpower::kNavigatorModule))->Register(navigator);
    return navigator;
}

// @func 0x006C0FF8 CreateNavigatorInDefaultSpace
NavigatorGoal* CreateNavigatorInDefaultSpace(const Vec3& worldPos, const replay::NavigatorTune* tune) {
    return CreateNavigator(spaces::DefaultSpaceFor("CreateNavigator"), worldPos, tune);
}

}  // namespace navpower::r23

namespace navpower::refs {
// @func 0x00A77378 TrackedHandleF2C458::Simulate
void TrackedHandleF2C458::Simulate() { r23::CoreSystemSimulate(value_8); }
}  // namespace navpower::refs

namespace navpower {
// @func 0x0069E23C Mover::IsNearStartInModeOne
bool Mover::IsNearStartInModeOne() {
    if (behaviours_2F4.mode_0 != 1) return false;
    const float radius = activeTune_2F0->radius_8.radius;
    // NOTE: slot 29 of the walker behaviour.
    if (!behaviours_2F4.walker_4->IsInCustomLink()) return false;
    const small::Vec3 p = behaviours_2F4.active_18->Position();
    const float dx = startPos_320.x - p.x, dy = startPos_320.y - p.y, dz = startPos_320.z - p.z;
    const float limit = radius * 15.0f;
    return dx * dx + dy * dy + dz * dz <= limit * limit;
}
}  // namespace navpower

namespace navpower {
// @func 0x006A6C58 Mover::GetCustomLinkInfo
bool Mover::GetCustomLinkInfo(r23::LocalLinkSpec* out) {
    if (createdOffGraph_14 || !behaviours_2F4.jumping_C || !behaviours_2F4.jumping_C->HasLinkInfo()) return false;
    if (!out) return true;
    r23::ToLocalLinkSpec(*space_10, customLink_410, out);
    out->inLink_30 = behaviours_2F4.jumping_C->IsInCustomLink();
    return true;
}
}  // namespace navpower

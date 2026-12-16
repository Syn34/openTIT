#include "middleware/navpower/NavRound8.h"

#include "middleware/navpower/NavAsync.h"
#include "middleware/navpower/NavMover.h"
#include "middleware/navpower/NavSmall2.h"
#include "middleware/navpower/NavRound23.h"

#include <cmath>
#include <new>

#include "middleware/audio/SndSmall2.h"

namespace navpower::r8 {

mem::MemoryManager& Memory() {
    static mem::MemoryManager manager;
    return manager;
}

// NOTE: this item also holds a following TU static initializer.
// @func 0x00628174 FrameAverage::Tick
void FrameAverage::Tick() {
    if (++frames_A0 <= 29) return;
    float frames = static_cast<float>(frames_A0);
    frames_A0 = 0;
    average_B0 = static_cast<float>(accumulated_AC) / frames;
    accumulated_AC = 0;
}

// NOTE: this item also holds a following TU static initializer.
// @func 0x006CA17C OwnerRef::OwnerValue
uint32_t OwnerRef::OwnerValue() const { return owner_BC->value_C; }

// NOTE: this item also holds a following TU static initializer.
// @func 0x0067A37C ReturnZero
uint32_t ReturnZero() { return 0; }

// NOTE: this item also holds a following TU static initializer.
// @func 0x00680030 AccumulatorTable::ResetAll
void AccumulatorTable::ResetAll() {
    for (int32_t i = 0; i < count_8; ++i)
        for (uint32_t& s : entries_4[i].sums) s = 0;
    dirty_C = 1;
}

// NOTE: this item also holds a following TU static initializer.
// @func 0x006A1E10 ScaledContextValue
void ScaledContextValue(float* out) { *out = small2::GetCurrentContextValue() * 20.0f; }

// NOTE: this item also holds a following TU static initializer.
// @func 0x006BB13C FramedPoint::WorldPosition
bool FramedPoint::WorldPosition(Vec3* out) const {
    if (out) *out = small3::TransformPoint(holder_8->frame->transform_3C, local_24);
    return true;
}

uint32_t g_listCategory = 0;

// NOTE: this item also holds a following TU static initializer.
// @func 0x006747BC NewListHeader
ListHeader* NewListHeader() {
    uint32_t category = g_listCategory;
    ListHeader* h = static_cast<ListHeader*>(Memory().Allocate(sizeof(ListHeader), category));
    *h = ListHeader{};
    h->category_C = category;
    return h;
}


// @func 0x00627C94 ChildHolder20::ReleaseChild
void ChildHolder20::ReleaseChild() { small3::CallSlot1IfPresent(child_20); }

// @func 0x00684288 ChildHolder1C::ReleaseAndClear
void ChildHolder1C::ReleaseAndClear() {
    small3::CallSlot1IfPresent(child_1C);
    child_1C = nullptr;
}

// @func 0x006C2910 IdOwner::AssignIds
void IdOwner::AssignIds() { ids_B0.AssignIds(); }

// @func 0x00A78D40 BehaviorA::SetDirectionTarget
void BehaviorA::SetDirectionTarget(const Vec3& d) { agent_8->contact_7C.FaceFixedDirection(d); }
// @func 0x00A78D70 BehaviorA::SetPointTarget
void BehaviorA::SetPointTarget(const Vec3& p) { agent_8->contact_7C.FacePoint(p); }
// @func 0x00A78DA0 BehaviorA::SetFlag8
void BehaviorA::SetFlag8() { agent_8->contact_7C.FaceStrictlyDirectionOfTravel(); }
// @func 0x00A78DD0 BehaviorA::ClearFlag8
void BehaviorA::ClearFlag8() { agent_8->contact_7C.FaceDirectionOfTravel(); }
// @func 0x00A791C4 BehaviorB::SetDirectionTarget
void BehaviorB::SetDirectionTarget(const Vec3& d) { agent_4->contact_7C.FaceFixedDirection(d); }
// @func 0x00A791F4 BehaviorB::SetPointTarget
void BehaviorB::SetPointTarget(const Vec3& p) { agent_4->contact_7C.FacePoint(p); }
// @func 0x00A79224 BehaviorB::SetFlag8
void BehaviorB::SetFlag8() { agent_4->contact_7C.FaceStrictlyDirectionOfTravel(); }
// @func 0x00A79254 BehaviorB::ClearFlag8
void BehaviorB::ClearFlag8() { agent_4->contact_7C.FaceDirectionOfTravel(); }

// @func 0x006841DC ScaledField30::Refresh
void ScaledField30::Refresh() {
    float v;
    ScaledContextValue(&v);
    value_30 = v;
}

// @func 0x006CB74C ClampRepulsorType
int32_t ClampRepulsorType(int32_t type) {
    if (static_cast<uint32_t>(type) > 15) {
        async::ReportError("RepulsorType value of %d outside of valid range from %d to %d\n", type, 0, 15);
        return 15;
    }
    return type;
}

uint32_t g_rangeCategory = 0;

// @func 0x0066BFAC RangeHolder::Init
void RangeHolder::Init() {
    field_0 = 0;
    range_4.Init(0x28, 100, g_rangeCategory);
}

// @func 0x0067B490 NewObjectF2C410
NavObjectF2C410* NewObjectF2C410() { return new (Memory().Allocate(sizeof(NavObjectF2C410), 1)) NavObjectF2C410(); }
// @func 0x0067B4D8 NewObjectF2C470
NavObjectF2C470* NewObjectF2C470() { return new (Memory().Allocate(sizeof(NavObjectF2C470), 1)) NavObjectF2C470(); }

// @func 0x0067B520 NewCountedObject
CountedObjectF2C428* NewCountedObject() {
    auto* o = static_cast<CountedObjectF2C428*>(Memory().Allocate(sizeof(CountedObjectF2C428), 1));
    *o = CountedObjectF2C428{nullptr, 0, 0, 0, 1};  // NOTE: vtable 0x00F2C428 not modelled
    return o;
}

// @func 0x0062438C BoxVolume::WorldBounds
small3::Aabb BoxVolume::WorldBounds() const { return small3::TransformAabb(bounds_C4, toWorld_44); }

// @func 0x00A74CD0 ProxyBufferOwner::~ProxyBufferOwner
// @func 0x00A74A08 ProxyBufferOwner::~ProxyBufferOwner  (deleting destructor)
ProxyBufferOwner::~ProxyBufferOwner() {
    // Last first; a proxy whose last holder goes is detached from its target and freed.
    for (int32_t i = proxyCount_1C - 1; i >= 0; --i) {
        Proxy* p = proxies_18[i];
        if (!p) continue;
        if (--p->holders == 0) {
            if (p->target) {
                *static_cast<void**>(p->target) = nullptr;
                p->target = nullptr;
            }
            Memory().Free(p);
        }
        proxies_18[i] = nullptr;
    }
    proxyCount_1C = 0;
    if (proxies_18) Memory().Free(proxies_18);
    proxies_18 = nullptr;
    proxyCapacity_20 = 0;
}

// @func 0x0067D390 TaskObjectF2C4B8::Shutdown
void TaskObjectF2C4B8::Shutdown() {
    active_4 = 0;
    if (taskset_C) Memory().Free(taskset_C);
    taskset_C = nullptr;
    Memory().Free(buffer_10);
    field_8 = 0;
    buffer_10 = nullptr;
}

// @func 0x0067D2B8 DeleteTaskObject
void DeleteTaskObject(TaskObjectF2C4B8* object) {
    object->Shutdown();
    Memory().Free(object);
}

// @func 0x0067C850 NewTaskObject
TaskObjectF2C4B8* NewTaskObject() {
    auto* o = static_cast<TaskObjectF2C4B8*>(Memory().Allocate(sizeof(TaskObjectF2C4B8), g_rangeCategory));
    *o = TaskObjectF2C4B8{nullptr, 0, 0, 0, 0, -1};  // NOTE: vtable 0x00F2C4B8 not modelled
    return o;
}

void HeapBuffer::Release() {
    count = 0;
    if (data) {
        Memory().Free(data);
        data = nullptr;
    }
    capacity = 0;
}
// @func 0x00A768FC BufferOwnerF2C340::~BufferOwnerF2C340
// @func 0x00A76968 BufferOwnerF2C340::~BufferOwnerF2C340  (deleting destructor)
BufferOwnerF2C340::~BufferOwnerF2C340() { buffer_4.Release(); }
// @func 0x00A74C60 BufferOwnerF2C2C0::~BufferOwnerF2C2C0
// @func 0x00A74B90 BufferOwnerF2C2C0::~BufferOwnerF2C2C0  (deleting destructor)
BufferOwnerF2C2C0::~BufferOwnerF2C2C0() { buffer_4.Release(); }

}  // namespace navpower::r8

namespace navpower {
// @func 0x006A6408 Mover::ApplyPuppetRot
void Mover::ApplyPuppetRot(const small::Vec4& rot) {
    if (behaviours_2F4.mode_0 != kMoverModePuppet) {
        async::ReportError("SetPuppetRot() ignored (called while not in puppet mode)\n");
        return;
    }
    behaviours_2F4.puppet_14->SetPuppetRot(rot);
}
// @func 0x006A6478 Mover::ApplyPuppetPos
void Mover::ApplyPuppetPos(const small::Vec3& pos) {
    if (behaviours_2F4.mode_0 != kMoverModePuppet) {
        async::ReportError("SetPuppetPos() ignored (called while not in puppet mode)\n");
        return;
    }
    behaviours_2F4.puppet_14->SetPuppetPos(pos);
}
}  // namespace navpower

namespace navpower::r8 {

// @func 0x00683BF0 SwappableHeader::EndOffset
int32_t SwappableHeader::EndOffset() const {
    uint32_t base = base_8;
    if (!nativeOrder_0) small2::ByteSwapWordInPlace(&base);
    return static_cast<int32_t>(base + 0x18);
}

// @func 0x006769B8 SwappableHeader::ToggleByteOrder
void SwappableHeader::ToggleByteOrder() {
    nativeOrder_0 = nativeOrder_0 ? 0 : -1;
    small2::ByteSwapWordInPlace(&field_4);
    small2::ByteSwapWordInPlace(&base_8);
    small2::ByteSwapWordInPlace(&field_C);
}

// @func 0x006A2334 RangeSettings::Init
void RangeSettings::Init() {
    range_0 = small2::GetCurrentContextValue() * 2.0f;
    arriveRadius_4 = 0;
    enabled_8 = 1;
    flag_9 = checkFacing_A = 0;
    flag_18 = 0;
    vector_C = small::g_defaultVector;
}

// @func 0x006A2028 SpeedSettings::Init
void SpeedSettings::Init() {
    field_0 = 0;
    speed_4 = small2::GetCurrentContextValue() * 4.0f;
    angle_8 = 135.0f;
}

// @func 0x0065F488 NestedBufferOwner::Release
void NestedBufferOwner::Release() {
    if (nested_8) {
        Memory().Free(nested_8->data_8);
        Memory().Free(nested_8);
    }
    nested_8 = nullptr;
}


// @func 0x00676618 NewBufferOwner
BufferOwnerF2C340* NewBufferOwner() {
    uint32_t category = g_listCategory;
    return new (Memory().Allocate(sizeof(BufferOwnerF2C340), category)) BufferOwnerF2C340(category);
}

// @func 0x0067A68C HeapChain::FreeAll
void HeapChain::FreeAll() {
    for (Node* n = head_C; n;) {
        Node* next = n->next;
        Memory().Free(n);
        --count_14;
        n = next;
    }
    head_C = nullptr;
}

// @func 0x00A77F24 OriginBehavior::TransformAtOrigin
void OriginBehavior::TransformAtOrigin(small3::Mat44& out) const { agent_4->contact_7C.TransformAt(origin_8, out); }

// @func 0x006BAD90 AgentFilter::Accepts
bool AgentFilter::Accepts(const small3::Filterable& o) const {
    if (override_14) return override_14->Accepts(o);
    return small3::AgentAccepts(o, *holder_8->agent_4);
}


// @func 0x0066BF7C ChainOwner::Clear
void ChainOwner::Clear() { chain_4.FreeAll(); }

// @func 0x0062486C BoxVolume::Contains
bool BoxVolume::Contains(const Vec3& p, float margin) const {
    small3::Aabb grown = bounds_C4;
    grown.min = {grown.min.x - margin, grown.min.y - margin, grown.min.z - margin};
    grown.max = {grown.max.x + margin, grown.max.y + margin, grown.max.z + margin};
    return small3::PointInBox(small3::TransformPoint(transform_84, p), grown);
}

// @func 0x00A6D48C BoxVolume::BoundingSphere
small::Vec4 BoxVolume::BoundingSphere() const {
    const Vec3& lo = bounds_C4.min;
    const Vec3& hi = bounds_C4.max;
    const Vec3 center = small3::TransformPoint(
        toWorld_44, {(lo.x + hi.x) * 0.5f, (lo.y + hi.y) * 0.5f, (lo.z + hi.z) * 0.5f});
    const float dx = hi.x - lo.x, dy = hi.y - lo.y, dz = hi.z - lo.z;
    return {center.x, center.y, center.z, std::sqrt(dx * dx + dy * dy + dz * dz) * 0.5f};
}

// @func 0x00624328 BoxVolume::DistanceTo
float BoxVolume::DistanceTo(const Vec3& p) const { return small3::DistanceToBox(small3::TransformPoint(transform_84, p), bounds_C4); }


uint32_t g_quadCategory = 0;

// NOTE: the record initialiser lives next to the Sony audio code in the binary
// (snd::small2::TriQuad::Init); it is shared here.
// @func 0x006CBB6C QuadRecordOwner::Init
void QuadRecordOwner::Init() {
    field_4 = 0;
    auto* quad = static_cast<snd::small2::TriQuad*>(Memory().Allocate(sizeof(snd::small2::TriQuad), g_quadCategory));
    quad->Init();
    record_0 = quad;
}

// @func 0x00615594 SwappableHeader2::ToggleByteOrder
void SwappableHeader2::ToggleByteOrder() {
    nativeOrder_0 = nativeOrder_0 ? 0 : -1;
    small2::ByteSwapWordInPlace(&field_4);
    small2::ByteSwapWordInPlace(&field_8);
}

}  // namespace navpower::r8

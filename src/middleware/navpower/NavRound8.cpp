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
// @func 0x006CA17C OwnerRef::OwnerValue
uint32_t OwnerRef::OwnerValue() const { return owner_BC->value_C; }

// NOTE: this item also holds a following TU static initializer.
// @func 0x0067A37C ReturnZero
uint32_t ReturnZero() { return 0; }

// NOTE: this item also holds a following TU static initializer.
// @func 0x006A1E10 ScaledContextValue
void ScaledContextValue(float* out) { *out = small2::GetCurrentContextValue() * 20.0f; }

uint32_t g_listCategory = 0;





// @func 0x006CB74C ClampRepulsorType
int32_t ClampRepulsorType(int32_t type) {
    if (static_cast<uint32_t>(type) > 15) {
        async::ReportError("RepulsorType value of %d outside of valid range from %d to %d\n", type, 0, 15);
        return 15;
    }
    return type;
}

uint32_t g_rangeCategory = 0;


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

// @func 0x00615594 SwappableHeader2::ToggleByteOrder
void SwappableHeader2::ToggleByteOrder() {
    nativeOrder_0 = nativeOrder_0 ? 0 : -1;
    small2::ByteSwapWordInPlace(&field_4);
    small2::ByteSwapWordInPlace(&field_8);
}

}  // namespace navpower::r8

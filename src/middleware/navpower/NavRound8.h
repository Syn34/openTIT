// NavPower (bfx) round 8 helpers: small members whose items also carry a TU static
// initializer, plus a few accessors. Structs only declare what these functions touch.
#pragma once

#include <cstdint>

#include "middleware/navpower/NavMemory.h"
#include "middleware/navpower/NavSmall2.h"
#include "middleware/navpower/NavSmall3.h"

namespace navpower::r8 {

using small::Vec3;

// Global memory manager (first member of the NavPower system object).
mem::MemoryManager& Memory();

// Averages a per-frame accumulator over 30-frame windows.
struct FrameAverage {
    int32_t frames_A0;
    uint8_t pad_A4[8];
    int32_t accumulated_AC;
    float average_B0;
    void Tick();
};

struct OwnerInfo {
    uint8_t pad[0xC];
    uint32_t value_C;
};
struct OwnerRef {
    uint8_t pad[0xBC];
    OwnerInfo* owner_BC;
    uint32_t OwnerValue() const;
};

uint32_t ReturnZero();

// Table of 64-byte entries whose accumulators (+0x20..+0x38) are cleared together.
struct AccumulatorTable {
    struct Entry {
        uint8_t pad[0x20];
        uint32_t sums[7];
        uint8_t pad2[4];
    };
    uint32_t field_0;
    Entry* entries_4;
    int32_t count_8;
    uint32_t dirty_C;
    void ResetAll();
};

void ScaledContextValue(float* out);  // current context value * 20

// Object positioned relative to a frame: local position at +0x24, frame transform at
// frame->+0x3C.
struct FrameObject {
    uint8_t pad[0x3C];
    small3::Mat44 transform_3C;
};
struct FrameHolder {
    FrameObject* frame;
};
struct FramedPoint {
    uint8_t pad[8];
    FrameHolder* holder_8;
    uint8_t pad2[0x18];
    Vec3 local_24;
    bool WorldPosition(Vec3* out) const;
};

// 0x1C-byte list header allocated from the NavPower heap under the current category.
struct ListHeader {
    uint32_t field_0, field_4, field_8;
    uint32_t category_C;
    uint32_t field_10, field_14, field_18;
};
extern uint32_t g_listCategory;  // 0x011ADD88
ListHeader* NewListHeader();


// ---- batch 2 ----
struct ChildHolder20 {
    uint8_t pad[0x20];
    small3::VirtualObject* child_20;
    void ReleaseChild();
};
struct ChildHolder1C {
    uint8_t pad[0x1C];
    small3::VirtualObject* child_1C;
    void ReleaseAndClear();
};
struct IdOwner {
    uint8_t pad[0xB0];
    small2::SubIdBlock ids_B0;
    void AssignIds();
};

// Motion state of an agent (+0x7C): target mode plus flag fields.
struct MotionState {
    small3::TransformHolder holder;
    small2::TargetMode target;
    small::SimpleFields flags;
};
struct MotionAgent {
    uint8_t pad[0x7C];
    MotionState motion_7C;
};
// Behaviours keep their agent at +8 (BehaviorA) or +4 (BehaviorB) and forward to it.
struct BehaviorA {
    void* vtable_0;
    uint32_t field_4;
    MotionAgent* agent_8;
    void SetDirectionTarget(const Vec3& d);
    void SetPointTarget(const Vec3& p);
    void SetFlag8();
    void ClearFlag8();
};
struct BehaviorB {
    void* vtable_0;
    MotionAgent* agent_4;
    void SetDirectionTarget(const Vec3& d);
    void SetPointTarget(const Vec3& p);
    void SetFlag8();
    void ClearFlag8();
};

struct ScaledField30 {
    uint8_t pad[0x30];
    float value_30;
    void Refresh();
};

int32_t ClampRepulsorType(int32_t type);  // valid 0..15

extern uint32_t g_rangeCategory;  // 0x011ADD84
struct RangeHolder {
    uint32_t field_0;
    small::RangeRecord range_4;
    void Init();
};

// Small heap objects created by factories (vtables 0x00F2C410 / 0x00F2C470 derive from
// the 0x00F2C440 base).
struct NavObjectF2C410 : small::Base00F2C440 {};
struct NavObjectF2C470 : small::Base00F2C440 {};
NavObjectF2C410* NewObjectF2C410();
NavObjectF2C470* NewObjectF2C470();

struct CountedObjectF2C428 {  // vtable 0x00F2C428, 0x14 bytes
    struct Entry {
        void* block;  // heap block owned by the entry
        uint32_t extra;
    };
    void* vtable_0;
    Entry* entries_4;  // heap array {data, count, capacity}
    int32_t count_8;
    int32_t capacity_C;
    uint32_t refCount_10;
};
CountedObjectF2C428* NewCountedObject();

struct TaskObjectF2C4B8 {  // vtable 0x00F2C4B8, 0x18 bytes
    void* vtable_0;
    uint8_t active_4;
    uint32_t field_8;
    void* taskset_C;  // SPURS task set (shut down and joined before it is freed)
    void* buffer_10;
    int32_t id_14;

    // Stops the object: releases the task set and the buffer (base part reset).
    // NOTE: the port has no SPURS; the original's shutdown/join calls have no counterpart.
    void Shutdown();
};
void DeleteTaskObject(TaskObjectF2C4B8* object);
TaskObjectF2C4B8* NewTaskObject();

// Owner of one heap buffer {data, count, capacity} at +4 (vtables 0x00F2C340, 0x00F2C2C0).
struct HeapBuffer {
    void* data;
    uint32_t count;
    uint32_t capacity;
    void Release();
};
struct BufferOwnerF2C340 {
    explicit BufferOwnerF2C340(uint32_t category) : category_10(category) {}
    virtual ~BufferOwnerF2C340();
    static void operator delete(void* p) { small::FreeNavObject(p); }
    HeapBuffer buffer_4 = {nullptr, 0, 0};
    uint32_t category_10;
    uint8_t flag_14 = 0, flag_15 = 0;
};
BufferOwnerF2C340* NewBufferOwner();  // allocated under g_listCategory
struct BufferOwnerF2C2C0 {
    virtual ~BufferOwnerF2C2C0();
    static void operator delete(void* p) { small::FreeNavObject(p); }
    HeapBuffer buffer_4;
};
// Adds an array of weak proxies (+0x18) that it lets go of on destruction (vtable 0x00F2C2A8).
struct ProxyBufferOwner : BufferOwnerF2C2C0 {
    struct Proxy {
        void* target;
        int32_t holders;
    };
    ~ProxyBufferOwner() override;
    uint32_t pad_10[2];
    Proxy** proxies_18 = nullptr;
    int32_t proxyCount_1C = 0;
    int32_t proxyCapacity_20 = 0;
};

// Mover puppet mode (mode 4 at +0x2F4); the client motion delegate sits at +0x308.
struct PuppetDelegate {
    virtual void Slot0() {}
    // slots 22 / 23 of the delegate's vtable
    virtual void SetPuppetPos(const Vec3& pos) = 0;
    virtual void SetPuppetRot(const small::Vec4& rot) = 0;
};
struct PuppetMover {
    int32_t mode_2F4;
    PuppetDelegate* delegate_308;
    void SetPuppetRot(const small::Vec4& rot);
    void SetPuppetPos(const Vec3& pos);
};

// Serialized header whose words may be stored byte-swapped: word 0 marks the byte order.
struct SwappableHeader {
    int32_t nativeOrder_0;
    uint32_t field_4;
    uint32_t base_8;
    uint32_t field_C;
    int32_t EndOffset() const;  // base (in native order) + 0x18
    void ToggleByteOrder();
};

struct RangeSettings {
    float range_0;
    uint32_t field_4;
    uint8_t enabled_8, flag_9, flag_A;
    Vec3 vector_C;
    uint8_t flag_18;
    void Init();  // range = 2 * context value, vector = default
};
struct SpeedSettings {
    uint32_t field_0;
    float speed_4;   // 4 * context value
    float angle_8;   // 135 degrees
    void Init();
};

struct NestedBuffer {
    uint32_t field_0, field_4;
    void* data_8;
};
struct NestedBufferOwner {
    uint32_t field_0, field_4;
    NestedBuffer* nested_8;
    void Release();
};


// Singly linked chain of heap nodes (link in the first word) with a node count.
struct HeapChain {
    struct Node {
        Node* next;
    };
    uint8_t pad[0xC];
    Node* head_C;
    uint32_t field_10;
    uint32_t count_14;
    void FreeAll();
};

// Behaviour with its agent at +4 and a local origin at +8.
struct OriginBehavior {
    void* vtable_0;
    MotionAgent* agent_4;
    Vec3 origin_8;
    void TransformAtOrigin(small3::Mat44& out) const;
};

// Filter that defers to an installed override (slot 10) or else to the owner's agent rules.
struct FilterOverride {
    virtual void Slot0() = 0;
    virtual void Slot1() = 0;
    virtual void Slot2() = 0;
    virtual void Slot3() = 0;
    virtual void Slot4() = 0;
    virtual void Slot5() = 0;
    virtual void Slot6() = 0;
    virtual void Slot7() = 0;
    virtual void Slot8() = 0;
    virtual void Slot9() = 0;
    virtual bool Accepts(const small3::Filterable& o) = 0;
};
struct AgentHolder {
    uint32_t field_0;
    small3::QueryAgent* agent_4;
};
struct AgentFilter {
    uint8_t pad[8];
    AgentHolder* holder_8;
    uint8_t pad2[8];
    FilterOverride* override_14;
    bool Accepts(const small3::Filterable& o) const;
};


struct ChainOwner {
    uint32_t field_0;
    HeapChain chain_4;
    void Clear();
};

// Box volume with its own transform (+0x84) and local bounds (+0xC4).
struct BoxVolume {
    uint8_t pad[0x44];
    small3::Mat44 toWorld_44;    // box frame -> world
    small3::Mat44 transform_84;  // world -> box frame
    small3::Aabb bounds_C4;
    float DistanceTo(const Vec3& p) const;
    // World-space bounding sphere: (center, radius) with radius = half the box diagonal.
    small::Vec4 BoundingSphere() const;
    bool Contains(const Vec3& p, float margin) const;  // box grown by margin on every side
};


// Owner of one heap-allocated 0x30-byte quad record (category g_quadCategory).
extern uint32_t g_quadCategory;  // 0x011AED74
struct QuadRecordOwner {
    void* record_0;
    uint32_t field_4;
    void Init();
};

// Two-word variant of SwappableHeader.
struct SwappableHeader2 {
    int32_t nativeOrder_0;
    uint32_t field_4;
    uint32_t field_8;
    void ToggleByteOrder();
};

}  // namespace navpower::r8

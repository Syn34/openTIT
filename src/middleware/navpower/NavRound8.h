// NavPower (bfx) round 8 helpers: small members whose items also carry a TU static
// initializer, plus a few accessors. Structs only declare what these functions touch.
#pragma once

#include <cstdint>

#include "middleware/navpower/NavMemory.h"
#include "middleware/navpower/NavNodePool.h"
#include "middleware/navpower/NavSmall2.h"
#include "middleware/navpower/NavSmall3.h"

namespace navpower::r23 { struct BehaviourAgent; }

namespace navpower::r8 {

using small::Vec3;

// Global memory manager (first member of the NavPower system object).
mem::MemoryManager& Memory();

// Averages a per-frame accumulator over 30-frame windows.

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


void ScaledContextValue(float* out);  // current context value * 20

// 0x1C-byte list header allocated from the NavPower heap under the current category.
extern uint32_t g_listCategory;  // 0x011ADD88


// ---- batch 2 ----
// Behaviours reach the agent's surface contact (agent +0x7C) through these pointers.
using MotionAgent = r23::BehaviourAgent;
int32_t ClampRepulsorType(int32_t type);  // valid 0..15

extern uint32_t g_rangeCategory;  // 0x011ADD84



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
    float arriveRadius_4;  // when > 0: being this close to the goal counts as arrived
    uint8_t enabled_8, flag_9;
    uint8_t checkFacing_A;  // arriving also needs the facing to match vector_C
    Vec3 vector_C;          // facing wanted at the goal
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
    small3::Aabb WorldBounds() const;  // world-space bounds of the transformed box
};


// Owner of one heap-allocated 0x30-byte quad record (category g_quadCategory).
extern uint32_t g_quadCategory;  // 0x011AED74

// Two-word variant of SwappableHeader.
struct SwappableHeader2 {
    int32_t nativeOrder_0;
    uint32_t field_4;
    uint32_t field_8;
    void ToggleByteOrder();
};

}  // namespace navpower::r8

// NavPower helpers ported in round 13: owned heap blocks, resizable record buffers,
// optional-object release and small accessors.
#pragma once

#include <cstdint>

#include "middleware/navpower/NavRound8.h"
#include "middleware/navpower/NavSmall.h"
#include "middleware/navpower/NavSmall2.h"

namespace navpower::r13 {

// Heap block that may or may not be owned by its holder.
struct OwnedBlock {
    void* data_0;
    uint32_t size_4;
    bool owned_8;
    // Frees the block when owned, then forgets it.
    void Release();
};

// Buffer of 40-byte records that only grows: Reserve drops the old storage (contents are
// not kept) when more than the current capacity is needed.
struct RecordBuffer40 {
    void* data_0;
    uint32_t pad_4;
    int32_t capacity_8;
    void Reserve(int32_t count);
};

// Object with a virtual "destroy" in vtable slot 1.
struct Destroyable {
    virtual void Slot0() {}
    virtual void Destroy() = 0;
};
void DestroyIfSet(Destroyable* object);

// Ring of nodes linked through next_14, each pointing at an entry whose field_18 is a
// signed state: true when every entry of the ring is non-negative.
struct RingEntry {
    uint8_t pad_0[0x18];
    int32_t state_18;
};
struct RingNode {
    uint8_t pad_0[8];
    RingEntry* entry_8;
    uint8_t pad_C[8];
    RingNode* next_14;
};
struct RingOwner {
    uint8_t pad_0[8];
    RingNode* head_8;
    bool AllEntriesNonNegative() const;
};

// Accessor of an owner's sub-object payload (+0x24 of the object at +0x2C).
struct Sub2C {
    uint8_t pad_0[0x24];
    uint8_t payload_24[1];
};
struct Sub2COwner {
    uint8_t pad_0[0x2C];
    Sub2C* sub_2C;
    uint8_t* Payload() const;
};

void ClearWord(uint32_t* word);

// Mover custom-link mode (mode 3 at +0x2F4): the link traversal behaviour at +0x300
// receives client supplied link positions/rotations.
struct CustomLinkBehavior {
    virtual void Slot0() {}
    // slots 26 / 27 / 29 of the behaviour's vtable
    virtual void SetCustomLinkPos(const small::Vec3& pos) = 0;
    virtual void SetCustomLinkRot(const small::Vec4& rot) = 0;
    virtual bool IsInCustomLink() = 0;
    // slot 30: leave custom-link mode through the default jump (speed may be null)
    virtual void SwapToDefaultJump(const float* initialSpeed) = 0;
};
struct CustomLinkTune {
    uint8_t pad_0[0x94];
    bool keepSpeedOnJumpSwap_94;  // NOTE: name guessed from use
};
// Upper bound for a client supplied jump speed. NOTE: 0x011AE7BC +0x0C
extern float g_maxDefaultJumpSpeed;
struct CustomLinkMover {
    int32_t mode_2F4;
    CustomLinkBehavior* behavior_300;
    const CustomLinkTune* tune_13C;
    small::Vec3 velocity_440;
    void SetCustomLinkRot(const small::Vec4& rot);
    void SetCustomLinkPos(const small::Vec3& pos);
    void SwapToDefaultJump(const float* initialSpeed);
};

// Pair of heap arrays released together (second one first).
struct HeapBufferPair {
    r8::HeapBuffer first_0;
    uint32_t pad_C;
    r8::HeapBuffer second_10;
    void Release();
};

// 0x18-byte serialized record led by a swappable header.
struct SwappableRecord18 {
    r8::SwappableHeader header;
    uint32_t extra_10[2];
};
// Copies the record and brings the copy into native byte order.
void CopyInNativeOrder(const SwappableRecord18* src, SwappableRecord18* dst);

// Distance from p to the segment a-b (the parameter is clamped to the segment; a tiny
// epsilon keeps degenerate segments finite).
float DistancePointToSegment(const small::Vec3& p, const small::Vec3& a, const small::Vec3& b);
struct Segment {
    small::Vec3 a, b;
};
float SqDistancePointToSegment(const small::Vec3& p, const Segment& seg);
float DistancePointToSegment(const small::Vec3& p, const Segment& seg);
// Closest point of segment a-b to p. Returns 8 when it is the start point, 4 when it is the
// end point, 0 when it lies inside the segment.
int32_t ClosestPointOnSegmentClassified(const small::Vec3& p, const small::Vec3& a, const small::Vec3& b,
                                        small::Vec3* out);
// axis * dot(v, axis) + dot(v, axis x c) * (axis x d): re-expresses v in the frame spanned
// by the axis and the two cross products (NOTE: used to carry vectors between link frames).
small::Vec3 ReframeAroundAxis(const small::Vec3& v, const small::Vec3& axis, const small::Vec3& c,
                              const small::Vec3& d);

// Plane {normal, d}: true when p lies on the inner side (dot(p, n) - d >= -tolerance) of
// every plane.
struct Plane {
    small::Vec3 normal;
    float d;
};
bool InsideAllPlanes(const small::Vec3& p, const Plane* planes, int32_t count, float tolerance);

// Nav area polygon: vertices of 0x18 bytes from +0x3C; bits 24..30 of word +0x2C give the
// index of the third vertex used for the face normal.
struct AreaVertex {
    small::Vec3 pos;
    uint8_t pad_C[0xC];
};
struct AreaPolygon {
    uint8_t pad_0[0x10];
    small::Vec3 center_10;
    uint8_t pad_1C[0x28 - 0x1C];
    uint32_t vertexCount_28;  // low 7 bits
    uint32_t packed_2C;
    uint8_t pad_30[0xC];
    AreaVertex vertices_3C[3];
    small::Vec3 ComputeNormal() const;  // unit normal of (v1 - v0) x (vk - v0), zero if degenerate
    void Transform(const small3::Mat44& m);  // center and every vertex
    // Index of the vertex farthest from the line through the polygon (FarthestPointFromLine).
    int32_t FarthestVertexFromLine() const;
};

// Optional convex region bounded by three planes (+0x14), active when the flag at +0 is set.
struct PlaneRegion {
    bool enabled_0;
    uint8_t pad_1[0x13];
    Plane planes_14[3];
    // True when the region is active and `p` lies outside it.
    bool Excludes(const small::Vec3& p, float tolerance) const;
};

// Countdown timers plus a cached speed: Tick lowers both timers by dt (clamped at zero) and
// refreshes the speed from the owning mover (scale * |velocity|).
struct MoverRef {
    uint8_t pad_0[0x2BC];
    float speedScale_2BC;
    uint8_t pad_2C0[0x440 - 0x2C0];
    small::Vec3 velocity_440;
};
struct MoverRefHolder {
    MoverRef* mover_0;
};
struct CooldownState {
    float timerA_0;
    float timerB_4;
    uint8_t pad_8[4];
    float speed_C;
    uint8_t pad_10[8];
    MoverRefHolder* holder_18;
    void Tick(float dt);
};

// Heap objects (derived from the empty base F2C190) owning one heap array and one extra
// heap block; their deleting destructors free both and then the object.
struct BufferAndBlockF2C138 : small::Base00F2C190 {
    r8::HeapBuffer buffer_4;
    uint8_t pad_10[0x24 - 0x10];
    void* block_24;
    ~BufferAndBlockF2C138() override;
    static void operator delete(void* p) { small::FreeNavObject(p); }
};
struct BufferAndBlockF2C568 : small::Base00F2C190 {
    r8::HeapBuffer buffer_4;
    uint8_t pad_10[0x20 - 0x10];
    void* block_20;
    ~BufferAndBlockF2C568() override;
    static void operator delete(void* p) { small::FreeNavObject(p); }
};

// Change-detecting parameter cache: Update stores a new key and bumps the serial only when
// it differs from the cached one.
struct ParamKey {
    uint32_t words[4];
    uint8_t flag_10;
    float values_14[3];
};
struct ParamCache {
    int32_t serial_0;
    uint8_t pad_4[0x10];
    ParamKey cached_14;
    int32_t keySerial_34;
    void Update(const ParamKey& key);
};

// Aligned allocation through the installed allocator callback: alignment 1 << (flags & 31)
// (at least 8); flag 0x40 zero-fills. The requested size and the alignment padding are
// stored in the two words before the returned block.
using AllocFn = void* (*)(int32_t size, int32_t userData);
extern AllocFn g_alignedAllocFn;     // NOTE: 0x00F8E328
extern int32_t g_alignedAllocUser;   // NOTE: 0x011D8858
void* AlignedAlloc(uint32_t size, uint32_t flags);

// Owner of a singly linked chain of heap children (linked through +0x14, destroyed through
// their virtual deleting destructor) and one heap array.
struct ChainChild {
    virtual void Slot0() {}
    virtual void Destroy() = 0;  // deleting destructor
    uint8_t pad_4[0x10];
    ChainChild* next_14;
};
struct ChildChainOwner {
    uint32_t pad_0;
    r8::HeapBuffer buffer_4;
    uint8_t pad_10[4];
    ChainChild* first_14;
    // delete-expression of the owner: destroys the chain and the array, then frees it.
    static void Delete(ChildChainOwner* owner);
};

// Three heap arrays released together (last first).
struct HeapBufferTriple {
    r8::HeapBuffer first_0;
    uint32_t pad_C;
    r8::HeapBuffer second_10;
    uint32_t pad_1C;
    r8::HeapBuffer third_20;
    void Release();
};

// Unit vector of an axis direction: 0 +X, 1 +Y, 2 +Z, 3 -X, 4 -Y, 5 -Z (others: +Z).
small::Vec3 AxisDirection(uint32_t index);

// Segment a-b clipped against the planes (inside: dot(p, n) >= d), skipping plane
// `skipIndex`: true when part of the segment survives every plane.
bool SegmentInsidePlanes(const small::Vec3& a, const small::Vec3& b, const Plane* planes, int32_t count,
                         int32_t skipIndex);

// Word array owner built as a copy of another word array.
struct WordArray {
    const uint32_t* words;
    int32_t count;
};
extern uint32_t g_wordArrayCategory;  // NOTE: 0x011AD23C, default allocation category
struct CopiedWordArray : r8::BufferOwnerF2C2C0 {
    uint32_t category_10;
    uint8_t flag_14;
    explicit CopiedWordArray(const WordArray& src);
};

// Array of {heap block, value} pairs that owns the blocks (derived from empty base F2C440).
struct EmptyBaseF2C440 {
    virtual ~EmptyBaseF2C440() = default;
};
struct OwnedBlockArray : EmptyBaseF2C440 {
    struct Entry {
        void* block;
        uint32_t value;
    };
    r8::HeapBuffer entries_4;  // Entry elements
    ~OwnedBlockArray() override;
};

// Index (>= 2) of the point farthest from the line through points[0] and points[1];
// 0 when there are only two points.
int32_t FarthestPointFromLine(const small::Vec3* points, int32_t count);

// Mover position query covering the custom-link and puppet modes.
struct PuppetPositionSource {
    virtual void Slot0() {}
    virtual small::Vec3 GetPosition() = 0;  // slot 7 of the original vtable
};
struct LinkTraversal {
    uint8_t pad_0[0x10];
    small::Vec3 pos_10;
};
struct PositionedMover {
    uint8_t pad_0[0x14C];
    small::Vec3 pos_14C;
    uint8_t pad_158[0x198 - 0x158];
    LinkTraversal* link_198;
    uint8_t pad_19C[0x2F4 - 0x19C];
    int32_t mode_2F4;
    uint8_t pad_2F8[0x308 - 0x2F8];
    PuppetPositionSource* puppet_308;
};
// Mover view for the linked-position query (vtable 0x00F2C6E8 slot 6).
struct LinkedPositionMover {
    small2::LinkedPosition linked_148;
    int32_t mode_2F4;
    // False in puppet mode; otherwise the linked position, when there is one.
    bool TryGetLinkedPosition(small::Vec3* out) const;
};

// Current position of a mover (the default vector for no mover).
small::Vec3 MoverGetPos(PositionedMover* mover);

// Objects whose destructors only release their heap-array members.
struct EmptyBaseF2C750 {
    virtual ~EmptyBaseF2C750() = default;
};
struct BufferPairF2C740 : EmptyBaseF2C750 {
    r8::HeapBuffer first_4;
    uint32_t pad_10;
    r8::HeapBuffer second_14;
    ~BufferPairF2C740() override;
    static void operator delete(void* p) { small::FreeNavObject(p); }
};
struct TwinBufferOwners {
    uint8_t pad_0[0xBB8];
    r8::BufferOwnerF2C2C0 first_BB8{};
    uint8_t pad[4];
    r8::BufferOwnerF2C2C0 second_BD0{};
    ~TwinBufferOwners();
};

// True when a resource header (read in the other byte order when `foreignOrder`) carries
// a supported format version (0x25 or 0x26).
bool IsSupportedResourceVersion(bool foreignOrder, const r8::SwappableHeader2& header);

// Releases and frees an owned buffer triple, clearing the slot.
void DestroyHeapBufferTriple(HeapBufferTriple** slot);

// Behaviour whose origin comes from a virtual query (slot 7) instead of a stored field.
struct VirtualOriginBehavior {
    virtual ~VirtualOriginBehavior() = default;
    virtual small::Vec3 Origin() const = 0;
    r8::MotionAgent* agent_4 = nullptr;
    void TransformAtOrigin(small3::Mat44& out) const;
};

// Behaviour that filters objects with its owner's agent rules (vtable 0x00F2C8D8 slot 10).
struct AgentRuleBehavior {
    const r8::AgentHolder* holder_4;
    bool Accepts(const small3::Filterable& o) const;
};

// Small helper object (vtable 0x00F2C950) created on demand at owner +0x60.
// NOTE: its two words are only ever zero-initialised here.
struct LazyPairF2C950 : small::Base00F2C960 {
    uint32_t field_4 = 0;
    uint32_t field_8 = 0;
    static void operator delete(void* p) { small::FreeNavObject(p); }
};
struct LazyPairOwner {
    uint8_t pad_0[0x60];
    LazyPairF2C950* pair_60;
};
// Creates the owner's helper object the first time it is needed; null owners are ignored.
void EnsureLazyPair(LazyPairOwner* owner);

}  // namespace navpower::r13

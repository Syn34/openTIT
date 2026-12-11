// Further small NavPower (bfx) helpers (round 7): list unlinking into free pools,
// reference replacement, polygon vertex queries, guarded virtual calls, record
// initialisers and a 3x3 vector transform.
// NOTE: original names are not in the binary; structs are named by role and only declare
// the members these helpers touch. Unknown fields keep their original offset in the name.
#pragma once

#include <cstdint>
#include <mutex>

#include "middleware/navpower/NavSmall.h"

namespace navpower::small3 {

using small::Vec3;

// Generic polymorphic object reached through a pointer that may be null.
struct VirtualObject {
    virtual void Slot0() = 0;
    virtual void Slot1() = 0;
    virtual void Slot2() = 0;
};
void CallSlot1IfPresent(VirtualObject* obj);
void CallSlot2IfPresent(VirtualObject* obj);

// Object with an optional plain callback at +0x1C that receives the object itself.
struct SelfCallback {
    void (*callback_1C)(SelfCallback* self);
    void Invoke();
};

// Query forwarded to an installed handler (+0x60) with its user data (+0x6C);
// without a handler the answer is 0.
struct QueryHook {
    void (*handler_60)(void* user, uint32_t* out);
    void* user_6C;
    void Query(uint32_t* out) const;
};

// Owner of an optional "listener" object at +0x2F8 (vtable slot 27 receives a target).
// NOTE: SetTarget is vtable slot 27 in the original; earlier slots are not modelled.
struct TargetListener {
    virtual void SetTarget(void* target) = 0;
};
struct ListenerOwner {
    TargetListener* listener_2F8;
    void NotifyTarget(void* target);
};

// Pair of {a,b} references to nodes; occurrences of a node are replaced by its successor.
struct NodeRefPair {
    void* a;
    void* b;
};
struct NodeRefArray {
    NodeRefPair* items;
    int32_t count;
};
struct ReplaceableNode {
    void* replacement_14;
    void ReplaceIn(NodeRefArray& refs);
};

// Doubly linked node {next, prev}; when unlinked it is pushed on its pool's free list.
struct PoolNode {
    PoolNode* next;
    PoolNode* prev;
};
struct NodePool {
    PoolNode* freeList_10;
};
// List whose head sits at +0 and pool at +0xC (nodes flag "free" in word +0x18, bit 26).
struct NodeListA {
    PoolNode* head;
    NodePool* pool_C;
    void Release(PoolNode* node, uint32_t* nodeFlags);
};
// List whose head sits at +4 and pool at +0x10 (nodes flag "free" in word +0x48, bit 4).
struct NodeListB {
    PoolNode* head_4;
    NodePool* pool_10;
    void Release(PoolNode* node, uint32_t* nodeFlags);
};

// Singly linked chain through +0x28, head at owner+8.
struct ChainItem {
    ChainItem* next_28;
};
struct ChainOwner {
    ChainItem* head_8;
    void Remove(ChainItem* item);
};

// Navigation polygon record: vertex count in the low 7 bits of +0x28, then 24-byte
// vertex entries from +0x38 holding a neighbour id and an edge flag word.
// NOTE: same record as small2::EdgeSet, which views the entries from their flag word.
struct Polygon {
    struct Vertex {
        const Polygon* neighbour;  // 32-bit pointer in the original
        Vec3 position;
        uint32_t flags;  // bits 13..14: edge kind
        uint32_t field_14;
    };
    uint8_t header_0[0x10];
    Vec3 centre_10;
    uint8_t field_1C[0x0C];
    uint32_t header_28;
    uint8_t field_2C[0x0C];
    Vertex vertices_38[1];  // NOTE: inline array in the original
    int Count() const { return static_cast<int>(header_28 & 0x7F); }
    int IndexOfNeighbour(const Polygon* other) const;
    int CountLinkedKind1() const;
    void Translate(const Vec3& d);
};

// Raw sample stored with two of its values converted to centi-units.
struct SampleIn {
    uint32_t w[4];
    uint8_t tag;
    float f14;
    float f18;
};
struct SampleOut {
    uint32_t w[4];
    uint8_t tag;
    int32_t centi14;
    int32_t centi18;
    float weight;
};
void ConvertSample(SampleOut& out, const SampleIn& in, float weight);

// 0x5C-byte record: owner pointer, everything else cleared.
struct OwnedRecord {
    void* owner;
    uint32_t words_4[6];
    uint32_t field_1C;
    uint8_t flag_20;
    uint32_t words_24[13];
    uint32_t field_58;
    void Init(void* ownerPtr);
};

// Row-major 3x4 matrix (rows 16 bytes apart); returns v * M.
struct Mat34 {
    float m[3][4];
};
Vec3 TransformByRows(const Mat34& m, const Vec3& v);

// Two 16-byte lanes of `a` with the last component cleared, two copies of `b`, then zero.
struct LaneQuad {
    float v[4];
};
struct LanePack {
    LaneQuad a0, a1, b0, b1, zero;
};
void PackLanes(LanePack& out, const LaneQuad& a, const LaneQuad& b);

// Text output stream: slot 0 writes `length` bytes.
struct TextSink {
    virtual void Write(const char* text, int length) = 0;
    void WriteString(const char* text);
};

// Polygon + vertex index pair ({null, -1} when not found).
struct PolygonEdgeRef {
    const Polygon* polygon;
    int32_t index;
};
PolygonEdgeRef FindEdgeTo(const Polygon* polygon, const Polygon* neighbour);
PolygonEdgeRef OppositeEdge(const PolygonEdgeRef& edge);  // same edge seen from the neighbour

// Stack of variable-sized blocks {header, size, payload...}; popping one moves the
// write cursor to the end of the new top block.
struct SizedBlock {
    uint32_t field_0;
    uint32_t size;
};
struct BlockStack {
    uint8_t* cursor_C;
    SizedBlock** blocks_10;
    uint32_t depth_14;
    void Pop();
};

// Three-byte key with a change counter: assigning a different key bumps the counter.
struct VersionedKey {
    uint32_t version_0;
    uint8_t key_38[3];
    uint32_t keyVersion_3C;
    void Set(const uint8_t key[3]);
};

// Affine 4x4 built from three axes and a translation (w = 0,0,0,1).
struct Mat44 {
    float m[4][4];
};
void BuildAffine(Mat44& out, const Vec3& x, const Vec3& y, const Vec3& z, const Vec3& t);

// Cursor over the payload items of the `index`-th section of a section table.
struct Section {
    int32_t itemCount;
    uint8_t header_4[0x10];
    // items follow at +0x14
};
struct SectionEntry {
    uint32_t field_0;
    Section* section;
};
struct SectionTable {
    SectionEntry** entries;
    int32_t count;
};
struct SectionCursor {
    SectionTable* table;
    int32_t index;
    uint8_t* items;
    int32_t itemCount;
    int32_t position;
    void Reset();
};

// True when every slot in the array (at +0x18) holds an object whose first word is set.
struct SlotArray {
    void*** data_18;
    int32_t count_1C;
    bool AllSlotsLive() const;
};

Vec3 TransformPoint(const Mat44& m, const Vec3& p);  // p * rotation rows + row 3

// Object with an optional attachment carrying a local offset (+0x10).
struct Attachment {
    uint8_t header[0x10];
    Vec3 offset_10;
};
struct Placed {
    uint8_t header[0x14];
    Vec3 pos_14;
    uint8_t body[0x14C - 0x20];
    Attachment* attachment_14C;
    Vec3 WorldPosition() const;  // pos + attachment offset (zero without one)
};
struct PlacedRef4 {  // holder with the object at +4, cached position at +8
    uint32_t field_0;
    Placed* object_4;
    Vec3 position_8;
    void UpdatePosition();
};
struct PlacedHolder4 {
    uint32_t field_0;
    Placed* object_4;
};
struct PlacedHolder8 {
    uint32_t field_0[2];
    Placed* object_8;
};
Vec3 WorldPositionOf(const PlacedHolder4& h);
Vec3 WorldPositionOf(const PlacedHolder8& h);

// Agent velocity estimate: 3/4 of its scaled heading (+0x440, scale +0x2BC).
struct HeadingAgent {
    uint8_t header[0x2BC];
    float speedScale_2BC;
    uint8_t body[0x440 - 0x2C0];
    Vec3 heading_440;
};
struct AgentHandle {
    uint8_t header[0x18];
    HeadingAgent** agent_18;
};
Vec3 DampedHeading(const AgentHandle& h);

// Position setter forwarded to an optional controller (slot 16) or stored at +0x48.
struct PositionController {
    virtual void SetPosition(const Vec3& p) = 0;  // NOTE: slot 16 in the original
};
struct ControlledPosition {
    uint8_t header[0x14];
    PositionController* controller_14;
    uint8_t body[0x48 - 0x18];
    Vec3 position_48;
    void SetPosition(const Vec3& p);
};

// Position query answered by an optional callback (+0x68, user data +0x6C), else +0x10.
struct PositionSource {
    uint8_t header[0x10];
    Vec3 position_10;
    uint8_t body[0x68 - 0x1C];
    void (*query_68)(Vec3* out, void* user);
    void* user_6C;
    Vec3 Position() const;
};

// Axis-aligned box {min, max}.
struct Aabb {
    Vec3 min;
    Vec3 max;
};
bool PointInBox(const Vec3& p, const Aabb& box);

// Array (at +4) of {object, done} pairs: true while some live object is not done.
struct PendingPair {
    void* object;
    uint8_t done;
};
struct PendingList {
    uint32_t field_0;
    PendingPair* data_4;
    int32_t count_8;
    bool AnyPending() const;
};

// Swaps the byte order of three consecutive 32-bit values in place.
void SwapEndian3x32(uint8_t bytes[12]);

// Debug colour from flag bits: bit0 red, bit1 green, bit2 blue, bit3 half intensity.
struct Rgba {
    float r, g, b, a;
};
Rgba DebugColorFromFlags(uint32_t flags);

// Open-addressing map of (key, value) pairs; keys of -1 mark empty buckets.
struct PairHashMap {
    struct Bucket {
        int32_t key;
        int32_t value;
    };
    Bucket* buckets;
    int32_t field_4;  // negative when the storage is not owned
    uint32_t mask;
    uint32_t Find(int32_t key, int32_t value) const;  // bucket index, or mask+1
    void ReleaseStorage();
};
// Allocator object used for the map storage (a global object in the original).
struct BlockAllocator {
    virtual void Slot0() = 0;
    virtual void Slot1() = 0;
    virtual void* Allocate(int size) = 0;
    virtual void Free(void* p, int size) = 0;
};
void SetMapAllocator(BlockAllocator* allocator);
BlockAllocator* GetMapAllocator();

// Quaternions stored scalar first {w, x, y, z}.
struct QuatWxyz {
    float w, x, y, z;
};
QuatWxyz QuatMultiply(const QuatWxyz& a, const QuatWxyz& b);
void QuatNormalize(QuatWxyz& q);  // falls back to identity for a zero quaternion
// Rigid transform (rows = rotated axes, row 3 = translation) from a rotation and offset.
void BuildTransform(Mat44& out, const QuatWxyz& q, const Vec3& t);
// Bounding box of the eight transformed corners of `box`.
Aabb TransformAabb(const Aabb& box, const Mat44& m);
// Plane n.p = d.
struct PlaneEq {
    Vec3 normal;
    float d;
};
// The six inward-facing planes of `box` placed by `m` (axis 0 min, axis 0 max, axis 1 ...).
void BuildBoxPlanes(const Aabb& box, const Mat44& m, PlaneEq out[6]);

// Behaviour objects that defer to an optional "override" object at +0x14.
struct BehaviourOverride {
    virtual Vec3 Position() const = 0;        // NOTE: slot 15 in the original
    virtual void QueryMode(int32_t* out) = 0;  // NOTE: slot 18 in the original
};
struct BehaviourOwner {
    uint8_t header[0xBC];
    float urgency_BC;
};
struct DeferringBehaviour {
    uint8_t header[0x0C];
    BehaviourOwner* owner_C;
    uint8_t field_10[4];
    BehaviourOverride* override_14;
    Vec3 position_18;
    Vec3 Position() const;
    void QueryMode(int32_t* out) const;  // writes 2 when the owner is urgent
};

// Mover with optional sub-objects deciding "is moving fast" and "current goal".
struct GoalInfo {
    uint32_t field_0;
    uint32_t field_4;
    Vec3 point;
};
struct MoverPolicy {
    virtual bool GetGoal(GoalInfo* out) = 0;  // NOTE: slot 17 in the original
    virtual bool IsFast() = 0;                // NOTE: slot 23 in the original
};
struct PolicyMover {
    uint8_t header[0x2D8];
    float speed_2D8;
    uint8_t field_2DC[0x2FC - 0x2DC];
    MoverPolicy* speedPolicy_2FC;
    uint8_t field_300[0x0C];
    MoverPolicy* goalPolicy_30C;
    bool IsFast() const;
    bool GetGoal(GoalInfo* out) const;
};

// Two segments are "the same" when both endpoint pairs lie within `tolerance`.
struct Segment {
    Vec3 p0, p1;
};
bool SegmentsCoincide(const Segment& a, const Segment& b, float tolerance);

// Object carrying a 4x4 transform at +0x90; produces a copy with a new origin.
struct TransformHolder {
    uint8_t header[0x90];
    Mat44 transform_90;
    void TransformAt(const Vec3& origin, Mat44& out) const;
};

// Moves the matrix origin along its own axes by `v` (row 3 += v * rows 0..2).
void TranslateLocal(Mat44& m, const Vec3& v);

// Squared distance from a point to an axis-aligned box (0 inside).
float DistanceSqToBox(const Vec3& p, const Aabb& box);

// Pointer vectors whose removals are counted in the system statistics.
struct PtrVector {
    void** data;
    int32_t count;
    void RemoveAll(void* value);  // removes every occurrence
};
struct RegistryA {
    uint8_t header[0x18];
    PtrVector items_18;
    void Unregister(void* item);
};
struct RegistryB {
    uint8_t header[0x08];
    PtrVector items_8;
    void Unregister(void* item);
};
int32_t RegisteredCountA();  // NOTE: original: system->sub_8->sub_C->field_28
int32_t RegisteredCountB();  // NOTE: original: system->sub_8->sub_C->field_24

// Intrusive reference: the referenced object counts references in units of 0x100 in
// its word +4 (the low byte holds flags). Copies happen under the system lock.
struct RefCounted {
    uint32_t field_0;
    uint32_t refsAndFlags;
};
struct SharedRef {
    RefCounted* object;
    void Assign(const SharedRef& src);  // NOTE: does not release the previous object
};
void SetSystemLock(std::mutex* lock);  // null = no locking (system without a mutex)
std::mutex* GetSystemLock();

// Layer/flag filtering of navigation objects.
struct Filterable {
    uint8_t header[0x24];
    uint32_t includeBits_24;
    uint32_t flags_28;  // bit 29: exclusion bits at +0x2E apply
    uint16_t field_2C;
    uint16_t excludeBits_2E;
};
// mode 0: reject when any exclusion bit is present; otherwise reject when all are.
bool PassesFilter(const Filterable& o, int32_t mode, uint32_t exclusion, uint32_t inclusion);
struct FilterSpec {  // embedded at +0x4C of its owner
    int32_t mode;
    uint32_t exclusion;
    uint32_t inclusion;
};
struct FilterOwner {
    uint8_t header[0x4C];
    FilterSpec filter_4C;
    bool Accepts(const Filterable& o) const;
};
struct QueryAgent {  // mode +0x48, exclusion +0x4C, inclusion +0xF8
    uint8_t header[0x48];
    int32_t mode_48;
    uint32_t exclusion_4C;
    uint8_t body[0xF8 - 0x50];
    uint32_t inclusion_F8;
};
bool AgentAccepts(const Filterable& o, const QueryAgent& agent);

// Of two endpoints (+0x64, +0x70) returns the one farther from `from`.
struct EndpointPair {
    uint8_t header[0x64];
    Vec3 a_64;
    Vec3 b_70;
};
Vec3 FartherEndpoint(const EndpointPair& e, const Vec3& from);

// Closest point to `q` on the segment.
Vec3 ClosestPointOnSegment(const Segment& s, const Vec3& q);
float DistanceToBox(const Vec3& p, const Aabb& box);

// Counted reference whose object counts in whole units (word +4), plus a tag word.
struct CountedRef {
    RefCounted* object;
    uint32_t tag;
    void Assign(const CountedRef& src);  // NOTE: does not release the previous object
};
bool IsRefLive(const SharedRef& ref);  // object present and its first word non-zero

// [begin, end) character range compared against a C string.
struct CharRange {
    const char* begin;
    const char* end;
    bool Equals(const char* s) const;
};

// printf through a 1 KB stack buffer (NavPower's log sink).
void LogPrintf(const char* fmt, ...);

}  // namespace navpower::small3

// Small NavPower (bfx) helpers ported in round 18: lazily created lists, an id list
// object and a list-owning class destructor.
// NOTE: original names are not in the binary; names describe the role.
#pragma once

#include <cstddef>
#include <cstdint>

#include "middleware/navpower/NavArea.h"
#include "middleware/navpower/NavArray.h"
#include "middleware/navpower/NavLinkListener.h"
#include "middleware/navpower/NavReplaySpecs.h"
#include "middleware/navpower/NavRound13.h"
#include "middleware/navpower/NavRound8.h"
#include "middleware/navpower/NavSmall.h"
#include "middleware/navpower/NavSmall3.h"
#include "middleware/navpower/NavSpatial.h"

namespace navpower::r18 {

// Empty heap array header (data, count, capacity, category).
struct ListHeader {
    void* data;
    int32_t count;
    int32_t capacity;
    uint32_t category;
};
// Returns table[index], creating an empty list (category 2) there first if needed.
ListHeader* GetOrCreateList(ListHeader** table, int32_t index);

// Frees every list of a 32-slot table made by GetOrCreateList and clears the slots.
void FreeLists(ListHeader** table);

// Owner of a heap array (+0) and a heap array of list pointers (+0x10).
struct ListTableOwner {
    ListHeader array_0;
    ListHeader lists_10;  // data = ListHeader*[count]
    // Frees every list, the list table and the array.
    void Clear();
};

// Heap array (+4) of records that each own a heap array at +0x18.
struct RecordWithArray {
    uint8_t pad_0[0x18];
    ListHeader items_18;
};
struct RecordTable {
    uint32_t pad_0;
    ListHeader records_4;  // data = RecordWithArray*[count]
    // Frees every record (and its array), then the table.
    void Clear();
};



// Distance along the 2D ray (origin, unit dir; x/y only) at which it enters the circle,
// or g_rayMissDistance when the ray's line misses it.
float RayCircleEntry(const small::Vec3& origin, const small::Vec3& dir, const small::Vec3& center,
                     float radius);
extern float g_rayMissDistance;  // NOTE: runtime NavPower global (0x011AD984 + 0xC); port: FLT_MAX

// Object swept along a segment (endpoints +0x64 / +0x70) with a radius (+0x34).
struct SweptSphere {
    uint8_t pad_0[0x34];
    float radius_34;
    uint8_t pad_38[0x64 - 0x38];
    small::Vec3 a_64;
    small::Vec3 b_70;
    small::Vec3 c_7C;  // used by the quad form (QuadOutsideRegion)
    small::Vec3 d_88;
};
// True when the region is enabled and the sphere around the segment midpoint (radius =
// segment length + radius_34) lies outside it.
bool SweptSphereOutsideRegion(const SweptSphere& s, const r13::PlaneRegion& region);
// Same for the quad a, b, c, d: the sphere around its centre reaching its farthest corner
// (plus radius_34).
bool QuadOutsideRegion(const SweptSphere& s, const r13::PlaneRegion& region);

// Default follower tuning (circulation on, 1..2 s, slowness 0.75, bulk 0.2, padding 0.25 units).
void InitFollowerTune(replay::FollowerTune* tune);


// Default navigator tuning, scaled by the current context's unit length.
void InitNavigatorTune(replay::NavigatorTune* tune);

// Four tuning values set together under the system lock.
// NOTE: role not identified; defaults are 5 units, 0.25 and 45 (degrees?).
struct LockedDefaults {
    float distance_0;
    float factor_4;
    float angle_8;
    bool flag_C;
    bool flag_D;
};
void InitLockedDefaults(LockedDefaults* d);

// Default mover tuning (MoverTune), scaled by the current context's unit length. The
// turn-in-place and the movement groups are set under the system lock.
void InitMoverTune(replay::MoverTune* tune);

// Movement request block (goal vector, range and speed settings).
struct MoveRequest {
    uint32_t field_0;
    small::Vec3 vector_4;
    uint32_t field_10;
    uint8_t flag_14;
    uint32_t field_18;
    r8::RangeSettings range_1C;
    small::TripleBytes flagsA_38;
    small::TripleBytes flagsB_3B;
    r8::SpeedSettings speed_40;
    uint32_t field_4C;
    small::Vec3 vector_50;
    uint8_t flag_5C, flag_5D, flag_5E;

    void Init();
};

// Holder of a weak proxy (+0x10) and two heap arrays (+0x2C, +0x3C) (vtable 0x00F2C5B0).
class ProxyArraysOwner {
public:
    virtual ~ProxyArraysOwner();

private:
    struct Array {
        void* data;
        int32_t count;
        int32_t capacity;
        uint32_t category;
        void Release();
    };
    uint8_t pad_4[0xC];
    struct Proxy {
        void* target;
        int32_t holders;
    }* proxy_10 = nullptr;
    uint8_t pad_14[0x2C - 0x14];
    Array first_2C{};
    Array second_3C{};
};

class ProxyArraysOwnerF2C6C8 : public ProxyArraysOwner {
public:
    ~ProxyArraysOwnerF2C6C8() override;
};
class ProxyArraysOwnerF2C970 : public ProxyArraysOwner {
public:
    ~ProxyArraysOwnerF2C970() override;
};

// Affine frame whose Z axis is `forward` (normalised) and whose origin is `pos`; X and Y are
// built from a helper axis (-Y, or -X when forward is closer to the X axis).
void BuildFrameFromForward(small3::Mat44& out, const small::Vec3& forward, const small::Vec3& pos);

// Mode of an object: 2 when its owner's settings (+4 -> +4 -> +0x9C) are set, else 0.
struct ModeSettings {
    uint8_t pad_0[0x9C];
    uint32_t value_9C;
};
struct ModeOwner {
    uint32_t pad_0;
    ModeSettings* settings_4;
};
struct ModeObject {
    uint32_t pad_0;
    ModeOwner* owner_4;
    void GetMode(int32_t* out) const;
};

// Small length used as a geometric tolerance: 1e-4 units of the current context.
float SmallTolerance();

// Clips the ray interval [*tMin, *tMax] of origin + t * dir against the half-space
// dot(n, x) >= d of `plane` (n = xyz, d = w); false when nothing of it remains.
bool ClipRayToHalfSpace(const small::Vec4& plane, const small::Vec3& origin, const small::Vec3& dir,
                        float* tMin, float* tMax);

// Destroys a counted object: frees the pointer held by every entry of its array (last
// first), the array itself and then the object.
void DestroyCountedObject(r8::CountedObjectF2C428* object);

// Per-object creation limit: true when there is no tracked object, or its limit (+0x50) is
// set and already reached by the lazily created counter (+0x60).
struct LimitCounter {  // vtable 0x00F2C950 (base 0x00F2C960)
    void* vtable_0;
    uint32_t field_4;
    int32_t count_8;
};
struct LimitedObject {
    uint8_t pad_0[0x50];
    int32_t limit_50;
    uint8_t pad_54[0x60 - 0x54];
    LimitCounter* counter_60;
};
struct LimitedHolder {
    uint8_t pad_0[0x30];
    LimitedObject* object_30;
};
void DeleteLimitCounter(LimitCounter* counter);
extern uint32_t g_limitCounterCategory;  // NOTE: NavPower global 0x011AED74
bool IsLimitReached(LimitedHolder* const* const* handle);

// Circular doubly linked list of values with a sentinel node; nodes come from the list's
// own pool (12-byte nodes, 100 per chunk).
// Objects kept in a PooledList: destroyed through vtable slots 2 (shut down) and 1 (delete).
struct PooledItem {
    virtual void Slot0() {}
    virtual void Destroy() = 0;
    virtual void Shutdown() = 0;
    uint32_t key_4;
};
struct PooledList {
    struct Node {
        PooledItem* value_0;
        Node* prev_4;
        Node* next_8;
    };
    spatial::NodePool* pool_0;
    spatial::NodePool* poolAlias_4;
    Node* sentinel_8;
    int32_t count_C;

    void Init();
    // Inserts `value` right after the sentinel (under the system lock).
    void PushFront(PooledItem* value);
    // Shuts down and destroys every item, newest-last first; the lock is released between
    // items so other threads can get in.
    void DestroyAll();
    // Destroys the first item (from the back) whose key matches.
    void RemoveByKey(uint32_t key);
    // Destroys every item (under the system lock), then frees the node storage.
    void Release();
private:
    void Unlink(Node* node);  // unlinks and returns the node to the pool
};

// Object that keeps a heap copy of a name at +0x10 (the navigator; the mover keeps its own
// at +0x310, see Mover::SetName).
struct NamedObject10 {
    uint8_t pad_0[0x10];
    char* name_10;
    void SetName(const char* name);
};
// Replaces the heap string in `slot` with a copy of `name` (null clears it).
void AssignHeapString(char** slot, const char* name);

// Shortest distance from the points at parameters t1 and t2 of `segment` to `area`.
float MinDistanceToAreaAt(const small3::Segment& segment, const area::Area& area, float t1, float t2);

// True when the move from `from` to `to`, projected onto the area plane, is longer than
// a tenth of a unit.
bool MovesAlongArea(const small::Vec3& from, const small::Vec3& to, const area::Area& area);

// Direction kept tangent to the area its owner stands on (owner +0x20: weak area reference).
struct AreaRefSlot {
    uint8_t pad_0[0x20];
    struct Proxy {
        const area::Area* area;
    }* proxy_20;
};
struct SurfaceDirection {
    uint32_t pad_0;
    AreaRefSlot* owner_4;
    uint8_t pad_8[0x2C - 0x8];
    small::Vec3 direction_2C;
    // Stores `dir` minus its component along the current area's normal (as is without one).
    void Set(const small::Vec3& dir);
};
extern uint32_t g_nameCategory;  // NOTE: NavPower global 0x011ADD34

// Contact with a boundary edge of an area (kind 1): its outward normal is
// normalize(edge direction x up); any other contact reports the default vector.
struct EdgeContact {
    uint8_t pad_0[0x10];
    struct Proxy {
        void* target;
    }* proxy_10;  // weak reference keeping track of the area
    small::Vec3 up_14;
    const area::Area* area_20;
    int32_t edge_24;
    int32_t kind_28;
    small::Vec3 OutwardNormal() const;
};

// ---- transition cache of the search workspace ------------------------------------------
// The hierarchical area planner (workspace vtable slot 8, 0x006535F0) caches area-to-area
// transitions per edge and per custom link. NOTE: the planner that fills the cache is not
// ported (slot 8 keeps the A* fallback), so in the port the cache stays empty; its upkeep on
// re-carving and link removal is.

// One crossing point of an area edge (an edge with a neighbour carries 1..3 of them,
// spread along it by its length) and the cached costs from it to every other crossing
// point of the two areas the edge joins. Records are carved from the workspace's 25000-byte
// chunks and addressed through the table: an edge's cost word (Area::Edge pad_10[1], shared
// by both sides of the edge) holds bits 0..23 first table slot, bits 24..26 crossing count,
// bit 27 slots assigned, bit 28 slots in this side's edge order (else reversed), bit 29
// records built.
struct CacheEntry;
// Header shared by the crossing records and the link ends of the cache.
struct TransitionHeader {
    const area::Area* area_0;       // the side the record was built from
    const area::Area* neighbour_4;  // the area across the edge (link ends: the far area)
    uint32_t bits_8;                // bits 20..31: number of slots
    uint32_t field_C, field_10;
    CacheEntry* entries_14;         // chain of the link entries leaving this record
    uint32_t edges_18;  // bits 25..31 edge of area_0, 18..24 edge of neighbour_4,
                        // 15..17 crossing index, bit 14 either area has flags_28 bit 29,
                        // bit 12 a link end (CacheEnd: the point is stored)
    uint16_t areaFlags_1C;          // flags_2E of both areas
    // Where the record lies: a link end's stored point, else its crossing point on the edge.
    small::Vec3 Point() const;
};
constexpr uint32_t kRecordIsLinkEnd = 0x1000u;
constexpr uint32_t kRecordCollected = 0x2000u;  // edges_18: gathered as a search start/goal

struct TransitionRecord : TransitionHeader {
    struct Slot {
        const TransitionRecord* target;  // null: dropped
        uint32_t targetIndex;            // table slot of target while the records are built
        uint32_t extra;                  // bits 12..31 cost + 1, bits 8..11 area class
    };
    Slot slots_20[1];
    int32_t SlotCount() const { return int32_t(bits_8 >> 20); }
    static uint32_t BytesFor(int32_t slots) {
        return uint32_t(sizeof(TransitionHeader) + size_t(slots) * sizeof(Slot));  // slots follow the header
    }
    uint32_t Bytes() const { return BytesFor(SlotCount()); }
};
constexpr uint32_t kUnknownEdgeCost = 0xFFFFFF;  // cost word: no cost and no records

struct LinkNode;
// One end of a cached link half (pool 1, 0x2C bytes): the midpoint of the half's entry or
// exit segment.
struct CacheEnd : TransitionHeader {
    small::Vec3 point_20;
};
// One cached transition (pool 2, 0x14 bytes) from a record or link end to another, chained
// on its start's entries_14.
struct CacheEntry {
    TransitionHeader* end_0;  // start (the chain owner)
    TransitionHeader* to_4;
    CacheEntry* next_8;
    uint32_t cost_C;          // cost + 1 (0xFFFFFFFF: too far)
    LinkNode* node_10;        // link node that owns the entry
};
// Cache node of a custom link half (pool 0, 0x28 bytes), on the workspace's node list.
struct LinkNode {
    LinkNode* next_0;
    LinkNode* prev_4;
    CacheEnd* ends_8[2];
    HeapArray<CacheEntry*> entries_10;
    r23::LinkHalf* half_20;  // the half whose registered_38 is this node
    uint32_t typeBits_24;    // type bits of the half's link
};

// Search workspace (vtable 0x00F2C248): two arrays and three node pools
// (0x28-byte nodes x200, 0x2C x500, 0x14 x1000).
// NOTE: slot 8 (custom area planner, 0x006535F0) keeps the interface default (no plan, the
// A* search runs).
struct SearchWorkspace : r23::LinkListener {
    void* owner_4;
    uint8_t cacheDisabled_8;     // set: the cache is not maintained (rebuilt from scratch)
    HeapArray<TransitionRecord*> table_C;  // records addressed by the edges' cost words
    LinkNode* linkNodes_1C;
    HeapArray<uint8_t*> chunks_20;  // 25000-byte blocks the records are carved from
    uint8_t* chunkCursor_30 = nullptr;  // free space of the newest chunk
    uint8_t* chunkEnd_34 = nullptr;
    uint32_t garbageBytes_38;    // bytes of records dropped since the last rebuild
    uint32_t field_3C;
    float costScale_40 = 1.0f;   // distance -> slot cost. NOTE: not set by Init; source unknown
    spatial::NodePool* pools_44[3];

    void Init(void* owner);
    // Empties the cache and frees the node pools and the arrays.
    ~SearchWorkspace() override;
    // NavPower heap (the deleting destructor frees through it).
    static void operator delete(void* p);
    // Releases every link node and record and empties the cache.
    void ClearCache();
    // Releases `node`: its entries leave their ends' chains, then entries, ends and node go
    // back to their pools; the link half forgets it.
    void ReleaseLinkNode(LinkNode* node);
    // Slot 6: takes the half's node off the node list and releases it.
    void OnLinkHalfRemoved(r23::LinkHalf* half) override;
    // Slot 5: with the cache maintained, an unregistered half gets its link node.
    void OnLinkHalfAdded(r23::LinkHalf* half) override;
    // Registers a usable link half in the cache: a node with the two ends (midpoints of its
    // entry and exit segments), the entry between them and the entries joining each end to
    // the nearest crossing records of its area.
    void AddLinkNode(r23::LinkHalf* half);
    // Gathers the records leaving `area` (marked kRecordCollected): every crossing record of
    // its edges and the exit end of every usable link half arriving in it.
    void CollectAreaRecords(const area::Area& area, HeapArray<TransitionHeader*>& out);
    // Slot 7: lazily kept costs update the half's cache node; otherwise the cache is dropped.
    void OnLinkTypeBitsChanged(r23::LinkHalf* half, uint32_t bits) override;
    // Slot 2 (0x0064E1A0, tagged in NavUtil.h): the cache is no longer maintained.
    void InvalidateCache() override { cacheDisabled_8 = 1; }
    // Slot 3: the transitions through the replaced areas are dropped: pairs naming them in
    // the neighbours' records, and the replaced areas' own records. Once more than a fifth of
    // the chunk memory is garbage the cache is disabled instead.
    void OnAreasReplaced(const spatial::PodArray<area::Area*>& areas,
                         const spatial::PodArray<area::Area*>& neighbours) override;
    // Slot 4: gives the new areas' edges crossing points and records, links the records'
    // slots and adds the back-links into the neighbours' existing records.
    void OnAreasAdded(const spatial::PodArray<area::Area*>& areas) override;

private:
    TransitionRecord** Table() const { return table_C.data; }
    void BuildEdgeRecords(area::Area& area);
    CacheEnd* NewCacheEnd(const area::Area* from, const area::Area* to, const small::Vec3& point);
    // Joins link end `end` (in `area`) and the (up to) three crossing records of `area` nearest
    // to it: towards the end when `leaving` is false, away from it when true.
    void ConnectToNearestCrossings(CacheEnd& end, const area::Area& area, bool leaving, LinkNode& node);
    void AddCrossingSlots(const area::Area& area, int32_t entryEdge, int32_t crossing,
                          TransitionRecord& record);
};
extern uint32_t g_searchCategory;  // NOTE: NavPower global 0x011AD258

// Disjoint-set forest over a heap array of parent links: a negative entry marks a root
// (minus the set size).
struct DisjointSets {
    ListHeader* parents_0;  // data = int32_t[count]
    // Merges the sets of `a` and `b` (path compression; the lower root index survives).
    void Union(int32_t a, int32_t b);
};

// Heading request: 0/1 head for the goal, 2 head for `vector_4` as a point, 3 use
// `vector_4` as a direction; anything else has no heading (default vector).
struct HeadingRequest {
    uint32_t mode_0;
    small::Vec3 vector_4;
};
small::Vec3 RequestedHeading(const HeadingRequest& request, const small::Vec3& from, const small::Vec3& goal);

// Plain float slot at +0x18.
struct FloatSlot18 {
    uint8_t pad_0[0x18];
    float value_18;
    void Set(float v);
};

}  // namespace navpower::r18

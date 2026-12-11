// More small NavPower (bfx) helpers: comparators, bit flags, id/handle lookups, vector
// members and simple record initialisers (round 6).
// NOTE: original names are not in the binary; structs are named by role and only declare
// the members these helpers touch. Unknown fields keep their original offset in the name.
#pragma once

#include <cstdint>

#include "middleware/navpower/NavSmall.h"

namespace navpower::small2 {

using small::Vec3;

// Pointer array with its element storage at +4.
struct PtrArray {
    uint32_t count;
    void** data;
    void* At(int index) const;
};

// Bounds-checked pointer list (data at +0x64, count at +0x68).
struct BoundedPtrList {
    void** data_64;
    int32_t count_68;
    void* Get(int index) const;  // null when out of range
    int IndexOf(const void* p) const;
};

// Table of optional indirections (at +0x18): slot -> object -> first word.
struct IndirectSlotTable {
    uint32_t*** slots_18;
    uint32_t Resolve(int index) const;  // 0 when the slot is empty
};

// Circular singly linked ring through +0x14; every node carries a value at +0x10.
struct RingNode {
    uint32_t value_10;
    RingNode* next_14;
    void SetValueOnRing(uint32_t value);
};

void CopyVec3(Vec3& dst, const Vec3& src);

struct NineWords {
    uint32_t w[9];
    void Clear();
};

// Header word followed by eight small counts that default to 8.
struct EightCounts {
    uint32_t field_0;
    uint8_t counts[8];
    void Init();
};

// Target-mode record: mode 2 aims at a point (+0x5C), mode 3 at a direction (+0x68).
struct TargetMode {
    int32_t mode_8;
    uint32_t field_14;
    Vec3 point_5C;
    Vec3 direction_68;
    void SetPointTarget(const Vec3& p);
    void SetDirectionTarget(const Vec3& d);
};

struct Offset30 {
    Vec3 offset_30;
    void AddOffset(const Vec3& d);
};

// Velocity-like vector at +8 with a scalar at +0x14.
struct ScaledVec {
    Vec3 dir_8;
    float scale_14;
    Vec3 Scaled() const;
};

// Two {a, b, c, defaultWord} quads initialised to zero / the library default word.
struct DefaultedPair {
    struct Quad {
        uint32_t a, b, c, tag;
    } first, second;
    void Init();
};
extern uint32_t g_defaultTag;  // 0x011ADD84

// Handle -> object -> id at +8 (-1 when either link is null).
struct HandleTarget {
    uint32_t field_0;
    uint32_t field_4;
    int32_t id_8;
};
int32_t GetHandleId(HandleTarget* const* handle);

// Flag word at +0x17C consulted only when the global debug override is off.
struct FlaggedAgent {
    uint32_t flags_17C;
    bool IsFlag1Effective() const;  // bit 1
    bool IsFlag0Effective() const;  // bit 0
};

// Bit set at +0x14.
struct BitMask14 {
    uint32_t bits_14;
    void SetBit(int bit, bool on);
};

// Sequential id assignment for one record's sub-ids.
struct SubIdBlock {
    uint32_t counter_0;
    uint32_t id_10, id_34, id_3C, id_50, id_64;
    void AssignIds();
};

// Context record (value at +0, word at +4) selected from the system or the default.
struct Context {
    float value_0;
    uint32_t word_4;
};
const Context& CurrentContext();
uint32_t GetCurrentContextWord();
float GetCurrentContextValue();

// Comparators (qsort style): 1 when a > b, -1 when a < b, 0 otherwise.
int CompareByPointeeX(const void* a, const void* b);
int CompareByPointeeY(const void* a, const void* b);
int CompareByPointeeZ(const void* a, const void* b);
struct Scored10 {
    float score_10;
};
int CompareByScore(const Scored10* a, const Scored10* b);

void ByteSwap32InPlace(uint8_t* bytes);

bool IsSystemCounterSet();      // system->sub_4C->field_10 != 0
uint8_t GetSystemSub38Byte8();  // system->sub_38->byte_8

struct Positioned70 {
    Vec3 pos_70;
};
struct PointBounds {
    Vec3 min, max;
    static PointBounds FromPosition(const Positioned70& src);
};

struct TrackedPoint {
    Vec3 pos;
    uint32_t field_C, field_10;
    uint64_t field_18;
    uint8_t flag_20;
    void Init();
};
extern Vec3 g_initialPosition;

bool IsSystemSub38Active();

struct Record {
    uint32_t field_10, field_14, field_18, field_1C, field_20, field_24;
};
struct RecordPayload {
    uint32_t a, b, c, d, e, f;
};
RecordPayload CopyRecordPayload(const Record* const* src);

// Linear ramp: 0 at or below lo, scale at or above hi.
float RampValue(float x, float lo, float hi, float scale);

struct SlotContainer {
    int32_t count_1C;
    void** slots_20;  // NOTE: inline array in the original
};
struct SlotIterator {
    SlotContainer* container_0;
    int32_t index_4;
    void Advance();  // to the next non-empty slot
};

void ByteSwapWordInPlace(uint32_t* word);

struct WeightedLink {
    float weight_0;
    void* const* link_18;
    bool IsActive() const;
};

// Remembers that the mover reached state 3 or 4 (bytes +0x408 / +0x409).
struct StateLatch {
    int32_t state_2F4;
    uint8_t reached3_408, reached4_409;
    bool LatchState();
};

struct Positioned14 {
    Vec3 pos_14;
};
Vec3 GetPositionOrDefault(const Positioned14* p);

struct LinkedPosition {
    void* const* link_10;
    Vec3 pos_14;
    bool TryGetPosition(Vec3* out) const;
};

uint32_t ElapsedMicroseconds(const small::Stopwatch& sw);

struct EdgeSet {
    struct Edge {  // 24 bytes
        uint32_t flags;
        uint32_t rest[5];
    };
    uint32_t header_28;  // low 7 bits: edge count
    Edge edges_48[1];    // NOTE: inline array in the original
    int CountKind1() const;
    void Adjacency(int a, int b, bool* isNext, bool* isPrev) const;
};

extern void (*g_navFree)(void* block);  // installed NavPower free callback
void AlignedFree(void* allocator, void* p);

struct GoalHolder {
    Vec3 goal_88;
    uint8_t noGoal_9D;
    Vec3 GoalOrDefault() const;
};

struct Displaced10 {
    Vec3 point_10;
    void Undo(const Vec3& from, const Vec3& to);
};

struct Box {
    Vec3 min, max;
};
Box ExpandBox(float margin, const Box& b);

struct SegmentSource {
    float length_40, value_44;
    uint32_t field_48, field_4C, field_80, field_F8;
};
struct SegmentInfo {
    uint32_t field_0, field_4, field_8, field_C;
    uint8_t hasLength_10;
    float length_14, value_18, field_1C;
};
SegmentInfo MakeSegmentInfo(const SegmentSource& src);

struct TimedRecord {
    uint32_t field_0;
    float duration_4, field_8, field_C;
    Vec3 vec_10;
    uint32_t field_1C, id_20;
    uint64_t user_28;
    void Init(float duration, uint64_t user);
};

struct IndexMap {
    int32_t* const* storage_0;
    int32_t count_4;
    void Init(int32_t* const* storage, int32_t count);  // fills with -1
};

struct KeyTable {
    struct Entry {
        int32_t key;
        uint32_t value;
    };
    Entry* entries_0;
    uint32_t flags_4;
    int32_t lastIndex_8;
    void Init();  // 16 empty entries from the map allocator
    uint32_t Find(int32_t key) const;  // slot of key, or lastIndex + 1 when absent
    void Clear();
};

struct Velocity18 {
    Vec3 vel_18;
};
// Removes the part of the velocity that points along the normal (when positive).
void RemoveApproachComponent(Velocity18& v, const Vec3& n);

struct KeyedArray {
    struct Entry {  // 24 bytes
        uint32_t key;
        uint32_t rest[5];
    };
    Entry* data_0;
    int32_t count_4;
    Entry* Find(uint32_t key) const;
};

uint32_t BlockUsableSize(const void* p);

// Delegate interface reached through +0x30C of the mover object. Only the slots the
// forwarding helpers use are declared; NOTE: names are by vtable slot, purpose unknown.
struct MoverDelegate {
    virtual ~MoverDelegate() = default;
    virtual bool Slot10() = 0;
    virtual void Slot11() = 0;
    virtual void Slot12() = 0;
    virtual void Slot13() = 0;
};
struct DelegatingMover {
    MoverDelegate* delegate_30C;
    bool ForwardSlot10();
    void ForwardSlot11();
    void ForwardSlot12();
    void ForwardSlot13();
};

// Service object at system->sub_40.
struct SystemService {
    virtual ~SystemService() = default;
    virtual void Slot3() = 0;
    virtual void Slot9(void* arg) = 0;
};
void SetSystemService(SystemService* service);
void CallSystemServiceSlot3();
void CallSystemServiceSlot9(void* arg);

}  // namespace navpower::small2

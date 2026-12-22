// NavPower (bfx) helpers ported in round 22: small wrappers, factories, a stay-in-place
// timer and assorted owner/destructor bodies.
// NOTE: original names are not in the binary; names describe the role.
#pragma once

#include <cstdint>

namespace navpower::debugdraw { struct Colour; }

#include "middleware/navpower/NavAsync.h"
#include "middleware/navpower/NavRound18.h"
#include "middleware/navpower/NavSpatial.h"
#include "middleware/navpower/NavReplayIdMap.h"
#include "middleware/navpower/NavReplaySpecs.h"
#include "middleware/navpower/NavRefs.h"
#include "middleware/navpower/NavSmall3.h"

namespace navpower::r22 {

using small::Vec3;


// Pose stored as a translation (+0xC) and a rotation (+0x18).
struct StoredPose {
    uint8_t pad_0[0xC];
    Vec3 position_C;
    small3::QuatWxyz rotation_18;
    void ToMatrix(small3::Mat44& out) const;
};

// Objects notified with the system's current tick value (system +0x14) through vtable slot 2.
struct TickReceiver {
    virtual void Slot0() {}
    virtual void Slot1() {}
    virtual void OnTick(uint32_t tick) = 0;
};
extern uint32_t g_systemTick;  // NOTE: NavPower system object +0x14
void NotifyTick(TickReceiver* receiver);

// Creates and initialises a search workspace owned by `owner`.
r18::SearchWorkspace* CreateSearchWorkspace(void* owner);

// Copies the system's reference vector (system +0x28 -> Vec3) into `out`.
// NOTE: what the vector stands for is unknown.
extern Vec3 g_systemReferenceVector;
Vec3* GetSystemReferenceVector(Vec3* out);


// Creates the asynchronous simulation worker; null when its thread could not be started.
async::AsyncSimThread* CreateAsyncSimThread(const async::AsyncSimThread::Config& config);

// Object tracking a position source (+0x30, vtable slot 3 reports the position) and the
// area it stands on (+0x24 -> weak area reference, area at +0x20).
struct PositionSource {
    virtual void Slot0() {}
    virtual void Slot1() {}
    virtual void Slot2() {}
    // Slot 3: where a mover entering the link at `entry` comes out (r23::LinkType::ExitPoint).
    virtual Vec3 ExitPoint(const Vec3& entry) = 0;
};
struct AreaHolder {
    uint8_t pad_0[0x20];
    const area::Area* area_20;
};
struct AreaTracker {
    uint8_t pad_0[0x8];
    small3::Segment segment_8;  // the tracked segment
    uint32_t pad_20;
    AreaHolder* areaRef_24;
    uint8_t pad_28[8];
    PositionSource* source_30;
};
// NOTE: AreaTracker is a view of a custom link end (r23::LinkHalf): segment_8 its entry,
// areaRef_24 the partner end (its area at +0x20), source_30 the link type.
// The link's exit point for `entry`, moved onto the partner end's area (unchanged when
// there is no area).
Vec3 ClosestPointOnTrackedArea(const AreaTracker& tracker, const Vec3& entry);
// `q` brought onto the tracked area: with `snapOnly` the area's closest point to the
// tracked position, otherwise that point offset by q's distance from the tracked segment.
Vec3 ProjectOntoTrackedArea(const AreaTracker& tracker, const Vec3& q, bool snapOnly);

// Node list returned to a pool on release (or a heap chain when one was used instead).
struct PooledNode {
    PooledNode* freeNext_0;
    PooledNode* next_4;
    struct Owner {
        uint32_t pad_0;
        PooledNode* node_4;
    }* owner_8;
};
// Node storage: either a heap chain or a list of nodes borrowed from a pool.
struct NodeStorage {
    spatial::NodePool* pool_0;
    spatial::NodePool* chain_4;
    PooledNode* nodes_8;
    // Frees the heap chain (with its nodes) or hands the node list back to the pool.
    void Release();
};
// Owner of a heap chain (+0xC) and a heap allocated node storage (+0x10).
struct ChainAndNodesOwner {
    uint8_t pad_0[0xC];
    spatial::NodePool* chain_C;
    NodeStorage* nodes_10;
    void Release();  // frees both and clears the slots
};
struct RecordNodeOwner {
    uint32_t pad_0;
    NodeStorage nodes_4;
    uint8_t pad_10[4];
    r18::RecordTable records_14;
    // Frees the records, then the heap chain (with its nodes) or hands the node list back
    // to the pool.
    void Release();
};

// Measures how long an agent stays within a small radius of a reference point.
struct StayTimer {
    float time_0;
    Vec3 anchor_4;
    // While `pos` stays within min(speed / 8, maxRadius) of the anchor the timer grows by
    // `dt`; otherwise it restarts at `pos`. A (near) zero speed just resets the timer.
    void Update(const Vec3& pos, float speed, float maxRadius, float dt);
};

// Repulsion velocity accumulator: contributions are kept in the constraint plane chosen by
// the mover tune's repulsionConstraintMode (0 off, 1 the world "up" plane, otherwise the
// accumulator's own surface normal +0x28; a zero normal leaves them unconstrained).
struct RepulsionOwner {
    uint32_t pad_0;
    const replay::MoverTune* tune_4;
};
struct RepulsionAccumulator {
    uint32_t pad_0;
    RepulsionOwner* owner_4;
    uint32_t pad_8;
    Vec3 sum_C;
    uint8_t pad_18[0x10];
    Vec3 normal_28;
    void Add(const Vec3& direction, float scale);
};

// hkSmallArray storage header: data, 16-bit size and 16-bit capacity whose top bit marks
// storage the array does not own and bit 14 is a user flag kept across growth.
struct SmallArrayBase {
    void* data_0 = nullptr;
    uint16_t size_4 = 0;
    uint16_t capacityAndFlags_6 = 0;
    static constexpr uint16_t kDontDeallocate = 0x8000, kUserFlag = 0x4000, kCapacityMask = 0x3FFF;
    // Moves the elements into fresh heap storage for `numElements` (Havok heap allocator).
    void Reserve(int32_t numElements, int32_t elemSize);
    // Doubles the capacity (one element for an empty array).
    void Grow(int32_t elemSize);
};

// Custom link usage counter (link object +0x60): reservations alive on the link.
struct LinkUsage {  // vtable 0x00F2C950 (r13::LazyPairF2C950)
    uint32_t vtable_0;
    int32_t users_4;         // movers currently using the link
    int32_t reservations_8;
};
// Points `slot` at the custom `link` a mover starts using: the previously held link loses
// a user, the new one gains one (its usage record is created on demand). A null link
// leaves everything unchanged.
void UseCustomLink(refs::RefPtr& slot, refs::ObjectWithBlock* link);
extern uint32_t g_nextLinkReservationId;  // NOTE: system(0x011AD9B8)->+8->+0xC->+0x20
struct ReservableLink : refs::RefTarget {
    LinkUsage* usage_60 = nullptr;
};
// A reservation of a custom link (vtable 0x00F2C940) held through a counted reference.
// Destroying it logs the destruction for replay (unless already released), gives the
// reservation back to the link and drops the reference.
class LinkReservation : public refs::DetachingHolder {
public:
    // Reserves `link` (may be null): references it, counts the reservation on the link's
    // usage record and, unless `silent`, logs the creation for replay.
    LinkReservation(refs::ObjectWithBlock* link, bool silent);
    ~LinkReservation() override;
    refs::RefBlock* link_8 = nullptr;
    bool released_C = false;
    uint32_t replayId_10 = 0;
};

// Resource loaders registered per (component << 16 | resource type) key.
struct ResourceHandlerTable {
    using Handler = bool (*)(void* resource, uint32_t key, void* arg0, void* arg1);
    struct Entry {  // 0x10 bytes
        uint32_t key;
        Handler handler;
        // NOTE: the two other per-type hooks (a header version check and the removal
        // handler) are kept as opaque pointers until their users are ported.
        const void* versionCheck;
        const void* remove;
    };
    Entry* entries_0 = nullptr;
    int32_t count_4 = 0;
    int32_t capacity_8 = 0;
    uint32_t category_C = 0;
    // Registers the hooks for resource type `key`; false (nothing changes) when the type
    // already has them.
    bool Register(uint32_t key, Handler handler, const void* versionCheck, const void* remove);
    // Hands a resource to the loader registered for `key`; logs and returns false when the
    // component or the resource type is unknown.
    bool AddResource(void* resource, uint32_t key, void* arg0, void* arg1) const;
};
extern const int32_t* g_componentSlots;  // NOTE: NavPower system +0x08 (one word per component)

// List of owned objects with a "kept" flag (+4) per entry; the owner keeps it at +4.
struct OwnedObjectList {
    struct Entry {  // 8 bytes
        refs::RefTarget* object;
        uint16_t kept;
    };
    uint32_t pad_0;
    Entry* entries_4 = nullptr;
    int32_t count_8 = 0;
    // Destroys the first entry not marked kept and closes the gap (order is preserved).
    void RemoveFirstUnkept();
};

// Object pose kept as a position (+0x60) and a rotation (+0x78).
struct PoseWithRotation78 {
    uint8_t pad_0[0x60];
    Vec3 position_60;
    uint8_t pad_6C[0xC];
    small3::QuatWxyz rotation_78;
    void ToMatrix(small3::Mat44& out) const;  // rotation rows, then the position row
};

// A named profiling slot, registered (by static initialisers) in the profile-slot registry.
struct ProfileSlot {
    ProfileSlot* next_0 = nullptr;
    uint32_t pad_4 = 0;
    const char* name_8 = nullptr;
    int32_t index_C = 0;  // entry of the profiler that times this slot
};
// The registry (NavPower global 0x011ADDB0: count +0x30, list head +0x34). NOTE: nothing in
// the port registers slots yet.
struct ProfileSlotRegistry {
    int32_t count_30 = 0;
    ProfileSlot* head_34 = nullptr;
    void Register(ProfileSlot* slot) {
        slot->index_C = count_30++;
        slot->next_0 = head_34;
        head_34 = slot;
    }
};
extern ProfileSlotRegistry g_profileSlots;

// Per-system frame profiler (vtable 0x00F2C548): one 0x40-byte entry per registered profile
// slot accumulates calls and time per frame; it also owns a call-stack table.
struct FrameProfiler {
    struct Entry {  // 0x40 bytes
        const char* name_0;
        uint32_t pad_4;
        bool active_8;
        uint8_t pad_9[0x17];
        uint32_t frameCalls_20;
        uint32_t frameTime_24;
        uint32_t totalCalls_28;
        uint32_t totalTime_2C;
        uint32_t maxCalls_30;
        uint32_t maxTime_34;
        uint32_t maxCallTime_38;  // NOTE: maintained elsewhere
        uint32_t pad_3C;
    };
    // One entry per slot of g_profileSlots (named after it, all numbers zero), frame count 1
    // and an empty call-stack table.
    FrameProfiler();
    virtual ~FrameProfiler();
    static void operator delete(void* p) { r8::Memory().Free(p); }
    Entry* entries_4 = nullptr;
    int32_t count_8 = 0;
    uint32_t frames_C = 1;
    r18::ListTableOwner* table_10 = nullptr;
    // Slot 2: folds this frame's numbers into the totals and peaks, writes the per-system
    // table (average / peak frame time and count, average / peak call time) to `out` and
    // starts a new frame.
    void Report(small3::TextSink& out);
    // Slot 4: clears every entry's numbers and restarts the frame count.
    void Reset();
    r18::ListTableOwner* Table() const;  // slot 5
};

// Steering output filter: the desired velocity is kept on the surface the agent stands on
// (its contact's up vector) and, against a boundary edge, never points out through it.
// The last two filtered velocities are remembered.
struct ContactOwner {
    uint8_t pad_0[0x10];
    r18::EdgeContact contact_10;
};
struct VelocityFilter {
    uint32_t pad_0;
    ContactOwner* owner_4;
    uint8_t pad_8[0x158 - 8];
    Vec3 desired_158;
    uint8_t pad_164[4];
    int32_t historyIndex_168;
    bool hasHistory_16C;
    Vec3 history_170[2];
    void SetDesired(const Vec3& velocity);
};

// Ring of the last 1000 positions an agent passed (debug trail). A new position replaces
// the newest one while it stays within a tenth of a unit of the one before it.
struct PositionTrail {
    static constexpr int32_t kSize = 1000;
    Vec3 points_0[kSize];
    int32_t head_2EE0 = -1;  // newest point, -1 when empty
    int32_t tail_2EE4 = 0;   // oldest point
    void Add(const Vec3& p);
    // Draws the trail (oldest to newest) as debug lines placed by `frame`.
    void Draw(const small3::Mat44& frame, const debugdraw::Colour& colour) const;
};

// Moves `point` onto the closest area of `layer` within `radius` and then a thousandth of
// a unit towards the area's centre, so it ends up safely inside. Nothing changes when no
// area is close enough.
extern spatial::AreaFilter g_snapFilter;  // NOTE: NavPower global 0x011AD1AC
void SnapIntoClosestArea(spatial::SpaceGraphs& layer, Vec3* point, float radius);


// Debug text output (system +0x34): formatted text goes to the sink's slot 2 when enabled.
struct DebugTextSink {
    virtual void Slot0() {}
    virtual void Slot1() {}
    virtual void Write(const void* channel, const char* text) = 0;
};
struct DebugOutput {
    DebugTextSink* sink_0 = nullptr;
    bool enabled_70 = false;
};
extern DebugOutput* g_debugOutput;
extern uint32_t g_debugChannel;  // NOTE: NavPower global 0x011ADB20
void DebugPrintf(const char* fmt, ...);
// Prints `text` through DebugPrintf.
void DebugPrint(const char* text);
// Statistics dumps are enabled (NOTE: system +0x58 -> byte 0).
extern bool g_printStats;

}  // namespace navpower::r22

namespace navpower::replay {
class RecordReader;
// Replays a SetMoverSystemParams call read from the replay stream; always true.
bool PlayMoverSystemParams(RecordReader& r);

// Replay id -> live object maps kept by the mover / navigator modules.
// Set while the owning module is started (MoverSettings / NavigatorSettings::Start).
extern ReplayIdMap* g_moverReplayIds;      // system->+8->+0x10->+0x1C->+4
extern ReplayIdMap* g_navigatorReplayIds;  // NavigatorSettings::navigators_34
extern ReplayIdMap* g_repulsorReplayIds;   // NavigatorSettings::repulsors_44
extern ReplayIdMap* g_linkReservationReplayIds;  // NavigatorSettings::ownedObjects_54

// Playback of logged API calls: read the arguments, find the object by its replay id and
// repeat the call. All return true. NOTE: the original makes the call even for an unknown
// id (with a null object); the port skips it.
bool PlayMoverSetDebugName(RecordReader& r);
bool PlayNavigatorSetDebugName(RecordReader& r);
bool PlayNavigatorSetPos(RecordReader& r);
bool PlayNavigatorGetPosAlongPath(RecordReader& r);
bool PlayCreateNavigator(RecordReader& r);
bool PlayNavigatorCalculateNextNCorners(RecordReader& r);
bool PlayCreateLinkReservation(RecordReader& r);
bool PlayMoverApplyClientMotion(RecordReader& r);
bool PlayMoverGetDesiredMotion(RecordReader& r);
bool PlayMoverTurnToEnd(RecordReader& r);
bool PlayMoverSwapToDefaultJump(RecordReader& r);
bool PlayMoverStop(RecordReader& r);
bool PlayMoverFollowMover(RecordReader& r);
bool PlayMoverGetClosestReachablePos(RecordReader& r);
bool PlayMoverTeleport(RecordReader& r);
bool PlayMoverSetTune(RecordReader& r);
bool PlayCreateMover(RecordReader& r);
bool PlayMoverReplayPosRecords(RecordReader& r);
bool PlayMoverTeleportToSpace(RecordReader& r);
bool PlayMoverCalculateNextNCorners(RecordReader& r);
bool PlayMoverMoveInDirection(RecordReader& r);
bool PlayRepulsorSetRadiusData(RecordReader& r);
bool PlayNavigatorSetTune(RecordReader& r);
bool PlayNavigatorSetGoalPos(RecordReader& r);
}  // namespace navpower::replay

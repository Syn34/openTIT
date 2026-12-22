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
// Measures how long an agent stays within a small radius of a reference point.
struct StayTimer {
    float time_0;
    Vec3 anchor_4;
    // While `pos` stays within min(speed / 8, maxRadius) of the anchor the timer grows by
    // `dt`; otherwise it restarts at `pos`. A (near) zero speed just resets the timer.
    void Update(const Vec3& pos, float speed, float maxRadius, float dt);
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

// Points `slot` at the custom `link` a mover starts using: the previously held link loses
// a user, the new one gains one (its usage record is created on demand). A null link
// leaves everything unchanged.
void UseCustomLink(refs::RefPtr& slot, r23::LinkType* link);
extern uint32_t g_nextLinkReservationId;  // NOTE: system(0x011AD9B8)->+8->+0xC->+0x20
// A reservation of a custom link (vtable 0x00F2C940) held through a counted reference.
// Destroying it logs the destruction for replay (unless already released), gives the
// reservation back to the link and drops the reference.
class LinkReservation : public refs::DetachingHolder {
public:
    // Reserves `link` (may be null): references it, counts the reservation on the link's
    // usage record and, unless `silent`, logs the creation for replay.
    LinkReservation(r23::LinkType* link, bool silent);
    ~LinkReservation() override;
    refs::RefBlock* link_8 = nullptr;
    bool released_C = false;
    uint32_t replayId_10 = 0;
};

// Resource loaders registered per (component << 16 | resource type) key.
struct ResourceHandlerTable {
    using Handler = bool (*)(void* resource, uint32_t key, void* arg0, void* arg1);
    // Undoes a block's loader: (owner, key, the r23::BlockReader at the block).
    using RemoveHandler = bool (*)(void* resource, uint32_t key, void* reader);
    using VersionCheck = bool (*)(bool foreignOrder, const r8::SwappableHeader2& header);
    struct Entry {  // 0x10 bytes
        uint32_t key;
        Handler handler;
        RemoveHandler remove;  // called by ResourceManager::RemoveResource
        // Whether a header of this type can be loaded. NOTE: nothing in the game asks.
        VersionCheck isSupported_C;
    };
    Entry* entries_0 = nullptr;
    int32_t count_4 = 0;
    int32_t capacity_8 = 0;
    uint32_t category_C = 0;
    // Registers the hooks for resource type `key`; false (nothing changes) when the type
    // already has them.
    bool Register(uint32_t key, Handler handler, RemoveHandler remove, VersionCheck isSupported);
    // Hands a resource to the loader registered for `key`; logs and returns false when the
    // component or the resource type is unknown.
    bool AddResource(void* resource, uint32_t key, void* arg0, void* arg1) const;
};
extern const int32_t* g_componentSlots;  // NOTE: NavPower system +0x08 (one word per component)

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

// NavPower (bfx) helpers ported in round 23.
// NOTE: original names are not in the binary; names describe the role.
#pragma once

#include <cstdint>

#include "middleware/navpower/NavSmall.h"
#include "middleware/navpower/NavSmall3.h"
#include "middleware/navpower/NavArea.h"

namespace navpower::r23 {

using small::Vec3;
using small::Vec4;

// Clears a single 32-bit slot (handle, pointer or counter).
void ClearSlot(uint32_t* slot);

// Rotation quaternion (w first) for `angle` radians about the unit vector `axis`.
small3::QuatWxyz QuatFromAxisAngle(float angle, const Vec3& axis);

// Slope settings shared by the agents of one kind.
struct SlopeSettings {
    uint8_t pad_0[0xE8];
    float maxSlopeDegrees_E8;  // surfaces within this angle of "up" count as flat
    uint8_t alwaysUseUp_EC;
};
// Contact of an agent with the surface it stands on: a heading angle measured in the frame
// of the current area (rows 0 and 1 span the heading plane; row 2 is compared with "up"),
// and the resulting orientation frame, optionally blended from the previous rotation.
struct SurfaceContact {
    uint32_t pad_0;
    const SlopeSettings* settings_4;
    uint8_t pad_8[0xC - 0x8];
    float angle_C;           // heading angle (radians) in the area frame
    float scale_10;
    uint8_t pad_14[0x1C - 0x14];
    small3::Mat44 frame_1C;  // area frame (see BuildAreaFrame)
    uint8_t pad_5C[0x74 - 0x5C];
    small3::QuatWxyz previousRotation_74;
    float blendTime_84;
    float blendDuration_88;
    uint8_t blending_8C;
    uint8_t ignoreSlopeOverride_8D;
    uint8_t pad_8E[2];
    small3::Mat44 orientation_90;  // rows: forward, side, up; no translation

    Vec3 Row(int i) const { return {frame_1C.m[i][0], frame_1C.m[i][1], frame_1C.m[i][2]}; }
    // Direction of the heading: row 0 * cos(angle) + row 1 * sin(angle).
    Vec3 DirectionAtAngle() const;
    // Up vector to use for this contact: the world reference vector when the settings
    // force it (unless overridden) or when frame row 2 is within the slope limit of it,
    // otherwise frame row 2.
    Vec3 EffectiveUp() const;
    Vec3 ScaledEffectiveUp() const;  // EffectiveUp() * scale_10
    // Rebuilds orientation_90 from the heading and the effective up vector; while blending,
    // the result is slerped from previousRotation_74 by blendTime / blendDuration.
    void UpdateOrientation();
    // Points the heading along `dir` (projected into the surface when it is treated as
    // flat), then updates the orientation.
    void FaceDirection(const Vec3& dir);
    void FaceDirectionCopy(Vec3 dir);
    // Moves onto `area`: the heading keeps its world direction in the new area frame.
    // The slope override follows the area's bit 31 of ids_30.
    void SetArea(const area::Area* area);
};

// Rigid-body motion state: transform plus the swept (start/end of step) transform.
struct alignas(16) MotionState {
    Vec4 rotation[3];      // columns of the orientation matrix
    Vec4 translation_30;
    Vec4 centerOfMass0_40; // w: start time of the step
    Vec4 centerOfMass1_50; // w: inverse step length
    Vec4 rotation0_60;     // quaternion at the start of the step
    Vec4 rotation1_70;     // quaternion at the end of the step
    Vec4 centerOfMassLocal_80;
    Vec4 deltaAngle_90;
    Vec3 RotateToWorld(const Vec4& local) const;
    // Teleports the body to `position`: the step collapses to a single point.
    void WarpToPosition(const Vec4& position);
    // Moves the centre of mass in body space, shifting the swept centres to match.
    void SetCenterOfMassLocal(const Vec4& local);
    // Teleports the body to a new pose (quaternion x, y, z, w); the step collapses.
    void WarpToTransform(const Vec4& position, const Vec4& rotation);
    void WarpToRotation(const Vec4& rotation);  // keeps the current position
    // Same, from a rigid transform (three rotation columns plus translation).
    void WarpToMatrix(const Vec4 (&transform)[4]);
private:
    void CollapseStep(const Vec4& rotation);
};

}  // namespace navpower::r23

#include "middleware/navpower/NavSpatial.h"
#include "middleware/navpower/NavRefs.h"
#include "middleware/navpower/NavSpaces.h"
#include "middleware/navpower/NavLocked.h"
#include "middleware/navpower/NavRound8.h"
#include "middleware/navpower/NavRound18.h"

namespace navpower::r23 {

// Slerp set-up between two rotations (x, y, z, w). The end rotation is flipped onto the
// start's hemisphere so the blend takes the short way.
struct QuatBlend {
    Vec4 from_0;
    Vec4 to_10;
    float angle_20;     // angle between the two
    float invSin_24;    // 1 / sin(angle)
    bool linear_28;     // angle too small for slerp: blend linearly
    void Init(const Vec4& from, const Vec4& to);
    // Normalised blend at `t` (0 = from, 1 = to); identity (first component 1) when the
    // blend degenerates. NOTE: callers store the quaternions w first.
    Vec4 Evaluate(float t) const;
};

// Link crossing between two parallel edges: maps a point near one edge to the matching
// position on the other edge (same fraction along it).
struct EdgeCrossing {
    uint8_t pad_0[0x64];
    Vec3 nearA_64, nearB_70;  // first edge
    Vec3 farA_7C, farB_88;    // second edge
    Vec3 MapToOppositeEdge(const Vec3& p) const;
};

// Converts six consecutive 32-bit values (a box: min and max corners) between big- and
// little-endian byte order in place.
void ByteSwapBox(uint32_t (&words)[6]);

// Inverts a rigid transform in place: transposes the rotation and moves the translation
// into the inverted frame.
void InvertRigidTransform(small3::Mat44& m);

// Rigid transform (rows: rotated axes, row 3: translation) from pitch (euler.y, about the
// side axis) and yaw (euler.z, about up); euler.x is ignored.
void BuildTransformFromEuler(small3::Mat44& out, const Vec3& euler, const Vec3& translation);

// Half-edge of a planar subdivision (a tracking record used as an edge).
using HalfEdge = spatial::TrackingRecord;
// Splits a face with a new edge pair: `outA` runs from the head of `from` to the head of
// `to` (following `from`), `outB` the other way (following `to`).
void InsertDiagonal(spatial::TrackingRecordList& list, HalfEdge* from, HalfEdge* to, HalfEdge** outA,
                    HalfEdge** outB);

// Link with two halves (one per connected area); each half is registered with the link
// system's listener and chained into its owner's list.
struct LinkListener {
    virtual void Slot0() {}
    virtual void Slot1() {}
    virtual void Slot2() {}
    virtual void Slot3() {}
    virtual void Slot4() {}
    virtual void Slot5() {}
    virtual void OnLinkHalfRemoved(struct LinkHalf* half) = 0;
};
struct LinkHalf {
    virtual void Slot0() {}
    virtual void Destroy() = 0;
    uint8_t pad_4[0x20 - 0x4];
    small3::ChainOwner* owner_20;
    LinkHalf* partner_24;
    uint8_t pad_28[0x38 - 0x28];
    int32_t registered_38;
};
struct LinkSystem {
    uint8_t pad_0[0x4020];
    LinkListener* listener_4020;
    // Unregisters and destroys both halves of the link `half` belongs to.
    void DestroyLink(LinkHalf* half);
};

// Cursor over a serialized block that starts with a SwappableHeader-style header.
struct BlockReader {
    uint32_t* header_0;
    uint8_t* end_4;          // header + base + 0x18
    int32_t nativeOrder_8;   // 1 when the block was already in native order
    uint8_t* cursor_C;
    uint32_t fields_10[3];
    uint32_t category_1C;
    // Opens `header`; unless `assumeNative`, a byte-swapped header is converted in place
    // (its three words after the order mark) and marked native. The cursor starts at +0x18.
    void Open(uint32_t* header, bool assumeNative);
};

// Two-phase update over groups of updatables (each group keeps its members at +0xBC):
// every member gets PreUpdate(dt), then every member gets PostUpdate(dt).
struct Updatable {
    virtual void Slot0() {}
    virtual void Slot1() {}
    virtual void PreUpdate(float dt) = 0;
    virtual void PostUpdate(float dt) = 0;
};
struct UpdatableGroup {
    uint8_t pad_0[0xBC];
    Updatable** members_BC;
    int32_t memberCount_C0;
};
struct UpdateGroups {
    UpdatableGroup** groups_0;
    int32_t count_4;
    uint8_t pad_8[8];
    bool paused_10;
    void Update(float dt);
};

// Two tables of counted references kept by the replay resource registry (vtable
// 0x00F2C528): a heap-allocated table of {key pair, ref} and an inline table of {key, ref}.
template <typename Entry>
struct RefTable {
    Entry* data_0 = nullptr;
    int32_t count_4 = 0;
    int32_t capacity_8 = 0;
    void ReleaseAll();  // releases the refs (last first) and frees the storage
};
struct KeyPairRef {
    uint32_t key_0, key_4;
    refs::RefPtr ref_8;
    refs::RefPtr& Ref() { return ref_8; }
};
struct KeyRef {
    uint32_t key_0;
    refs::RefPtr ref_4;
    refs::RefPtr& Ref() { return ref_4; }
};
struct ResourceRefTables : small::Base00F2C538 {
    RefTable<KeyPairRef>* pairs_4 = nullptr;
    RefTable<KeyRef> singles_8;
    ~ResourceRefTables() override;
};

// Binary min-heap of {value, key} pairs ordered by unsigned key; 1-based (the caller puts
// a sentinel in slot 0).
struct KeyedMinHeap {
    spatial::PodArray<spatial::PodWords<2>> slots;  // w[0] value, w[1] key
    void Push(uint32_t value, uint32_t key);
    // Changes the key of `entry` (an element of slots) and restores the heap order by
    // moving it up or down.
    void UpdateKey(spatial::PodWords<2>* entry, uint32_t key);
};

// Weak reference: objects keep a shared proxy at +0 that holders count; when the last
// holder lets go the proxy is detached from its object and freed.
struct WeakProxy {
    struct WeakTarget* target_0;
    int32_t holders_4;
};
struct WeakTarget {
    WeakProxy* proxy_0;
};
void ReleaseWeakProxy(WeakProxy* proxy);
WeakProxy* AcquireWeakProxy(WeakTarget* target);  // creates the proxy on first use

// A target point plus the object it belongs to, with the owner's change counter value at
// the time it was last set.
struct TrackedTarget {
    Vec3 point_0;
    WeakProxy* object_C;
    uint32_t stamp_10;
};
extern uint32_t g_staleTargetStamp;  // NOTE: global at 0x011AD334; forces the next update
struct TargetPair {
    uint32_t version_0;  // bumped on every change
    uint32_t pad_4;
    const area::SpaceGraphs* graphs_8;  // graphs searched when resolving
    uint32_t layer_C;                   // plan layer searched
    uint32_t graphStamp_10;             // NOTE: version of the graph data; newer forces a re-resolve
    spatial::AreaFilter filter_14;
    uint8_t pad_20[0x34 - 0x20];
    uint32_t filterStamp_34;            // NOTE: version of the filter; newer forces a re-resolve
    uint8_t pad_38[0x40 - 0x38];
    TrackedTarget first_40;
    TrackedTarget second_54;
    // First target resolved onto the nav graph.
    Vec3 resolvedPoint_68;
    WeakProxy* resolvedArea_74;
    uint32_t resolvedStamp_78;
    uint32_t pointStamp_7C;
    uint32_t areaStamp_80;
    // Each setter stores the point and object, unless the target is current (not stale),
    // the point moved less than the tolerance and the object is unchanged.
    void SetFirst(const Vec3& point, WeakTarget* object);
    void SetSecond(const Vec3& point, WeakTarget* object);
    // Brings the resolved first target up to date: the area is the target's own object when
    // it is an area of the searched layer, else the closest area of that layer; the point
    // is the closest point of that area. False when the target is stale or no area is found.
    bool ResolveFirst();
    const Vec3* ResolvedFirstPoint();  // the resolved point, or the default vector
    const void* ResolvedFirstArea();   // the resolved area, or null
private:
    void Set(TrackedTarget& target, const Vec3& point, WeakTarget* object);
};

// Small map stored as a list of {key, value} words.
struct KeyValueList {
    spatial::PodArray<spatial::PodWords<2>> pairs;
    void Set(uint32_t key, uint32_t value);  // replaces the value of an existing key
};

// Up to eight components run together (slots filled by SetSlotIfFree), with a run state:
// 0 never started, 1 running, 2 stopped.
struct Component {
    virtual void Slot0() {}
    virtual void Destroy() = 0;
    virtual void Start() = 0;
    virtual void Slot3() {}
    virtual void Stop() = 0;
    virtual void Notify(void* arg) = 0;
    virtual void Update() = 0;
};
struct ComponentSet {
    Component* slots_0[8];
    int32_t state_20;
    void DestroyAll();         // destroys every component and clears the slots
    void Broadcast(void* arg); // Notify(arg) on every component
    bool Start();              // from "never started" or "stopped"; false otherwise
    void Stop();               // when running; components stop in reverse order
    void Update();             // when running
};

// Plane given by its normal and offset: points p with dot(normal, p) >= offset are above.
struct Plane {
    Vec3 normal;
    float offset;
};
// Finds the edge where the area's boundary passes from above the plane to below it and the
// crossing point on that edge. Gives {null, -1} when there is no such edge or the edge is
// (nearly) parallel to the plane.
void FindPlaneExitEdge(const area::Area& area, const Plane& plane, spatial::AreaEdgeRef* outEdge,
                       Vec3* outPoint);

// The walker behaviour (bfxWalkerBehavior, vtable 0x00F2C5D0, 0x2D4 bytes): the mover's
// default follow-path behaviour. Layout from its constructor (0x0068E6C8); the virtual
// methods ported so far live on the bfxWalkerBehavior view in NavTrivialVirtuals.h.
// Field names keep their offsets; most purposes are not known yet.
struct WalkerOwner {
    uint8_t pad_0[0x60];
    struct Link { uint8_t pad_0[0x70]; uint32_t field_70; }* link_60;
};
struct WalkerSlot {           // two of these at +0xB8 and +0xE0
    Vec3 vector_0{0, 0, 0};
    int32_t field_C = 4;
    int32_t field_10 = -1;
    uint8_t flag_14 = 0;
    uint32_t field_18 = 0, field_1C = 0, field_20 = 0;
    uint8_t flag_24 = 0;
};
extern uint32_t g_behaviourCategory;  // NOTE: allocation category at 0x011AE8BC
struct WalkerBehavior {
    virtual ~WalkerBehavior() = default;
    // `start` carries the start position at +0x30.
    WalkerBehavior(const uint8_t* start, WalkerOwner* owner);

    WalkerOwner* owner_4;
    Vec3 startPos_8;
    Vec3 field_20, field_30, field_3C, field_4C;  // reset to the default vector
    uint8_t flag_2C = 0, flag_48 = 0;
    uint32_t field_58 = 0;
    spatial::PodArray<uint32_t> list_5C;
    Vec3 field_6C{0, 0, 0}, field_78{0, 0, 0};
    uint8_t flag_84 = 0;
    Vec3 field_88{0, 0, 0};
    float maxTurnDegrees_94 = 180.0f;  // NOTE: 180 degrees; purpose guessed
    uint8_t flag_98 = 0;
    r8::RangeSettings range_9C;
    WalkerSlot slotA_B8, slotB_E0;
    uint8_t flag_10C = 1;
    uint32_t field_108 = 0;
    uint32_t field_110 = 0, field_114 = 0, field_118 = 0, field_11C = 0;
    uint8_t flag_124 = 0;
    uint8_t flags_128[2] = {0, 0}, flags_13C[2] = {0, 0};
    uint8_t flag_150 = 1, flag_151 = 0, flag_152 = 0;
    float field_154 = 0.0f;
    Vec3 field_158;
    uint8_t flag_164 = 0;
    uint32_t field_168 = 0;
    uint8_t flag_16C = 0;
    Vec3 field_170, field_17C, field_188;
    uint8_t block_194[0x78] = {};
    int32_t field_20C = -1;
    uint32_t field_210 = 0;
    float field_214 = 0.0f, field_218 = 0.5f, field_21C = 0.0f, field_220 = 0.0f;
    float field_224 = -1.0f;
    Vec3 field_228{0, 0, 0};
    float field_234 = 0.0f, field_238 = 0.0f, field_23C = -1.0f;
    uint8_t flag_240 = 0;
    spatial::PodArray<uint32_t> list_244, list_254;
    uint32_t field_264 = 0;
    uint8_t block_268[0x4C] = {};
    spatial::PodArray<uint32_t> list_2B4, list_2C4;
};
WalkerBehavior* NewWalkerBehavior(const uint8_t* start, WalkerOwner* owner);

// Rotation of a matrix (upper 3x3, rows = rotated axes) as a unit quaternion; a degenerate
// result falls back to the identity.
small3::QuatWxyz QuatFromMatrix(const small3::Mat44& m);

// Behaviours created for a mover by the behaviour factories. `context` holds the mover's
// agent block at +4 (mover + 0x138: linked position at +0x10, a state block at +0x88).
struct AgentBlock {
    uint8_t pad_0[0x10];
    small2::LinkedPosition linked_10;
    uint8_t pad_end[0x88 - 0x10 - sizeof(small2::LinkedPosition)];
    uint8_t state_88[1];  // NOTE: block used by the jumping behaviour; size unknown
};
struct BehaviourContext {
    uint32_t field_0;
    AgentBlock* agent_4;
};
// Puppet behaviour (vtable 0x00F2C760, 0x34 bytes): the client drives the mover directly.
struct PuppetBehavior {
    virtual ~PuppetBehavior() = default;
    BehaviourContext* context_4;
    AgentBlock* agent_8;
    Vec3 position_C;                 // from the start transform
    small3::QuatWxyz rotation_18;    // from the start transform
    Vec3 linkedPos_28;               // agent's nav-graph position, or zero when off the graph
    void SetTransform(const small3::Mat44& m);  // position and rotation from a transform
};
// Jumping behaviour (vtable 0x00F2C848, 0xB0 bytes).
struct TrackedItem;
struct OwnedObject {  // destroyed through vtable slot 1
    virtual void Slot0() {}
    virtual void Destroy() = 0;
};
struct JumpingBehavior : small::Base00F2C668 {
    ~JumpingBehavior() override;
    uint8_t* agentState_4;           // agent block + 0x88
    BehaviourContext* context_8;
    uint8_t pad_C[0x60 - 0xC];
    Vec3 position_60;
    uint8_t pad_6C[0x78 - 0x6C];
    small3::QuatWxyz rotation_78;
    uint32_t field_94 = 0, field_98 = 0;
    uint8_t flag_9C = 1, flag_9D = 0, flag_9E = 0;
    OwnedObject* owned_A0 = nullptr;
    refs::RefPtr ref_A4{nullptr};
    WeakProxy* weak_A8 = nullptr;
    TrackedItem* item_AC = nullptr;
};
// `start` is the start transform (rows = axes, row 3 = position).
PuppetBehavior* NewPuppetBehavior(const small3::Mat44& start, BehaviourContext* context);
JumpingBehavior* NewJumpingBehavior(const small3::Mat44& start, BehaviourContext* context);

// Frame of an area's plane: x along its first edge, y the polygon normal (from corners 0, 1
// and the normal vertex), z = y cross x; origin at zero.
void BuildAreaFrame(const area::Area& area, small3::Mat44& out);

// Items registered with the system's tracked-item list: each holds a counted reference and
// its node in the list. NOTE: the registry lives at system(0x011AD9B8)+0x38: item pool
// +0xC, list +0x10.
struct TrackedItemRegistry {
    spatial::NodePool* itemPool_C = nullptr;
    r18::PooledList* list_10 = nullptr;
};
extern TrackedItemRegistry g_trackedItems;
struct TrackedItem {
    refs::RefPtr ref_0;
    uint8_t pad_4[0x44 - 0x4];
    r18::PooledList::Node* node_44;
    // Takes the item off the registry list (its node goes back to the list's pool) and
    // drops its reference.
    void Detach();
};
// Detaches `item` (may be null) and returns it to the registry's item pool.
void FreeTrackedItem(TrackedItem* item);

// Probe result that can hold a tracked item while mode_0 is 1.
struct GroundProbe {
    int32_t mode_0;
    uint32_t pad_4;
    uint32_t field_8;
    uint32_t pad_C;
    Vec3 offset_10;
    TrackedItem* item_1C;
    // Stores the component of (p - origin) along `axis` (as axis * distance) and releases
    // the tracked item, if any.
    void SetOffsetAlong(const Vec3& p, const Vec3& origin, const Vec3& axis);
    void ReleaseItem();  // frees the tracked item and clears the slot
};

// Behaviours that forward a target to their agent's target pair (agent +0x64).
struct AgentTargets {
    uint8_t pad_0[0x64];
    TargetPair* targets_64;
};
struct AgentBehaviour4 {  // agent at +4
    uint32_t pad_0;
    AgentTargets* agent_4;
    void SetTarget(const Vec3& point, WeakTarget* object);
};
struct AgentBehaviour8 {  // agent at +8
    uint32_t pad_0, pad_4;
    AgentTargets* agent_8;
    void SetTarget(const Vec3& point, WeakTarget* object);
};

// Spaces updated by the core system (system +0x2C).
extern UpdateGroups* g_spaceGroups;
// Public API: advances the simulated time (system +0x1C) and updates every space.
// NOTE: with profiling enabled the original also times the update into a profiler slot.
void CoreSystemSimulate(float simTime);

// 0x40-byte header of a serialized nav graph: four words, five floats, a bounding box and
// a trailing word. Converted in place between byte orders.
struct GraphFileHeader {
    uint32_t words_0[4];
    float values_10[5];
    uint32_t bounds_24[6];  // min and max corners
    uint32_t field_3C;
    void SwapByteOrder();
};

// Custom link description as the client passes it (world space, handles) and as the space
// keeps it (space frame, counted/weak references).
struct ClientLinkSpec {
    refs::ObjectWithBlock* const* object_0;  // handle of the link's user object (may be null)
    Vec3 start_4;
    Vec3 end_10;
    spaces::Trackable* const* startArea_1C;  // area handles (may be null)
    spaces::Trackable* const* endArea_20;
};
struct LocalLinkSpec {
    refs::RefPtr object_0;
    refs::ObjectWithBlock* rawObject_4;
    Vec3 start_8;
    Vec3 end_14;
    spaces::AreaRef startArea_20;
    spaces::AreaRef endArea_28;
};
// Converts a client link description into `space`'s frame (transform at +0x3C).
void ToLocalLinkSpec(const api::Space& space, const ClientLinkSpec& in, LocalLinkSpec* out);

// Serialized tree block: bounding box (6 words), payload size in bytes, then the payload:
// a sequence of entries whose first word is negative for a one-word entry, otherwise
// followed by two floats. Converted in place between byte orders.
void SwapTreeBlockByteOrder(uint8_t* block);

// Converts a serialized area record (header plus its edges, see area::Area) in place
// between byte orders. The edge count is read once the header has been converted.
void SwapAreaByteOrder(area::Area* area);

// Up vector for standing on `area`: the world reference vector when the settings force it
// (unless the area overrides that, ids_30 bit 31) or when the area's plane normal is within
// the slope limit of it; otherwise the area's normal.
Vec3 EffectiveUpForArea(const area::Area& area, const SlopeSettings& settings);

// A point attached to an area: kept on the area's plane, with the area's normal and a
// weak reference to the area (areas keep their weak proxy in their first word).
struct SurfacePoint {
    uint32_t field_0;
    Vec3 position_4;
    WeakProxy* area_10 = nullptr;
    Vec3 normal_14;
    uint32_t pad_20[2];
    uint32_t field_28;
    // With an area: moves to the area's closest point, projected onto its plane, and
    // references the area. Without one only the position is stored.
    void Set(const Vec3& point, area::Area* area);
};

// Ring of pool-allocated nodes, each holding a counted reference (+0x48), kept at +0x24
// of its owner.
struct RefNode {
    uint8_t pad_0[0x48];
    refs::RefPtr ref_48;
    RefNode* next_50;
    RefNode* prev_54;
};
struct RefNodeRing {
    spatial::NodePool* pool_0;
    uint32_t pad_4;
    RefNode* sentinel_8;
};
struct RefNodeRingOwner {
    uint8_t pad_0[0x24];
    RefNodeRing ring_24;
    // Drops the first node that references the same block as `ref` (its reference is
    // released and the node goes back to the pool).
    void Remove(const refs::RefPtr& ref);
};

// Table of {id, reference block} pairs of the live replay objects. NOTE: reached in the
// original as system(0x011AD9B8)->+8->+4->+0x20, table at +0x14.
struct IdBlockTable {
    struct Entry {
        int32_t id;
        refs::RefBlock* block;
    };
    Entry* entries;
    int32_t count;
};
extern IdBlockTable* g_replayObjects;
// Object registered under `id`, or null. The block is briefly referenced while it is read
// (so an unreferenced block is cleaned up, as in the original).
refs::RefTarget* FindReplayObject(int32_t id);

// Public API: closest point (world space) of a referenced area to `worldPoint`. `info`
// (optional) gets the boundary edge the point lies on (-1 inside) and whether it is on one.
// A dead area reference gives the initial-position vector.
struct ClosestPointInfo {
    bool onEdge_0;
    int32_t edge_4;
};
Vec3 ClosestPointOnAreaRef(const spaces::AreaRef& ref, const Vec3& worldPoint, ClosestPointInfo* info);

// Rotation (w first) of the frame whose x axis is `forward` and whose z axis is `up` made
// orthogonal to it (y = forward x up).
small3::QuatWxyz QuatFromForwardUp(const Vec3& forward, const Vec3& up);

// Scheduler that can run the simulation step on another thread (system +0x40). Only the
// slots SystemSimulate uses are declared; NOTE: their exact purposes are inferred.
struct SimulationScheduler {
    virtual void Slot0() {}
    virtual void Slot1() {}
    virtual void Slot2() {}
    virtual void AfterSubmit() = 0;            // slot 3
    virtual void Slot4() {}
    virtual void Kick() = 0;                   // slot 5
    virtual void Slot6() {}
    virtual bool RunsAsync() = 0;              // slot 7
    virtual void Submit(refs::TrackedHandleF2C458* step) = 0;  // slot 8
};
extern SimulationScheduler* g_simScheduler;
// Public API: simulates `simTime` seconds, through the scheduler when it runs the
// simulation asynchronously (the step is queued as a value handle), else directly.
void SystemSimulate(float simTime);

// Cheap polar angle (radians, -pi..pi, rational approximation of atan2(y, x)).
float FastAtan2(float y, float x);
// Angle window seen from `origin` towards `point` in the plane of axes (a, -b): writes
// {angle + pi, angle} to out; a point on the origin gives the full window {pi, -pi}.
// `touched` (optional) gets its byte at +4 set. Always returns true.
struct AngleWindow {
    float upper;
    float lower;
};
struct TouchFlag {
    uint8_t pad_0[4];
    uint8_t touched_4;
};
bool AngleWindowTowards(AngleWindow* out, const Vec3& point, const Vec3& a, const Vec3& b, const Vec3& origin,
                        TouchFlag* touched);

// Polar angles (FastAtan2 in the plane of axes a, b, seen from `origin`) of two points.
AngleWindow AnglesOfSegment(const Vec3& p, const Vec3& q, const Vec3& origin, const Vec3& a, const Vec3& b);

// Gives every linked edge of `polygon` (and the matching edge of its neighbour) a travel
// cost (vertex field +0x14): the centre-to-centre distance scaled by 500 / context value
// and by the sum of both polygons' cost classes (shape bits 20..23), plus one, truncated.
void AssignEdgeCosts(small3::Polygon& polygon);

// For an unlinked edge: walks around its end corner through the linked neighbours to the
// last polygon reached and, when that polygon (an allocated one, header bit 31) has an open
// edge ending where this edge starts, links the two edges to each other.
void StitchOpenEdge(const small3::PolygonEdgeRef& edge);

// Ray origin + dir * t for t in [0, *maxT] against the area's plane: on a hit inside the
// area's prism (tolerance: context value * 1e-4) *maxT becomes the hit parameter, *hitArea
// the area, and the result is true.
bool RayHitsArea(const area::Area& area, const Vec3& origin, const Vec3& dir, float* maxT,
                 const area::Area** hitArea);

// Area-weighted centroid of a polygon (fan triangles from the first point); the plain
// average of the points for fewer than three points or a degenerate polygon, the default
// vector for none.
Vec3 PolygonCentroid(const Vec3* points, int32_t count);

// One of six fixed axis-permutation frames (0..5); any other index gives the identity.
// NOTE: the original copies a runtime global matrix (0x011ADA80 + 0x48) for other indices,
// set up as the identity.
small3::Mat44 AxisFrame(uint32_t index);

// Splits the face of `from` with a new edge pair (see InsertDiagonal): `outA` keeps the old
// face, the edges around `outB` get a new face copied from it. Both new edges are marked
// (flag bit 14). The mesh object keeps its edges (TrackingRecordList view) and its faces
// (OwnedRecordList view). Returns the new face.
spatial::OwnedRecord* SplitFace(spatial::TrackingRecordList& mesh, HalfEdge* from, HalfEdge* to, HalfEdge** outA,
                                HalfEdge** outB);

// The axis frame of the current context (see AxisFrame), translated by `offset`.
small3::Mat44 ContextFrame(const Vec3& offset);

// Owner of the axis context: copies a context in, derives its up vector (and, unless the
// context's axis index is 2, the forward axis of the current context) and updates its
// components.
struct AxisContext {
    float value_0;
    uint32_t axisIndex_4;
    uint8_t flag_8;
};
struct AxisVectors {
    Vec3 up_0;
    Vec3 forward_C;
};
struct AxisContextOwner {
    uint32_t pad_0;
    AxisContext* context_4;
    ComponentSet* components_8;
    uint8_t pad_C[0x28 - 0xC];
    AxisVectors* vectors_28;
    void SetContext(const AxisContext& context);
};

// The navigator's goal: a target pair at +0xB0 (first = goal).
struct NavigatorGoal {
    uint32_t pad_0[2];
    const area::Space* space_8;
    uint32_t replayId_C;
    uint8_t pad_10[0xB0 - 0x10];
    TargetPair targets_B0;
    const void* GoalArea();  // resolved goal area, or null
    Vec3 GoalPoint();        // resolved goal point, or the default vector
    bool GoalAreaNormal(Vec3* out);  // plane normal of the goal area; false without one
};
// Public API (navigator GetPos): the navigator's resolved position in world space.
Vec3 NavigatorGetPos(NavigatorGoal* navigator);
// Public API (navigator GetArea): reference to the navigator's resolved area (empty
// reference without one), in the navigator's space.
spaces::AreaRef* NavigatorGetArea(spaces::AreaRef* out, NavigatorGoal* navigator);

// Callbacks run when the system stops (system +0x4C): run in ascending priority order.
struct ShutdownCallbacks {
    struct Entry {  // 0x14 bytes
        uint32_t field_0, field_4;
        void (*callback_8)();
        uint32_t field_C;
        float priority_10;
    };
    struct OwnerSlot {
        OwnedObject* object;
    };
    Entry* entries_0;
    int32_t count_4;
    int32_t capacity_8;
    uint32_t category_C;
    OwnerSlot* owner_10;  // object destroyed before the callbacks run
    uint32_t pad_14;
    struct Buffer {
        void* data_0;
        int32_t count_4;
        int32_t capacity_8;
    }* buffer_18;
    void Run();
    void Release();  // frees the buffer, the owner slot (destroying its object) and entries
};
void DestroyShutdownCallbacks(ShutdownCallbacks* callbacks);  // Release + free (null ok)
extern ShutdownCallbacks* g_shutdownCallbacks;
void RunShutdownCallbacks();  // no-op without a callback list

// System parts SystemStop works on (NOTE: system +0x08, +0x48 and +0x2C -> +0x1C).
extern ComponentSet* g_systemComponents;
}  // namespace navpower::r23
namespace navpower::r22 { struct OwnedObjectList; }
namespace navpower::r23 {
extern r22::OwnedObjectList* g_systemObjects;
extern refs::RefPtr* g_defaultSpaceHandle;
// Public API: stops a running system (reports and ignores the call otherwise).
void SystemStop();

}  // namespace navpower::r23
namespace navpower { struct Mover; }
namespace navpower::r23 {
// Recorded mover positions: {replay id, position} per mover.
struct MoverPositionRecord {
    uint32_t replayId_0;
    Vec3 position_4;
};
struct MoverPositionList {
    MoverPositionRecord* records_0;
    int32_t count_4;
};
// Mover registry with the largest distance between a recorded position and where the
// mover's behaviour is now.
struct MoverRegistry {
    uint32_t pad_0[2];
    Mover** movers_8;
    int32_t moverCount_C;
    uint8_t pad_10[0x34 - 0x10];
    float maxDeviation_34;
    // Sets maxDeviation_34 from the records (movers that are not found are skipped).
    void MeasureDeviation(const MoverPositionList& records);
};

// Graph node with a visit stamp (+4) and its links (+0x18): {node, two words} each.
struct LinkedNode {
    struct Link {
        LinkedNode* node;
        uint32_t field_4, field_8;
    };
    uint32_t pad_0;
    uint32_t visitStamp_4;
    uint8_t pad_8[0x18 - 0x8];
    Link* links_18;
    int32_t linkCount_1C;
};
// Depth-first walk from `start`: every node reached is stamped with `stamp` and appended to
// `out` (nodes already carrying the stamp are not entered again).
void CollectConnected(LinkedNode* start, uint32_t stamp, HeapArray<LinkedNode*>& out);

}  // namespace navpower::r23

// NavPower (bfx) helpers ported in round 23.
// NOTE: original names are not in the binary; names describe the role.
#pragma once

#include <cstdint>

#include "middleware/navpower/NavSmall.h"
#include "middleware/navpower/NavSmall3.h"

namespace navpower::r23 {

using small::Vec3;
using small::Vec4;

// Clears a single 32-bit slot (handle, pointer or counter).
void ClearSlot(uint32_t* slot);

// Rotation quaternion (w first) for `angle` radians about the unit vector `axis`.
small3::QuatWxyz QuatFromAxisAngle(float angle, const Vec3& axis);

// A heading that turns in a plane: the direction at `angle_C` between two basis vectors.
struct PlanarArc {
    uint8_t pad_0[0xC];
    float angle_C;
    uint8_t pad_10[0x1C - 0x10];
    Vec3 axisA_1C;  // direction at angle 0
    uint32_t pad_28;
    Vec3 axisB_2C;  // direction at angle pi/2
    Vec3 DirectionAtAngle() const;
};

// Slope settings shared by the agents of one kind.
struct SlopeSettings {
    uint8_t pad_0[0xE8];
    float maxSlopeDegrees_E8;  // surfaces within this angle of "up" count as flat
    uint8_t alwaysUseUp_EC;
};
// Contact of an agent with the surface it stands on.
struct SurfaceContact {
    uint32_t pad_0;
    const SlopeSettings* settings_4;
    uint8_t pad_8[0x10 - 0x8];
    float scale_10;
    uint8_t pad_14[0x3C - 0x14];
    Vec3 normal_3C;
    uint8_t pad_48[0x8D - 0x48];
    uint8_t ignoreSlopeOverride_8D;
    // Up vector to use for this contact: the world reference vector when the settings
    // force it (unless overridden) or when the surface is flatter than the slope limit,
    // otherwise the surface normal.
    Vec3 EffectiveUp() const;
    Vec3 ScaledEffectiveUp() const;  // EffectiveUp() * scale_10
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
#include "middleware/navpower/NavRound8.h"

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
    uint8_t pad_4[0x40 - 0x4];
    TrackedTarget first_40;
    TrackedTarget second_54;
    // Each setter stores the point and object, unless the target is current (not stale),
    // the point moved less than the tolerance and the object is unchanged.
    void SetFirst(const Vec3& point, WeakTarget* object);
    void SetSecond(const Vec3& point, WeakTarget* object);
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
};
// Jumping behaviour (vtable 0x00F2C848, 0xB0 bytes).
struct JumpingBehavior {
    virtual ~JumpingBehavior() = default;
    uint8_t* agentState_4;           // agent block + 0x88
    BehaviourContext* context_8;
    uint8_t pad_C[0x60 - 0xC];
    Vec3 position_60;
    uint8_t pad_6C[0x78 - 0x6C];
    small3::QuatWxyz rotation_78;
    uint32_t field_94 = 0, field_98 = 0;
    uint8_t flag_9C = 1, flag_9D = 0, flag_9E = 0;
    uint32_t fields_A0[4] = {};
};
// `start` is the start transform (rows = axes, row 3 = position).
PuppetBehavior* NewPuppetBehavior(const small3::Mat44& start, BehaviourContext* context);
JumpingBehavior* NewJumpingBehavior(const small3::Mat44& start, BehaviourContext* context);

// Frame of an area's plane: x along its first edge, y the polygon normal (from corners 0, 1
// and the normal vertex), z = y cross x; origin at zero.
void BuildAreaFrame(const area::Area& area, small3::Mat44& out);

}  // namespace navpower::r23

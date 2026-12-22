// NavPower (bfx) helpers ported in round 23.
// NOTE: original names are not in the binary; names describe the role.
#pragma once

#include <cfloat>
#include <cstdint>

#include "middleware/navpower/NavSmall.h"
#include "middleware/navpower/NavSmall3.h"
#include "middleware/navpower/NavArea.h"
#include "middleware/navpower/NavComponent.h"
#include "middleware/navpower/NavLinkListener.h"

namespace navpower { struct Space; }
namespace navpower::sap { struct Body; }
namespace navpower::r26 { struct LocalCorner; struct WorldCorner; }
namespace navpower::spaces { struct Trackable; }
namespace navpower::edgewalk { struct EdgeRef; }
namespace navpower::r13 { struct CopiedWordArray; }
namespace navpower::r18 { struct LinkNode; }
namespace navpower::r23 { struct PathCostSample; }
namespace navpower::replay { struct LinkData; }
namespace navpower::refs { struct RefBlock; }
namespace navpower::r23 {

using small::Vec3;
using small::Vec4;

// Rotation quaternion (w first) for `angle` radians about the unit vector `axis`.
small3::QuatWxyz QuatFromAxisAngle(float angle, const Vec3& axis);

// Slope settings shared by the agents of one kind.
struct SlopeSettings {
    uint8_t pad_0[0xE8];
    float maxSlopeDegrees_E8;  // surfaces within this angle of "up" count as flat
    uint8_t alwaysUseUp_EC;
    uint8_t pad_ED[3];
    // Seconds the orientation blend takes for a half turn (180 degrees) of surface normal.
    float normalBlendSeconds_F0;
};
// Contact of an agent with the surface it stands on: a heading angle measured in the frame
// of the current area (rows 0 and 1 span the heading plane; row 2 is compared with "up"),
// and the resulting orientation frame, optionally blended from the previous rotation.
struct SurfaceContact {
    const navpower::Space* space_0;  // space of the agent (its mover module's last step time is read)
    // NOTE: really the agent's replay::MoverTune; this view only names the slope fields.
    const SlopeSettings* settings_4;
    // Facing rule (values of navpower::MoverFacing): 0 direction of travel, 1 strictly the
    // direction of travel, 2 towards facingPoint_5C, 3 along facingDir_68.
    int32_t facingMode_8;
    float angle_C;           // heading angle (radians) in the area frame
    float scale_10;          // NOTE: the mover reads this as its current turn rate (rad/s)
    uint32_t settled_14;     // 1 once the heading is lined up and the turn has stopped
    // @func 0x0068A8CC SurfaceContact::SetTargetTurnRate
    void SetTargetTurnRate(float rate) { targetTurnRate_18 = rate; }

    float targetTurnRate_18; // turn rate (rad/s) requested by client motion
    small3::Mat44 frame_1C;  // area frame (see BuildAreaFrame)
    Vec3 facingPoint_5C;
    Vec3 facingDir_68;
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
    // Signed angle (radians, -pi..pi) from the direction `dir` (taken in the surface plane
    // of the effective up vector) to the current heading.
    float HeadingAngleFrom(const Vec3& dir) const;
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
    // Crosses from area `from` onto area `to` over a hinge along `hingeAxis` (unit vector):
    // the heading direction is rotated about the hinge from the old surface plane into the
    // new one, the frame switches to `to`, and the orientation starts (or extends) a blend
    // whose length grows with the angle between the two surface normals.
    void CrossOntoArea(const area::Area& from, const area::Area& to, const Vec3& hingeAxis);

    // Facing rules (see facingMode_8); point and direction requests also clear settled_14.
    void FaceDirectionOfTravel();
    void FaceStrictlyDirectionOfTravel();
    void FacePoint(const Vec3& point);
    void FaceFixedDirection(const Vec3& dir);
    // The contact orientation with its origin moved to `origin`.
    void TransformAt(const Vec3& origin, small3::Mat44& out) const;

    // Direction the agent at `pos` moving with `velocity` wants to face under the facing
    // rule; `goal` is where it is heading (used by the direction-of-travel rule, which
    // allows backpedalling and sidestepping at low speed).
    Vec3 FacingTarget(const Vec3& pos, const Vec3& velocity, const Vec3& goal) const;
    // Angle between the current heading and FacingTarget() (see HeadingAngleFrom).
    float AngleToFacingTarget(const Vec3& pos, const Vec3& velocity, const Vec3& goal) const;
    // One turning step of `dt` seconds towards FacingTarget(): the turn rate (scale_10)
    // accelerates within the tune's turn speed and acceleration angle; with client motion
    // the rate requested by the client (targetTurnRate_18) may drive the heading instead.
    void TurnTowardsFacing(const Vec3& pos, const Vec3& velocity, float dt, const Vec3& goal, bool clientMotion);
};

// Turn controller: acceleration (rad/s^2, within +-maxAccel) to apply this step so that an
// angle `current` turning at `rate` reaches `target` without overshooting.
float SolveTurnAcceleration(float current, float target, float rate, float maxAccel, float dt);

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
#include "middleware/navpower/NavDebugDraw.h"
#include "middleware/navpower/NavRefs.h"
#include "middleware/navpower/NavSpaces.h"
#include "middleware/navpower/NavLocked.h"
#include "middleware/navpower/NavMoverTypes.h"
#include "middleware/navpower/NavRound8.h"
#include "middleware/navpower/NavRound18.h"
#include "middleware/navpower/NavReplayRead.h"
#include "middleware/navpower/NavReplaySpecs.h"
#include "middleware/navpower/NavObstacles.h"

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
void InsertDiagonal(spatial::HalfEdgeMesh& list, HalfEdge* from, HalfEdge* to, HalfEdge** outA,
                    HalfEdge** outB);

// Link with two halves (one per connected area); each half is registered with the link
// system's listener and chained into its owner's list.
// Type object of a custom link (behaviour shared by its links).
struct LinkHalf;
// Reservations alive on a custom link (vtable 0x00F2C950), created the first time one is made.
struct LinkUsage : small::Base00F2C960 {
    int32_t users_4 = 0;         // movers currently using the link
    int32_t reservations_8 = 0;
    // NOTE: the code after this function (0x006C0430) is a static initialiser of a default table.
    // @func 0x006C03F4 LinkUsage::~LinkUsage  (deleting destructor)
    ~LinkUsage() override = default;
    static void operator delete(void* p) { small::FreeNavObject(p); }
};
// The type owns its usage record; its halves are destroyed by islands::DestroyTypeLinks.
struct LinkType : refs::DetachingHolder {
    ~LinkType() override;
    // The usage record, created on first use.
    LinkUsage& Usage();
    // Changes the plan layers the type has links on: links on layers dropped from `mask` are
    // destroyed, layers added get their links generated; layers_20 becomes `mask`.
    void SetLayers(uint32_t mask);
    // Enables or disables every link of the type (LinkHalf::flags_2C bit 31 on both halves);
    // halves whose usability changes update the islands and the search cache.
    void Enable(bool enable);
    // Applies new link settings: plan layers (links regenerated), direction (the reverse halves
    // blocked through bit 30), type bits (islands and cache refreshed); stores all of `data`.
    void SetLinkData(const replay::LinkData& data);
    // Creates this type's links on plan layer `layer` (bit index `layerIndex`); islands the new
    // links join are queued in `pending` (an islands::IslandRefreshList).
    virtual void GenerateLinks(spatial::SpaceGraphs& layer, void* pending) = 0;
    // Where a mover entering the link at `entry` comes out.
    virtual Vec3 ExitPoint(const Vec3& entry) const = 0;
    // The link's entry and exit edges (two points each, space coordinates; slots 4/5).
    virtual void EntryEdge(Vec3 out[2]) const = 0;
    virtual void ExitEdge(Vec3 out[2]) const = 0;
    // Draws the links on the plan layers in `layerMask` (slot 6) and their approach and jump
    // ranges (slot 7).
    virtual void DebugDraw(const small3::Mat44& frame, uint32_t layerMask) const = 0;
    virtual void DrawRanges(const small3::Mat44& frame, uint32_t layerMask) const = 0;
    // Whether the link lies wholly outside `view` (slot 8).
    virtual bool IsOutside(const r13::PlaneRegion& view) const = 0;
    const area::PlanLayerTable* planner_8 = nullptr;  // planner the type belongs to
    spatial::PodArray<LinkHalf*> links_C;  // link halves of this type
    uint32_t layers_20 = 0;  // plan layers (bit n = layer n) the type creates links on
    // NOTE: 1 makes the jump start in its waiting state (the client drives the link).
    int32_t entryMode_24 = 0;
    uint32_t typeBits_2C = 0;  // matched against a search's link type mask
    float approachRange_38 = 0;  // arrival range used when walking to the link's entry
    float jumpReach_3C = 0;      // the jump may start this close to the entry segment
    bool exactApproach_40 = false;  // NOTE: copied into the approach range's enabled_8
    // NOTE: used as an additive cost by FindCheapestLinkTo and as a length factor by
    // FindShortcutLink.
    float cost_30 = 0.0f;
    LinkUsage* usage_60 = nullptr;
    uint32_t replayId_5C = 0;  // id the replay recorder knows the link by
    // Remaining fields of the type's LinkData (+0x20..+0x54 in the original).
    bool bidirectional_28 = true;
    float maxSnapDist_34 = 0;
    uint64_t userData_48 = 0;
    uint32_t maxSimultaneous_50 = 0;
    bool enabled_58 = true;
};
// Debug colours of custom links (0x011ACD04).
struct LinkDebugColours {
    debugdraw::Colour unusable{1, 0, 0, 1};         // neither half usable (and the bare type)
    debugdraw::Colour usable{0.5f, 0, 1, 1};        // a link that can be taken
    debugdraw::Colour endMarker{0, 1, 1, 1};        // crosses on the type's end points
    debugdraw::Colour approachRange{0, 1, 0, 1};    // approach range circles
    debugdraw::Colour jumpReach{0, 0.5f, 1, 1};     // jump reach circles
    debugdraw::Colour stripApproach{0, 1, 0, 1};    // strip links: approach range capsules
    debugdraw::Colour stripReach{0, 0.5f, 1, 1};    // strip links: jump reach capsules
};
extern LinkDebugColours g_linkColours;

// One end of a custom link, chained (next_28) into the list its area keeps at +8.
// NOTE: vtable 0x00F2C0D8.
struct LinkHalf : refs::DetachingHolder {
    // @func 0x00A6A59C LinkHalf::~LinkHalf
    // @func 0x00A6A6A8 LinkHalf::~LinkHalf  (deleting destructor)
    ~LinkHalf() override = default;
    small3::Segment entry_8;      // where the link can be entered
    area::Area* owner_20;  // the area this end lies in (its links_8 chain holds this half)
    LinkHalf* partner_24;
    LinkHalf* next_28;
    uint32_t flags_2C;  // bit 31 enabled, bits 29/30 block it
    const LinkType* type_30;
    spatial::SpaceGraphs* layer_34;  // plan-layer record the link was registered in (its search workspace is the link listener)
    r18::LinkNode* registered_38;  // the search workspace's cache node for this half (null: none)

    bool Usable() const { return (flags_2C & 0x80000000u) && !(flags_2C & 0x60000000u); }
    // NOTE: bits 27..28 of flags_2C: 1 on the exit half (kLinkHalfExit), reported to the
    // client as "one way".
    uint32_t DirectionMode() const { return (flags_2C >> 27) & 3; }
    // Where a mover entering at `entry` comes out, moved onto the partner half's area
    // (unchanged when there is no area).
    Vec3 ExitOnArea(const Vec3& entry) const;
    // Where the jump of a mover at `from` lands: the exit point of the entry segment's
    // closest point; without `toEndPointOnly` shifted by the mover's offset from the segment.
    Vec3 LandingPoint(const Vec3& from, bool toEndPointOnly) const;
};
// Whether the link behind the counted reference to one of its halves takes no more movers:
// its reservation limit (maxSimultaneous_50, 0 = none) is reached, or the link is gone.
bool IsLinkFull(const refs::RefBlock* half);
// Takes `half` out of its area's link chain (no-op when absent).
void UnchainLinkHalf(area::Area& area, LinkHalf* half);
// Planner state read by AreaStepCost (only its per-step base cost).
struct PathCostGraph {
    uint8_t pad_0[0x14];
    uint32_t stepCost_14;  // NOTE: name inferred from its use as an integer base cost
};
// Cost of moving from area `from` to the next area `to` of a path (always >= 1 for the
// float forms). With a custom `link`: the distance between the area centres scaled by the
// params' weight and the link cost, raised by the link's current users when penalising.
// Without a link: either the integer form (`integerCost`: the graph's step cost raised by
// the target's crowding percentage and the area's penalty class) or the centre distance
// raised by crowding and scaled by the mean traversal class of both areas and the weight.
// `params` is the converted cost sample (SampleOut: tag = penalise crowding, centi14 =
// crowding percent, centi18 = cap in percent (0: none), weight = distance scale).
uint32_t AreaStepCost(const PathCostGraph* graph, const area::Area* from, const area::Area* to,
                      const small3::SampleOut& params, const LinkType* link, bool integerCost);
// Runs a path search job on an SPU (SPURS job with the search program); 0 on success, 2
// when the job could not be run, in which case the caller searches on the PPU.
// NOTE: the port has no SPUs: the job is always reported as not run.
struct PathSearchJob;
int32_t RunPathSearchJobOnSpu(PathSearchJob* job);
// Area filter extended with the custom link types a search may use.
struct LinkSearchFilter : spatial::AreaFilter {
    uint32_t linkTypes_C;
};
// Among the usable links starting in `area` and leading into `target` whose type passes the
// filter, the one with the lowest cost of walking from `from` to its entry (scaled by the
// area's traversal class, or its penalty class when the filter penalises the area) plus
// crossing it; null when none.
const LinkHalf* FindCheapestLinkTo(const area::Area* area, const area::Area* target, const Vec3& from,
                                   const LinkSearchFilter& filter);
// The usable link starting in `area` and ending in `target` that makes the trip from -> to
// shortest (walk to its entry, scaled crossing, walk from its exit), provided it beats the
// straight distance; null when none does.
const LinkHalf* FindShortcutLink(const area::Area* area, const area::Area* target, const Vec3& from,
                                 const Vec3& to, const LinkSearchFilter& filter);
// Unregisters both halves of the link `half` belongs to from the layer's link listener and
// destroys them.
void DestroyLink(spatial::SpaceGraphs& layer, LinkHalf* half);

// Cursor over a serialized block that starts with a SwappableHeader-style header.
// The payload is a sequence of nested blocks, each led by a BlockHeader.
struct BlockReader {
    struct BlockHeader {
        uint32_t type_0;            // resource key (component << 16 | type)
        uint32_t size_4;            // payload bytes after the header
        uint32_t pointers64_8;      // non-zero: written for 64-bit pointers
    };
    uint32_t* header_0;
    uint8_t* end_4;          // header + base + 0x18
    int32_t nativeOrder_8;   // 1 when the block was already in native order
    uint8_t* cursor_C;
    spatial::PodArray<BlockHeader*> blocks_10;  // blocks entered (innermost last)
    // Opens `header`; unless `assumeNative`, a byte-swapped header is converted in place
    // (its three words after the order mark) and marked native. The cursor starts at +0x18.
    void Open(uint32_t* header, bool assumeNative);
    // Enters the block at the cursor: its header is brought into native order and the
    // cursor moves to the payload.
    BlockHeader* PushBlock();
    // Leaves the innermost block: the cursor moves past its payload.
    void Pop();
};

// Binary min-heap of {value, key} pairs ordered by unsigned key; 1-based (the caller puts
// a sentinel in slot 0).
struct KeyedMinHeapSlot {
    const area::Area* area;  // NOTE: a 32-bit area word in the original 8-byte slot
    uint32_t key;
};
struct KeyedMinHeap {
    spatial::PodArray<KeyedMinHeapSlot> slots;
    void Push(const area::Area* area, uint32_t key);
    // Changes the key of `entry` (an element of slots) and restores the heap order by
    // moving it up or down.
    void UpdateKey(KeyedMinHeapSlot* entry, uint32_t key);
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
// Appends a held copy of `proxy` (null allowed; it may live in the list itself).
void PushWeakProxy(spatial::PodArray<WeakProxy*>& list, WeakProxy* const& proxy);
// Path area lists (TargetPair::pathAreas_A8): each entry holds its area's weak proxy and
// counts one user of the area record. Reserve keeps the entries (re-counted into the new
// storage); PushBack appends a counted copy of `area` (which may live in the list itself).
void ReservePathAreas(spatial::PodArray<WeakProxy*>& list, int32_t capacity);
void PushPathArea(spatial::PodArray<WeakProxy*>& list, WeakProxy* const& area);
// Takes / gives back one counted hold of a path area entry (the proxy's holder count and
// the area's user count).
void HoldPathArea(WeakProxy* area);
void DropPathArea(WeakProxy* area);
WeakProxy* AcquireWeakProxy(WeakTarget* target);  // creates the proxy on first use

// A target point plus the object it belongs to, with the owner's change counter value at
// the time it was last set.
// What NextCorners is asked for (the client's CalculateNextNCorners arguments).
struct CornerRequest {
    int32_t maxCorners_0;
    float maxDistance_4;              // corners stop once the path is this long
    uint8_t everyAreaBoundary_8;      // add a corner where the path crosses each area edge
    uint8_t includeStart_9;           // the start point is the first corner
};
struct TrackedTarget {
    Vec3 point_0;
    WeakProxy* object_C;
    uint32_t stamp_10;
};
extern uint8_t g_traceRebuilds;  // NOTE: NavPower debug byte at 0x011AD414; reports each replan
// Distance limit of the corner path PathLength measures (0x011AD338: none).
extern float g_pathLengthCornerDistance;
extern uint32_t g_staleTargetStamp;  // NOTE: global at 0x011AD334; forces the next update
extern float g_targetPairDefault;    // NOTE: 0x011AD338 (word after g_staleTargetStamp)
extern const uint8_t g_defaultTargetFlags[3];  // NOTE: NavPower global 0x011AD1CC
// One step of a planned path (0x48 bytes): the link crossed there, counted.
struct PathStep {
    Vec3 entry_0;               // where the step starts
    Vec3 exit_C;                // where it ends
    Vec3 direction_18;          // unit direction from entry_0 to exit_C (zero when they meet)
    int32_t kind_24;            // NOTE: 1 restarts the unfolded frame (see UnfoldPathStep)
    refs::RefBlock* link_28;    // link taken by the step (counted), or null
    uint32_t flags_2C;          // top four bits: step flags (copied when steps shift)
    Vec3 unfoldedEntry_30;      // entry_0/exit_C laid out in the unfolded path frame
    Vec3 unfoldedExit_3C;
};
// Path step lists (TargetPair::pathSteps_B8): steps hold a counted reference to their link.
void ReservePathSteps(spatial::PodArray<PathStep>& list, int32_t capacity);
// Corners of a path from `from` to `to` through the area chain `areas` (start point first,
// a corner at every area crossing; `detour` lets the markers reroute around inner vertices).
bool CornersAlongAreaChain(const Vec3& from, const Vec3& to, spatial::PodArray<const area::Area*>& areas,
                           const replay::PathSpec& spec, bool detour, int32_t maxCount,
                           spatial::PodArray<r26::LocalCorner>& out);
void PushPathStep(spatial::PodArray<PathStep>& list, const PathStep& step);
// A point of interest on the planned path, owned by the step `step_18` steps ahead.
// Marker kinds (word_1C): the corner at a step's exit end / entry end that the path turns
// around, a custom link's entry and exit, and the end of the funnel (the goal or the
// closest point of a link step's crossing).
enum : uint32_t { kMarkerExitCorner = 0, kMarkerEntryCorner = 1, kMarkerLinkEntry = 2, kMarkerLinkExit = 3, kMarkerEnd = 4 };
struct PathMarker {
    Vec3 point_0;     // world (space-local) position
    Vec3 vector_C;    // position in the unfolded path frame
    int32_t step_18;
    uint32_t word_1C; // marker kind (kMarker*)
};
// A link taken by the planned path (counted) and a per-link word.
struct PathLink {
    refs::RefBlock* link_0;
    int32_t step_4;  // index of the path step the link belongs to
};
// Route state of a navigator (+0xB0) or a mover agent (heap, agent +0x64): the two
// targets (first = own position, second = goal), each resolved onto the plan layer, and
// the path planned between them. Every change bumps version_0 and is stamped with it.
struct TargetPair {
    // Binds the pair to `space`'s plan layer `layer` with the path spec (whose first words
    // are the area filter) and the three option flags; every stamp starts stale.
    TargetPair(navpower::Space* space, uint32_t layer, const replay::PathSpec& spec, const uint8_t flags[3]);
    // Drops the planned path (its link references and area proxies) and the target proxies.
    ~TargetPair();
    TargetPair(const TargetPair&) = delete;
    TargetPair& operator=(const TargetPair&) = delete;

    uint32_t version_0;  // bumped on every change
    navpower::Space* space_4;
    const area::PlanLayerTable* graphs_8;  // space->PlanLayers(): plan-layer table searched when resolving
    uint32_t layer_C;                   // plan layer searched
    uint32_t graphStamp_10;             // NOTE: version of the graph data; newer forces a re-resolve
    // The path spec; its first three words double as the area filter (and linkUsageFlags
    // as the link mask) of the searches.
    union {
        replay::PathSpec pathSpec_14;
        spatial::AreaFilter filter_14;
    };
    uint32_t filterStamp_34;            // NOTE: version of the filter; newer forces a re-resolve
    uint8_t flags_38[3];                // option flags (SetFlags)
    uint32_t stamp_3C;                  // version of the flags; newer invalidates the cached path
    TrackedTarget first_40;
    TrackedTarget second_54;
    // First target resolved onto the nav graph.
    Vec3 resolvedPoint_68;
    WeakProxy* resolvedArea_74;
    uint32_t resolvedStamp_78;
    uint32_t pointStamp_7C;
    uint32_t areaStamp_80;
    // Second target resolved onto an area reachable from the resolved first area.
    Vec3 resolvedSecondPoint_84;
    WeakProxy* resolvedSecondArea_90;
    uint32_t secondStamp_94;
    spatial::PodArray<const area::Area*> list_98;  // areas of the planned path (32-bit words in the original)
    // Path found between the two resolved areas (filled by the planner): the areas it
    // crosses, its steps, and the links it takes, valid while the stamps below hold.
    spatial::PodArray<WeakProxy*> pathAreas_A8;
    spatial::PodArray<PathStep> pathSteps_B8;
    spatial::PodArray<PathLink> pathLinks_C8;
    uint32_t pathStamp_D8;
    spatial::PodArray<PathMarker> markers_DC;
    uint32_t markersStamp_EC;           // version markers_DC were built at
    // Corners handed out by NextCorners, the version they were made at and the request
    // they answer (maxCorners/maxDistance/everyAreaBoundary/includeStart).
    spatial::PodArray<r26::LocalCorner> corners_F0;
    uint32_t cornersStamp_100;
    int32_t cornerMax_104;              // starts at 2
    float cornerDistance_108;
    uint8_t cornerEveryBoundary_10C, cornerIncludeStart_10D;
    uint64_t pathGraphVersion_110;  // layer graph-set version the path was built against

    // Sets the three option flags; a change bumps the version (stamp_3C).
    void SetFlags(const uint8_t flags[3]);
    // Sets the path spec / plan layer; a change bumps the version (filterStamp_34 /
    // graphStamp_10).
    // @func 0x00644A60 TargetPair::SetPathSpec
    void SetPathSpec(const replay::PathSpec& spec) {
        const replay::PathSpec& c = pathSpec_14;
        if (spec.obstacleMode == c.obstacleMode && spec.obstacleBlockageFlags == c.obstacleBlockageFlags &&
            spec.areaUsageFlags == c.areaUsageFlags && spec.linkUsageFlags == c.linkUsageFlags &&
            spec.usePathSharingPenalty == c.usePathSharingPenalty && spec.pathSharingPenalty == c.pathSharingPenalty &&
            spec.maxPathSharingPenalty == c.maxPathSharingPenalty && spec.maxSearchDist == c.maxSearchDist)
            return;
        pathSpec_14 = spec;
        filterStamp_34 = ++version_0;
    }
    // Restamps every input, so that everything derived from them is resolved anew.
    void Invalidate();

    // @func 0x00644818 TargetPair::SetLayer
    void SetLayer(uint32_t layer) {
        if (layer_C == layer) return;
        layer_C = layer;
        graphStamp_10 = ++version_0;
    }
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
    // Brings the resolved second target up to date: its own area when reachable from the
    // first area, else the closest reachable area to the target point. A still-valid
    // cached path keeps the current result. False when stale or nothing is reachable.
    bool ResolveSecond();
    const Vec3* ResolvedSecondPoint();  // the resolved second point, or the default vector
    const void* ResolvedSecondArea();   // the resolved second area, or null
    // Drops the first path step: the first word of list_98, the first path area, step and
    // (when it belongs to step 0) link; with `dropMarkers` also the markers of step 0.
    // Step indices of the remaining links and markers move down by one.
    void PopFrontStep(bool dropMarkers);
    // Replans the area path between the resolved areas: clears the path lists, asks the
    // planner of the searched plan layer for the chain of areas (from the resolved first
    // point to the resolved second point under pathSpec_14) and stores it in list_98 and
    // pathAreas_A8. False when the layer or either resolved area is missing or no path exists.
    bool RebuildAreaPath();
    // Brings the planned path up to date with the targets: rebuilds it when the graph data,
    // filter or flags changed, an area or link of the path has gone or the agent left the
    // path; otherwise trims the step the agent has passed and follows a goal that moved into
    // the last or second-to-last path area. False when a target is stale or cannot be
    // resolved, or no path exists.
    bool UpdatePath();
    // UpdatePath, then the path areas (list_98) and in *count how many of them lead up to the
    // first custom link (all when there is none); null (count 0) when there is no path.
    const spatial::PodArray<const area::Area*>* UpdatedAreaPath(int32_t* count);
    // UpdatePath as a 0/1 result.
    int32_t HasPath();
    // UpdatePath, then the first link the path takes (null when it takes none).
    struct LinkHalf* NextPathLink();
    // The next corners of the path (space local) for `request`: rebuilds the path markers
    // (markers_DC) when the path changed or they no longer reach far enough, shifts them
    // when only the start moved, and caches the corners per request. Null without a path.
    const spatial::PodArray<r26::LocalCorner>* NextCorners(const CornerRequest& request);
    // Length of the whole corner path from the agent (0 without one).
    float PathLength();
    // The point `distance` along the corner path from the agent (direction_1C: of the path
    // segment it lies on). It stops early at a link corner (kind 1) with `stopAtLink`, and
    // at the path's end (kind 2). False when there is no corner path.
    struct PathSample {
        Vec3 position_0;
        int32_t kind_C;                 // 0 on the path, 1 at a link, 2 at the end
        spaces::Trackable* area_10;     // area of the corner after the point (or the end)
        const LinkHalf* link_14; // the link reached
        float distance_18;              // path length to the point
        Vec3 direction_1C;
    };
    bool PointAlongPath(float distance, bool stopAtLink, PathSample& out);
    // Brings pathAreas_A8 in line with list_98 (one weak, counted hold per area) after the
    // area chain was edited in place.
    void SyncPathAreas();
private:
    bool CachedPathValid(const area::Area* firstArea, const area::Area* secondArea) const;
    void Set(TrackedTarget& target, const Vec3& point, WeakTarget* object);
};

// Small map stored as a list of {key, value} words.
struct KeyValueList {
    spatial::PodArray<spatial::PodWords<2>> pairs;
    void Set(uint32_t key, uint32_t value);  // replaces the value of an existing key
};

// Up to eight components run together (slots filled by SetSlotIfFree), with a run state:
// 0 never started, 1 running, 2 stopped.
// Component: NavComponent.h.

// Plane given by its normal and offset: points p with dot(normal, p) >= offset are above.
struct Plane {
    Vec3 normal;
    float offset;
};
// Finds the edge where the area's boundary passes from above the plane to below it and the
// crossing point on that edge. Gives {null, -1} when there is no such edge or the edge is
// (nearly) parallel to the plane.
// Lays step `index` out in the unfolded path frame: each step's points are rotated about the
// fold between the previous step's area and this step's area so the path reads as one plane.
// The first step (or one after a kind-1 step) starts a fresh frame with a vertical
// direction of its own length.
// Step flag bits (PathStep::flags_2C) of an edge-crossing step.
constexpr uint32_t kStepPrevAfterEdge = 0x80000000u;   // previous area lies across the next edge
constexpr uint32_t kStepPrevBeforeEdge = 0x40000000u;  // previous area lies across the previous edge
constexpr uint32_t kStepExitCornerInner = 0x20000000u;   // the exit corner is surrounded by areas
constexpr uint32_t kStepEntryCornerInner = 0x10000000u;  // the entry corner is surrounded by areas
// Turns a chain of areas into path steps: one per crossing (kind 0: the shared edge, entry
// and exit at its corners; kind 1: a custom link, preferred when FindShortcutLink finds one,
// and used when two consecutive areas share no edge), then a final kind-2 step at `to`, and
// lays every step out in the unfolded frame. Link steps also add a PathLink. Fails (steps
// and links cleared) when two consecutive areas are neither adjacent nor linked.
struct LinkSearchFilter;
bool BuildPathSteps(const Vec3& from, const Vec3& to, const spatial::PodArray<const area::Area*>& areas,
                    const LinkSearchFilter& filter, spatial::PodArray<PathStep>& steps,
                    spatial::PodArray<PathLink>& links);
void UnfoldPathStep(int32_t index, const spatial::PodArray<const area::Area*>& areas,
                    spatial::PodArray<PathStep>& steps);
// Grows a window of consecutive path areas around `centre`: alternately one area back (at
// most 5 behind) and one forward towards `target` (at most 9 ahead), only across areas that
// share an edge, while the window holds at most 14 extra areas and the area records add up to
// at most 3000 bytes. The counts are written to *outBefore / *outAfter; returns true when the
// window reaches `target` (or centre is the target).
bool GrowAreaWindow(const spatial::PodArray<const area::Area*>& areas, int32_t centre, int32_t target,
                    int32_t* outBefore, int32_t* outAfter);
void FindPlaneExitEdge(const area::Area& area, const Plane& plane, spatial::AreaEdgeRef* outEdge,
                       Vec3* outPoint);

// The walker behaviour (bfxWalkerBehavior, vtable 0x00F2C5D0, 0x2D4 bytes): the mover's
// default follow-path behaviour. Layout from its constructor (0x0068E6C8).
// Field names keep their offsets; most purposes are not known yet.
struct BehaviourAgent;
// Walker globals (NavPower data at 0x011AE4F0): the "no bound" values its searches start from,
// the debug colours and the debug switches (names from the original's parameter table).
struct WalkerSettings {
    float lowest_0 = -FLT_MAX;
    float cornerDistance_4 = FLT_MAX;  // corner request distance: no limit
    debugdraw::Colour goalColour_14{1, 0, 0, 1};
    debugdraw::Colour turnCircleColour_94{1, 0.5f, 0, 1};
    debugdraw::Colour cornerColour_64{1, 1, 0, 1};  // box around the funnel corner
    // A velocity cone drawn in coneColourToReplace_74 uses coneColourReplacement_B4 instead;
    // probes use probeColour_84.
    debugdraw::Colour coneColourToReplace_74{0, 0, 0, 1};
    debugdraw::Colour probeColour_84{1, 1, 1, 1};
    debugdraw::Colour coneColourReplacement_B4{0.5f, 0.5f, 0.5f, 1};
    Vec3 up_C4{0, 0, 1};               // reference up axis for the braking side test
    bool drawTargetPos_E8 = false;     // "mover_target_pos"
    bool drawDetour_104 = false;       // "mover_detour"
    bool drawTargets_120 = false;      // "goal_approach": the steering targets as boxes
    bool drawSpeeds_13C = false;       // "draw_walker_speeds"
    bool drawOrbit_158 = false;        // "draw_walker_orbit"
    // Steer with reciprocal velocity obstacles (the blocked headings), sidestep towards a free
    // heading instead of avoiding oncoming movers, and check the blocked headings by ray casting.
    bool useVelocityObstacles_174 = false;      // "enable_rvo_calculations"
    bool sidestepToFreeHeading_190 = false;     // "use_rvo_steering"
    bool checkVelocityObstacles_1AC = false;    // "perform_rvo_hedgehog_test"
};
extern WalkerSettings g_walkerSettings;
// A window of headings {upper, lower} (radians).
struct AngleWindow {
    float upper;
    float lower;
};
// A blocked range of headings (radians, relative to the current heading) as the free-heading
// scan reads it: the free gap before entry i runs from entry i-1's `to_0` to entry i's
// `from_4` (entries in increasing order).
struct HeadingArc {
    float to_0;
    float from_4;
};
// One sampled heading of the walker's RVO self-check (CheckVelocityObstacles): the
// heading's angle (radians) and whether a velocity along it stays clear of every obstacle.
struct HeadingSample {
    float angle_0;
    uint32_t free_4;
};
// A body as the reciprocal-velocity-obstacle (RVO) step sees it: position, velocity, the
// three radii it adds up to its reach and the owning mover's id.
struct RvoBody {
    Vec3 position_0;
    Vec3 velocity_C;
    float radii_18[3];
    int32_t moverId_24;
    float Reach() const { return radii_18[0] + radii_18[1] + radii_18[2]; }
};
static_assert(sizeof(RvoBody) == 0x28, "RvoBody layout");
struct RvoBodyList {
    const RvoBody* data_0;
    int32_t count_4;
};
// Debug record of one obstacle's velocity cone (BuildVelocityObstacles / VelocityConeWindows).
struct RvoConeRecord {
    int32_t moverId_0 = -1;
    uint8_t touched_4 = 0;
    uint8_t pad_5[3] = {};
    Vec3 tangentA_8{}, tangentB_14{};  // the cone's tangent points on the obstacle's disc
    Vec3 apex_20{};                    // the walker's position
    Vec3 origin_2C{};                  // walker position minus the obstacle's ground velocity
    float speed_38 = 0.0f;             // the walker's speed (radius of the velocity circle)
    int32_t windowCount_3C = 0;
    Vec3 hitStart_40{}, hitEnd_4C{};   // the last window's ends on the cone's edges
    Vec3 extra_58{}, extra_64{};       // two more debug points (drawn when flags_70[2] / [3])
    uint8_t flags_70[4] = {};          // [0] a window was found, [1] its ends were recorded
    // Debug drawing for the walker of `agent`: a label with the obstacle id and window count;
    // unless the obstacle was touching, the velocity circle, the cone's two edges and a line
    // from origin_2C to each flagged point. Colour by obstacle id.
    void Draw(const struct BehaviourAgent& agent) const;
};
static_assert(sizeof(RvoConeRecord) == 0x74, "RvoConeRecord layout");
// Debug record of one heading probe of CheckVelocityObstacles.
struct RvoProbeRecord {
    float angleDegrees_0;
    uint8_t blocked_4, inArc_5;
    uint8_t pad_6[2];
    Vec3 obstacle_8;   // last obstacle tested (x, y) at the walker's height
    Vec3 direction_14; // relative velocity direction (x, y)
    Vec3 origin_20;    // the walker's position
    float reach_2C;    // combined reach of walker and obstacle
    // Debug drawing for the walker of `agent`, placed by the optional moving `frame`: the
    // reach circle around origin_20, the obstacle's axes and, when blocked, the direction.
    void Draw(const struct BehaviourAgent& agent, const small3::Mat44* frame) const;
};
static_assert(sizeof(RvoProbeRecord) == 0x30, "RvoProbeRecord layout");
// A turning circle beside the walker's goal (centre, radius, plane normal).
struct TurnCircle {
    Vec3 centre_0;
    float radius_C;
    Vec3 normal_10;
};
// Radius of the free circle ahead of `point` along `direction` on `area`: half of how far a
// walk of 2 * `radius` gets (or `radius`), shrunk to the nearest wall around its centre.
float FreeTurnRadius(const Vec3& point, const Vec3& direction, const area::Area* area, float radius);
struct WalkerSlot {           // two of these at +0xB8 and +0xE0
    Vec3 vector_0{0, 0, 0};
    int32_t field_C = 4;
    int32_t field_10 = -1;
    uint8_t flag_14 = 0;
    uint32_t field_18 = 0;
    refs::RefPtr ref_1C{};          // counted reference (released by the walker's destructor)
    WeakProxy* proxy_20 = nullptr;  // weak proxy (released by the walker's destructor)
    uint8_t flag_24 = 0;
};
extern uint32_t g_behaviourCategory;  // NOTE: allocation category at 0x011AE8BC
struct SteeringObstacle;
struct SteeringObstacleList;
// Debug switches of a mover (Mover::debugFlags_2B4).
enum MoverDebugFlags : uint32_t {
    kDebugMoverGoal = 1u << 0,
    kDebugMoverArrivals = 1u << 1,      // also records them
    kDebugMoverState = 1u << 3,         // the behaviour's name
    kDebugWalkerWindow = 1u << 16,      // the unfolded path areas and the walker in them
    kDebugWalkerSteering = 1u << 17,    // the steering terms (also records them)
    kDebugWalkerHeadings = 1u << 18,    // blocked headings and their self-check samples
    kDebugWalkerCones = 1u << 19,       // velocity cones of the debugged movers around
    kDebugWalkerTurnCircles = 1u << 20,
};
// The steering terms of one walker step in world space, then the walker's velocity.
struct WalkerSteeringRecord {
    Vec3 avoidance, repulsion, dodge, flocking, pathFollowing, circling, arrival, braking, following;
    Vec3 velocity;
};
struct WalkerBehavior : navpower::MoverBehaviour {
    // Restores the contact's facing from the agent's request (the walker may have
    // overridden it) and frees the walker's frames, lists and slot references.
    ~WalkerBehavior() override;
    // `start` carries the start position at +0x30.
    WalkerBehavior(const uint8_t* start, BehaviourAgent* agent);
    void SyncPosition() override;  // startPos_8 = the agent's probed position
    // Debug drawing: the two circles the walker would turn on at its current speed (radius
    // speed^2 / (3 x path acceleration)), either side of it.
    void DrawTurningCircles();
    // Vtable slot 21: what g_walkerSettings and the mover's debug flags ask for (see
    // MoverDebugFlags): the target position, the path window, the steering terms, the headings,
    // the velocity cones and the approach orbit.
    void DebugDraw() override;
    // Vtable slot 27 (Mover::TurnToEnd): with a walk going on, faces `forward` (a space-local
    // direction; null: the facing rule's direction towards the current goal), heading
    // towards field_30 switches to path following and a turn in place ends (its final facing
    // applied, the walker stops).
    void TurnToEnd(const Vec3* forward);
    // Vtable slot 17: while turning towards field_30 (state 1) or in place towards field_88
    // (state 4), and with a moving frame, the turn still to do (degrees, seconds at the
    // tune's turn speed) and the world direction it ends facing; false otherwise. `out` may
    // be null (just the answer).
    bool GetGoal(small3::GoalInfo* out) override;

    const char* GetStateName() const override;
    // Slot 9: nothing to do, TakeClientMotion restarts the walker after a custom link.
    void ResumeAt(const small3::Mat44&, const Vec3&, const area::Area*) override;
    Vec3 DesiredVelocity() override;  // slot 15: velocity_14
    // Slot 16: remembers the client's velocity, kept in the surface plane and, against a
    // blocking edge, never pointing out through it (field_158; the last two in field_170 and
    // field_17C).
    void OnClientMotion(const Vec3& velocity) override;
    // Slot 18: freely pushed while following the path or arriving.
    void QueryPushable(sap::BodyState* out) override;
    // NOTE: slot 30: purpose unknown, always false.
    virtual bool Slot30() const;
    uint32_t FlockId() const;        // slot 31
    int32_t RepulsorType() const;    // slot 32

    BehaviourAgent* agent_4;
    Vec3 startPos_8;
    Vec3 velocity_14{};
    Vec3 field_20, field_30, field_3C, field_4C;  // reset to the default vector
    uint8_t flag_2C = 0, flag_48 = 0;
    struct FrameHistory* frames_58 = nullptr;  // optional moving frame (field_30 is local to it)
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
    spatial::PodArray<SteeringObstacle> obstacles_110;  // gathered by PrepareStep, cleared after it
    uint32_t field_11C = 0;
    // Walker state: 1 heading for field_30, 2 following the path, 3 arriving, 4 turning to
    // field_88 (NOTE: names inferred from the facing each state sets).
    int32_t state_120 = 0;
    uint8_t flag_124 = 0;
    uint8_t flags_128[2] = {0, 0}, flags_13C[2] = {0, 0};
    // Facing request (navpower::MoverFacing and its point or direction) applied once the
    // arrival (state 3) or the turn in place (state 4) is over.
    int32_t facingAfterArrival_12C = 0;
    Vec3 facingAfterArrivalValue_130{};
    int32_t facingAfterTurn_140 = 0;
    Vec3 facingAfterTurnValue_144{};
    uint8_t flag_150 = 1, flag_151 = 0, flag_152 = 0;
    float field_154 = 0.0f;
    Vec3 field_158;
    uint8_t flag_164 = 0;
    uint32_t field_168 = 0;    // next of field_170 / field_17C to overwrite
    uint8_t flag_16C = 0;
    Vec3 field_170, field_17C, field_188;
    // The last ten positions (ring buffer: newest at recentIndex_20C), used to notice an
    // agent stuck against an edge while arriving.
    Vec3 recentPositions_194[10] = {};
    int32_t recentIndex_20C = -1;
    int32_t recentCount_210 = 0;
    float travelled_214 = 0.0f;       // distance walked since the walker (re)started
    float cornerRefresh_218 = 0.5f;   // seconds until the next corner refresh
    float field_21C = 0.0f, field_220 = 0.0f;
    float field_224 = -1.0f;
    Vec3 field_228{0, 0, 0};
    float field_234 = 0.0f, field_238 = 0.0f, field_23C = -1.0f;
    uint8_t flag_240 = 0;
    spatial::PodArray<HeadingArc> blockedHeadings_244;
    spatial::PodArray<HeadingSample> headingSamples_254;  // RVO self-check samples (debug)
    WalkerSteeringRecord* steering_264 = nullptr;  // debug: the last step's steering terms
    uint8_t cautious_268 = 0;  // an obstacle lies within the stopping distance ahead (CheckCaution)
    uint8_t block_269[3] = {};
    float pathAccel_26C = 0.0f;   // along-path acceleration of the last path-following step
    Vec3 probeHit_270{0, 0, 0};   // where the stopping-distance probe left the window (world)
    float probeDistance_27C = 0.0f;
    // The two tangent points of the last approach circle (ApproachPoint): the circle centre
    // is field_228 and its radius field_234.
    Vec3 approachTangentA_280{0, 0, 0}, approachTangentB_28C{0, 0, 0};
    // Debug view of the last circular-approach step (CircularApproachAcceleration): the
    // inward direction, the turning radius it implies and the walker's position.
    Vec3 circleInward_298{0, 0, 0};
    float circleTurnRadius_2A4 = 0.0f;
    Vec3 circlePosition_2A8{0, 0, 0};
    spatial::PodArray<RvoConeRecord> coneRecords_2B4;    // debug: per obstacle velocity cones
    spatial::PodArray<RvoProbeRecord> probeRecords_2C4;  // debug: RVO self-check probes
    // Enters walker state `state`. With a travel facing request (agent facing_6C 0 or 1) the
    // contact's facing follows the state first: state 1 faces field_30 (placed through the
    // current frame when there is one), state 2 the direction of travel, state 3 the arrival
    // direction (field_88 when approaching on a circle, otherwise the current heading).
    // Leaving state 4 clears its turn flags; entering it faces field_88; entering state 2
    // from outside 2/3 restarts path following. The transition values are reset.
    void SetState(int32_t state);
    // Vtable slot 33: starts the arrival (state 3) with the arrival flags set.
    // NOTE: name inferred from the state it enters.
    void BeginArrival();
    // Braking: an acceleration opposite to the velocity (first rotated into the current frame of
    // the moving frame when there is one) of the tune's start/stop acceleration, or speed / dt
    // when that is smaller.
    Vec3 BrakingAcceleration(float dt) const;
    // The client-motion velocity: with flag_16C set the average of field_170 and field_17C
    // becomes field_188 (and the flag is cleared).
    Vec3 ClientVelocity();
    // States 1 and 4 (turning before walking / turning at the end): turns the contact
    // towards field_30 (through the current frame) and, once within 5 degrees, starts
    // following the path (state 1 -> 2) or, for state 4, applies the pending facing
    // (facingAfterTurn_140) and goes idle (state 0). The mover's speed reads 0 meanwhile.
    void TurnInPlace(float dt);
    // Fills `out` with the bodies overlapping the agent's repulsor whose blockage flags
    // the repulsor's identity triggers, in the unfolded space of the moving frame: bodies
    // on an area of the frame through that area's transform, others through the current
    // area's (and only when within reach across the frame's up axis; with the tune's
    // ignoreUpsideDownMovers, movers whose up points away from ours are left out).
    // Needs frames_58.
    void GatherObstacles(spatial::PodArray<struct SteeringObstacle>& out);
    // While following the path (state 2), decides whether to start arriving (state 3):
    // within the arrival radius (plus the stopping distance when range_9C.enabled_8) of the
    // goal field_4C when that is the path's end; or, with `checkProgress`, once within
    // range_0 of field_30: lined up with the arrival direction field_88 (within 1 degree, or
    // 5 degrees while turning away from it) or nearly stopped / moving away / (with
    // `allowStop`) slow. Arrived without a final facing to turn to sets flag_124.
    void UpdateArrival(bool checkProgress, bool allowStop);
    // Rebuilds the moving frame (frames_58) along the agent's current path up to its first
    // link when the path changed since the frame was built (or always with `force`); drops
    // the frame when there is no path. frameStamp is field_11C.
    void RefreshFrames(bool force);
    // Vtable slot 24: stops the walker, at once (zero velocity, facing frozen, state 0) or
    // by arriving (states 1/2 -> 3; a pending final turn is cancelled).
    void Stop(const replay::StopSpec& spec);
    // Vtable slot 12: the walker ran into a blocking edge (`outward` its normal): the part
    // of its velocity heading into the edge is removed. With U-turns enabled, a walker that
    // is nearly stopped while following its path rebuilds its frames and arrives.
    void OnEdgeBlocked(const Vec3& outward) override;
    // Slot 13: sliding stopped in a corner between edge directions a and b: the velocity is
    // kept only while it points out between them; a path-following walker whose heading
    // does not (and that faces its direction of travel) starts arriving.
    void OnCornerStop(const Vec3& a, const Vec3& b) override;
    // Slot 11: the agent slid onto another area: the route restarts from there, the contact
    // and velocity are turned over the crossed edge, the cached position is refreshed.
    void OnAreaChanged(const Vec3& oldPos, const void* oldArea, const Vec3& newPos, const area::Area* newArea,
                       const Vec3& edgeDir) override;
    // Vtable slot 10: the walker may slide into the next area of its path (unless its
    // moving frame has no further area); with detours allowed, into any area it accepts
    // from which the path's last area is reachable.
    bool CanEnterArea(const area::Area* area) override;
    // Facing requests (slots 3..6). While turning in place (state 4) the request waits for
    // the turn to end. While following the path at speed, a request that needs more turning
    // than the tune's "when moving" angle is deferred: the walker arrives (state 3) and
    // applies it afterwards. Otherwise the surface contact faces as asked at once.
    void OrientInDirectionOfTravel() override;
    void OrientStrictlyInDirectionOfTravel() override;
    void OrientTowardsTargetPos(const Vec3& point) override;
    void OrientInDirection(const Vec3& dir) override;

    // Vtable slot 22: takes over the motion the client imposed: `velocity` (dropped below
    // the start/stop acceleration's 1/30 s step) and `heading`; the walker restarts from the
    // agent position (plus the ground probe offset), forgets its moving frame and pending
    // facings, and arrives (state 3), or stops (state 0) without velocity.
    // NOTE: the PS3 base declares other slot-22 signatures for other behaviours.
    void TakeClientMotion(const Vec3& velocity, const Vec3& heading);
    // Frame of the walker's target in the unfolded space of the moving frame's last area:
    // origin field_30, up the area's plane normal, forward the arrival direction field_88
    // (taken into that space and flattened onto the plane). Needs frames_58.
    void TargetFrame(small3::Mat44& out) const;
    // The corner cache (slotA_B8/slotB_E0, count field_108, dirty flag_10C): when dirty,
    // the next `maxCorners` funnel corners from `position` (window space) through the window
    // towards `goal` (world), portals inset by a tenth of `clearance`. Returns the count.
    int32_t UpdateCorners(int32_t maxCorners, const FrameHistory& window, const small3::Segment& goal,
                          const Vec3& position, float clearance);
    // The two turning circles of the circular approach to `goal` (window space): left and
    // right of the target frame's forward axis, each as large as the tune's preferred turning
    // radius allows without touching a wall.
    void TurnCircles(const Vec3& goal, TurnCircle& left, TurnCircle& right) const;
    // Where to head for to reach `goal` (window space). Without the circular approach (or
    // while the range check runs): `goal` pulled back against the arrival direction by the
    // stopping distance. Otherwise: the tangent point, from the agent, of the turning circle
    // on the side the agent comes from (remembered in field_228/field_234 and the tangents).
    Vec3 ApproachPoint(const Vec3& goal);
    // Steering while approaching the goal on a turning circle (circular approach on, the
    // walker facing-checked range, an approach circle chosen): once the walker's own turning
    // circle (radius field_234 to the left or right) meets the goal's circle (centre
    // goal field_3C + side x radius) it starts circling (field_21C = +-1 by the nearer
    // circle, field_220 its speed then, field_238 the side); while circling, the centripetal
    // acceleration v^2 / r towards the stored centre field_228 (eased when far off the
    // circle) plus a correction back onto it. Drifting away from the circle drops the
    // approach. field_23C gets the nearer circle's squared gap.
    Vec3 CircularApproachAcceleration();
    // Steering acceleration towards the target field_30 while following the path: probes
    // the stopping distance ahead through the window (probeHit_270/probeDistance_27C) and
    // speeds the turn up near walls (x1..10), near the target (`easeNearTarget`, x1..3) and
    // for sharp turns (x1..5) unless `steady`. Tight corners within braking distance put the
    // mover into caution (speed scale tune.cautionSpeedX_30). Facing well away (>= 120
    // degrees) or nearly stopped, it accelerates straight at the target; otherwise it turns
    // the velocity (lateral) and closes the gap to top speed (along the velocity, or the
    // contact's facing for a U-turning walker; no speed-up with `holdSpeed` or `steady`).
    // Accelerations are limited to what `dt` needs.
    Vec3 PathFollowingAcceleration(float dt, bool easeNearTarget, bool holdSpeed, bool steady);
    // The next point to steer for: the first funnel corner (refreshed when dirty), replaced
    // by the approach point when it is the goal (with flag_152), or when the second corner is
    // the goal, the first lies inside its turning circle and the tangent point is on the
    // other side of the line to the corner. `corner` / `cornerIsGoal` (optional) receive
    // the first corner. Returns true when `out` is an approach point.
    bool NextWaypoint(Vec3& out, Vec3* corner, bool* cornerIsGoal, float clearance);
    // Whether to give up the approach point `waypoint` and head for the funnel `corner`
    // instead: the agent is inside the approach circle (field_228, radius field_234) or the
    // circle is too small for the agent (unless the preferred turning radius is smaller than
    // the agent), the two directions differ by more than 70 degrees (`lenient`: only while
    // approaching), the waypoint lies almost on the line through the corner seen from the
    // agent (not `lenient`), or it is within a tenth of the agent radius of the corner.
    bool ShouldDropApproach(const Vec3& corner, const Vec3& waypoint, bool lenient) const;
    // Picks the steering target field_30 (flag_2C: it is the goal), the next path corner
    // field_4C (flag_48 its link flag) and the funnel corner field_3C: the approach point
    // when it is usable (else the stand-off point; failing that the corner, which also clears
    // flag_152). Optionally draws both as small boxes.
    void RefreshSteeringTarget(float clearance);
    // With `check` (and unless range_9C.flag_9): while the target field_30 is within
    // range_9C.range_0, whether the walker could not stop (at the tune's start/stop
    // acceleration) before the first of `obstacles` along its velocity.
    bool CannotStopBeforeObstacle(bool check, const SteeringObstacleList& obstacles) const;
    // Sideways push (across the current heading, the tune's path acceleration x 3, eased in
    // within 5 degrees) towards the free heading gap (blockedHeadings_244; gaps narrower than
    // 30 degrees are skipped, inner gaps lose 15 degrees at each side) nearest the heading.
    // Zero without blocked headings.
    Vec3 SidestepTowardsFreeHeading() const;
    // With a caution speed factor (tune cautionSpeedX_30 other than 1): when one of
    // `obstacles` ahead comes within twice the combined radii of the walker's path over its
    // stopping distance (relative motion), the mover slows to the caution factor
    // (cautionSpeedScale_2C0 / cautionDistance_2C4) and cautious_268 is set.
    void CheckCaution(const SteeringObstacleList& obstacles);
    // Flocking: the average pull (flockAcc_24, scaled by distance / maxFlockAccDist_28)
    // towards the obstacles of the walker's own flock within maxFlockAccDist_28. Zero for
    // an agent without a flock.
    Vec3 FlockingAcceleration(const SteeringObstacleList& obstacles);
    // Braking (opposite the velocity) to stop at the end of the cached corner path (or at
    // field_30 when the corners are dirty), needed when the stopping distance exceeds the
    // remaining path and the walker arrives with a range check or a large final turn;
    // full braking when the target lies sideways inside the turn ahead. Only with a
    // flagged corner cached, or with `force`. Zero otherwise.
    Vec3 ArrivalBraking(float dt, bool force);
    // Repulsion from the overlapping `obstacles` (outer and inner cushion springs, initial
    // push and damping, shared by bulk unless the system table applies), in frame space
    // (x/y only). With `findDodge`, `dodge` receives a sideways direction (scaled by the
    // repulsion so far x 0.7) away from the strongest pusher that lies ahead and is not
    // moving out of the way.
    Vec3 RepulsionAcceleration(const SteeringObstacleList& obstacles, bool findDodge, Vec3* dodge);
    // A predicted contact with an obstacle: which one and in how many seconds.
    struct ObstacleContact {
        const SteeringObstacle* obstacle_0 = nullptr;
        float time_4 = 0.0f;
    };
    // Sideways push (path acceleration x 3, x the obstacle's bulk share) to pass `contact`'s
    // obstacle (x/y in frame space): head-on, away from the side it is on (a near-centred
    // one keeps the side its body last chose, sap::Body field_70: 1 left, 2 right);
    // overtaking, away from its line of travel; crossing, away from the side it comes
    // from, unless we are at least as bulky and faster (no push).
    Vec3 AvoidancePush(const ObstacleContact& contact);
    // The obstacle (moving relative to us, not already overlapping, nearer than the funnel
    // corner field_3C and not sitting on it or inside the arrival radius around it) that
    // reaches us first within 3 seconds; its AvoidancePush, or zero.
    Vec3 AvoidOncoming(const SteeringObstacleList& obstacles);
    // Walks `displacement` from `start` (window space) through the window's area copies from
    // its cursor on, carrying the remaining move across each crossed edge into the next
    // area's plane. Returns true when the walk leaves the window or hits an edge that is not
    // the way to the next area (`exit` names it, `travelled` the distance walked); false when
    // it ends inside an area (`travelled` = the full length). When the first crossing is
    // close to an end of its edge (a fifth of the context value or a quarter of the edge),
    // `nearCornerDistance` receives the straight distance to it.
    static bool WalkThroughWindow(const Vec3& start, const Vec3& displacement, const FrameHistory& window,
                                  edgewalk::EdgeRef& exit, float& travelled, float& nearCornerDistance);

    // Slots 7/8: position (startPos_8) and transform (the contact's orientation there).
    // @func 0x00A77E84 WalkerBehavior::Position
    Vec3 Position() override { return startPos_8; }
    void GetTransform(small3::Mat44* out) override;
    // Slot 29: the next path corner (field_4C) is a custom link.
    // @func 0x00A77EF0 WalkerBehavior::IsAtCustomLink
    bool IsAtCustomLink() const { return flag_48 != 0; }
    // Slot 14: one walking step of `dt` seconds: integrates the acceleration field_20 (and
    // the braking when arriving) into the velocity, kept on the area plane and under the
    // top speed; slides the agent; tracks the arrival (UpdateArrival) and, once an
    // arriving walker has stopped (or is stuck sliding along an edge), applies the pending
    // facing and restarts (pending path), turns to the final facing (state 4) or goes idle;
    // turns in place, steps the ground probe and refreshes the corners every half second.
    void Update(float dt) override;
    // Slot 20: the agent targets `point` on `area`.
    void SetTargetPoint(const Vec3& point, WeakTarget* area) override;
    // Slot 23: starts walking to `goal` (arrival settings `range`).
    void SetWalkGoal(const navpower::WalkGoal& goal, const r8::RangeSettings& range);
    // Slot 25: the walker came to rest at the end of its walk (NOTE: name inferred from the
    // custom link approach, which waits for it).
    // @func 0x00A77EA8 WalkerBehavior::HasStopped
    bool HasStopped() const { return flag_124 != 0; }
    // Slot 26: the walker has no walk going on (state 0).
    // @func 0x00A77EB0 WalkerBehavior::IsIdle
    bool IsIdle() const { return state_120 == 0; }
    // Slot 28: steering preparation before the step.
    void PrepareStep(float dt);

  private:
    // Does a request whose wanted heading is `heading` need too large a turn while moving?
    bool FacingNeedsArrival(const Vec3& heading) const;
    void QueueFacingAfterTurn(int32_t kind, const Vec3& value);
    void DeferFacingUntilArrived(int32_t kind, const Vec3& value);
    void OrientAlongTravel(bool strict);

  public:
};
WalkerBehavior* NewWalkerBehavior(const uint8_t* start, BehaviourAgent* agent);

// Moving obstacle the walker steers around (0x30 bytes): position, velocity and three
// radius terms that add up to its reach.
struct SteeringObstacle {
    Vec3 position_0;
    Vec3 velocity_C;
    float radii_18[3];
    const sap::Body* body_24;  // the broadphase body it was taken from
    uint32_t flockId_28;       // the owning mover's flock id (0 when not a mover)
    uint32_t field_2C;         // body field_38
};
struct SteeringObstacleList {
    const SteeringObstacle* data_0;
    int32_t count_4;
};
// Distance along the ray (origin, dir; tested in x/y) to the first obstacle ahead whose
// reach plus `radius` it enters, counting slow obstacles (speed below a quarter of |dir|)
// and those whose centre lies well ahead of the entry point (cos > 0.7); "no hit"
// otherwise.
float FirstObstacleAlongRay(const Vec3& origin, const Vec3& dir, float radius, const SteeringObstacleList& list);

// Rotation of a matrix (upper 3x3, rows = rotated axes) as a unit quaternion; a degenerate
// result falls back to the identity.
small3::QuatWxyz QuatFromMatrix(const small3::Mat44& m);

// Puppet behaviour (vtable 0x00F2C760, 0x34 bytes): the client drives the mover directly.
struct PuppetBehavior : navpower::MoverBehaviour {
    // @func 0x006BA72C PuppetBehavior::~PuppetBehavior
    // @func 0x006BA6E8 PuppetBehavior::~PuppetBehavior  (deleting destructor)
    ~PuppetBehavior() override = default;
    const char* GetStateName() const override;
    BehaviourAgent* agent_4;
    const replay::MoverTune* tune_8;
    Vec3 position_C;                 // from the start transform, then the client's
    small3::QuatWxyz rotation_18;
    Vec3 normal_28;                  // surface normal where the puppet mode began (zero off the graph)
    // Slot 9: takes position and rotation from the transform.
    void ResumeAt(const small3::Mat44& transform, const Vec3& velocity, const area::Area* area) override;
    bool CanEnterArea(const area::Area* area) override;  // never
    void OnAreaChanged(const Vec3& oldPos, const void* oldArea, const Vec3& newPos, const area::Area* newArea,
                       const Vec3& edgeDir) override;
    void Update(float dt) override;  // nothing: the client moves the puppet
    // Slot 18: freely pushed when the tune constrains repulsion to a plane, else not at all.
    void QueryPushable(sap::BodyState* out) override;
    // Slot 20: the agent targets `point` on `area`.
    void SetTargetPoint(const Vec3& point, WeakTarget* area) override;
    Vec3 Position() override;                          // slot 7
    void GetTransform(small3::Mat44* out) override;    // slot 8: rotation_18 at position_C
    void SetPuppetPos(const Vec3& pos);                // slot 22
    void SetPuppetRot(const small::Vec4& rot);         // slot 23 (w, x, y, z)
    // Slot 24: another body pushed the mover's repulsor with `velocity` for `dt` seconds: moves
    // the puppet, in the plane the tune's repulsionConstraintMode asks for (0: not at all, 1:
    // across the world's up axis, else in the plane of normal_28 when there is one).
    void OnRepulsorMove(const Vec3& velocity, float dt);
};
extern float g_jumpDefaultDuration;  // flight time used when the jump speed is zero
struct TrackedItem;
struct BehaviourAgent;
struct OwnedObject {  // destroyed through vtable slot 1
    virtual void Slot0() {}
    virtual void Destroy() = 0;
};
// The mover tune's JumperTune block (MoverTune + 0x88).
struct JumperTune {
    float jumpSpeed_0;
    float arcFraction_4;  // apex height per unit of jump speed (x4)
    float turnBeforeJumpAngle_8;
};
// Jumping behaviour (vtable 0x00F2C848, 0xB0 bytes): flies the agent along a ballistic arc
// from where it stands to a target transform (custom links). The flight has a turning phase
// (rotation blends to the jump direction) and a flight phase (blends to the target rotation);
// the position integrates the launch velocity under a constant "gravity" along the system
// up vector.
struct JumpingBehavior : navpower::MoverBehaviour {
    ~JumpingBehavior() override;
    const char* GetStateName() const override;
    // Slots 9..11: the surface plays no part in a flight.
    void ResumeAt(const small3::Mat44&, const Vec3&, const area::Area*) override;
    bool CanEnterArea(const area::Area*) override;
    void OnAreaChanged(const Vec3&, const void*, const Vec3&, const area::Area*, const Vec3&) override;
    Vec3 DesiredVelocity() override;  // slot 15: the flight velocity (none while waiting)
    const JumperTune* jumperTune_4;  // agent tune + 0x88
    BehaviourAgent* agent_8;         // mover + 0x138
    QuatBlend blend_C;               // rotation blend of the current phase
    small3::QuatWxyz targetRotation_38;
    float speed_48 = 0;              // horizontal jump speed in use
    float defaultSpeed_4C = 0;       // tune jump speed x agent speed scale
    float duration_50 = 0;           // whole flight time
    float turnTime_54 = 0;           // first phase (rotate towards the jump direction)
    float flightTime_58 = 0;         // remaining phase (rotate to the target rotation)
    float gravity_5C = 0;            // acceleration along up (negative)
    Vec3 position_60;
    Vec3 targetPos_6C;
    small3::QuatWxyz rotation_78;
    Vec3 velocity_88;
    float elapsed_94 = 0;
    int32_t phase_98 = 0;            // 0 turning, 1 flying, 2 landed
    uint8_t skipFrame_9C = 1;        // the first update after creation does nothing
    uint8_t waiting_9D = 0;          // no motion while set
    uint8_t flag_9E = 0;
    refs::DetachingHolder* reservation_A0 = nullptr;  // r22::LinkReservation of the link
    refs::RefPtr link_A4{nullptr};   // the custom link being used
    WeakProxy* target_A8 = nullptr;  // object the landing point belongs to
    TrackedItem* landingProbe_AC = nullptr;

    // Current transform from rotation_78 / position_60 (vtable slot 8).
    void CurrentTransform(small3::Mat44* out) const;
    // Works out the arc from `from` to `to` at the given horizontal speed (default: tune
    // speed x agent speed scale): flight time, launch velocity, gravity and phase times.
    void ComputeArc(const small3::Mat44& from, const small3::Mat44& to, const float* speed);
    // Starts a jump (vtable slot 22). `link` is the custom link used (reserved for the jump),
    // `target` the object owning the landing point, `probeLanding` registers a ground probe
    // at the landing point whose hit later moves the target.
    void StartJump(const small3::Mat44& from, const small3::Mat44& to, bool waiting, refs::ObjectWithBlock* link,
                   WeakTarget* target, const float* speed, bool probeLanding);
    void SetTargetPoint(const Vec3& point, WeakTarget* area) override;  // slot 20: nothing
    // Vtable slot 30: leaves custom-link mode by jumping from the current transform to the
    // stored target (speed may be null: the default).
    void SwapToDefaultJump(const float* speed);
    // Advances the jump by `dt` seconds (vtable slot 14).
    void Update(float dt) override;
    Vec3 Position() override;                       // slot 7
    void GetTransform(small3::Mat44* out) override;  // slot 8
    bool HasLanded() const;       // slot 23: the flight is over
    float TimeLeft() const;       // slot 24: flight time still to go
    bool IsWaiting() const;       // slot 25: waiting for the client to drive the link
    void SetCustomLinkPos(const Vec3& pos);         // slot 26
    void SetCustomLinkRot(const small::Vec4& rot);  // slot 27 (w, x, y, z)
    bool IsInCustomLink() const;  // slot 29: client-driven custom-link mode
    // Slot 28: the client drives the link (waiting and custom-link flags together).
    void SetCustomLinkMode(bool on);
};
// `start` is the start transform (rows = axes, row 3 = position).
PuppetBehavior* NewPuppetBehavior(const small3::Mat44& start, BehaviourAgent* agent);
JumpingBehavior* NewJumpingBehavior(const small3::Mat44& start, BehaviourAgent* agent);

// Frame of an area's plane: x along its first edge, y the polygon normal (from corners 0, 1
// and the normal vertex), z = y cross x; origin at zero.
void BuildAreaFrame(const area::Area& area, small3::Mat44& out);

// Items registered with the system's tracked-item list: each holds a counted reference and
// its node in the list. NOTE: the registry lives at system(0x011AD9B8)+0x38: item pool
// +0xC, list +0x10.
// Client collision raycasts: cast from `from` to `*to`; on a hit `*to` becomes the hit point.
struct ProbeClient {
    uint32_t word_0, word_4;  // client data copied from the probing mover
};
struct CollisionQuery {
    virtual bool Raycast(const ProbeClient* client, const Vec3& from, Vec3* to) = 0;
};
struct SpaceCollisionQuery {  // also receives the space's user data
    virtual bool Raycast(const ProbeClient* client, const Vec3& from, Vec3* to, uint32_t spaceUserData) = 0;
};
struct TrackedItemRegistry {
    CollisionQuery* collision_0 = nullptr;
    SpaceCollisionQuery* spaceCollision_4 = nullptr;
    bool batchProcessing_8 = false;  // probes are queued for the client instead of cast at once
    spatial::NodePool* itemPool_C = nullptr;
    r18::PooledList* list_10 = nullptr;
    uint32_t field_14 = 0;
    // Whether the client installed a raycast.
    // @func 0x0066816C TrackedItemRegistry::HasCollision
    bool HasCollision() const { return collision_0 || spaceCollision_4; }
    // @func 0x006681AC TrackedItemRegistry::BatchProcessing
    bool BatchProcessing() const { return batchProcessing_8; }
    // Builds the item pool (0x48-byte items, 100 per chunk) and the empty item list.
    void Init();
    void Release();  // frees both
};
extern TrackedItemRegistry g_trackedItems;
// Raycast between two points of `space` through the client's collision (world space):
// `*to` is moved to the hit point. False on a miss or without collision callbacks.
bool SpaceRaycast(const navpower::Space& space, const ProbeClient* client, const Vec3& from, Vec3* to);
// Ground height below `pos` along `up`, through SpaceRaycast: first straight down within the
// layer's reach, else from above (clipped by a ceiling) down. False when probes are
// disabled or nothing was hit.
bool ProbeGroundHeight(const area::PlanLayer* layer, const area::Area* area, const ProbeClient* client,
                       const Vec3& pos, const Vec3& up, float* height);
extern bool g_groundProbesEnabled;  // 0x00F8DA71
struct TrackedItem {
    refs::RefPtr ref_0;     // object the probe belongs to
    Vec3 rayFrom_4;
    Vec3 rayTo_10;
    Vec3 anchor_1C;         // point the result is relative to
    uint64_t userData_28;   // client collision data (mover tune + 0xA8)
    uint8_t done_30;        // set once the probe has been answered
    uint8_t hit_31;         // ... and it hit something (at hit_34)
    Vec3 hit_34;            // starts as rayTo_10
    uint32_t id_40;
    r18::PooledList::Node* node_44;
    // Fills the item and links it at the front of the registry list (no lock taken).
    void Init(refs::ObjectWithBlock* owner, const Vec3& from, const Vec3& to, const Vec3& anchor, uint64_t userData);
    // Takes the item off the registry list (its node goes back to the list's pool) and
    // drops its reference.
    void Detach();
};
// Detaches `item` (may be null) and returns it to the registry's item pool.
void FreeTrackedItem(TrackedItem* item);
// Takes an item from the registry pool and initialises it (TrackedItem::Init).
TrackedItem* NewTrackedItem(refs::ObjectWithBlock* owner, const Vec3& from, const Vec3& to, const Vec3& anchor,
                            uint64_t userData);

// Probe result that can hold a tracked item while mode_0 is 1.
struct GroundProbe {
    // A probe that measures every `interval` seconds for the client data `client`.
    void Init(float interval, uint64_t client);
    int32_t mode_0;
    float interval_4;       // seconds between ground probes
    float timer_8;          // time left until the next probe
    float verticalSpeed_C;  // speed (along up) that reaches the ground by the next probe
    Vec3 offset_10;
    TrackedItem* item_1C;
    uint32_t replayId_20;  // the mover module's creation serial when the probe was made
    uint32_t pad_24;
    ProbeClient client_28;  // passed to the client's collision queries
    // Probes the ground below `pos` along `up` in `layer` (no-op without a layer): on a hit
    // offset_10 becomes the vertical offset to the ground. During replay playback the
    // recorded result is used instead; otherwise the result is logged. Releases the item.
    void Probe(const area::PlanLayer* layer, const area::Area* area, const Vec3& pos, const Vec3& up);
    // The agent slid from `oldPos` to `newPos` onto another area: keeps the probed ground
    // point where it was by taking the move out of the offset.
    void FollowAreaChange(const Vec3& oldPos, const Vec3& newPos);
    // Height of the ground below `pos` along `up` (recorded result during playback, logged
    // otherwise); false on a miss.
    // Counts down the probe timer by `dt`; when it runs out re-probes the ground (the
    // next interval is jittered by the mover's replay id) and updates verticalSpeed_C.
    void Update(float dt, const area::PlanLayer* layer, const area::Area* area, const Vec3& pos, const Vec3& up);
    // Same job through an asynchronous tracked ray (mode 1 while it is in flight): starts a
    // ray of the layer's probe height either side of `pos` when the timer runs out and
    // takes its answer on a later call. Nothing happens unless ground probes are enabled.
    void UpdateAsync(float dt, const area::PlanLayer* layer, const Vec3& pos, const Vec3& up);
    // Per-step update: refreshes the vertical speed (Update, or UpdateAsync when the system
    // asks for asynchronous probes), moves the offset along `up` by it (for at most the time
    // to the next probe) and pulls any sideways part of the offset back at one system unit
    // per second.
    void Step(float dt, const area::PlanLayer* layer, const area::Area* area, const Vec3& pos, const Vec3& up);
    bool MeasureHeight(const area::PlanLayer* layer, const area::Area* area, const Vec3& pos, const Vec3& up,
                       float* height);
    // Stores the component of (p - origin) along `axis` (as axis * distance) and releases
    // the tracked item, if any.
    void SetOffsetAlong(const Vec3& p, const Vec3& origin, const Vec3& axis);
    void ReleaseItem();  // frees the tracked item and clears the slot
    void ReleaseIfHeld();  // in mode 1: frees the item and resets the probe state
};

// Spaces updated by the core system (system +0x2C).
// Public API: advances the simulated time (system +0x1C) and updates every space.
// NOTE: with profiling enabled the original also times the update into a profiler slot.
void CoreSystemSimulate(float simTime);

// The 0x40-byte header of a serialized nav graph is area::GraphHeader.

// Custom link description as the client passes it (world space, handles) and as the space
// keeps it (space frame, counted/weak references).
using ClientLinkSpec = navpower::CustomLinkSpec;
struct LocalLinkSpec {
    refs::RefPtr object_0;
    refs::ObjectWithBlock* rawObject_4;
    Vec3 start_8;
    Vec3 end_14;
    spaces::AreaRef startArea_20;
    spaces::AreaRef endArea_28;
    bool inLink_30;
};
// Converts a client link description into `space`'s frame (transform at +0x3C).
void ToLocalLinkSpec(const api::Space& space, const ClientLinkSpec& in, LocalLinkSpec* out);

// Serialized tree block: bounding box (6 words), payload size in bytes, then the payload:
// a sequence of entries whose first word is negative for a one-word entry, otherwise
// followed by two floats. Converted in place between byte orders.
void SwapTreeBlockByteOrder(uint8_t* block);

// Converts a serialized area record (header plus its edges, see area::Area) in place
// between byte orders. The edge count is read once the header has been converted.
void SwapAreaByteOrder(area::DiskArea* area);  // on-disk record, before ConvertStaticAreas

// Up vector for standing on `area`: the world reference vector when the settings force it
// (unless the area overrides that, ids_30 bit 31) or when the area's plane normal is within
// the slope limit of it; otherwise the area's normal.
Vec3 EffectiveUpForArea(const area::Area& area, const SlopeSettings& settings);

// A point attached to an area: kept on the area's plane, with the area's normal and a
// weak reference to the area (areas keep their weak proxy in their first word).
// On the PS3 this is the data of a 0x50-byte object at agent +0x10 whose vtable is the mover
// forwarder's (0x00F2C6C8, base 0x00F2C5B0 = ProxyArraysOwner): field_0 is that vtable word,
// followed by two categorised arrays and the owning mover (+0x4C).
struct SurfacePoint {
    struct Array {  // {data, count, capacity, allocation category}
        void* data = nullptr;
        int32_t count = 0;
        int32_t capacity = 0;
        uint32_t category = 0;
    };
    SurfacePoint() = default;
    SurfacePoint(const SurfacePoint&) = delete;
    SurfacePoint& operator=(const SurfacePoint&) = delete;
    // Frees both arrays and lets go of the area.
    ~SurfacePoint() { Release(); }
    void Release();

    Vec3 position_4{};
    WeakProxy* area_10 = nullptr;
    Vec3 normal_14{};
    // Edge the point is sliding along (blocked at the area border): its area and index;
    // edgeMode_28 is 1 while the point slides along that edge.
    const area::Area* edgeArea_20 = nullptr;
    int32_t field_24 = -1;
    uint32_t edgeMode_28 = 0;
    Array first_2C{};   // areas visited during the current slide
    Array second_3C{};  // edges slid along during the current slide
    void* owner_4C = nullptr;  // the mover
    // Port: a navigator's surface point (vtable 0x00F2C970) has no mover; it lets the point
    // enter only the areas its path spec accepts (FilterAccepts) and ignores the
    // notifications. Set instead of owner_4C.
    const replay::PathSpec* areaFilter = nullptr;
    // The surface normal under the point; false (and `out` untouched) without an area.
    bool GetNormal(Vec3* out) const;
    // Whether the installed path spec's filter (areaFilter) lets the point enter `area`.
    bool FilterAccepts(const area::Area& area) const;
    // While sliding along an edge: the edge's outward normal in the surface plane; the
    // default vector otherwise.
    Vec3 EdgeOutwardNormal() const;
    // With an area: moves to the area's closest point, projected onto its plane, and
    // references the area. Without one only the position is stored.
    void Set(const Vec3& point, area::Area* area);
    // One slide step: moves along `velocity` for at most `dt` seconds across areas and
    // along blocking edges; returns the time left when the step had to stop early. The velocity is
    // re-expressed in the plane of each area entered.
    float SlideStep(Vec3& velocity, float dt);
    // Moves the point onto `area` after it crossed the current edge (edgeArea_20/field_24):
    // rebinds the area and its normal, snaps the position onto the shared edge as seen from
    // the new area and onto its plane, then tells the owner (OnAreaChanged).
    void EnterArea(const area::Area* area, const Vec3& edgeDir);
    // Moves the point over the nav surface with `velocity` for `dt` seconds: the velocity is
    // kept in the surface plane and up to ten slide steps are taken (stopping when the time
    // is used up or the velocity vanishes). The visited areas / edges start out with the
    // current area and, when sliding along one, the current edge.
    void Slide(const Vec3& velocity, float dt);

private:
    const area::Area* CurrentArea() const;
    void BindArea(const area::Area* area);
    // Neighbour across the current edge when it exists, was not visited during this slide
    // and the owner lets the point enter it.
    bool CanCross(const area::Area* neighbour);
    // Carries `velocity` into the plane of `neighbour` (rotating about `edgeDir`), enters it
    // and records it as visited.
    void CrossInto(Vec3& velocity, const area::Area* neighbour, const Vec3& edgeDir);
    float SlideFree(Vec3& velocity, float dt, const Vec3& displacement, float speed);
    float SlideAlongEdge(Vec3& velocity, float dt, const Vec3& displacement, float speed);
    // Reached the end corner of the current edge while sliding along it (towards corner b
    // when `forward`, corner a otherwise): steps to the next edge in that direction.
    float TurnCorner(Vec3& velocity, float dt, const Vec3& edgeDir, float along, float toCorner, bool forward);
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
small3::QuatWxyz QuatFromForwardUp(const Vec3& forward, const Vec3& side);

// Public API: simulates `simTime` seconds, through the scheduler when it runs the
// simulation asynchronously (the step is queued as a value handle), else directly.
void SystemSimulate(float simTime);

// Cheap polar angle (radians, -pi..pi, rational approximation of atan2(y, x)).
float FastAtan2(float y, float x);
// Angle window seen from `origin` towards `point` in the plane of axes (a, -b): writes
// {angle + pi, angle} to out; a point on the origin gives the full window {pi, -pi}.
// `touched` (optional) gets its byte at +4 set. Always returns true.
struct TouchFlag {
    uint8_t pad_0[4];
    uint8_t touched_4;
};
bool AngleWindowTowards(AngleWindow* out, const Vec3& point, const Vec3& a, const Vec3& b, const Vec3& origin,
                        TouchFlag* touched);
// Inserts the blocked arc `window` (from `lower` to `upper`; an upper below the lower wraps
// once round, +2 pi) into `arcs`, kept sorted by their start (after any equal starts).
void InsertHeadingArc(spatial::PodArray<HeadingArc>& arcs, const AngleWindow& window);
// Merges the overlapping arcs of the sorted list; then, when the last arc reaches past pi,
// folds the leading arcs it covers once wrapped round (start + 2 pi) into it.
void MergeHeadingArcs(spatial::PodArray<HeadingArc>& arcs);

// Reciprocal velocity obstacles (NavVelocityObstacles.cpp).
//
// The headings (as AnglesOfSegment pseudo-angles in the plane of axisA, axisB, seen from
// `origin`) at which a velocity of length `speed` from `origin` ends inside the cone that
// runs from `apex` past tangentA and tangentB (up = the plane's normal). Returns 0 (no
// heading), 1 (window in *first; the full turn {pi, -pi} when origin lies deep inside
// the cone) or 2 (the circle crosses both edges beyond the apex: two windows). `record`
// (optional) gets the inputs and the ends of the last window.
int32_t VelocityConeWindows(AngleWindow* first, AngleWindow* second, const Vec3& tangentA, const Vec3& tangentB,
                            const Vec3& apex, const Vec3& up, const Vec3& axisA, const Vec3& axisB,
                            const Vec3& origin, float speed, RvoConeRecord* record);
// Builds the walker's blocked headings: for every body of `others` within `range` (less
// its first radius) across and `maxHeight` along `up`, the headings whose velocity (at the
// walker's speed) would run into the body's velocity cone (or, when the walker overlaps
// it, the half turn facing it) are inserted into `arcs`, which are then merged and turned
// from pseudo-angles into radians. Headings are measured from `forward` (towards
// up x forward). `records` (optional) gets one RvoConeRecord per body tested.
void BuildVelocityObstacles(const RvoBody& self, const Vec3& up, const Vec3& forward, float range, float maxHeight,
                            const RvoBodyList& others, spatial::PodArray<HeadingArc>& arcs,
                            spatial::PodArray<RvoConeRecord>* records);
// Debug self-check of the blocked headings: probes 72 headings (5 degree steps from
// `heading`, an x/y direction) at the walker's speed against every body by ray casting,
// appends each probe to `samples` (and, for blocked ones and the first, a record to
// `probes`) and returns whether any probe disagrees with `arcs`.
bool VelocityObstaclesMismatch(const RvoBody& self, const Vec3& up, const float heading[2], const RvoBodyList& others,
                               const spatial::PodArray<HeadingArc>& arcs, spatial::PodArray<HeadingSample>& samples,
                               spatial::PodArray<RvoProbeRecord>& probes);
// Number of cone tests run by the current BuildVelocityObstacles call (statistics).
extern int32_t g_velocityConeTests;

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
// (flag bit 14). The mesh object keeps its edges  and its faces
// . Returns the new face.
spatial::OwnedRecord* SplitFace(spatial::HalfEdgeMesh& mesh, HalfEdge* from, HalfEdge* to, HalfEdge** outA,
                                HalfEdge** outB);

// Diagonals of a face of the half-edge mesh (vertex positions in PointNode::point_8; the
// face's edges run through prev_14; `normal` the face's up). Used to cut faces into
// convex pieces.
//
// Whether a diagonal from the head of `corner` to `point` leaves that corner inside the
// face: at a convex corner (prev/next turn left about `normal`) the point must not lie on
// the inner side of both corner edges; at a reflex corner it must lie on the inner side of
// the next edge but not of the previous one.
bool DiagonalInCorner(const HalfEdge* corner, const Vec3& point, const Vec3& normal);
// Whether the segment between the heads of `a` and `b` properly crosses an edge of a's face
// that touches neither of the two vertices.
bool DiagonalCrossesFace(const HalfEdge* a, const HalfEdge* b, const Vec3& normal);
// Whether the heads of `a` and `b` can be joined by a diagonal: distinct from a's tail and
// next vertex, inside both corners and crossing no edge.
bool IsValidDiagonal(const HalfEdge* a, const HalfEdge* b, const Vec3& normal);
// A partner for a diagonal from the head of `corner` in a face of at least four edges:
// starting at the first vertex ahead of the corner along its inward bisector, the first
// other vertex (not flagged bit 28) a valid diagonal reaches; null when there is none.
HalfEdge* FindDiagonalPartner(HalfEdge* corner, const Vec3& normal);

// The axis frame of the current context (see AxisFrame), translated by `offset`.
small3::Mat44 ContextFrame(const Vec3& offset);

// Unit length and up axis of the client's world.
struct AxisContext {
    float value_0;
    uint32_t axisIndex_4;
    uint8_t flag_8;
};
struct AxisVectors {
    Vec3 up_0{0, 0, 1};
    Vec3 forward_C{1, 0, 0};
};
}  // namespace navpower::r23
namespace navpower::mem { struct UserAllocator; }
namespace navpower {
// Creates the NavPower system object (g_navSystem) with its memory manager, subsystems and
// unit/axis context. NOTE: the port's heap is host backed; `arena` only selects the
// non-allocator setup.
small::NavSystem* CreateSystem(void* arena, uint32_t arenaSize, const r23::AxisContext& context,
                               mem::UserAllocator* allocator);
// Destroys the system object and its subsystems, then reports leaked blocks.
void DestroySystem();
}  // namespace navpower
namespace navpower::sap { struct Body; }
namespace navpower::r22 { struct PositionTrail; }
namespace navpower::r23 {
// Debug switch: navigators record their recent positions (settings block 0x011AEC18 +0).
extern bool g_recordNavigatorTrails;
// An arc of headings (degrees, measured from a zero-angle direction) a navigator can take
// without running into its neighbours.
struct FreeWedge {
    float fromDegrees;
    float toDegrees;
};

// The navigator (NOTE: still named after its goal part): position (+0x14, resolved onto the
// graph from the requested +0x20), goal (+0x2C / +0x38), velocity from the last step, its
// broadphase body and a target pair at +0xB0 (first = position, second = goal).
// vtable 0x00F2C990 (base spaces::NavigatorObject, vtable 0x00F2C728); 0x1E8 bytes.
struct NavigatorGoal : spaces::NavigatorObject {
    // Places a new navigator of `space` at `pos` (space local) with its own copy of `tune`:
    // takes the next navigator serial as replay id, creates its repulsion body and resolves
    // the position onto the graph.
    NavigatorGoal(navpower::Space* space, const Vec3& pos, const replay::NavigatorTune& tune);
    // Destroys the body, the trail and the route state.
    ~NavigatorGoal() override;
    static void operator delete(void* p);  // NavPower heap

    int32_t field_4 = 2;  // NOTE: purpose unknown (set to 2 at construction)
    char* debugName_10 = nullptr;  // heap copy of the client's debug name
    Vec3 position_14;
    Vec3 requestedPos_20;
    Vec3 resolvedTarget_2C;
    Vec3 requestedTarget_38;
    Vec3 previousPos_44;
    Vec3 velocity_50;
    replay::NavigatorTune tune_5C;
    sap::Body* body_A8;
    uint32_t pad_AC;
    TargetPair targets_B0;
    // Collision-free wedges of the last CalculateCollisionFreeWedges call (debug drawing).
    spatial::PodArray<FreeWedge> wedges_1C8;
    Vec3 zeroAngleDir_1D8{};  // their zero-angle direction (in the navigator's plane)
    r22::PositionTrail* trail_1E4 = nullptr;  // only while trails are recorded

    // Creates (or with `enable` false, destroys) the navigator's repulsion body: a sphere of
    // the tune's detection radius whose motion, position and state the navigator supplies.
    void SetBodyEnabled(bool enable);
    // Takes a new (validated) tune over: body data, plan layer and detection radius follow it.
    void SetTune(const replay::NavigatorTune& tune);
    // Makes everything resolved or planned so far stale.
    void ClearCachedData();
    // Keeps a copy of `name` (null clears it).
    void SetName(const char* name);
    // Moves the navigator by velocity * dt.
    void Move(const Vec3& velocity, float dt);
    // Puts the navigator at `pos` (resolved onto the graph) and records it in the trail.
    void SetPos(const Vec3& pos);
    // After a step of `dt` seconds: velocity = distance moved / dt (default vector for a tiny
    // step), remembered position, and the trail buffer created or dropped to follow the
    // debug switch.
    void UpdateVelocity(float dt);
    const void* GoalArea();  // resolved goal area, or null
    Vec3 GoalPoint();        // resolved goal point, or the default vector
    bool GoalAreaNormal(Vec3* out);  // plane normal of the goal area; false without one
    // The point `spec` names along the navigator's path (TargetPair::PointAlongPath).
    bool PointAlongPath(const replay::PosAlongPathSpec& spec, TargetPair::PathSample& out);
    // Up direction the navigator steers in on `area`: the world reference vector when the
    // area's plane is within tune field_40 degrees of it (or the area is a link area while
    // tune field_44 is set), else the area's normal.
    Vec3 SteeringUp(const area::Area* area) const;
    // Fills `wedges` (at most maxWedges) with the headings, as degree arcs from
    // `zeroDir` (space local), in which moving at `speed` stays clear of the blocking
    // bodies around the navigator; returns their count (0 when fully blocked or the
    // navigator has no body / area). With `ignoreGoalCampers`, bodies farther away than the
    // goal or standing on it are ignored.
    int32_t CollisionFreeWedges(float speed, const Vec3& zeroDir, int32_t maxWedges, FreeWedge* wedges,
                                bool ignoreGoalCampers);
    // Slides a point from the navigator's resolved position `distance` along `localDir`
    // (normalised) over the nav surface, entering only areas its path spec allows. Fills
    // the end point, whether it was stopped sliding along an edge, and its area. False when
    // the navigator is not on an area.
    bool PosInDirection(const Vec3& localDir, float distance, Vec3* outPos, bool* outBlocked, const void** outArea);
    // Sets the second target (requested at +0x38) and returns with the resolved point
    // stored at +0x2C. NOTE: field names of the navigator body are not modelled.
    void SetTargetPos(const Vec3& pos, WeakTarget* object);
    // Debug drawing, by the navigator module's feature flags and g_navigatorDebug: the
    // agent cone, the goal boxes and goal line, the name, the next path corners (labelled),
    // the replay id, the last collision-free wedges and the position trail.
    void DebugDraw() const;
};
// Navigator debug settings (NavPower block 0x011AEC18).
struct NavigatorDebugSettings {
    debugdraw::Colour goalColour_18{1, 0, 0, 1};       // goal box and goal line
    debugdraw::Colour coneColour_88{1, 1, 1, 1};    // agent cone
    debugdraw::Colour targetColour_98{1, 0.5f, 0, 1};     // resolved target box
    bool drawWedges_E0 = false;
    bool drawCorners_FC = false;
    bool drawId_118 = false;
};
extern NavigatorDebugSettings g_navigatorDebug;
// NOTE: further NavPower debug colours (0x011AEC60: path corner lines, 0x011AECA0: trail).
extern debugdraw::Colour g_navigatorCornerColour;
extern debugdraw::Colour g_navigatorTrailColour;
// Public API (navigator SetPos): moves the navigator to the world position `worldPos`. An area
// from another space is reported; the area is otherwise only checked, not used.
void NavigatorSetPos(NavigatorGoal* navigator, const Vec3& worldPos, const spaces::AreaRef* area);
// Result of NavigatorGetPosInDirection (world space).
struct PosInDirectionResult {
    Vec3 position_0;
    bool blocked_C;            // stopped against an edge it slid along
    spaces::AreaRef area_10;   // area of the end point
};
// Public API (navigator GetPosInDirection): where the navigator would end up sliding
// `distance` along the world direction `dir`. False (result untouched) off the graph.
bool NavigatorGetPosInDirection(NavigatorGoal* navigator, const Vec3& dir, float distance, PosInDirectionResult* out);
// Public API (navigator CalculateCollisionFreeWedges): CollisionFreeWedges for a world
// direction; the result is also kept on the navigator for debug drawing.
int32_t NavigatorCalculateCollisionFreeWedges(NavigatorGoal* navigator, float speed, const Vec3& dirOfZeroAngle,
                                              int32_t maxNumWedges, FreeWedge* wedges,
                                              const replay::NavWedgeSpec* spec);
// Public API (navigator EnableRepulsor): creates or destroys the navigator's repulsion body.
void NavigatorEnableRepulsor(NavigatorGoal* navigator, bool enable);
// Public API (navigator SetTune / ClearCachedData / SetDebugName; logged for replay).
void NavigatorSetTune(NavigatorGoal* navigator, const replay::NavigatorTune* tune);
void NavigatorClearCachedData(NavigatorGoal* navigator);
void NavigatorSetDebugName(NavigatorGoal* navigator, const char* name);
// Public API (navigator GetGoalPos): the navigator's resolved goal in world space.
Vec3 NavigatorGetGoalPos(const NavigatorGoal* navigator);
// Public API (navigator GetPos): the navigator's resolved position in world space.
Vec3 NavigatorGetPos(NavigatorGoal* navigator);
// Public API (navigator GetArea): reference to the navigator's resolved area (empty
// reference without one), in the navigator's space.
spaces::AreaRef* NavigatorGetArea(spaces::AreaRef* out, NavigatorGoal* navigator);
// Where a navigator's path is `spec.distAlongPath` ahead (world space): GetPosAlongPath result.
struct PosAlongPathResult {
    Vec3 position_0;
    int32_t kind_C;            // 0 on the path, 1 at a custom link, 2 at the end
    spaces::AreaRef area_10;   // area there (not at a link)
    bool oneWayLink_18;
    refs::RefPtr link_1C{nullptr};  // user object of the link reached (kind 1)
    float distance_20;         // path length to the point
    Vec3 direction_24;
};
// Public API (navigator GetPosAlongPath): fills `out` for the point `spec` names on the
// navigator's path; false when the path does not reach that far (`out` still holds the
// point the search stopped at).
bool NavigatorGetPosAlongPath(NavigatorGoal* navigator, const replay::PosAlongPathSpec* spec, PosAlongPathResult* out);
// Remaining path length of the navigator's current path.
float NavigatorCalculatePathDistanceToGoal(NavigatorGoal* navigator);
// Public API: up to `maxNumCorners` next corners of the navigator's path, in world
// coordinates. Returns the number written.
int32_t NavigatorCalculateNextNCorners(NavigatorGoal* navigator, const replay::CalculateCornersSpec* spec,
                                       int32_t maxNumCorners, r26::WorldCorner* outCorners);
// Public API (navigator SetGoalPos): world goal position, optionally on `area` (which must
// be in the navigator's space).
void NavigatorSetGoalPos(NavigatorGoal* navigator, const Vec3& worldPos, const spaces::AreaRef* area);

// Public API (CreateNavigator): creates a navigator at a world position in `space` and
// registers it with the space; null (the replay id is still consumed) without a space.
NavigatorGoal* CreateNavigator(const spaces::SharedRef& space, const Vec3& worldPos, const replay::NavigatorTune* tune);
// Same in the default space (reports an error once that space is disabled).
NavigatorGoal* CreateNavigatorInDefaultSpace(const Vec3& worldPos, const replay::NavigatorTune* tune);

// The replay player (system +0x4C): per category, a decoder for played-back records and a
// callback run when the system stops (in ascending priority order); while a replay plays,
// a cursor over the replay stream; and an optional filter of the (category, type) records
// that may be played back.
struct ShutdownCallbacks {
    // Decodes one played-back record into `out`; false when it could not be used.
    using DecodeFn = bool (*)(uint16_t type, uint32_t data, replay::ReplaySource* source, void* out);
    struct Entry {  // 0x14 bytes
        uint32_t category_0;
        DecodeFn decode_4;
        void (*callback_8)();
        const char* (*commandName_C)(uint32_t type);  // optional (record names for listings)
        float priority_10;
    };
    struct OwnerSlot {  // playback cursor
        replay::ReplaySource* object;     // stream; destroyed with the cursor
        replay::RecordHeader header_4;    // last header read
        const replay::RecordHeader* current_14;  // header_4 once a header was read, else null
        replay::RecordHeader saved_18;    // header before the last read (restored on a mismatch)
    };
    struct FilterEntry {
        uint32_t category;
        uint16_t type;
    };
    Entry* entries_0;
    int32_t count_4;
    int32_t capacity_8;
    uint32_t category_C;
    OwnerSlot* owner_10;  // object destroyed before the callbacks run
    uint32_t pad_14;
    struct Buffer {
        FilterEntry* data_0;
        int32_t count_4;
        int32_t capacity_8;
    }* buffer_18;
    void Run();
    // Adds a decoder for `category`; false (nothing changes) when one is registered already.
    bool RegisterDecoder(uint32_t category, DecodeFn decode, void (*onStop)(), const char* (*commandName)(uint32_t),
                         float priority);
    // Reads the next record of the replay; it must be the given (category, type) and pass the
    // filter, and is then decoded into `out` by the category's decoder. A record of another
    // kind is pushed back. False when nothing usable was read.
    bool ReadRecord(uint32_t category, uint16_t type, void* out);
    void Release();  // frees the buffer, the owner slot (destroying its object) and entries
};
void DestroyShutdownCallbacks(ShutdownCallbacks* callbacks);  // Release + free (null ok)
// Creates an empty replay player (no decoders, no stream; NavPower system +0x4C).
ShutdownCallbacks* CreateReplayPlayer();
extern ShutdownCallbacks* g_shutdownCallbacks;
bool IsReplayPlaying();  // a replay is being played back
void RunShutdownCallbacks();  // no-op without a callback list
// A logged mover ground probe (the result recorded with LogMoverGroundProbe).
struct GroundProbeRecord {
    uint32_t replayId = 0;
    bool collided = false;
    float height = 0;
};
// Playback: reads the next ground probe record; false when the replay has none here.
bool ReadGroundProbeRecord(GroundProbeRecord* out);
// Playback: consumes the next recorded mover position list record.
bool PlayMoverReplayPosRecords();

// The agent part of a mover as the movement behaviours see it (Mover +0x138).
// NOTE: a view; offsets in the names are the PS3 ones.
struct BehaviourAgent {
    const navpower::Space* space_0;
    const replay::MoverTune* tune_4;  // planLayer_3C names the plan layer the agent walks
    uint32_t pad_8[2];
    SurfacePoint point_10;            // agent position (position_4) and area
    // Broadphase body of the mover's repulsor (Mover::EnableRepulsor); its position is the
    // mover position reported in custom-link mode.
    sap::Body* repulsor_60 = nullptr;
    TargetPair* targets_64;
    uint32_t flockId_68 = 0;
    // Facing request (navpower::MoverFacing) and its point or direction; the walker hands
    // it to the surface contact.
    int32_t facing_6C = 0;
    Vec3 facingPoint_70{};
    SurfaceContact contact_7C;
    GroundProbe* probe_14C;           // optional

    float SpeedScale() const;         // the mover's speed multiplier (Mover +0x2B8 = agent +0x180)
    // Further speed factor of the mover (agent +0x188), times the follow weight while it
    // follows a live leader.
    float FollowSpeedScale() const;

    // The plan layer of the agent's space it walks on (null when out of range).
    const area::PlanLayer* PlanLayer() const;
    // Agent position plus the ground probe's offset (when there is a probe).
    Vec3 ProbedPosition() const;
    // Steps the ground probe (if any) for `dt` seconds at the agent's position.
    void UpdateGroundProbe(float dt);
    // The mover's "force client motion" switch (Mover +0x2E8 = agent +0x1B0).
    bool ForceClientMotion() const;
    // Whether the mover tune's obstacle and usage filter lets the agent enter `area`.
    bool AcceptsArea(const area::Area& area) const;
    // Puts the agent at `pos` on `area`, heading along `forward`, and targets that spot.
    void PlaceAt(const Vec3& pos, const Vec3& forward, area::Area* area);
};

// Behaviour holding the agent where it stands (vtable 0x00F2C7D8, 0x6C bytes).
struct DeferringBehaviorObject : navpower::MoverBehaviour {
    ~DeferringBehaviorObject() override;
    // Places the agent at the start transform's position on `area` and either probes the
    // ground there or, with `snapToStart`, keeps the start height.
    DeferringBehaviorObject(const small3::Mat44& start, area::Area* area, BehaviourAgent* agent, bool snapToStart);
    const char* GetStateName() const override;
    // Slots 3..6: the surface contact faces as asked.
    void OrientInDirectionOfTravel() override;
    void OrientStrictlyInDirectionOfTravel() override;
    void OrientTowardsTargetPos(const Vec3& point) override;
    void OrientInDirection(const Vec3& dir) override;
    // Slot 10: areas the returning walker may enter, else those the tune's filter accepts.
    bool CanEnterArea(const area::Area* area) override;
    // Slot 12: the part of the drift heading into the edge is removed.
    void OnEdgeBlocked(const Vec3& outward) override;
    // Slots 15, 16, 18: the returning walker's when there is one. Otherwise the drift
    // velocity; the client velocity goes to vector_48; freely pushed when there is a tether.
    Vec3 DesiredVelocity() override;
    void OnClientMotion(const Vec3& velocity) override;
    void QueryPushable(sap::BodyState* out) override;
    void DebugDraw() override;  // nothing
    // Slot 22: the tether point in world space (`out` may be null); always true.
    bool GetTetherPoint(Vec3* out) const;
    // Slots 7/8: the agent's position (plus the ground probe offset) and the contact's
    // orientation there.
    Vec3 Position() override;
    void GetTransform(small3::Mat44* out) override;
    // Slot 14: holds the agent in place for `dt` seconds.
    void Update(float dt) override;
    // Slot 20: the agent targets `point` on `area`.
    // Slot 9: after a custom link the agent settles (state 0) at the transform's position,
    // which becomes its tether point, drifting with `velocity`.
    void ResumeAt(const small3::Mat44& transform, const small::Vec3& velocity, const area::Area* area) override;
    void SetTargetPoint(const Vec3& point, WeakTarget* area) override;
    // Slot 11: the agent slid onto another area (the returning walker handles it when there
    // is one); the contact and drift velocity are turned over the crossed edge.
    void OnAreaChanged(const Vec3& oldPos, const void* oldArea, const Vec3& newPos, const area::Area* newArea,
                       const Vec3& edgeDir) override;
    // Slot 17: the returning walker's goal, else the turn-in-place goal.
    bool GetGoal(small3::GoalInfo* out) override;

    // Tether states (tune tetherDist_BC > 0): 0 settled (anchored at startPosition_30),
    // 1 pushed away (drifting), 2 walking back to position_24 with the walker in returner_14.
    int32_t state_4 = 0;
    BehaviourAgent* agent_8;
    const replay::MoverTune* tune_C;
    // Two owned helper objects (deleted through their virtual destructor slot).
    OwnedObject* owned_10 = nullptr;
    WalkerBehavior* returner_14 = nullptr;  // walker used in state 2
    Vec3 velocity_18;                  // drift velocity
    Vec3 position_24;                  // tether point
    Vec3 startPosition_30;             // where the agent last settled
    float timeSincePushed_3C;          // time since a repulsor last pushed the agent
    float idleTime_40 = 0;             // time spent (nearly) still / away from the tether
    float age_44 = 0;                  // time since creation
    Vec3 vector_48;                    // client velocity (used with the tune's client motion)
    uint8_t contactsRecorded_54 = 0;   // the initial contacts (list_5C) were recorded
    float pruneTimer_58 = 0;           // time since list_5C was last pruned
    // Bodies already overlapping when the behaviour started, with the smallest penetration
    // seen: they only push once they press in deeper than that.
    struct HeldRef {  // counted reference plus one word
        refs::RefPtr ref;
        float penetration;
    };
    spatial::PodArray<HeldRef> list_5C;

    // Changes tether state (see state_4).
    void SetState(int32_t state);
    // Walks back to `point` with the returner walker; false when there is no path.
    bool ReturnTo(const Vec3& point);
    // Repulsion from the overlapping bodies (springs on the cushions, damped by the relative
    // velocity); resets timeSincePushed_3C when something pushes.
    Vec3 RepulsionAcceleration(float dt);
    // Braking against the drift velocity.
    Vec3 BrakeAcceleration() const;
    // Integrates the drift (repulsion, external force, braking) and keeps the agent within
    // the tether distance, then slides, turns and probes.
    void Drift(float dt);
    void RecordContacts();  // the bodies overlapping now go into list_5C
    void PruneContacts();   // drops list_5C bodies that no longer overlap
};
// Goal of a behaviour that turns in place: while the agent (nearly) stands still (below 1% of
// its tune speed) and its contact turns towards a facing point or direction at no less than
// 5% of the tune's turn speed, fills `out` (when given) and returns true.
bool TurnInPlaceGoal(navpower::MoverBehaviour& behaviour, small3::GoalInfo* out, const BehaviourAgent& agent,
                     const Vec3& velocity);
DeferringBehaviorObject* NewDeferringBehavior(const small3::Mat44& start, area::Area* area,
                                              BehaviourAgent* agent, bool snapToStart);

// "MoveInDirection" behaviour (vtable 0x00F2C8D8, 0x38 bytes).
struct MoveInDirectionBehaviorObject : navpower::MoverBehaviour {
    // @func 0x006BF628 MoveInDirectionBehaviorObject::~MoveInDirectionBehaviorObject
    // @func 0x006BFB58 MoveInDirectionBehaviorObject::~MoveInDirectionBehaviorObject  (deleting destructor)
    ~MoveInDirectionBehaviorObject() override = default;
    const char* GetStateName() const override;
    // Slots 3..6: the surface contact faces as asked.
    void OrientInDirectionOfTravel() override;
    void OrientStrictlyInDirectionOfTravel() override;
    void OrientTowardsTargetPos(const Vec3& point) override;
    void OrientInDirection(const Vec3& dir) override;
    void ResumeAt(const small3::Mat44&, const Vec3&, const area::Area*) override;  // slot 9: nothing
    bool CanEnterArea(const area::Area* area) override;  // slot 10: the tune's area filter
    void OnEdgeBlocked(const Vec3& outward) override;    // slot 12: nothing
    Vec3 DesiredVelocity() override;                     // slot 15: direction x speed
    // Slot 16: vector_2C = `velocity` kept in the plane of the agent's area.
    void OnClientMotion(const Vec3& velocity) override;
    void QueryPushable(sap::BodyState* out) override;    // slot 18: when asked for (flags_24.c)
    bool IsBlocked() const;                              // slot 23: stopped by another body
    // Places the agent at the start transform's position on `area` and probes the ground.
    MoveInDirectionBehaviorObject(const small3::Mat44& start, area::Area* area, BehaviourAgent* agent);
    // New request: the direction is projected into the plane of the agent's area.
    void MoveInDirection(const small::Vec3& dir, float speed, const replay::MoveInDirectionSpec& spec);
    // Slots 7/8: as the deferring behaviour.
    Vec3 Position() override;
    void GetTransform(small3::Mat44* out) override;
    // Slot 14: moves the agent along its direction for `dt` seconds.
    void Update(float dt) override;
    // Slot 20: the agent targets `point` on `area`.
    void SetTargetPoint(const Vec3& point, WeakTarget* area) override;
    bool GetGoal(small3::GoalInfo* out) override;  // slot 17: the turn-in-place goal
    // Slot 11: the direction (and the client velocity, with client motion) are turned over
    // the crossed edge into the new area's plane, then the contact follows.
    void OnAreaChanged(const Vec3& oldPos, const void* oldArea, const Vec3& newPos, const area::Area* newArea,
                       const Vec3& edgeDir) override;

    BehaviourAgent* agent_4;
    Vec3 direction_8;  // unit direction in the plane of the agent's area
    float speed_14 = 0;
    Vec3 vector_18;
    small::TripleBytes flags_24;  // a: stop when blocked, b: blocking ignores cushions, c: pushable
    float blockedTime_28 = 0;     // time spent blocked (flags_24.a)
    Vec3 vector_2C;               // client velocity (used with the tune's client motion)

    // Is another body (that blocks us) touching us in front, along the travel direction?
    bool IsBlockedAhead();
};
MoveInDirectionBehaviorObject* NewMoveInDirectionBehavior(const small3::Mat44& start, area::Area* area,
                                                          BehaviourAgent* agent);
extern float g_deferringDefault;

// The agent's movement behaviour: one object per mode, the current one also in active_18.
struct BehaviourSlots {
    enum Mode : int32_t { kDeferring = 0, kWalker = 1, kMoveInDirection = 2, kJumping = 3, kPuppet = 4 };
    int32_t mode_0 = kDeferring;
    WalkerBehavior* walker_4 = nullptr;
    MoveInDirectionBehaviorObject* moveInDirection_8 = nullptr;
    JumpingBehavior* jumping_C = nullptr;
    DeferringBehaviorObject* deferring_10 = nullptr;
    PuppetBehavior* puppet_14 = nullptr;
    navpower::MoverBehaviour* active_18 = nullptr;
    // Destroys the current behaviour and creates the one for `mode` at `start` (unknown
    // modes leave no behaviour).
    void SetMode(int32_t mode, const small3::Mat44& start, area::Area* area, BehaviourAgent* agent);
};

// ---- replay decoders of the modules ----------------------------------------------------
// Destroys every mover and repulsor created by replay playback and empties both maps
// (first_4: movers, second_14: repulsors; entries are {replay id, object}).
void DestroyMoverReplayObjects(r13::MoverReplayMaps& maps);
// The mover module's replay maps, with the mover decoder registered with `player`.
r13::MoverReplayMaps* CreateMoverReplayModule(ShutdownCallbacks* player);
// Registers the navigator decoder with the system's replay player.
bool RegisterNavigatorReplayDecoder();
bool DecodeMoverRecord(uint16_t type, uint32_t data, replay::ReplaySource* source, void* out);
bool DecodeNavigatorRecord(uint16_t type, uint32_t data, replay::ReplaySource* source, void* out);  // NOTE: 0x011AE998, set at run time; purpose unknown

// System parts SystemStop works on (NOTE: system +0x08, +0x48 and +0x2C -> +0x1C).
extern ComponentSet* g_systemComponents;
}  // namespace navpower::r23
namespace navpower::r23 {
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
// The mover module of a space (space module slot 4, vtable 0x00F2C590, 0x38 bytes): the
// space's movers, stepped every frame, and the queue of obstacles they want created.
struct MoverRegistry final : SpaceModule {
    struct MoverList {
        spatial::PodArray<Mover*> movers{};
        float pending = 0;  // seconds of steering preparation still to run for this half
    };
    // With distributed steering updates the movers are split in two halves that take
    // turns preparing their steering.
    struct MoverLists {
        int32_t turn_0 = 0;  // half whose turn it is (0 / 1)
        MoverList first_4;
        MoverList second_18;
        MoverList& Turn() { return turn_0 == 0 ? first_4 : second_18; }
    };
    // Empty module of `space`, registered with the system's mover component.
    explicit MoverRegistry(Space* space);
    // Deletes every mover left, frees the lists and the obstacle queue and unregisters.
    ~MoverRegistry() override;
    static void operator delete(void* p);
    MoverRegistry(const MoverRegistry&) = delete;
    MoverRegistry& operator=(const MoverRegistry&) = delete;
    void PreSimulate(float dt) override { Update(dt); }
    void Simulate(float dt) override;
    // Every mover's debug drawing; during a replay with debug text on, how far the movers
    // strayed from the recording.
    void DebugDraw(const r13::PlaneRegion& view) override;
    // @func 0x00A77BE0 MoverRegistry::OwnerSpace
    const Space* OwnerSpace() const override { return space_4; }
    // Creates the oldest queued obstacle (nothing when `dt` is zero).
    void CreateQueuedObstacles(float dt);
    // While a replay records or plays: once a second, records (or checks off) every mover's
    // replay id and position.
    void RecordPositions(float dt);

    Space* space_4;
    spatial::PodArray<Mover*> movers_8{};
    float lastDt_18 = 0;
    float pending_1C = 0;  // seconds still to simulate
    MoverLists* lists_20 = nullptr;
    obstacles::ObstacleQueue obstacleQueue_24{};  // obstacles waiting to be created
    float recordTimer_30 = 0;  // seconds since the movers' positions were last recorded
    float maxDeviation_34 = 0;  // largest distance between a recorded position and the mover's now
    // Adds `mover` to the module and to the smaller half; counts it in the mover component.
    void AddMover(Mover* mover);
    // Drops every entry of `mover` from the module's lists (keeping their order) and
    // decrements the system's mover count.
    void RemoveMover(const Mover* mover);
    // Sets maxDeviation_34 from the records (movers that are not found are skipped).
    void MeasureDeviation(const MoverPositionList& records);
    // Advances every mover by `dt` in fixed sub-steps (at most 0.05 s; remainders below
    // 1/300 s carry over), each mover preparing its steering then moving.
    void StepAll(float dt);
    // As StepAll, but only the half whose turn it is prepares its steering (on its own
    // clock); the halves alternate each call.
    void StepDistributed(float dt);
    void Update(float dt);
};

// Depth-first walk over the region links from `start`: every node reached is stamped with
// `stamp` and appended to `out` (nodes already carrying the stamp are not entered again).
void CollectConnected(spatial::RegionNode* start, uint32_t stamp, HeapArray<spatial::RegionNode*>& out);

// Unfolded corridor ("frame history") of a walker: a window of up to 15 consecutive path areas
// around the walker's area, flattened edge by edge into one plane. Each area is copied, in
// unfolded coordinates, into a 3000-byte workspace (neighbouring copies are linked to each
// other), and frames_BE8[i] / frames_FA8[i] map unfolded corridor space to world space and
// back for area i of the window. current_1368 is the window index of the walker's own area.
extern uint32_t g_corridorRecordCategory;  // NOTE: NavPower global 0x011AD240
extern uint32_t g_frameHistoryCategory;    // NOTE: NavPower global 0x011AD244
struct FrameHistory {
    static constexpr int kMaxAreas = 15;
    static constexpr size_t kWorkspaceBytes = 3000;

    // Builds the window around areas[centre] that grows towards areas[target].
    FrameHistory(const spatial::PodArray<const area::Area*>& areas, int32_t centre, int32_t target);
    ~FrameHistory();
    static void* operator new(size_t size);
    static void operator delete(void* p);

    void Build(const spatial::PodArray<const area::Area*>& areas, int32_t centre, int32_t target);

    alignas(8) uint8_t workspace_0[kWorkspaceBytes];
    r8::BufferOwnerF2C2C0 records_BB8;  // area copies in the workspace, in window order
    uint32_t recordCategory_BC8;
    uint8_t targetOutside_BCC = 0;      // the window could not grow to reach the target
    r8::BufferOwnerF2C2C0 areas_BD0;    // the original areas of the window
    uint32_t areaCategory_BE0;
    uint8_t flag_BE4 = 0;
    small3::Mat44 frames_BE8[kMaxAreas];  // unfolded -> world
    small3::Mat44 frames_FA8[kMaxAreas];  // world -> unfolded
    uint32_t current_1368 = 0;
    // Cursor over records_BB8 positioned on the walker's area.
    const r8::BufferOwnerF2C2C0* cursorList_136C = nullptr;
    int32_t cursorIndex_1370 = -1;
};

// Snapshot of an obstacle's convex shape: its id, a tolerance (at least SmallTolerance, else
// the bounding centre's distance from the origin converted by TicksToSeconds), a caller value
// and up to twelve planes (normal, offset).
struct ShapeSnapshot {
    uint32_t sourceId_0;
    float tolerance_4;
    float value_8;
    Vec4 points_C[12];
    int32_t count_CC;
    void Capture(const obstacles::Obstacle& source, float value);
};

}  // namespace navpower::r23

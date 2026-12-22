// NavPower sweep-and-prune broadphase (the "n-body" overlap tracker used for repulsors and
// navigators): every tracked box has a min and a max endpoint on each of three sorted axis
// lists; when an endpoint passes another box's opposite endpoint the pair's overlap list
// entries are added or removed.
#pragma once
#include <cstdint>

#include "middleware/navpower/NavRefs.h"
#include "middleware/navpower/NavSpace.h"
#include "middleware/navpower/NavSpatial.h"

namespace navpower::r23 { struct NavigatorGoal; struct OwnedObject; struct WeakProxy; }

namespace navpower::sap {

struct Box;

// One endpoint on an axis list (0xC bytes). code = axis * 2 + (1 for a max endpoint).
struct Endpoint {
    float value;
    Box* box;
    int32_t code;
    bool IsMin() const { return (code & 1) == 0; }
    int32_t Axis() const { return code >> 1; }
};

// A tracked box: its six endpoints (x min, x max, y min, y max, z min, z max) and the boxes
// it currently overlaps on all three axes.
struct Box {
    Endpoint* ends[6];
    spatial::PodArray<Box*> overlaps_18;
    struct Body* owner_28;
    Endpoint* Min(int axis) const { return ends[axis * 2]; }
    Endpoint* Max(int axis) const { return ends[axis * 2 + 1]; }
};

// The three sorted axis lists.
struct Axes {
    spatial::PodArray<Endpoint> axis[3];
    void Release();  // frees the three lists
};

// Swaps two neighbouring endpoints (`lower` directly before `upper` in its list). When one
// is a min and the other a max of boxes that overlap on the other two axes, the pair is
// added to (overlapping on this axis too) or removed from both boxes' overlap lists.
void SwapEndpoints(Endpoint* lower, Endpoint* upper);

// Moves a box to new bounds (`bounds` = min xyz then max xyz) and re-sorts its endpoints
// on each axis by bubbling them past their neighbours (growing moves first, then shrinking).
void UpdateBox(Axes& axes, Endpoint* const* ends, const float* bounds);

// After a new box's min and max endpoints were appended to axis list `axis` (the last two
// entries), moves them to their sorted places: the min to index `minPos` and the max to
// index `maxPos` of the final list (minPos <= maxPos - 1), shifting the entries between
// and fixing every moved endpoint's back-pointer in its box.
void InsertEndpoints(Axes& axes, int axis, int32_t minPos, int32_t maxPos);

// How a body lets itself be pushed, as its client reports it.
enum Pushable : uint32_t {
    kNotPushed = 0,         // stands its ground
    kPushedAlongAxis = 1,   // only along BodyState::axis
    kPushedFreely = 2,
};
struct BodyState {
    uint32_t pushable = kNotPushed;
    small::Vec3 axis{};  // unit direction, for kPushedAlongAxis
};

struct Body;
// Appends every tracked box overlapping `bounds` (min xyz, max xyz) on all three axes.
void FindOverlappingBoxes(const Axes& axes, const float* bounds, spatial::PodArray<Box*>& out);
// Starts tracking a box with `bounds` for `owner` and links it with the boxes it overlaps.
Box* AddBox(Axes& axes, const float* bounds, Body* owner);

// Removes the min/max endpoints at `minPos`/`maxPos` from axis list `axis`.
void RemoveEndpoints(Axes& axes, int axis, int32_t minPos, int32_t maxPos);
// Stops tracking `box` (unlinks it from its overlaps and the axis lists) and frees it.
void RemoveBox(Axes& axes, Box* box);

// A sphere tracked by the broadphase (repulsors and navigators, vtable 0x00F2C9F0): its box
// is the centre +/- radius. A body may hand its motion to a client callback instead of
// integrating it. Bodies are registered with their space's navigator module, which
// destroys any still alive when it goes.
struct Body : refs::DetachingHolder {
    Body(Space* space, const small::Vec3& position, const small::Vec3& velocity, const small::Vec3& extent,
         float radius, uint32_t identityFlags, uint32_t blockageFlags, const void* handle);
    ~Body() override;

    Space* space_8;
    Axes* axes_C;
    small::Vec3 position_10;
    small::Vec3 velocity_1C;
    float radius_28;               // NOTE: first component of the extent vector given at creation
    float outerCushion_2C, innerCushion_30;  // rest of the radius data
    float bulk_34 = 1.0f;          // share of a push: the lighter body gives way more
    uint32_t type_38 = 0;          // repulsor type (0..15)
    float multiplier_3C = 1.0f;    // repulsion strength multiplier
    uint32_t identityFlags_40;     // what the body is
    uint32_t blockageFlags_44;     // what pushes it
    float radius_48;
    float radius_4C;               // half extent of the broadphase box
    r23::WeakProxy* area_50 = nullptr;  // weak reference to the nav area the body is on
    Box* box_54 = nullptr;
    const void* handle_58;         // client handle of the owner (the mover's handle base), may be null
    bool pushed_5C = false;        // moved by the last constraint solve
    // Client hooks (all take the user data at +0x6C): state query, motion, position.
    void (*state_60)(void* user, BodyState* out) = nullptr;
    // Client motion: called with the user data, the velocity and the time step.
    // NOTE: the original also passes an (unused) scratch pointer.
    void (*move_64)(void* user, const small::Vec3& velocity, float dt) = nullptr;
    void (*position_68)(small::Vec3* out, void* user) = nullptr;
    void* user_6C = nullptr;
    uint32_t field_70 = 0;
    uint32_t id_74 = 0;            // creation serial (navigator module counter)

    small::Vec3 Position() const;  // client position, else position_10
    // Appends the bodies whose boxes overlap this one's (only those this body's identity
    // blocks, when `blockingOnly`).
    void CollectOverlaps(spatial::PodArray<Body*>& out, bool blockingOnly) const;
    void QueryState(BodyState* out) const;  // client state, else not pushed
    // Puts the body at `pos` and updates its box in the broadphase.
    void SetPosition(const small::Vec3& pos);
    // Moves the body by velocity * dt (or lets the client callback do it).
    void Advance(const small::Vec3& velocity, float dt);
    void UpdateBroadphase();
};

// One body of a contact: its radius, client state (free until queried), share of the push
// it takes and its position at the time.
struct ContactSide {
    Body* body_0;
    float radius_4;
    BodyState state_8;
    float weight_18;
    small::Vec3 position_1C;
};
// A pair of overlapping bodies and how their separation is shared.
struct Contact {
    ContactSide a_0;
    ContactSide b_28;
    // Fills both sides and decides who moves: a side moves when it is active (non-zero
    // client state) and the other's identity matches its blockage flags; when both move the
    // push is split by bulk (the lighter one moves more).
    void Init(Body* a, Body* b);
};
// The navigators of one space (vtable 0x00F2C9D0), registered with the navigator module
// while it exists: its navigators, objects it owns (destroyed through their virtual
// destructor) and its contact record store.
// The navigator module's broadphase and the timer that rebalances the bodies' reach four
// times a second.
struct CrowdingBalancer {
    Axes* axes_0 = nullptr;  // the space's broadphase
    float elapsed_4 = 0.0f;
    // Creates the (empty) broadphase.
    void Init();
    // Frees the broadphase.
    void Destroy();
    // Accumulates `dt`; past a quarter second, regrows the uncrowded bodies and relieves the
    // crowded ones (20 overlaps either way) and starts over.
    void Update(float dt);
};

struct SpaceNavigators final : SpaceModule {
    explicit SpaceNavigators(Space* space);
    ~SpaceNavigators() override;
    static void operator delete(void* p);

    Space* space_4;
    spatial::PodArray<r23::NavigatorGoal*> navigators_8{};
    spatial::PodArray<Body*> bodies_18{};  // live bodies of the space (destroyed with it)
    void RegisterBody(Body* body);
    void UnregisterBody(Body* body);
    void RegisterNavigator(r23::NavigatorGoal* navigator);
    void UnregisterNavigator(r23::NavigatorGoal* navigator);
    CrowdingBalancer* broadphase_28 = nullptr;
    // Rebalances the bodies' reach.
    // @func 0x006CA328 SpaceNavigators::PreSimulate
    void PreSimulate(float dt) override { broadphase_28->Update(dt); }
    // Every navigator of the space updates its velocity for `dt` seconds.
    // With the navigator module's constraint solver on (and dt non-zero) the bodies are
    // first relaxed against each other (SeparateBodies).
    void Simulate(float dt) override;

    // Debug drawing of the space's bodies: radius and cushion circles of every body (when
    // the navigator module's draw-repulsors flag is set) and the broadphase boxes (when
    // debugdraw::g_drawBroadphaseBoxes is set).
    void DrawBodies() const;
    // DrawBodies, then every navigator's debug drawing.
    void DebugDraw(const r13::PlaneRegion& view) override;
    // @func 0x00A796E0 SpaceNavigators::OwnerSpace
    const Space* OwnerSpace() const override { return space_4; }
};

// Keeps the body of `side` within `maxDistance` of the side's position, pulling it in
// along the line between them.
void ApplyLeash(ContactSide& side, float maxDistance);

// Pushes overlapping bodies apart: every body is paired with up to five of the later bodies
// that press on it the most (at least one of the two must be free to give way, and block the
// other), then all pairs are relaxed up to five times. A body never ends
// further than dt / 4 from where it was. NOTE: name inferred.
void SeparateBodies(const spatial::PodArray<Body*>& bodies, float dt);

}  // namespace navpower::sap

namespace navpower::sap {
// Crowding relief: when `body` and the blocking bodies it overlaps number more than
// `maxCount`, the one whose broadphase reach (radius_4C) exceeds its extent the most
// gives up a tenth of its base radius of reach (never below its extent).
void RelieveCrowding(int32_t maxCount, Body* body);
// Bodies whose broadphase box overlaps at most `maxOverlaps` others grow their box half
// extent back by a tenth of the full radius per call (up to radius_48). `axis` is one axis
// list of the broadphase: each box is visited through its min endpoint.
void RegrowUncrowdedBodies(int32_t maxOverlaps, const spatial::PodArray<Endpoint>& axis);
// RelieveCrowding for every body whose box overlaps more than `maxOverlaps` others.
void RelieveCrowdedBodies(int32_t maxOverlaps, const spatial::PodArray<Endpoint>& axis);
// Tangents from `from` to the circle of `radius` around `centre` (projected onto the plane
// through `from` with unit `normal`): 0 when `from` is inside; 1 when on the circle
// (*a = from); else 2 with the tangent points in *a and *b.
int32_t CircleTangentPoints(const small::Vec3& from, const small::Vec3& centre, float radius,
                            const small::Vec3& normal, small::Vec3* a, small::Vec3* b);
}  // namespace navpower::sap

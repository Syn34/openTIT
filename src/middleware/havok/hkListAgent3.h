// The stream ("agent3") agents that keep an hkAgent1nMachine track of child agents:
//  * ListAgent3: the shared create/destroy/TIM/filter functions the list, collection and
//    bv-tree agent3s register (their agent data is just the 1n track);
//  * ConvexListAgent3: a convex list against another shape. While the bodies are apart it
//    treats the list as one convex hull and runs the predictive GSK agent on it ("GSK
//    mode"); once they get close it switches to a 1n track with one agent per child.
#pragma once
#include <cstdint>
#include <vector>

#include "middleware/havok/hkAgent1nMachine.h"
#include "middleware/havok/hkPredGskAgent3.h"

namespace hk {

namespace ListAgent3 {

// The agent data: a word the console leaves unused, then the 1n track (+0x04).
struct Data {
    std::uint32_t reserved;
    Agent1nTrack track;
};

// Starts an empty track; returns the end of the agent data.
void* create(const Agent3Input& input, AgentEntry* entry, void* data);
void destroy(AgentEntry* entry, void* data, ContactMgr* mgr, CollisionConstraintOwner& owner,
             const CollisionDispatcher* dispatcher);
void warpTime(AgentEntry* entry, void* data, float oldTime, float newTime, const CollisionInput& input);
void invalidateTim(AgentEntry* entry, void* data, const CollisionInput& input);
// The filter changed: drops the child agents whose pair is now disabled.
void updateFilter(AgentEntry* entry, void* data, const CdBody& a, const CdBody& b, const CollisionInput& input,
                  ContactMgr* mgr, CollisionConstraintOwner& owner);
// A shape against the enabled children of the list shape of body B.
void* process(const Agent3ProcessInput& input, AgentEntry* entry, void* data, Vector4* separatingNormal,
              ProcessCollisionOutput& output);
// The same for a track of child pairs of both bodies' containers (collection-collection).
void updateFilterNm(AgentEntry* entry, void* data, const CdBody& a, const CdBody& b, const CollisionInput& input,
                    ContactMgr* mgr, CollisionConstraintOwner& owner);

} // namespace ListAgent3

namespace ConvexListAgent3 {

// GSK mode keeps PredGskAgent3::Data; the mode bits live in its feature cache's flags byte
// (+0x0B), which the list mode keeps at the same place in front of its 1n track.
constexpr std::uint8_t kGskModeFlag = 0x20;     // the data is a PredGskAgent3::Data
constexpr std::uint8_t kListModePending = 0x40; // cleared on creation (set by process)

struct ListModeData {
    GskFeatureCache header;           // only flags is meaningful in list mode
    std::int16_t gskRetestCountdown;  // +0x0C steps until the hull is tried again
    std::uint16_t pad;
    Agent1nTrack track;               // +0x10
};
// Steps between two tries of going back from list mode to GSK mode.
constexpr std::int16_t kGskRetestInterval = 25;

inline bool inGskMode(const void* data)
{
    return (static_cast<const GskFeatureCache*>(data)->flags & kGskModeFlag) != 0;
}

// Starts in GSK mode: the predictive GSK agent over the whole list.
void* create(const Agent3Input& input, AgentEntry* entry, void* data);
void* cleanup(AgentEntry* entry, void* data, ContactMgr* mgr, CollisionConstraintOwner& owner);
void destroy(AgentEntry* entry, void* data, ContactMgr* mgr, CollisionConstraintOwner& owner,
             const CollisionDispatcher* dispatcher);
void removePoint(AgentEntry* entry, void* data, std::uint16_t id);
void commitPotential(AgentEntry* entry, void* data, std::uint16_t newId);
void createZombie(AgentEntry* entry, void* data, std::uint16_t id);
void warpTime(AgentEntry* entry, void* data, float oldTime, float newTime, const CollisionInput& input);
void invalidateTim(AgentEntry* entry, void* data, const CollisionInput& input);
// List mode only: the filter update of the 1n track (GSK mode has no children to drop).
void updateFilter(AgentEntry* entry, void* data, const CdBody& a, const CdBody& b, const CollisionInput& input,
                  ContactMgr* mgr, CollisionConstraintOwner& owner);
// GSK mode: the GSK separating normal. List mode: no useful normal (+x, w = -max float).
void getSeparatingNormal(const Agent3Input& input, AgentEntry* entry, void* data, Vector4& normalOut);
// One step. GSK mode runs the predictive GSK agent on the whole list (its points mapped to
// the children); when a point cannot be mapped to one child, or the pair sinks deeper than
// twice the smaller allowed penetration, the step's output is rolled back and the agent
// switches to list mode. List mode runs a 1n track over every child and every 25 steps
// checks whether the hull is clear of A again, switching back to GSK mode if so.
void* process(const Agent3ProcessInput& input, AgentEntry* entry, void* data, Vector4* separatingNormal,
              ProcessCollisionOutput& output);
// The shape types the agent is registered for. NOTE: names from the registration's use.
constexpr int kConvexShapeType = 0x17;
constexpr int kConvexListShapeType = 0x1A;
// Registers the agent for (convex, convex list) and (convex list, convex list).
void registerAgent3(CollisionDispatcher& dispatcher);
// The 1n track of a list-mode agent.
Agent1nTrack* getAgent1nTrack(AgentEntry* entry, void* data);

} // namespace ConvexListAgent3

namespace BvTreeAgent3 {
// A shape against a bounding-volume tree (body B): the children whose volumes overlap A's
// box (in the tree's frame, swept along the relative motion when predictive agents are
// on) are run through the 1n track. The agent data is ListAgent3::Data.
void* process(const Agent3ProcessInput& input, AgentEntry* entry, void* data, Vector4* separatingNormal,
              ProcessCollisionOutput& output);
// hkcdShapeType of a bounding-volume tree. NOTE: name from the registration's use.
constexpr int kBvTreeShapeType = 0x16;
// A's box in the tree's (B's) frame, `bTa` placing A there, grown for the step; returns -1
// when `cachedAabb` (if given) still contains it, else refreshes the cache, fills `hits`
// with the overlapping children (at most maxHits - 1, then kInvalidShapeKey) and returns
// their count.
int calcAabbAndQueryTree(const CdBody& bodyA, const CdBody& bodyB, const Transform& bTa, const Vector4& linearTimInfo,
                         const ProcessCollisionInput& input, Aabb* cachedAabb, std::vector<ShapeKey>& hits,
                         int maxHits);
// Registers the agent for (any shape, bv tree).
void registerAgent3(CollisionDispatcher& dispatcher);
} // namespace BvTreeAgent3

namespace CollectionCollectionAgent3 {
// Shape types of the pairs. NOTE: names assumed from the registrations (0x16 is also the
// bv tree type above; 0x12 the list).
constexpr int kCollectionShapeType = 0x16;
constexpr int kListShapeType = 0x12;
// Two shape collections: every pair of children whose boxes overlap (in A's frame) is run
// through an Nm track. The agent data is ListAgent3::Data.
void* process(const Agent3ProcessInput& input, AgentEntry* entry, void* data, Vector4* separatingNormal,
              ProcessCollisionOutput& output);
void registerAgent3(CollisionDispatcher& dispatcher);
} // namespace CollectionCollectionAgent3

// A convex body (A) against a shape collection: the convex shape is wrapped in a
// one-child list and the pair runs through the collection-collection agent.
namespace ConvexCollectionAgent3 {
void* process(const Agent3ProcessInput& input, AgentEntry* entry, void* data, Vector4* separatingNormal,
              ProcessCollisionOutput& output);
void registerAgent3(CollisionDispatcher& dispatcher);
} // namespace ConvexCollectionAgent3

} // namespace hk

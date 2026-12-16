// The stream ("agent3") agents that keep an hkAgent1nMachine track of child agents:
//  * ListAgent3: the shared create/destroy/TIM functions the list, collection and bv-tree
//    agent3s register (their agent data is just the 1n track);
//  * ConvexListAgent3: a convex list against another shape. While the bodies are apart it
//    treats the list as one convex hull and runs the predictive GSK agent on it ("GSK
//    mode"); once they get close it switches to a 1n track with one agent per child.
#pragma once
#include <cstdint>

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

} // namespace ListAgent3

namespace ConvexListAgent3 {

// GSK mode keeps PredGskAgent3::Data; the mode bits live in its feature cache's flags byte
// (+0x0B), which the list mode keeps at the same place in front of its 1n track.
constexpr std::uint8_t kGskModeFlag = 0x20;     // the data is a PredGskAgent3::Data
constexpr std::uint8_t kListModePending = 0x40; // cleared on creation (set by process)

struct ListModeData {
    GskFeatureCache header;   // only flags is meaningful in list mode
    std::uint32_t pad;
    Agent1nTrack track;       // +0x10
};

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
// The 1n track of a list-mode agent.
Agent1nTrack* getAgent1nTrack(AgentEntry* entry, void* data);

} // namespace ConvexListAgent3

} // namespace hk

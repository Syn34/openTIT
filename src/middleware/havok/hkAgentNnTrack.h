// The agentNn machine: hkpAgentNnTrack holds one entry per pair of collidables that
// overlap in the broad phase (a collision agent plus its contact manager). Each
// entry is also linked from both collidables' collision-entry lists so the pair can
// be found from either side (hkAgentNnMachine_FindAgent).
//
// On the console a track is a list of 512-byte sectors of variable-size entries; here
// it is a deque of fixed entries, which keeps the property the machine relies on:
// adding at the end never moves an existing entry, and freeing an entry moves the
// track's last entry into the hole (relinking it from its collidables).
#pragma once
#include <cstdint>
#include <deque>
#include <functional>

#include "middleware/havok/hkBroadPhaseListeners.h"
#include "middleware/havok/hkForwarders.h"

namespace sly::physics {
class World;
} // namespace sly::physics

namespace hk {

struct CdBody;
struct Collidable;
struct CollisionInput;
struct ProcessCollisionInput;
struct ProcessCollisionOutput;
struct CollisionConstraintOwner;
class CollisionAgent;
class ContactMgr;

enum class AgentNnTrackType : std::uint8_t { Midphase = 1, Narrowphase = 2 };

struct AgentNnEntry {
    LinkedCollidable* collidable[2] = {nullptr, nullptr};
    // Where this entry sits in each collidable's collision-entry list.
    std::uint16_t indexInCollidable[2] = {0, 0};
    std::uint8_t agentType = 0;
    AgentNnTrackType trackType = AgentNnTrackType::Narrowphase;
    void* contactMgr = nullptr;
    // Set when the entry was made with addAgent(..., input): the two bodies in the
    // order the agent wants them and the agent the dispatcher built for them.
    const CdBody* body[2] = {nullptr, nullptr};
    CollisionAgent* agent = nullptr;
};

class AgentNnTrack {
public:
    explicit AgentNnTrack(AgentNnTrackType type = AgentNnTrackType::Narrowphase) : m_type(type) {}

    int size() const { return int(m_entries.size()); }
    AgentNnEntry& operator[](int i) { return m_entries[std::size_t(i)]; }
    AgentNnTrackType type() const { return m_type; }

    // hkAgentNnMachine_CreateAgent: a new entry for the pair, linked from both.
    AgentNnEntry* createAgent(LinkedCollidable& a, LinkedCollidable& b, int agentType, void* contactMgr);
    // hkAgentNnMachine_DestroyAgent: unlinks the entry from its collidables and frees it.
    void destroyAgent(AgentNnEntry& entry);
    // hkAgentNnMachine_InternalDeallocateEntry: frees the slot (the last entry moves in).
    void deallocateEntry(AgentNnEntry& entry);
    // hkAgentNnMachine_CopyAndRelinkAgentEntry: a copy of `entry` (from another track)
    // appended here, with its collidables pointing at the copy.
    AgentNnEntry* copyAndRelinkEntry(const AgentNnEntry& entry);
    // hkAgentNnMachine_AppendTrack: moves every entry of `other` to the end of this
    // track (island merge); `other` is left empty.
    void appendTrack(AgentNnTrack& other);
    // hkAgentNnMachine_ProcessTrack: runs `process` on every entry in track order.
    void processTrack(const std::function<void(AgentNnEntry&)>& process);

private:
    void relink(AgentNnEntry& entry);

    AgentNnTrackType m_type;
    std::deque<AgentNnEntry> m_entries;
};

// The linked collision-entry list standing for a broad-phase collidable (created on
// first use; the port's collidables do not embed one).
LinkedCollidable& linkedCollidableOf(const Collidable& collidable);
void forgetLinkedCollidable(const Collidable& collidable);

// The agent track of a world (the port has one per world; the console has one
// narrow-phase track per simulation island).
AgentNnTrack& agentTrackOf(const sly::physics::World* world);
// The world is going: its track and agents go too.
void forgetAgentTrack(const sly::physics::World* world);

// The collision input new pairs are created with (default dispatcher, world tolerance).
const CollisionInput& worldCollisionInput();

// hkpWorldAgentUtil::addAgent / removeAgent.
AgentNnEntry* addAgent(AgentNnTrack& track, LinkedCollidable& a, LinkedCollidable& b);
void removeAgent(AgentNnTrack& track, AgentNnEntry& entry);
// The full addAgent: picks the agent type for the pair from the dispatcher (the
// predictive table when the input asks for predictive agents), swaps the bodies when
// the agent wants them the other way round and builds the agent.
AgentNnEntry* addAgent(AgentNnTrack& track, LinkedCollidable& linkedA, const Collidable& a,
                       LinkedCollidable& linkedB, const Collidable& b, const CollisionInput& input,
                       ContactMgr* contactMgr = nullptr);

// hkpWorldAgentUtil::invalidateTim: forgets the time-of-impact state of every agent
// the collidable takes part in (after it was moved by hand).
void invalidateTim(LinkedCollidable& collidable, const CollisionInput& input);
// hkpWorldAgentUtil::warpTime: moves the time-of-impact state of every agent of the
// track from oldTime to newTime (the island's time was reset).
void warpTime(AgentNnTrack& track, float oldTime, float newTime, const CollisionInput& input);

// hkAgentNnMachine_UpdateShapeCollectionFilter: the collision filter changed; the
// entry's agent re-checks which of its children still collide.
void updateShapeCollectionFilter(AgentNnEntry& entry, const CollisionInput& input, CollisionConstraintOwner& owner);

// hkAgentNnMachine_ProcessTrack (continuous): runs every agent of the track for the
// step and hands each time of impact inside the step to `onToi`.
void processTrackContinuous(AgentNnTrack& track, const ProcessCollisionInput& input, ProcessCollisionOutput& output,
                            const std::function<void(AgentNnEntry&, const ProcessCollisionOutput&)>& onToi);

// hkpSimulation::processAgentCollideDiscrete: runs one pair's agent for the step and
// hands any contacts it produced to the pair's contact manager.
void processAgentCollideDiscrete(AgentNnEntry& entry, const ProcessCollisionInput& input,
                                 ProcessCollisionOutput& output);

} // namespace hk

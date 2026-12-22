#include "middleware/havok/hkAgentNnTrack.h"

#include <memory>
#include <utility>
#include <mutex>
#include <unordered_map>

#include "middleware/havok/hkAgentRegisterUtil.h"
#include "middleware/havok/hkCollisionAgents.h"
#include "middleware/havok/hkConstraintOwner.h"
#include "middleware/havok/hkWorldComponents.h"

namespace hk {

namespace {

// Appends a collision entry for `entry` to `owner`, pointing at `partner`.
std::uint16_t linkInto(LinkedCollidable& owner, const LinkedCollidable& partner, AgentNnEntry& entry)
{
    owner.m_collisionEntries.push_back({&entry, &partner});
    return std::uint16_t(owner.m_collisionEntries.size() - 1);
}

// Removes collision entry `index` of `owner`; its last entry moves into the hole and the
// agent it belongs to learns its new index.
void unlinkFrom(LinkedCollidable& owner, std::uint16_t index)
{
    auto& entries = owner.m_collisionEntries;
    const std::size_t last = entries.size() - 1;
    if (index != last) {
        entries[index] = entries[last];
        auto* moved = static_cast<AgentNnEntry*>(entries[index].agentEntry);
        const int side = moved->collidable[0] == &owner ? 0 : 1;
        moved->indexInCollidable[side] = index;
    }
    entries.pop_back();
}

} // namespace

void AgentNnTrack::relink(AgentNnEntry& entry)
{
    for (int side = 0; side < 2; ++side)
        entry.collidable[side]->m_collisionEntries[entry.indexInCollidable[side]].agentEntry = &entry;
}

// @func 0x008E8940 hkAgentNnMachine_CreateAgent
AgentNnEntry* AgentNnTrack::createAgent(LinkedCollidable& a, LinkedCollidable& b, int agentType, void* contactMgr)
{
    m_entries.emplace_back();
    AgentNnEntry& entry = m_entries.back();
    entry.collidable[0] = &a;
    entry.collidable[1] = &b;
    entry.agentType = std::uint8_t(agentType);
    entry.trackType = m_type;
    entry.contactMgr = contactMgr;
    entry.indexInCollidable[0] = linkInto(a, b, entry);
    entry.indexInCollidable[1] = linkInto(b, a, entry);
    return &entry;
}

// @func 0x008E9160 hkAgentNnMachine_DestroyAgent
void AgentNnTrack::destroyAgent(AgentNnEntry& entry)
{
    // Unlink the higher index first only matters within one list; the two sides are
    // different collidables.
    unlinkFrom(*entry.collidable[0], entry.indexInCollidable[0]);
    unlinkFrom(*entry.collidable[1], entry.indexInCollidable[1]);
    entry.collidable[0] = entry.collidable[1] = nullptr;
    deallocateEntry(entry);
}

// @func 0x008E8E90 hkAgentNnMachine_InternalDeallocateEntry
void AgentNnTrack::deallocateEntry(AgentNnEntry& entry)
{
    AgentNnEntry& last = m_entries.back();
    if (&entry != &last) {
        entry = last;
        if (entry.collidable[0])
            relink(entry);
    }
    m_entries.pop_back();
}

// @func 0x008E8620 hkAgentNnMachine_CopyAndRelinkAgentEntry
AgentNnEntry* AgentNnTrack::copyAndRelinkEntry(const AgentNnEntry& entry)
{
    m_entries.push_back(entry);
    AgentNnEntry& copy = m_entries.back();
    copy.trackType = m_type;
    relink(copy);
    return &copy;
}

// @func 0x008EAAD8 hkAgentNnMachine_AppendTrack
void AgentNnTrack::appendTrack(AgentNnTrack& other)
{
    for (AgentNnEntry& entry : other.m_entries)
        copyAndRelinkEntry(entry);
    other.m_entries.clear();
}

// NOTE: the console's per-entry work (TOI-aware agent stepping, "TtProcessNnEntry")
// is done by the port's own contact solver; the track only drives the iteration.
// @func 0x008E9648 hkAgentNnMachine_ProcessTrack
void AgentNnTrack::processTrack(const std::function<void(AgentNnEntry&)>& process)
{
    for (AgentNnEntry& entry : m_entries)
        process(entry);
}

namespace {

struct Registry {
    std::mutex lock;
    std::unordered_map<const Collidable*, std::unique_ptr<LinkedCollidable>> linked;
    std::unordered_map<const sly::physics::World*, std::unique_ptr<AgentNnTrack>> tracks;
};

Registry& registry()
{
    static Registry r;
    return r;
}

} // namespace

LinkedCollidable& linkedCollidableOf(const Collidable& collidable)
{
    Registry& r = registry();
    std::lock_guard<std::mutex> guard(r.lock);
    auto& slot = r.linked[&collidable];
    if (!slot)
        slot = std::make_unique<LinkedCollidable>();
    return *slot;
}

void forgetLinkedCollidable(const Collidable& collidable)
{
    Registry& r = registry();
    std::lock_guard<std::mutex> guard(r.lock);
    r.linked.erase(&collidable);
}

AgentNnTrack& agentTrackOf(const sly::physics::World* world)
{
    Registry& r = registry();
    std::lock_guard<std::mutex> guard(r.lock);
    auto& slot = r.tracks[world];
    if (!slot)
        slot = std::make_unique<AgentNnTrack>();
    return *slot;
}

void forgetAgentTrack(const sly::physics::World* world)
{
    std::unique_ptr<AgentNnTrack> dropped;
    Registry& r = registry();
    std::lock_guard<std::mutex> guard(r.lock);
    const auto it = r.tracks.find(world);
    if (it == r.tracks.end())
        return;
    dropped = std::move(it->second);
    r.tracks.erase(it);
}

// The bare form used by the broad-phase listener, which has no collision input: an
// entry without agent.
AgentNnEntry* addAgent(AgentNnTrack& track, LinkedCollidable& a, LinkedCollidable& b)
{
    return track.createAgent(a, b, 0, nullptr);
}

// The world's collision input as pair creation sees it: the default dispatcher with
// every agent registered and Havok's default world tolerance.
// NOTE: the port's worlds carry no hkpWorldCinfo, so the tolerance is the hkpWorldCinfo
// default (0.1) and no filter is set (the port's broad phase filters pairs itself).
const CollisionInput& worldCollisionInput()
{
    static const CollisionInput s_input = [] {
        CollisionInput input;
        input.m_dispatcher = &getDefaultCollisionDispatcher();
        input.m_tolerance = 0.1f;
        return input;
    }();
    return s_input;
}

// @func 0x00962238 hkpWorldAgentUtil::removeAgent
void removeAgent(AgentNnTrack& track, AgentNnEntry& entry)
{
    track.destroyAgent(entry);
}

// hkAgentNnMachine_getAgentType (hkAgentNnMachine.h, whose stream-entry view of
// AgentNnEntry cannot share a translation unit with the track's).
void agentNnMachineGetAgentType(const CdBody& a, const CdBody& b, const CollisionInput& input,
                                int& agentTypeOut, int& isFlippedOut);

// The agent3 type decides whether the pair runs flipped (hkAgentNnMachine_getAgentType);
// the agent itself comes from the agent2 table of the same quality (the port runs
// every pair through agent2 objects, which is what the agent3 bridge does).
// NOTE: the console takes the predictive choice from the collision quality of the two
// objects (dispatcher quality table); the port has no quality table and follows the
// input's m_createPredictiveAgents. The contact manager is the caller's (the console
// asks the dispatcher's factory for the pair's response types).
// @func 0x00961D28 hkpWorldAgentUtil::addAgent
AgentNnEntry* addAgent(AgentNnTrack& track, LinkedCollidable& linkedA, const Collidable& a,
                       LinkedCollidable& linkedB, const Collidable& b, const CollisionInput& input,
                       ContactMgr* contactMgr)
{
    const CdBody* bodyA = &a;
    const CdBody* bodyB = &b;
    LinkedCollidable* first = &linkedA;
    LinkedCollidable* second = &linkedB;

    int agentType = 0;
    int flipped = 0;
    const bool haveShapes = a.m_shape && b.m_shape;
    if (input.m_dispatcher && haveShapes)
        agentNnMachineGetAgentType(a, b, input, agentType, flipped);
    if (flipped) {
        std::swap(bodyA, bodyB);
        std::swap(first, second);
    }

    AgentNnEntry* entry = track.createAgent(*first, *second, agentType, contactMgr);
    entry->body[0] = bodyA;
    entry->body[1] = bodyB;
    if (const CollisionDispatcher* dispatcher = haveShapes ? input.m_dispatcher : nullptr) {
        const auto typeOf = [](const CdBody& body) { return static_cast<const Shape*>(body.m_shape)->m_type; };
        const auto& table = input.m_createPredictiveAgents ? dispatcher->m_agent2TypesPred : dispatcher->m_agent2Types;
        const auto& funcs = dispatcher->m_agent2Func[table[typeOf(*bodyA)][typeOf(*bodyB)]];
        if (funcs.create)
            entry->agent = funcs.create(*bodyA, *bodyB, input, contactMgr);
    }
    return entry;
}

// @func 0x00961FE0 hkpWorldAgentUtil::invalidateTim
void invalidateTim(LinkedCollidable& collidable, const CollisionInput& input)
{
    for (LinkedCollidable::CollisionEntry& link : collidable.getCollisionEntries()) {
        auto* entry = static_cast<AgentNnEntry*>(link.agentEntry);
        if (entry && entry->agent)
            entry->agent->invalidateTim(input);
    }
}

// The console walks both the island's narrow-phase and mid-phase tracks; the port's
// world has one track holding both kinds of entries.
// @func 0x00962060 hkpWorldAgentUtil::warpTime
void warpTime(AgentNnTrack& track, float oldTime, float newTime, const CollisionInput& input)
{
    track.processTrack([&](AgentNnEntry& entry) {
        if (entry.agent)
            entry.agent->warpTime(oldTime, newTime, input);
    });
}

// The console walks the entry's agent3 stream, descending into the child streams of
// the collection agents (with the child bodies' transforms) and calling each stream
// agent's filter update; the port's agents hold their children themselves, so the
// entry's agent does the walk.
// @func 0x008EA358 hkAgentNnMachine_UpdateShapeCollectionFilter
void updateShapeCollectionFilter(AgentNnEntry& entry, const CollisionInput& input, CollisionConstraintOwner& owner)
{
    if (entry.agent && entry.body[0] && entry.body[1])
        entry.agent->updateShapeCollectionFilter(*entry.body[0], *entry.body[1], input, owner);
}

// Each entry is processed with the time of impact reset to "none"; an agent that finds
// one before the end of the step leaves it in output.toi, which is handed on with the
// entry (the continuous simulation turns it into a TOI event).
// @func 0x008EB5E0 hkAgentNnMachine_ProcessTrack (continuous)
void processTrackContinuous(AgentNnTrack& track, const ProcessCollisionInput& input, ProcessCollisionOutput& output,
                            const std::function<void(AgentNnEntry&, const ProcessCollisionOutput&)>& onToi)
{
    constexpr float kNoToi = 3.40282e38f;
    track.processTrack([&](AgentNnEntry& entry) {
        if (!entry.agent || !entry.body[0] || !entry.body[1])
            return;
        output.toi.time = kNoToi;
        entry.agent->processCollision(*entry.body[0], *entry.body[1], input, output);
        if (output.toi.time < input.m_stepInfo.endTime && onToi)
            onToi(entry, output);
    });
}

// @func 0x00943AF4 hkpSimulation::processAgentCollideDiscrete
// NOTE: the console also points the input at the dispatcher's collision-quality info
// for the entry's quality and skips the contact manager while a global "no contact
// processing" switch is set; the port's input carries one quality.
void processAgentCollideDiscrete(AgentNnEntry& entry, const ProcessCollisionInput& input,
                                 ProcessCollisionOutput& output)
{
    output.reset();
    if (!entry.agent || !entry.body[0] || !entry.body[1])
        return;
    entry.agent->processCollision(*entry.body[0], *entry.body[1], input, output);
    if (output.numContactPoints() > 0 && entry.contactMgr)
        static_cast<ContactMgr*>(entry.contactMgr)->processContact(entry.body[0], entry.body[1], input, &output);
}

// @func 0x009791F0 hkpEntityEntityBroadPhaseListener::addCollisionPair
// @func 0x009791E8 hkpEntityEntityBroadPhaseListener::addCollisionPair (thunk)
void EntityEntityBroadPhaseListener::addCollisionPair(const BroadPhaseHandlePair& pair)
{
    const Collidable& collidableA = *pair.a->collidable();
    const Collidable& collidableB = *pair.b->collidable();
    LinkedCollidable& a = linkedCollidableOf(collidableA);
    LinkedCollidable& b = linkedCollidableOf(collidableB);
    addAgent(agentTrackOf(m_world), a, collidableA, b, collidableB, worldCollisionInput());
}

// @func 0x0097917C hkpEntityEntityBroadPhaseListener::removeCollisionPair
// @func 0x00979174 hkpEntityEntityBroadPhaseListener::removeCollisionPair (thunk)
void EntityEntityBroadPhaseListener::removeCollisionPair(const BroadPhaseHandlePair& pair)
{
    LinkedCollidable& a = linkedCollidableOf(*pair.a->collidable());
    LinkedCollidable& b = linkedCollidableOf(*pair.b->collidable());
    if (void* agent = findAgent(a, b))
        removeAgent(agentTrackOf(m_world), *static_cast<AgentNnEntry*>(agent));
}

} // namespace hk

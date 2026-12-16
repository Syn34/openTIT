// hkpListAgent3 helpers and hkpConvexListAgent3; see hkListAgent3.h.
#include "middleware/havok/hkListAgent3.h"

#include <new>

namespace hk {

namespace ListAgent3 {

// NOTE: the console also uses these four for the collection and bv-tree agent3s; the name
// is a guess.
// @func 0x008E1F68 hkListAgent3::create
void* create(const Agent3Input&, AgentEntry*, void* data)
{
    Data* agent = ::new (data) Data{};
    agent1nMachineCreate(agent->track);
    return agent + 1;
}

// @func 0x008E1F38 hkListAgent3::destroy
void destroy(AgentEntry*, void* data, ContactMgr* mgr, CollisionConstraintOwner& owner,
             const CollisionDispatcher* dispatcher)
{
    agent1nMachineDestroy(static_cast<Data*>(data)->track, *dispatcher, mgr, owner);
}

// The bv-tree (0x008DC584) and collection (0x008DD710) agent3s carry their own copies.
// @func 0x008E1ED8 hkListAgent3::warpTime
// @func 0x008DC584 hkpBvTreeAgent3::warpTime
// @func 0x008DD710 hkpCollectionAgent3::warpTime
void warpTime(AgentEntry*, void* data, float oldTime, float newTime, const CollisionInput& input)
{
    agent1nMachineWarpTime(static_cast<Data*>(data)->track, oldTime, newTime, input);
}

// @func 0x008E1F08 hkListAgent3::invalidateTim
// @func 0x008DC5B4 hkpBvTreeAgent3::invalidateTim
// @func 0x008DD740 hkpCollectionAgent3::invalidateTim
void invalidateTim(AgentEntry*, void* data, const CollisionInput& input)
{
    agent1nMachineInvalidateTim(static_cast<Data*>(data)->track, input);
}

// @func 0x008E1FBC hkListAgent3::updateFilter
// @func 0x008DC5E4 hkpBvTreeAgent3::updateFilter
void updateFilter(AgentEntry*, void* data, const CdBody& a, const CdBody& b, const CollisionInput& input,
                  ContactMgr* mgr, CollisionConstraintOwner& owner)
{
    Agent1nFilterUpdate update;
    update.bodyA = &a;
    update.bodyB = &b;
    update.containerB = static_cast<const Shape*>(b.m_shape)->getContainer();
    update.input = &input;
    update.contactMgr = mgr;
    update.constraintOwner = &owner;
    agent1nMachineUpdateShapeCollectionFilter(static_cast<Data*>(data)->track, update);
}

} // namespace ListAgent3

namespace ConvexListAgent3 {

namespace {
Agent1nTrack& trackOf(void* data) { return static_cast<ListModeData*>(data)->track; }
GskFeatureCache& headerOf(void* data) { return *static_cast<GskFeatureCache*>(data); }
} // namespace

// @func 0x008E11A4 hkConvexListAgent3::create
void* create(const Agent3Input& input, AgentEntry* entry, void* data)
{
    void* end = PredGskAgent3::create(input, entry, data);
    GskFeatureCache& header = headerOf(data);
    header.flags = std::uint8_t((header.flags | kGskModeFlag) & ~kListModePending);
    return end;
}

// NOTE: the console forwards to the GSK cleanup whatever the mode; a list-mode agent has
// no manifold points there (cleanup is only used on GSK-mode agents).
// @func 0x008E117C hkConvexListAgent3::cleanup
void* cleanup(AgentEntry* entry, void* data, ContactMgr* mgr, CollisionConstraintOwner& owner)
{
    return PredGskAgent3::cleanup(entry, data, mgr, owner);
}

// @func 0x008E133C hkConvexListAgent3::destroy
void destroy(AgentEntry* entry, void* data, ContactMgr* mgr, CollisionConstraintOwner& owner,
             const CollisionDispatcher* dispatcher)
{
    if (inGskMode(data))
        PredGskAgent3::destroy(entry, data, mgr, owner, dispatcher);
    else
        agent1nMachineDestroy(trackOf(data), *dispatcher, mgr, owner);
}

// The contact point bookkeeping only concerns the GSK manifold; in list mode the child
// agents own the points.
// @func 0x008E1440 hkConvexListAgent3::removePoint
void removePoint(AgentEntry* entry, void* data, std::uint16_t id)
{
    if (inGskMode(data))
        PredGskAgent3::removePoint(entry, data, id);
}

// @func 0x008E1400 hkConvexListAgent3::commitPotential
void commitPotential(AgentEntry* entry, void* data, std::uint16_t newId)
{
    if (inGskMode(data))
        PredGskAgent3::commitPotential(entry, data, newId);
}

// @func 0x008E13C0 hkConvexListAgent3::createZombie
void createZombie(AgentEntry* entry, void* data, std::uint16_t id)
{
    if (inGskMode(data))
        PredGskAgent3::createZombie(entry, data, id);
}

// @func 0x008E12B8 hkConvexListAgent3::warpTime
void warpTime(AgentEntry*, void* data, float oldTime, float newTime, const CollisionInput& input)
{
    if (!inGskMode(data))
        agent1nMachineWarpTime(trackOf(data), oldTime, newTime, input);
}

// @func 0x008E12F8 hkConvexListAgent3::invalidateTim
void invalidateTim(AgentEntry*, void* data, const CollisionInput& input)
{
    if (!inGskMode(data))
        agent1nMachineInvalidateTim(trackOf(data), input);
}

// @func 0x008E11F0 hkConvexListAgent3::updateFilter
void updateFilter(AgentEntry*, void* data, const CdBody& a, const CdBody& b, const CollisionInput& input,
                  ContactMgr* mgr, CollisionConstraintOwner& owner)
{
    if (inGskMode(data))
        return;
    Agent1nFilterUpdate update;
    update.bodyA = &a;
    update.bodyB = &b;
    update.containerB = static_cast<const Shape*>(b.m_shape)->getContainer();
    update.input = &input;
    update.contactMgr = mgr;
    update.constraintOwner = &owner;
    agent1nMachineUpdateShapeCollectionFilter(trackOf(data), update);
}

// @func 0x008E1480 hkConvexListAgent3::getSeparatingNormal
void getSeparatingNormal(const Agent3Input& input, AgentEntry* entry, void* data, Vector4& normalOut)
{
    if (inGskMode(data)) {
        PredGskAgent3::getSeparatingNormal(input, entry, data, normalOut);
        return;
    }
    normalOut = Vector4{1.0f, 0.0f, 0.0f, -1.70141e38f};   // "unknown": far below any distance
}

// @func 0x008E1170 hkConvexListAgent3::getAgent1nTrack
Agent1nTrack* getAgent1nTrack(AgentEntry*, void* data)
{
    return &trackOf(data);
}

} // namespace ConvexListAgent3

} // namespace hk

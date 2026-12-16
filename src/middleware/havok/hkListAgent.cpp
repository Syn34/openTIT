// See hkListAgent.h.
#include "middleware/havok/hkListAgent.h"

#include <vector>

#include "middleware/havok/hkGskAgentUtil.h"
#include "middleware/havok/hkListShape.h"

namespace hk {

ListAgent::ListAgent(const CollisionInput& input, ContactMgr* mgr) : m_dispatcher(input.m_dispatcher)
{
    m_contactMgr = mgr;
    agent1nMachineCreate(m_agentTrack);
}

// @func 0x008C398C hkpListAgent::createListBAgent
CollisionAgent* ListAgent::create(const CdBody& a, const CdBody& b, const CollisionInput& input, ContactMgr* mgr)
{
    (void)a;
    (void)b;
    return new ListAgent(input, mgr);
}

// @func 0x008C38BC hkpSymmetricAgent<hkpListAgent>::createListAAgent
CollisionAgent* SymmetricListAgent::create(const CdBody& a, const CdBody& b, const CollisionInput& input,
                                           ContactMgr* mgr)
{
    (void)a;
    (void)b;
    return new SymmetricListAgent(input, mgr);
}

// The hit list is every enabled child of the list, so the machine creates and runs an
// entry for each of them.
void ListAgent::processTrack(const CdBody& a, const CdBody& b, const ProcessCollisionInput& input,
                             ProcessCollisionOutput& output)
{
    const auto& list = *static_cast<const ListShape*>(b.m_shape);
    std::vector<ShapeKey> hits;
    hits.reserve(std::size_t(list.m_childInfo.size()) + 1);
    for (int i = 0; i < list.m_childInfo.size(); ++i)
        if (list.isChildEnabled(i))
            hits.push_back(ShapeKey(i));
    hits.push_back(kInvalidShapeKey);

    Agent3ProcessInput agentInput;
    initAgent3Input(agentInput, a, b, input, static_cast<ContactMgr*>(m_contactMgr));
    agent1nMachineProcess(m_agentTrack, agentInput, list, hits.data(), output);
}

void ListAgent::updateTrackFilter(const CdBody& a, const CdBody& b, const CollisionInput& input,
                                  CollisionConstraintOwner& owner)
{
    Agent1nFilterUpdate update;
    update.bodyA = &a;
    update.bodyB = &b;
    update.containerB = static_cast<const Shape*>(b.m_shape)->getContainer();
    update.input = &input;
    update.contactMgr = static_cast<ContactMgr*>(m_contactMgr);
    update.constraintOwner = &owner;
    agent1nMachineUpdateShapeCollectionFilter(m_agentTrack, update);
}

// @func 0x008C32F0 hkpListAgent::processCollision
void ListAgent::processCollision(const CdBody& a, const CdBody& b, const ProcessCollisionInput& input,
                                 ProcessCollisionOutput& output)
{
    processTrack(a, b, input, output);
}

// @func 0x008C4230 hkpSymmetricAgent<hkpListAgent>::processCollision
void SymmetricListAgent::processCollision(const CdBody& a, const CdBody& b, const ProcessCollisionInput& input,
                                          ProcessCollisionOutput& output)
{
    processTrack(b, a, input, output);
}

// @func 0x008C3270 hkpListAgent::updateShapeCollectionFilter
void ListAgent::updateShapeCollectionFilter(const CdBody& a, const CdBody& b, const CollisionInput& input,
                                            CollisionConstraintOwner& owner)
{
    updateTrackFilter(a, b, input, owner);
}

// @func 0x008C3C40 hkpSymmetricAgent<hkpListAgent>::updateShapeCollectionFilter
void SymmetricListAgent::updateShapeCollectionFilter(const CdBody& a, const CdBody& b, const CollisionInput& input,
                                                     CollisionConstraintOwner& owner)
{
    updateTrackFilter(b, a, input, owner);
}

// @func 0x008C3618 hkpListAgent::cleanup
void ListAgent::cleanup(CollisionConstraintOwner& owner)
{
    agent1nMachineDestroy(m_agentTrack, *m_dispatcher, static_cast<ContactMgr*>(m_contactMgr), owner);
    delete this;
}

// @func 0x008C35EC hkpListAgent::invalidateTim
void ListAgent::invalidateTim(const CollisionInput& input) { agent1nMachineInvalidateTim(m_agentTrack, input); }

// @func 0x008C35C0 hkpListAgent::warpTime
void ListAgent::warpTime(float oldTime, float newTime, const CollisionInput& input)
{
    agent1nMachineWarpTime(m_agentTrack, oldTime, newTime, input);
}

void ListAgent::getPenetrations(const CdBody& a, const CdBody& b, const CollisionInput& input,
                                CdBodyPairCollector& collector)
{
    SymmetricShapeCollectionAgent::staticGetPenetrations(a, b, input, collector);
}

void ListAgent::getClosestPoints(const CdBody& a, const CdBody& b, const CollisionInput& input,
                                 CdPointCollector& collector)
{
    SymmetricShapeCollectionAgent::staticGetClosestPoints(a, b, input, collector);
}

void ListAgent::linearCast(const CdBody& a, const CdBody& b, const LinearCastCollisionInput& input,
                           CdPointCollector& collector, CdPointCollector* startCollector)
{
    SymmetricShapeCollectionAgent::staticLinearCast(a, b, input, collector, startCollector);
}

void SymmetricListAgent::getPenetrations(const CdBody& a, const CdBody& b, const CollisionInput& input,
                                         CdBodyPairCollector& collector)
{
    ShapeCollectionAgent::staticGetPenetrations(a, b, input, collector);
}

void SymmetricListAgent::getClosestPoints(const CdBody& a, const CdBody& b, const CollisionInput& input,
                                          CdPointCollector& collector)
{
    ShapeCollectionAgent::staticGetClosestPoints(a, b, input, collector);
}

// @func 0x008C4774 hkpSymmetricAgentLinearCast<hkpListAgent>::linearCast
void SymmetricListAgent::linearCast(const CdBody& a, const CdBody& b, const LinearCastCollisionInput& input,
                                    CdPointCollector& collector, CdPointCollector* startCollector)
{
    ShapeCollectionAgent::staticLinearCast(a, b, input, collector, startCollector);
}

// @func 0x008C368C hkpListAgent::registerAgent
void ListAgent::registerAgent(CollisionDispatcher& dispatcher)
{
    CollisionDispatcher::AgentFuncs flipped;
    flipped.create = &SymmetricListAgent::create;
    flipped.getPenetrations = &ShapeCollectionAgent::staticGetPenetrations;
    flipped.getClosestPoints = &ShapeCollectionAgent::staticGetClosestPoints;
    flipped.linearCast = &ShapeCollectionAgent::staticLinearCast;
    flipped.isFlipped = true;
    flipped.isPredictive = true;
    dispatcher.registerCollisionAgent(flipped, kListShapeType, CollisionDispatcher::kAllShapeTypes);

    CollisionDispatcher::AgentFuncs direct;
    direct.create = &ListAgent::create;
    direct.getPenetrations = &SymmetricShapeCollectionAgent::staticGetPenetrations;
    direct.getClosestPoints = &SymmetricShapeCollectionAgent::staticGetClosestPoints;
    direct.linearCast = &SymmetricShapeCollectionAgent::staticLinearCast;
    direct.isPredictive = true;
    dispatcher.registerCollisionAgent(direct, CollisionDispatcher::kAllShapeTypes, kListShapeType);
}

} // namespace hk

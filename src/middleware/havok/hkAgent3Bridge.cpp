// hkAgent3Bridge; see hkAgent3Bridge.h.
#include "middleware/havok/hkAgent3Bridge.h"

#include "middleware/havok/hkBreakableMaterial.h"

namespace hk::Agent3Bridge {

namespace {
constexpr std::uint8_t kStreamCallAgent = 6;      // hkAgent3::STREAM_CALL_AGENT
constexpr std::uint8_t kTransformFlag = 0x08;

std::uint8_t shapeType(const CdBody& body)
{
    return static_cast<const breakable::ShapeHeader*>(body.m_shape)->type;
}
} // namespace

// Asks the dispatcher for the agent2 registered for the two shape types (from the
// predictive table when the input wants predictive agents), stores it in the data
// block and marks the entry as "call the agent".
// @func 0x0088486C hkAgent3Bridge::create
void* create(const Agent3Input& input, AgentEntry* entry, BridgeData* freeMemory)
{
    entry->streamCommand = std::uint8_t((entry->streamCommand & kTransformFlag) | kStreamCallAgent);
    const CollisionDispatcher* dispatcher = input.input->m_dispatcher;
    const CollisionDispatcher::CreateFunc createAgent = dispatcher->getCreateFunc(
        shapeType(*input.bodyA), shapeType(*input.bodyB), input.input->m_createPredictiveAgents);
    freeMemory->agent = createAgent(*input.bodyA, *input.bodyB, *input.input, input.contactMgr);
    entry->numContactPoints = -1;
    return freeMemory + 1;
}

// @func 0x00884B78 hkAgent3Bridge::process
void* process(const Agent3ProcessInput& input, AgentEntry* entry, BridgeData* data, Vector4* separatingNormal,
              ProcessCollisionOutput& output)
{
    (void)entry;
    (void)separatingNormal;
    data->agent->processCollision(*input.bodyA, *input.bodyB, *input.input, output);
    return data + 1;
}

// @func 0x00884B30 hkAgent3Bridge::destroy
void destroy(AgentEntry* entry, BridgeData* data, ContactMgr* mgr, CollisionConstraintOwner& owner,
             const CollisionDispatcher* dispatcher)
{
    (void)entry;
    (void)mgr;
    (void)dispatcher;
    data->agent->cleanup(owner);
}

// @func 0x00884ADC hkAgent3Bridge::updateFilter
void updateFilter(AgentEntry* entry, BridgeData* data, const CdBody& bodyA, const CdBody& bodyB,
                  const CollisionInput& input, CollisionConstraintOwner& owner)
{
    (void)entry;
    data->agent->updateShapeCollectionFilter(bodyA, bodyB, input, owner);
}

// @func 0x00884A94 hkAgent3Bridge::invalidateTim
void invalidateTim(AgentEntry* entry, BridgeData* data, const CollisionInput& input)
{
    (void)entry;
    data->agent->invalidateTim(input);
}

// @func 0x00884A4C hkAgent3Bridge::warpTime
void warpTime(AgentEntry* entry, BridgeData* data, float oldTime, float newTime, const CollisionInput& input)
{
    (void)entry;
    data->agent->warpTime(oldTime, newTime, input);
}

// @func 0x00884A04 hkAgent3Bridge::removePoint
void removePoint(AgentEntry* entry, BridgeData* data, ContactPointId id)
{
    (void)entry;
    data->agent->removePoint(id);
}

// @func 0x008849BC hkAgent3Bridge::commitPotential
void commitPotential(AgentEntry* entry, BridgeData* data, ContactPointId id)
{
    (void)entry;
    data->agent->commitPotential(id);
}

// @func 0x00884974 hkAgent3Bridge::createZombie
void createZombie(AgentEntry* entry, BridgeData* data, ContactPointId id)
{
    (void)entry;
    data->agent->createZombie(id);
}



namespace {
// The dispatcher stores generic agent3 entry points; these unwrap the bridge's data.
AgentEntry* bridgeEntry(hk::AgentEntry* entry) { return reinterpret_cast<AgentEntry*>(entry); }
BridgeData* bridgeData(void* data) { return static_cast<BridgeData*>(data); }
} // namespace

// @func 0x008847A8 hkAgent3Bridge::registerAgent3
int registerAgent3(CollisionDispatcher& dispatcher)
{
    Agent3Funcs funcs;
    funcs.create = [](const Agent3Input& input, hk::AgentEntry* entry, void* freeMemory) -> void* {
        return create(input, bridgeEntry(entry), bridgeData(freeMemory));
    };
    funcs.destroy = [](hk::AgentEntry* entry, void* data, ContactMgr* mgr, CollisionConstraintOwner& owner,
                       const CollisionDispatcher* d) { destroy(bridgeEntry(entry), bridgeData(data), mgr, owner, d); };
    funcs.removePoint = [](hk::AgentEntry* entry, void* data, std::uint16_t id) {
        removePoint(bridgeEntry(entry), bridgeData(data), id);
    };
    funcs.commitPotential = [](hk::AgentEntry* entry, void* data, std::uint16_t id) {
        commitPotential(bridgeEntry(entry), bridgeData(data), id);
    };
    funcs.createZombie = [](hk::AgentEntry* entry, void* data, std::uint16_t id) {
        createZombie(bridgeEntry(entry), bridgeData(data), id);
    };
    funcs.updateFilter = [](hk::AgentEntry* entry, void* data, const CdBody& a, const CdBody& b,
                            const CollisionInput& input, ContactMgr*, CollisionConstraintOwner& owner) {
        updateFilter(bridgeEntry(entry), bridgeData(data), a, b, input, owner);
    };
    funcs.invalidateTim = [](hk::AgentEntry* entry, void* data, const CollisionInput& input) {
        invalidateTim(bridgeEntry(entry), bridgeData(data), input);
    };
    funcs.warpTime = [](hk::AgentEntry* entry, void* data, float oldTime, float newTime, const CollisionInput& input) {
        warpTime(bridgeEntry(entry), bridgeData(data), oldTime, newTime, input);
    };
    funcs.process = [](const Agent3ProcessInput& input, hk::AgentEntry* entry, void* data, Vector4* normal,
                       ProcessCollisionOutput& output) -> void* {
        return process(input, bridgeEntry(entry), bridgeData(data), normal, output);
    };
    funcs.isPredictive = true;
    return dispatcher.registerAgent3(funcs, CollisionDispatcher::kAllShapeTypes, CollisionDispatcher::kAllShapeTypes);
}

} // namespace hk::Agent3Bridge

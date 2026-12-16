// hkpCollisionInput as the collision filters see it: the dispatcher, which knows for each
// shape type the other types it can be treated as (hkpCollisionDispatcher's
// "has alternate type" masks).
#pragma once
#include <cstdint>

#include "middleware/havok/hkMath.h"

namespace hk {

struct CdBody;
class CdPointCollector;
class CdBodyPairCollector;
struct LinearCastCollisionInput;
struct CollisionInput;
class CollisionAgent;
class ContactMgr;
class CollisionFilter;

struct CollisionDispatcher {
    // A static (agent-less) linear cast of body A along the input's path against B:
    // hits go to castCollector, points already touching at the start to
    // startCollector (when given).
    using LinearCastFunc = void (*)(const CdBody& a, const CdBody& b, const LinearCastCollisionInput& input,
                                    CdPointCollector& castCollector, CdPointCollector* startCollector);
    // The agent entry points registered for one pair of agent types.
    // Builds the agent for a new pair (hkpCollisionAgent create function).
    using CreateFunc = CollisionAgent* (*)(const CdBody& a, const CdBody& b, const CollisionInput& input,
                                           ContactMgr* contactMgr);
    // Agent-less overlap / closest-point queries.
    using GetPenetrationsFunc = void (*)(const CdBody& a, const CdBody& b, const CollisionInput& input,
                                         CdBodyPairCollector& collector);
    using GetClosestPointsFunc = void (*)(const CdBody& a, const CdBody& b, const CollisionInput& input,
                                          CdPointCollector& collector);
    struct AgentFuncs {
        CreateFunc create = nullptr;
        GetPenetrationsFunc getPenetrations = nullptr;
        GetClosestPointsFunc getClosestPoints = nullptr;
        LinearCastFunc linearCast = nullptr;
    };
    static constexpr int kMaxAgentTypes = 35;
    static constexpr int kMaxAgent2Types = 160;

    // Bits of an alternate-type mask the filters test.
    // NOTE: named by what the group filter does with them; the hkcdShapeType names are
    // not recovered.
    enum : std::uint32_t {
        kAltCollection = 1u << 18,      // the shape is its own child container
        kAltBvTree = 1u << 22,          // children through getContainer()
        kAltUseRootInfo = 1u << 25,     // children have no filter info: use the root's
        kAltAlwaysCollide = 1u << 26,   // children are never filtered
    };
    static constexpr int kMaxShapeTypes = 64;

    std::uint32_t m_hasAlternateType[kMaxShapeTypes] = {};   // +0x110

    // Agent table: the pair of shape types picks an agent type, which picks the funcs.
    std::uint8_t m_agent2Types[kMaxAgentTypes][kMaxAgentTypes] = {};       // +0x1A0
    // The table used when the input asks for predictive agents.
    std::uint8_t m_agent2TypesPred[kMaxAgentTypes][kMaxAgentTypes] = {};   // +0x660
    AgentFuncs m_agent2Func[kMaxAgent2Types];

    LinearCastFunc getLinearCastFunc(std::uint8_t typeA, std::uint8_t typeB) const
    {
        return m_agent2Func[m_agent2Types[typeA][typeB]].linearCast;
    }
    const AgentFuncs& funcsFor(std::uint8_t typeA, std::uint8_t typeB) const
    {
        return m_agent2Func[m_agent2Types[typeA][typeB]];
    }
    CreateFunc getCreateFunc(std::uint8_t typeA, std::uint8_t typeB, bool predictive) const
    {
        const std::uint8_t agentType = predictive ? m_agent2TypesPred[typeA][typeB] : m_agent2Types[typeA][typeB];
        return m_agent2Func[agentType].create;
    }

    // Whether agent registration checks its tables (turned off while the default
    // agents are registered in bulk).
    // @func 0x008809C8 hkpCollisionDispatcher::setEnableChecks
    void setEnableChecks(bool checkEnabled) { m_checkEnabled = checkEnabled; }
    bool m_checkEnabled = true;   // +0x20D3

    bool hasAlternate(std::uint8_t type, std::uint32_t mask) const
    {
        return type < kMaxShapeTypes && (m_hasAlternateType[type] & mask) != 0;
    }
};

struct CollisionInput {
    const CollisionDispatcher* m_dispatcher = nullptr;
    // The world's filter; its shape-collection part decides which children collide.
    const CollisionFilter* m_filter = nullptr;
    float m_tolerance = 0.0f;                  // +0x40 the distance closest points look within
    bool m_createPredictiveAgents = false;   // +0x70
};

// hkpLinearCastCollisionInput: the cast path of body A (world space).
struct LinearCastCollisionInput : CollisionInput {
    Vector4 m_path;
};

} // namespace hk

// hkAgentNnMachine helpers; see hkAgentNnMachine.h.
#include "middleware/havok/hkAgentNnMachine.h"

#include "middleware/havok/hkCollidable.h"
#include "middleware/havok/hkShapeContainer.h"

namespace hk {

namespace {

constexpr float kInvalidTime = -1.0f;

std::uint8_t shapeTypeOf(const CdBody& body)
{
    return static_cast<const Shape*>(body.m_shape)->m_type;
}

} // namespace

bool isNnCallEntry(const AgentEntry& entry)
{
    const std::uint8_t command = entry.streamCommand & 0xF7;
    return command == 2 || command == 6;
}

bool isNnTimEntry(const AgentEntry& entry)
{
    return (entry.streamCommand & 0xF7) == 4;
}

void* nnAgentData(AgentNnStreamEntry& entry)
{
    auto* bytes = reinterpret_cast<std::uint8_t*>(&entry);
    return bytes + (isNnTimEntry(entry) ? sizeof(AgentNnTimEntry) : sizeof(AgentNnStreamEntry));
}

// @func 0x008E7FF0 hkAgentNnMachine_getAgentType
void agentNnMachineGetAgentType(const CdBody& a, const CdBody& b, const CollisionInput& input,
                                int& agentTypeOut, int& isFlippedOut)
{
    const CollisionDispatcher& dispatcher = *input.m_dispatcher;
    const std::uint8_t typeA = shapeTypeOf(a);
    const std::uint8_t typeB = shapeTypeOf(b);
    const auto& table = input.m_createPredictiveAgents ? dispatcher.m_agent3TypesPred : dispatcher.m_agent3Types;

    int agentType = table[typeA][typeB];
    bool flipped;
    if (agentType == CollisionDispatcher::kBridgeAgent3Type)
        flipped = dispatcher.funcsFor(typeA, typeB).isFlipped;   // the agent2 decides
    else
        flipped = dispatcher.m_agent3Func[agentType].symmetric == Agent3Funcs::kFlippedCopy;
    if (flipped)
        agentType = table[typeB][typeA];

    isFlippedOut = flipped ? 1 : 0;
    agentTypeOut = agentType;
}

// hkpSimulation's agent visitor (used when the world rebases time): invalidates the
// cached TOI of one agent; the first argument is the visitor's unused context.
// @func 0x00943714 hkpSimulation invalidateTim agent visitor
void simulationInvalidateTimVisitor(void* /*context*/, AgentNnStreamEntry& entry, const CollisionInput& input)
{
    agentNnMachineInvalidateTimInAgent(entry, input);
}

// @func 0x008E81C8 hkAgentNnMachine_InvalidateTimInAgent
void agentNnMachineInvalidateTimInAgent(AgentNnStreamEntry& entry, const CollisionInput& input)
{
    if (isNnTimEntry(entry)) {
        auto& tim = static_cast<AgentNnTimEntry&>(entry);
        tim.timeOfSeparatingNormal = kInvalidTime;
        tim.separatingNormal = Vector4{};
    } else if (!isNnCallEntry(entry)) {
        return;
    }
    if (auto invalidate = input.m_dispatcher->m_agent3Func[entry.agentType].invalidateTim)
        invalidate(&entry, nnAgentData(entry), input);
}

// @func 0x008E7EC8 hkAgentNnMachine_WarpTimeInAgent
void agentNnMachineWarpTimeInAgent(AgentNnStreamEntry& entry, float oldTime, float newTime, const CollisionInput& input)
{
    if (isNnTimEntry(entry)) {
        entry.timeOfSeparatingNormal = entry.timeOfSeparatingNormal == oldTime ? newTime : kInvalidTime;
    } else if (!isNnCallEntry(entry)) {
        return;
    }
    if (auto warp = input.m_dispatcher->m_agent3Func[entry.agentType].warpTime)
        warp(&entry, nnAgentData(entry), oldTime, newTime, input);
}

} // namespace hk

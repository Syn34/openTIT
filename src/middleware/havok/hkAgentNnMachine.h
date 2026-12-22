// hkAgentNnMachine: the top-level agent stream of the world's collision pairs. Every
// broad-phase pair gets one "Nn" entry (header + agent3 data); these helpers pick the
// agent3 for a new pair and pass time warps / TIM resets to one entry's agent.
#pragma once
#include <cstdint>

#include "middleware/havok/hkCollisionInput.h"
#include "middleware/havok/hkMath.h"

namespace hk {

struct CdBody;

// hkpAgentNnEntry, as far as these helpers read it: the agent3 header, then (for TIM
// entries) the separating-normal time and normal; the agent data starts at +0x20 for
// plain entries and at +0x30 for TIM entries.
struct AgentNnStreamEntry : AgentEntry {
    std::uint8_t pad04[0x18 - 0x04];   // agent key, collidables, track type
    float timeOfSeparatingNormal;      // +0x18 TIM entries only
    std::uint8_t pad1C[0x20 - 0x1C];
};
struct AgentNnTimEntry : AgentNnStreamEntry {
    Vector4 separatingNormal;          // +0x20
};

// The stream command classes of an Nn entry (low bits, transform flag ignored).
bool isNnCallEntry(const AgentEntry& entry);     // commands 2 / 6 (+ transform flag)
bool isNnTimEntry(const AgentEntry& entry);      // command 4 (+ transform flag)
void* nnAgentData(AgentNnStreamEntry& entry);

// The agent3 type for the pair (predictive table when the input asks for predictive
// agents) and whether it must run with the bodies swapped; a flipped pair gets the type
// registered for (B, A).
void agentNnMachineGetAgentType(const CdBody& a, const CdBody& b, const CollisionInput& input,
                                int& agentTypeOut, int& isFlippedOut);
// Forgets the entry's TIM (time -1, zero normal) and tells its agent.
void agentNnMachineInvalidateTimInAgent(AgentNnStreamEntry& entry, const CollisionInput& input);
void simulationInvalidateTimVisitor(void* context, AgentNnStreamEntry& entry, const CollisionInput& input);
// Moves the entry's TIM from oldTime to newTime (a TIM of another time is dropped) and
// tells its agent.
void agentNnMachineWarpTimeInAgent(AgentNnStreamEntry& entry, float oldTime, float newTime, const CollisionInput& input);

} // namespace hk

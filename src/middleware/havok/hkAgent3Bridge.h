// hkAgent3Bridge: lets an ordinary hkpCollisionAgent (an "agent2", a heap object with
// virtual methods) sit in an agent3 stream. The stream entry's data block holds just
// the agent pointer, and every agent3 entry point forwards to the matching virtual.
#pragma once
#include <cstdint>

#include "middleware/havok/hkCollisionAgents.h"

namespace hk::Agent3Bridge {

// hkpAgentEntry header bytes the bridge writes.
struct AgentEntry {
    std::uint8_t streamCommand;      // low 3 bits: the command; bit 3: transform flag
    std::uint8_t pad1;
    std::int8_t numContactPoints;    // -1: unknown (the agent2 keeps its own)
};

// hkpAgent3Input / hkpAgent3ProcessInput: the two bodies and the collision input.
template <typename Input>
struct Agent3InputT {
    const CdBody* bodyA;                   // +0x00
    std::uint8_t bodyAExtra[0x10 - 0x04];  // per-body data that travels with the body
    const CdBody* bodyB;                   // +0x10
    std::uint8_t bodyBExtra[0x20 - 0x14];
    std::uint8_t pad20[0x30 - 0x20];
    const Input* input;                    // +0x30
    std::uint8_t pad34[0x40 - 0x34];
    ContactMgr* contactMgr;                // +0x40
    std::uint8_t pad44[0x50 - 0x44];
    Transform aTb;                         // +0x50 body B's frame in body A's
    float distAtT1;                        // +0x90 estimated distance at the step's end (process only)
    std::uint8_t pad94[0xA0 - 0x94];
    Vector4 linearTimInfo;                 // +0xA0 relative linear motion used by the TIMs
};
using Agent3Input = Agent3InputT<CollisionInput>;
using Agent3ProcessInput = Agent3InputT<ProcessCollisionInput>;

// The bridge's agent data: the agent pointer, padded to the stream's 16-byte unit.
struct BridgeData {
    CollisionAgent* agent;
    std::uint8_t pad[12];
};

void* create(const Agent3Input& input, AgentEntry* entry, BridgeData* freeMemory);
void* process(const Agent3ProcessInput& input, AgentEntry* entry, BridgeData* data, Vector4* separatingNormal,
              ProcessCollisionOutput& output);
void destroy(AgentEntry* entry, BridgeData* data, ContactMgr* mgr, CollisionConstraintOwner& owner,
             const CollisionDispatcher* dispatcher);
void updateFilter(AgentEntry* entry, BridgeData* data, const CdBody& bodyA, const CdBody& bodyB,
                  const CollisionInput& input, CollisionConstraintOwner& owner);
void invalidateTim(AgentEntry* entry, BridgeData* data, const CollisionInput& input);
void warpTime(AgentEntry* entry, BridgeData* data, float oldTime, float newTime, const CollisionInput& input);
void removePoint(AgentEntry* entry, BridgeData* data, ContactPointId id);
void commitPotential(AgentEntry* entry, BridgeData* data, ContactPointId id);
void createZombie(AgentEntry* entry, BridgeData* data, ContactPointId id);

// Registers the bridge as the agent3 for every pair of shape types (predictive too) and
// returns its agent3 type.
int registerAgent3(CollisionDispatcher& dispatcher);

} // namespace hk::Agent3Bridge

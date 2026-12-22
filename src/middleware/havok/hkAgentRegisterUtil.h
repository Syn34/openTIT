// hkpAgentRegisterUtil: fills a collision dispatcher with the shape-type hierarchy and the
// default collision agents.
#pragma once

#include "middleware/havok/hkCollisionInput.h"

#include <memory>

namespace hk {

// Declares which shape types can be handled by the agents of a more general type
// (convex primitives -> convex, meshes/lists -> collection, trees -> bv tree, ...).
void registerAlternateShapeTypes(CollisionDispatcher& dispatcher);

// Registers the shape hierarchy and every default agent, general agents first so the
// specialised ones override them.
void registerAllAgents(CollisionDispatcher& dispatcher);

// Optional extra registrations run between the list agents and the transform agent
// (the console keeps a nullable function pointer for an optional Havok module).
using RegisterAgentsHook = void (*)(CollisionDispatcher& dispatcher);
extern RegisterAgentsHook g_registerOptionalAgents;

// A dispatcher with the agent3 bridge installed for every pair (the dispatcher
// constructor's job) and, when asked, all default agents registered.
std::unique_ptr<CollisionDispatcher> createCollisionDispatcher(bool registerDefaultAgents);

// The process-wide dispatcher used by the port's Havok-compatible queries; created and
// filled with the default agents on first use.
CollisionDispatcher& getDefaultCollisionDispatcher();

// The number (1-9) a stream agent goes by outside the process that registered it, from its
// process function; 0 for one that has none. The console tells its SPU jobs which agents to
// run this way.
int agent3ProcessId(Agent3Funcs::ProcessFunc process);

} // namespace hk

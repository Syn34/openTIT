// hkPredGskAgent3: the predictive GSK convex-convex agent in its stream ("agent3") form.
// Its agent data carries the pair's GSK feature cache and manifold, whose points own the contact point ids.
#pragma once
#include <cstdint>

#include "middleware/havok/hkCollisionInput.h"
#include "middleware/havok/hkForwarders.h"
#include "middleware/havok/hkGsk.h"

namespace hk::PredGskAgent3 {

// The agent data that follows the stream entry header.
// NOTE: on the console the cache is packed (only the used points and vertices) and the
// entry size follows from its counts; the port keeps the fixed-size cache.
struct Data {
    GskFeatureCache featureCache;   // +0x00 the pair's closest feature
    GskManifold manifold;           // +0x0C the manifold
};

// The agent's creation: starts the closest-feature cache (a triangle B whole) with an
// empty manifold. Returns the end of the agent data.
void* create(const Agent3Input& input, AgentEntry* entry, void* data);
// The separating normal (world space, w = distance between the shapes' surfaces).
void getSeparatingNormal(const Agent3Input& input, AgentEntry* entry, void* data, Vector4& normalOut);
// Gives every committed contact point back to the manager. cleanup returns the end of the
// agent data; destroy is the same for an agent that is going away.
void* cleanup(AgentEntry* entry, void* data, ContactMgr* mgr, CollisionConstraintOwner& owner);
void destroy(AgentEntry* entry, void* data, ContactMgr* mgr, CollisionConstraintOwner& owner,
             const CollisionDispatcher* dispatcher);
// One step: a full GSK update when the pair may be in contact by the step's end, else just
// a refresh of the manifold points. Returns the end of the agent data.
void* process(const Agent3ProcessInput& input, AgentEntry* entry, void* data, Vector4* separatingNormal,
              ProcessCollisionOutput& output);
// The cheap part of a step: refreshes the manifold points along `normal` (w: the surface
// distance at the step's end) and reports them. False, with nothing reported, when a point
// left its feature and the step has to be done in full.
bool refreshManifold(const Agent3ProcessInput& input, Data& agent, const Vector4& normal,
                     ProcessCollisionOutput& output);
// Registers the agent for a pair of shape types; returns the agent3 type.
int registerAgent3(CollisionDispatcher& dispatcher, int typeA, int typeB);

// Gives the pending (potential, id 0xFFFF) point its committed id.
void commitPotential(AgentEntry* entry, void* data, std::uint16_t newId);
// Turns the point `id` into a zombie (it keeps the id but loses its features).
void createZombie(AgentEntry* entry, void* data, std::uint16_t id);
// Removes the point `id` and the vertices only it used.
void removePoint(AgentEntry* entry, void* data, std::uint16_t id);

} // namespace hk::PredGskAgent3

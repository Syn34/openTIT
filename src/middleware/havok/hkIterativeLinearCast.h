// hkpIterativeLinearCastAgent's static linear cast and the GSK convex-convex agent's
// registration (hkpPredGskfAgent / hkpGskBaseAgent create functions).
#pragma once
#include <functional>

#include "middleware/havok/hkCollisionAgents.h"

namespace hk {
namespace IterativeLinearCast {
// The closest-point query the cast repeats.
using ClosestPointsFn =
    std::function<void(const CdBody& a, const CdBody& b, const CollisionInput& input, CdPointCollector& collector)>;
// The cast with a given closest-point query (an agent's own, or the dispatcher's).
void castWith(const ClosestPointsFn& getClosestPoints, const CdBody& a, const CdBody& b,
              const LinearCastCollisionInput& input, CdPointCollector& castCollector,
              CdPointCollector* startCollector);
// Casts body A along input.m_path against B by conservative advancement: the
// dispatcher's closest-point query is repeated with A moved along the path by the
// distance it can safely travel, until the gap is within the config's early-out
// distance (a hit), the bodies part, or the cast collector's early-out fraction is
// passed. Points already within the tolerance at the start go to startCollector.
void staticLinearCast(const CdBody& a, const CdBody& b, const LinearCastCollisionInput& input,
                      CdPointCollector& castCollector, CdPointCollector* startCollector);
} // namespace IterativeLinearCast

namespace GskConvexConvexRegistration {
// Agent for a convex pair: with a contact manager the predictive GSK agent, without one
// a query-only GSK agent.
CollisionAgent* create(const CdBody& a, const CdBody& b, const CollisionInput& input, ContactMgr* mgr);
// Registers (convex, convex).
void registerAgent(CollisionDispatcher& dispatcher);
} // namespace GskConvexConvexRegistration

} // namespace hk

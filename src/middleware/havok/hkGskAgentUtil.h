// hkpGskAgentUtil: the per-step work shared by the GSK convex-convex agents -- find the
// closest point of the pair, keep the contact manifold up to date and write the pair's
// contact points into the process output.
#pragma once
#include "middleware/havok/hkAgent3Bridge.h"
#include "middleware/havok/hkCollisionAgents.h"
#include "middleware/havok/hkGsk.h"

namespace hk {

// One step of a GSK agent without time-of-impact handling. `featureCache` is the pair's
// closest-feature cache (in `agentData`), `manifold` its contact manifold.
// `separatingNormal` receives the world separating normal (w = surface distance). With
// `forceAdd` the new closest point is offered to the manifold even beyond the add
// distance. The manifold's points (refreshed) and the new point are appended to
// output.firstFreeContactPoint.
void processGskCollisionNoTim(const Agent3ProcessInput& input, AgentEntry* entry, void* agentData,
                              GskFeatureCache& featureCache, GskManifold& manifold, Vector4& separatingNormal,
                              bool forceAdd, ProcessCollisionOutput& output);

// How far the surfaces of the pair can close along `normal` (world, B to A) during the
// collision step: the relative travel of the centres of mass plus what the rotations can add
// at the objects' radii (hkSweptTransformUtil::calcTimInfo dotted with the normal). The
// bodies' motions are their root MotionStates.
float maxApproachDuringStep(const CdBody& bodyA, const CdBody& bodyB, const ProcessCollisionInput& input,
                            const Vector4& normal);

// Fills the agent3 input an agent2 hands to a stream machine for (A, B): the bodies, the
// collision input, the contact manager, B's frame in A's and the relative linear motion of
// A against B over the step (w: what the rotations add at the objects' radii), from the
// bodies' root motion states.
void initAgent3Input(Agent3ProcessInput& out, const CdBody& bodyA, const CdBody& bodyB,
                     const ProcessCollisionInput& input, ContactMgr* contactMgr);

// hk4dGskCollideCalcToi: the predictive step. Walks the pair forward through the step
// along the bodies' swept transforms (conservative advancement) from the current separating
// normal, until the surfaces come within `toiSeparation`. When they do before the step's
// end and earlier than the output's current time of impact, the contact manager is offered
// the impact and, if it accepts, it replaces output.toi. `separatingNormal` and
// `featureCache` are left at the last evaluated pose. `minSeparation` is the distance the
// pair may reach without a time of impact; `allowedPenetration` the pair's allowance.
void calcTimeOfImpact(const Agent3ProcessInput& input, float allowedPenetration, float minSeparation,
                      float toiSeparation, GskFeatureCache& featureCache, Vector4& separatingNormal,
                      ProcessCollisionOutput& output);

} // namespace hk

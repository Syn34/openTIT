// hkaRagdollInstance; see hkRagdollInstance.h.
#include "middleware/havok/hkRagdollInstance.h"

#include <unordered_map>

namespace hk {

RagdollInstance::RagdollInstance(const std::vector<ConstrainedEntity*>& rigidBodies,
                                 const std::vector<ConstraintInstanceImpl*>& constraints,
                                 const std::vector<std::int32_t>& boneToRigidBodyMap,
                                 const ReferencedObject* skeleton)
    : m_rigidBodies(rigidBodies), m_constraints(constraints), m_boneToRigidBodyMap(boneToRigidBodyMap),
      m_skeleton(skeleton)
{
    for (const ConstrainedEntity* body : m_rigidBodies)
        body->addReference();
    for (const ConstraintInstanceImpl* constraint : m_constraints)
        constraint->addReference();
    if (m_skeleton)
        m_skeleton->addReference();
}

// NOTE: the console's destructors work on loaded images (destroyRagdollInstance in hkMemberDtors.cpp).
RagdollInstance::~RagdollInstance()
{
    for (const ConstraintInstanceImpl* constraint : m_constraints)
        constraint->removeReference();
    for (const ConstrainedEntity* body : m_rigidBodies)
        body->removeReference();
    if (m_skeleton)
        m_skeleton->removeReference();
}

// @func 0x00A699D8 hkaRagdollInstance::clone
RagdollInstance* RagdollInstance::clone(ConstraintInstanceImpl::CloningMode mode) const
{
    std::vector<ConstrainedEntity*> bodies;
    std::unordered_map<const ConstrainedEntity*, ConstrainedEntity*> copyOf;
    for (const ConstrainedEntity* body : m_rigidBodies)
        copyOf[body] = bodies.emplace_back(body->clone());
    const auto counterpart = [&copyOf](const ConstrainedEntity* old) {
        const auto at = copyOf.find(old);
        return at == copyOf.end() ? nullptr : at->second;
    };
    std::vector<ConstraintInstanceImpl*> constraints;
    for (const ConstraintInstanceImpl* constraint : m_constraints)
        constraints.push_back(
            constraint->clone(counterpart(constraint->entityA()), counterpart(constraint->entityB()), mode));

    auto* const copy = new RagdollInstance(bodies, constraints, m_boneToRigidBodyMap, m_skeleton);
    for (const ConstrainedEntity* body : bodies)
        body->removeReference();
    for (const ConstraintInstanceImpl* constraint : constraints)
        constraint->removeReference();
    return copy;
}

} // namespace hk

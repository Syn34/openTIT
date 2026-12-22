// hkaRagdollInstance: the bodies and constraints of a ragdoll, with the bones they move.
#pragma once
#include <cstdint>
#include <vector>

#include "middleware/havok/hkConstraintInstance.h"
#include "middleware/havok/hkReferencedObject.h"

namespace hk {

class RagdollInstance : public ReferencedObject {
public:
    // Takes references on everything given.
    RagdollInstance(const std::vector<ConstrainedEntity*>& rigidBodies,
                    const std::vector<ConstraintInstanceImpl*>& constraints,
                    const std::vector<std::int32_t>& boneToRigidBodyMap, const ReferencedObject* skeleton);
    ~RagdollInstance() override;

    // A ragdoll of its own with copies of the bodies and constraints, on the same skeleton. The caller owns the
    // reference.
    RagdollInstance* clone(ConstraintInstanceImpl::CloningMode mode) const;

    const std::vector<ConstrainedEntity*>& rigidBodies() const { return m_rigidBodies; }
    const std::vector<ConstraintInstanceImpl*>& constraints() const { return m_constraints; }
    // The body that moves a bone, -1 for none.
    const std::vector<std::int32_t>& boneToRigidBodyMap() const { return m_boneToRigidBodyMap; }
    const ReferencedObject* skeleton() const { return m_skeleton; }

private:
    std::vector<ConstrainedEntity*> m_rigidBodies;         // +0x08
    std::vector<ConstraintInstanceImpl*> m_constraints;    // +0x14
    std::vector<std::int32_t> m_boneToRigidBodyMap;        // +0x20
    const ReferencedObject* m_skeleton;                    // +0x2C
};

} // namespace hk

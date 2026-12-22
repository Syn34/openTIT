// hkpPhysicsSystem: a set of bodies with the constraints, actions and phantoms between them,
// added to a world, loaded or copied as one.
#pragma once
#include <cstdint>
#include <vector>

#include "middleware/havok/hkReferencedObject.h"
#include "middleware/havok/hkString.h"

namespace sly::physics {
class Phantom;
} // namespace sly::physics

namespace hk {

class Action;
class ConstrainedEntity;
class ConstraintInstanceImpl;

// The system holds a reference on everything in it.
// NOTE: hkMemberDtors.cpp (PhysicsSystemImage) carries the tags of the console destructors.
class PhysicsSystem : public ReferencedObject {
public:
    PhysicsSystem() = default;
    PhysicsSystem(const PhysicsSystem&) = delete;
    PhysicsSystem& operator=(const PhysicsSystem&) = delete;
    ~PhysicsSystem() override;

    // Copies the whole system: new bodies and phantoms, and constraints and actions that
    // join the new bodies the way the old ones were joined. Datas of constraints are shared
    // unless they hold a body to the world. The caller owns the reference.
    PhysicsSystem* clone() const;

    // Each takes a reference.
    void addRigidBody(ConstrainedEntity* body);
    void addConstraint(ConstraintInstanceImpl* constraint);
    void addAction(Action* action);
    void addPhantom(sly::physics::Phantom* phantom);

    std::vector<ConstrainedEntity*> m_rigidBodies;       // +0x08
    std::vector<ConstraintInstanceImpl*> m_constraints;  // +0x14
    std::vector<Action*> m_actions;                      // +0x20 (null where one could not be cloned)
    std::vector<sly::physics::Phantom*> m_phantoms;      // +0x2C
    StringPtr m_name;                                    // +0x38
    std::uintptr_t m_userData = 0;                       // +0x3C
    bool m_active = true;                                // +0x40 bodies are added awake
};

} // namespace hk

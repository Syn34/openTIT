// hkpPhysicsSystem; see hkPhysicsSystem.h.
#include "middleware/havok/hkPhysicsSystem.h"

#include <algorithm>

#include "middleware/havok/hkActions.h"
#include "middleware/havok/hkConstraintInstance.h"
#include "sly/physics/PhysicsWorld.h"

namespace hk {

namespace {

// The object of `copies` at the place `old` has in `originals`; null when it is not there.
template <class T>
T* counterpart(const std::vector<T*>& originals, const std::vector<T*>& copies, const void* old)
{
    const auto at = std::find(originals.begin(), originals.end(), old);
    return at == originals.end() ? nullptr : copies[std::size_t(at - originals.begin())];
}

class SystemCloneMap : public ActionCloneMap {
public:
    SystemCloneMap(const PhysicsSystem& from, const PhysicsSystem& to) : m_from(from), m_to(to) {}

    ReferencedObject* entity(ReferencedObject* old) const override
    {
        return counterpart(m_from.m_rigidBodies, m_to.m_rigidBodies, dynamic_cast<ConstrainedEntity*>(old));
    }
    sly::physics::Body* body(sly::physics::Body* old) const override
    {
        for (std::size_t i = 0; i < m_from.m_rigidBodies.size(); ++i)
            if (old && m_from.m_rigidBodies[i]->body == old)
                return m_to.m_rigidBodies[i]->body;
        return nullptr;
    }

private:
    const PhysicsSystem& m_from;
    const PhysicsSystem& m_to;
};

} // namespace

PhysicsSystem::~PhysicsSystem()
{
    for (ConstrainedEntity* body : m_rigidBodies)
        body->removeReference();
    for (sly::physics::Phantom* phantom : m_phantoms)
        phantom->RemoveReference();
    for (ConstraintInstanceImpl* constraint : m_constraints)
        constraint->removeReference();
    for (Action* action : m_actions)
        if (action)
            action->removeReference();
}

void PhysicsSystem::addRigidBody(ConstrainedEntity* body)
{
    body->addReference();
    m_rigidBodies.push_back(body);
}
void PhysicsSystem::addConstraint(ConstraintInstanceImpl* constraint)
{
    constraint->addReference();
    m_constraints.push_back(constraint);
}
void PhysicsSystem::addAction(Action* action)
{
    action->addReference();
    m_actions.push_back(action);
}
void PhysicsSystem::addPhantom(sly::physics::Phantom* phantom)
{
    phantom->AddReference();
    m_phantoms.push_back(phantom);
}

// @func 0x0092C020 hkpPhysicsSystem::clone
PhysicsSystem* PhysicsSystem::clone() const
{
    auto* copy = new PhysicsSystem();
    copy->m_name = m_name;
    copy->m_active = m_active;
    copy->m_userData = m_userData;

    copy->m_rigidBodies.reserve(m_rigidBodies.size());
    for (const ConstrainedEntity* body : m_rigidBodies)
        copy->m_rigidBodies.push_back(body->clone());
    copy->m_phantoms.reserve(m_phantoms.size());
    for (const sly::physics::Phantom* phantom : m_phantoms)
        copy->m_phantoms.push_back(phantom->Clone());

    copy->m_constraints.reserve(m_constraints.size());
    for (const ConstraintInstanceImpl* constraint : m_constraints) {
        ConstrainedEntity* a = counterpart(m_rigidBodies, copy->m_rigidBodies, constraint->entityA());
        ConstrainedEntity* b = constraint->isConstrainedToWorld()
                                   ? nullptr
                                   : counterpart(m_rigidBodies, copy->m_rigidBodies, constraint->entityB());
        copy->m_constraints.push_back(
            constraint->clone(a, b, ConstraintInstanceImpl::CloningMode::ShallowIfNotConstrainedToWorld));
    }

    const SystemCloneMap map(*this, *copy);
    copy->m_actions.reserve(m_actions.size());
    for (const Action* action : m_actions)
        copy->m_actions.push_back(action ? action->cloneMapped(map) : nullptr);
    return copy;
}

} // namespace hk

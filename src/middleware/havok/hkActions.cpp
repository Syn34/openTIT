// hkpAction family and hkpProjectileGun (see hkActions.h).
#include "middleware/havok/hkActions.h"

#include "middleware/havok/hkMemory.h"

namespace hk {

namespace {
void release(ReferencedObject*& object)
{
    if (object) {
        object->removeReference();
        object = nullptr;
    }
}
} // namespace

template <class T>
void Action::freeAction(T* action)
{
    const int size = action->m_memSizeAndFlags;
    action->~T();
    MemoryRouter::getInstance().heap().blockFree(action, size);
}

// @func 0x0090000C hkpAction::~hkpAction (deleting)
void Action::destroyAndFree(Action* action) { freeAction(action); }

// @func 0x008FFF84 hkpUnaryAction::~hkpUnaryAction
// @func 0x009000A0 hkpUnaryAction::~hkpUnaryAction (base object copy)
UnaryAction::~UnaryAction() { release(m_entity); }

// @func 0x00900128 hkpUnaryAction::~hkpUnaryAction (deleting)
void UnaryAction::destroyAndFree(UnaryAction* action) { freeAction(action); }

// @func 0x008FFDA8 hkpUnaryAction::getEntities
void UnaryAction::getEntities(std::vector<ReferencedObject*>& entitiesOut) { entitiesOut.push_back(m_entity); }

// @func 0x00AB7FA4 hkpBinaryAction::~hkpBinaryAction
// @func 0x00AB8120 hkpBinaryAction::~hkpBinaryAction (base object copy)
BinaryAction::~BinaryAction()
{
    release(m_entityA);
    release(m_entityB);
}

// @func 0x00AB81C8 hkpBinaryAction::~hkpBinaryAction (deleting)
void BinaryAction::destroyAndFree(BinaryAction* action) { freeAction(action); }

// @func 0x00AB7EC0 hkpBinaryAction::getEntities
void BinaryAction::getEntities(std::vector<ReferencedObject*>& entitiesOut)
{
    entitiesOut.push_back(m_entityA);
    entitiesOut.push_back(m_entityB);
}

// @func 0x009E3388 hkpAngularDashpotAction::~hkpAngularDashpotAction
AngularDashpotAction::~AngularDashpotAction() = default;
// @func 0x009E33B8 hkpAngularDashpotAction::~hkpAngularDashpotAction (deleting)
void AngularDashpotAction::destroyAndFree(AngularDashpotAction* action) { freeAction(action); }

// @func 0x009E3854 hkpDashpotAction::~hkpDashpotAction
DashpotAction::~DashpotAction() = default;
// @func 0x009E3884 hkpDashpotAction::~hkpDashpotAction (deleting)
void DashpotAction::destroyAndFree(DashpotAction* action) { freeAction(action); }

// @func 0x009CE870 hkpReorientAction::~hkpReorientAction
ReorientAction::~ReorientAction() = default;
// @func 0x009CECF8 hkpReorientAction::~hkpReorientAction (deleting)
void ReorientAction::destroyAndFree(ReorientAction* action) { freeAction(action); }

// @func 0x009E3C8C hkpMotorAction::~hkpMotorAction
MotorAction::~MotorAction() = default;
// @func 0x009E3E90 hkpMotorAction::~hkpMotorAction (deleting)
void MotorAction::destroyAndFree(MotorAction* action) { freeAction(action); }

// @func 0x009E4A00 hkpSpringAction::~hkpSpringAction
SpringAction::~SpringAction() = default;
// @func 0x009E4A30 hkpSpringAction::~hkpSpringAction (deleting)
void SpringAction::destroyAndFree(SpringAction* action) { freeAction(action); }

// @func 0x009E2C80 hkpProjectileGun::fireGun
void ProjectileGun::fireGun(void* world, const Transform& viewTransform)
{
    if (m_reload > 0.0f)
        return;
    m_reload = m_reloadTime;
    onGunFired(world, viewTransform);
}

// @func 0x009E2CF0 hkpProjectileGun::stepGun
void ProjectileGun::stepGun(float timeStep, void* world, const void* characterBody, const Transform& viewTransform,
                            bool fire, bool fireRmb)
{
    if (m_reload > 0.0f)
        m_reload -= timeStep;
    onUpdate(timeStep, world, characterBody, viewTransform, fire, fireRmb);
}

} // namespace hk

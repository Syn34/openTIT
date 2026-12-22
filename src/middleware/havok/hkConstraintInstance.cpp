// hkpConstraintInstance; see hkConstraintInstance.h.
#include "middleware/havok/hkConstraintInstance.h"

#include <algorithm>

#include "middleware/havok/hkConstraintDataLayouts.h"
#include "middleware/havok/hkEntityCallbackUtil.h"
#include "middleware/havok/hkMemory.h"
#include "middleware/havok/hkWorldCallbackUtil.h"
#include "sly/physics/PhysicsWorld.h"

namespace hk {

ConstrainedEntity::~ConstrainedEntity()
{
    if (m_ownsBody)
        body->RemoveReference();
}

std::uint32_t ConstrainedEntity::uid() const { return body ? body->uid : 0xFFFFFFFFu; }

ConstrainedEntity* ConstrainedEntity::clone() const
{
    auto* copy = new ConstrainedEntity();
    copy->motionType = motionType;
    if (body) {
        copy->body = body->Clone();
        copy->m_ownsBody = true;
    }
    return copy;
}

// @func 0x0090AA54 hkpConstraintInstance::hkpConstraintInstance(hkpEntity*, hkpEntity*, hkpConstraintData*, ConstraintPriority)
ConstraintInstanceImpl::ConstraintInstanceImpl(ConstrainedEntity* a, ConstrainedEntity* b,
                                               ReferencedObject* data, Priority priority)
    : m_data(data), m_entities{a, b}, m_priority(priority)
{
    ReferencedObject::lockAll();
    m_entities[0]->addReferenceLockUnchecked();
    if (m_entities[1])
        m_entities[1]->addReferenceLockUnchecked();
    m_data->addReferenceLockUnchecked();
    ReferencedObject::unlockAll();
}

// @func 0x0090AB8C hkpConstraintInstance::hkpConstraintInstance(ConstraintPriority)
ConstraintInstanceImpl::ConstraintInstanceImpl(Priority priority) : m_priority(priority) {}

// @func 0x0090AD38 hkpConstraintInstance::~hkpConstraintInstance
// @func 0x0090AEB0 hkpConstraintInstance::~hkpConstraintInstance (second copy)
// @func 0x0090B028 hkpConstraintInstance::~hkpConstraintInstance (deleting)
ConstraintInstanceImpl::~ConstraintInstanceImpl()
{
    fireConstraintDeleted(this);
    for (ConstrainedEntity* e : m_entities)
        if (e)
            e->removeReference();
    // The modifier chain is owned; it ends at the constraint's own atoms.
    MemoryAllocator& heap = MemoryRouter::getInstance().heap();
    for (ModifierLink* m = m_constraintModifiers; m && m->isModifier();) {
        ModifierLink* next = m->child;
        heap.blockFree(m, m->modifierAtomSize);
        m = next;
    }
    if (m_data)
        m_data->removeReference();
}

// @func 0x00966518 hkpWorldConstraintUtil::findModifier
ModifierLink* ConstraintInstanceImpl::findModifier(std::uint16_t type) const
{
    ModifierLink* modifier = m_constraintModifiers;
    if (!modifier || modifier->type == type)
        return modifier;
    for (modifier = modifier->child; modifier && modifier->isModifier(); modifier = modifier->child) {
        if (modifier->type == type)
            return modifier;
    }
    return nullptr;
}

// NOTE: the console also adds the solver space the modifier needs to the instance's and its
// island's totals; the PC solver allocates nothing per constraint.
// @func 0x00967078 hkpWorldConstraintUtil::addModifier
void ConstraintInstanceImpl::addModifier(ModifierLink* modifier)
{
    const auto insertAfter = [modifier](ModifierLink* father) {
        modifier->child = father->child;
        modifier->childSize = father->childSize;
        father->child = modifier;
        father->childSize = modifier->modifierAtomSize;
    };
    if (ModifierLink* first = m_constraintModifiers) {
        if (modifier->type == atoms::kModifierMovingSurface) {
            ModifierLink* last = first;
            while (last->child && last->child->isModifier())
                last = last->child;
            insertAfter(last);
            return;
        }
        if (first->type == atoms::kModifierIgnoreConstraint) {
            insertAfter(first);
            return;
        }
    }
    // In front of everything: the modifier wraps what the solver ran so far.
    if (m_internal) {
        modifier->child = static_cast<ModifierLink*>(m_internal->atoms);
        modifier->childSize = m_internal->atomsSize;
        m_internal->atoms = modifier;
        m_internal->atomsSize = modifier->modifierAtomSize;
    } else {
        // Not in a world yet: the chain goes in front of the older modifiers, or ends here.
        // NOTE: the console links the data's own atoms instead, losing the older modifiers.
        modifier->child = m_constraintModifiers;
        modifier->childSize = m_constraintModifiers ? m_constraintModifiers->modifierAtomSize : 0;
    }
    m_constraintModifiers = modifier;
}

// @func 0x0090B1E8 hkpConstraintInstance::clone
ConstraintInstanceImpl* ConstraintInstanceImpl::clone(ConstrainedEntity* newEntityA, ConstrainedEntity* newEntityB,
                                                      CloningMode mode) const
{
    const auto* data = dynamic_cast<const constraint::ConstraintDataBase*>(m_data);
    ReferencedObject* newData = nullptr;
    if (mode == CloningMode::ShallowIfNotConstrainedToWorld && isConstrainedToWorld()) {
        newEntityB = nullptr;
        newData = data ? constraint::deepClone(*data) : nullptr;
    } else if (mode == CloningMode::DatasWithMotors) {
        newData = data ? constraint::cloneIfHasMotors(*data) : nullptr;
    }
    if (!newData) {
        newData = m_data;
        newData->addReference();
    }
    auto* copy = new ConstraintInstanceImpl(newEntityA, newEntityB, newData, m_priority);
    newData->removeReference();   // the instance holds it now
    copy->m_name = m_name;
    return copy;
}

// @func 0x00966490 hkpWorldConstraintUtil::updateFatherOfMovedAtom
void ConstraintInstanceImpl::updateFatherOfMovedAtom(const void* oldAtom, void* newAtom, std::uint16_t newSize)
{
    auto updateInternal = [&] {
        if (m_internal) {
            m_internal->atoms = newAtom;
            m_internal->atomsSize = newSize;
        }
    };
    if (!m_constraintModifiers) {
        updateInternal();
        return;
    }
    if (m_constraintModifiers == oldAtom) {
        m_constraintModifiers = static_cast<ModifierLink*>(newAtom);
        updateInternal();
        return;
    }
    ModifierLink* father = m_constraintModifiers;
    while (father->child != oldAtom)
        father = father->child;
    father->childSize = newSize;
    father->child = static_cast<ModifierLink*>(newAtom);
}

// @func 0x0090AB4C hkpConstraintInstance::entityRemovedCallback
void ConstraintInstanceImpl::entityRemovedCallback(ConstrainedEntity* entity)
{
    if (m_owner)
        removeConstraintImmediately(entity->world, this, true);
}

// @func 0x009110E8 hkpConstraintChainInstance::entityRemovedCallback
void ConstraintChainInstanceImpl::entityRemovedCallback(ConstrainedEntity* entity)
{
    WorldLink* world = entity->world;
    ++world->criticalOperationsLockCount;
    if (world->removeAction && m_action)
        world->removeAction(world, m_action);
    removeConstraintFromCriticalLockedIsland(world, this);
    if (--world->criticalOperationsLockCount == 0 && world->executePendingOperations)
        world->executePendingOperations(world);
}

// @func 0x0090AC20 hkpConstraintInstance::setPriority
void ConstraintInstanceImpl::setPriority(Priority priority)
{
    m_priority = priority;
    if (m_internal)
        m_internal->priority = priority;
}

// @func 0x0090AC3C hkpConstraintInstance::pointNullsToFixedRigidBody
void ConstraintInstanceImpl::pointNullsToFixedRigidBody()
{
    for (int i = 0; i < 2; ++i) {
        if (m_entities[i])
            continue;
        ConstrainedEntity* other = m_entities[1 - i];
        if (!other || !other->world)
            continue;
        m_entities[i] = other->world->fixedRigidBody;
        m_entities[i]->addReference();
    }
}

// @func 0x0090A9D0 hkpConstraintInstance::setFixedRigidBodyPointersToZero
void ConstraintInstanceImpl::setFixedRigidBodyPointersToZero(const WorldLink* world)
{
    for (ConstrainedEntity*& e : m_entities) {
        if (e == world->fixedRigidBody) {
            e->removeReference();
            e = nullptr;
        }
    }
}

// @func 0x0090A97C hkpConstraintInstance::isConstrainedToWorld
bool ConstraintInstanceImpl::isConstrainedToWorld() const
{
    if (!m_entities[1])
        return true;
    const WorldLink* world = m_entities[0]->world;
    return world && m_entities[1] == world->fixedRigidBody;
}

// @func 0x0090AD08 hkpConstraintInstance::getSimulationIsland
SimulationIsland* ConstraintInstanceImpl::getSimulationIsland() const
{
    const ConstrainedEntity* e = m_entities[0]->isFixed() ? m_entities[1] : m_entities[0];
    return e->simulationIsland;
}

// @func 0x009112F0 hkpConstraintChainInstance::~hkpConstraintChainInstance
// @func 0x009111B8 hkpConstraintChainInstance::~hkpConstraintChainInstance (deleting)
ConstraintChainInstanceImpl::~ConstraintChainInstanceImpl()
{
    for (ConstrainedEntity* e : m_chainedEntities)
        e->removeReference();
    m_action->removeReference();
}

// @func 0x00911400 hkpConstraintChainInstanceAction::getEntities
void ConstraintChainInstanceAction::getEntities(std::vector<ConstrainedEntity*>& entitiesOut) const
{
    entitiesOut = m_constraintInstance->m_chainedEntities;
}

// @func 0x00911584 hkpConstraintChainInstanceAction::entityRemovedCallback
void ConstraintChainInstanceAction::entityRemovedCallback(ConstrainedEntity* entity)
{
    m_constraintInstance->entityRemovedCallback(entity);
}

// @func 0x0091BEF8 hkpEntity::sortConstraintsSlavesDeterministically
// @func 0x0091B880 hkAlgorithm::quickSortRecursive<hkpConstraintInstance*> (the sort itself)
void sortConstraintSlavesDeterministically(const ConstrainedEntity& entity,
                                           std::vector<ConstraintInstanceImpl*>& slaves)
{
    if (!entity.isFixed())
        return;
    const auto otherUid = [&entity](const ConstraintInstanceImpl* constraint) {
        const ConstrainedEntity* other = constraint->m_entities[0] == &entity ? constraint->m_entities[1]
                                                                             : constraint->m_entities[0];
        return other ? other->uid() : 0xFFFFFFFFu;
    };
    std::sort(slaves.begin(), slaves.end(), [&](const ConstraintInstanceImpl* a, const ConstraintInstanceImpl* b) {
        return a->m_uid != b->m_uid ? a->m_uid < b->m_uid : otherUid(a) < otherUid(b);
    });
    for (std::size_t i = 0; i < slaves.size(); ++i)
        if (slaves[i]->m_internal)
            slaves[i]->m_internal->slaveIndex = std::uint16_t(i);
}

// @func 0x00916240 hkpConstraintCallbackUtil::fireConstraintDeleted
void fireConstraintDeleted(ConstraintInstanceImpl* constraint)
{
    // NOTE: the console wraps each call in "TtconDeletedCb" monitor timers.
    auto& listeners = constraint->m_listeners;
    for (int i = int(listeners.size()) - 1; i >= 0; --i)
        if (listeners[i])
            listeners[i]->constraintDeletedCallback(constraint);
    listeners.erase(std::remove(listeners.begin(), listeners.end(), nullptr), listeners.end());
}

// @func 0x00916618 hkpConstraintCallbackUtil::fireConstraintAdded
void fireConstraintAdded(ConstraintInstanceImpl* constraint)
{
    fireReverse(constraint->m_listeners, [&](ConstraintListener* l) { l->constraintAddedCallback(constraint); });
    removeNullListeners(constraint->m_listeners);
}

// @func 0x00916430 hkpConstraintCallbackUtil::fireConstraintRemoved
void fireConstraintRemoved(ConstraintInstanceImpl* constraint)
{
    fireReverse(constraint->m_listeners, [&](ConstraintListener* l) { l->constraintRemovedCallback(constraint); });
    removeNullListeners(constraint->m_listeners);
}

// @func 0x00916800 hkpConstraintCallbackUtil::fireConstraintBroken
void fireConstraintBroken(const ConstraintBrokenEvent& event)
{
    auto& listeners = event.constraintInstance->m_listeners;
    fireReverse(listeners, [&](ConstraintListener* l) { l->constraintBreakingCallback(event); });
    removeNullListeners(listeners);
}

} // namespace hk

namespace hk {

// Detaches a constraint from its world: the world's and the constraint's own listeners
// hear about it first (when asked), then it leaves its owner. Outside a critical section
// the removal itself is wrapped in one, so operations queued by the listeners run after.
// @func 0x0096B498 hkpWorldOperationUtil::removeConstraintImmediately
void removeConstraintImmediately(WorldLink* world, ConstraintInstanceImpl* constraint,
                                 bool fireCallbacks)
{
    const bool outermost = world->criticalOperationsLockCount == 0;
    ++world->criticalOperationsLockCount;
    if (fireCallbacks) {
        if (world->listeners)
            WorldCallbackUtil::fireConstraintRemoved(*world->listeners, constraint);
        if (!constraint->m_listeners.empty())
            fireConstraintRemoved(constraint);
    }
    removeConstraintFromOwner(world, constraint);
    --world->criticalOperationsLockCount;
    if (outermost && world->executePendingOperations)
        world->executePendingOperations(world);
}

} // namespace hk

namespace hk {

// NOTE: on the console this also builds the constraint's solver runtime and grows the
// island's constraint info; the PC solver keeps its own per-constraint state, so only
// ownership and island bookkeeping are modelled.
// @func 0x00966580 hkpWorldConstraintUtil::addConstraint
void addConstraintToOwner(WorldLink* world, ConstraintInstanceImpl* constraint)
{
    constraint->addReference();
    ConstrainedEntity* a = constraint->m_entities[0];
    ConstrainedEntity* b = constraint->m_entities[1];
    if (a && b && !a->isFixed() && !b->isFixed() &&
        a->simulationIsland != b->simulationIsland && world->requestIslandMerge)
        world->requestIslandMerge(world, a, b);
    // The owner is the island of the moving entity (or the world when it has none yet).
    SimulationIsland* island = constraint->getSimulationIsland();
    constraint->m_owner = island ? static_cast<void*>(island) : static_cast<void*>(world);
    world->constraints.push_back(constraint);
}

// @func 0x00966DD8 hkpWorldConstraintUtil::removeConstraintImmediately
void removeConstraintFromOwner(WorldLink* world, ConstraintInstanceImpl* constraint)
{
    auto& list = world->constraints;
    const auto it = std::find(list.begin(), list.end(), constraint);
    if (it == list.end())
        return;
    list.erase(it);
    constraint->m_owner = nullptr;
    constraint->removeReference();
}

// @func 0x0096AFA0 hkpWorldOperationUtil::addConstraintImmediately
ConstraintInstanceImpl* addConstraintImmediately(WorldLink* world, ConstraintInstanceImpl* constraint,
                                                 bool fireCallbacks)
{
    const bool outermost = world->criticalOperationsLockCount == 0;
    ++world->criticalOperationsLockCount;
    addConstraintToOwner(world, constraint);
    if (fireCallbacks) {
        if (world->listeners)
            WorldCallbackUtil::fireConstraintAdded(*world->listeners, constraint);
        if (!constraint->m_listeners.empty())
            fireConstraintAdded(constraint);
    }
    --world->criticalOperationsLockCount;
    if (outermost && world->executePendingOperations)
        world->executePendingOperations(world);
    return constraint;
}

// @func 0x0096AB78 hkpWorldOperationUtil::addConstraintToCriticalLockedIsland
void addConstraintToCriticalLockedIsland(WorldLink* world, ConstraintInstanceImpl* constraint)
{
    addConstraintToOwner(world, constraint);
    if (world->listeners)
        WorldCallbackUtil::fireConstraintAdded(*world->listeners, constraint);
    if (!constraint->m_listeners.empty())
        fireConstraintAdded(constraint);
}

// @func 0x0096A7F8 hkpWorldOperationUtil::removeConstraintFromCriticalLockedIsland
void removeConstraintFromCriticalLockedIsland(WorldLink* world, ConstraintInstanceImpl* constraint)
{
    if (world->listeners)
        WorldCallbackUtil::fireConstraintRemoved(*world->listeners, constraint);
    if (!constraint->m_listeners.empty())
        fireConstraintRemoved(constraint);
    removeConstraintFromOwner(world, constraint);
}

// @func 0x009865E4 hkpSimulationIsland::addConstraintToCriticalLockedIsland
void IslandConstraintOwner::addConstraintToCriticalLockedIsland(ConstraintInstanceImpl* constraint)
{
    hk::addConstraintToCriticalLockedIsland(constraint->entityA()->world, constraint);
}

// @func 0x009868CC hkpSimulationIsland::removeConstraintFromCriticalLockedIsland
void IslandConstraintOwner::removeConstraintFromCriticalLockedIsland(ConstraintInstanceImpl* constraint)
{
    hk::removeConstraintFromCriticalLockedIsland(constraint->entityA()->world, constraint);
}

// @func 0x009878CC hkPhysicsCommandMachineProcess
void processPhysicsCommands(WorldLink* world, const PhysicsCommand* commands, int count)
{
    for (const PhysicsCommand* command = commands; command != commands + count; ++command) {
        switch (command->type) {
        case PhysicsCommand::AddConstraintToLockedIsland:
            addConstraintToCriticalLockedIsland(world, command->constraint);
            if (command->constraint->m_internal)
                command->constraint->m_internal->callbackRequest |= command->callbackRequest;
            break;
        case PhysicsCommand::RemoveConstraintFromLockedIsland:
            removeConstraintFromCriticalLockedIsland(world, command->constraint);
            break;
        default:
            return;
        }
    }
}

} // namespace hk


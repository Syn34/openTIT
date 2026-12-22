// hkpWorld listener registries; see hkWorldListeners.h.
#include "middleware/havok/hkWorldListeners.h"

#include <algorithm>
#include <unordered_map>

namespace hk {

namespace {
struct WorldListenerLists {
    std::vector<ConstraintListener*> constraint;                 // hkpWorld +0x144
    std::vector<WorldDeletionListener*> worldDeletion;           // hkpWorld +0x150
    std::vector<WorldPostSimulationListener*> postSimulation;    // hkpWorld +0x168
};

std::unordered_map<const sly::physics::World*, WorldListenerLists>& registry()
{
    static std::unordered_map<const sly::physics::World*, WorldListenerLists> lists;
    return lists;
}

WorldListenerLists& listsOf(const sly::physics::World* world) { return registry()[world]; }

// Clears the listener's slot; the list keeps its length so iteration stays valid.
template <typename T>
void clearSlot(std::vector<T*>& list, T* listener)
{
    const auto it = std::find(list.begin(), list.end(), listener);
    if (it != list.end())
        *it = nullptr;
}

template <typename T>
void dropEmpty(std::vector<T*>& list)
{
    list.erase(std::remove(list.begin(), list.end(), nullptr), list.end());
}
} // namespace

// @func 0x0092D8BC hkpWorld::addConstraintListener
void addConstraintListener(sly::physics::World* world, ConstraintListener* listener)
{
    listsOf(world).constraint.push_back(listener);
}

// @func 0x0092D340 hkpWorld::removeConstraintListener
void removeConstraintListener(sly::physics::World* world, ConstraintListener* listener)
{
    clearSlot(listsOf(world).constraint, listener);
}

// @func 0x0092D74C hkpWorld::addWorldDeletionListener
void addWorldDeletionListener(sly::physics::World* world, WorldDeletionListener* listener)
{
    listsOf(world).worldDeletion.push_back(listener);
}

// @func 0x0092D430 hkpWorld::removeWorldDeletionListener
void removeWorldDeletionListener(sly::physics::World* world, WorldDeletionListener* listener)
{
    clearSlot(listsOf(world).worldDeletion, listener);
}

// @func 0x0092D804 hkpWorld::addWorldPostSimulationListener
void addWorldPostSimulationListener(sly::physics::World* world, WorldPostSimulationListener* listener)
{
    listsOf(world).postSimulation.push_back(listener);
}

// @func 0x0092D3B8 hkpWorld::removeWorldPostSimulationListener
void removeWorldPostSimulationListener(sly::physics::World* world, WorldPostSimulationListener* listener)
{
    clearSlot(listsOf(world).postSimulation, listener);
}

const std::vector<ConstraintListener*>& constraintListeners(const sly::physics::World* world)
{
    return listsOf(world).constraint;
}

const std::vector<WorldDeletionListener*>& worldDeletionListeners(const sly::physics::World* world)
{
    return listsOf(world).worldDeletion;
}

const std::vector<WorldPostSimulationListener*>& worldPostSimulationListeners(const sly::physics::World* world)
{
    return listsOf(world).postSimulation;
}

void compactWorldListeners(const sly::physics::World* world)
{
    const auto it = registry().find(world);
    if (it == registry().end())
        return;
    dropEmpty(it->second.constraint);
    dropEmpty(it->second.worldDeletion);
    dropEmpty(it->second.postSimulation);
}

void forgetWorldListeners(const sly::physics::World* world) { registry().erase(world); }

} // namespace hk

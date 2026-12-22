// hkpWorldExtension registry (see hkWorldExtension.h).
#include "middleware/havok/hkWorldExtension.h"

#include <algorithm>
#include <unordered_map>
#include <vector>

namespace hk {

namespace {
std::unordered_map<const sly::physics::World*, std::vector<WorldExtension*>>& registry()
{
    static std::unordered_map<const sly::physics::World*, std::vector<WorldExtension*>> worlds;
    return worlds;
}
} // namespace

// @func 0x00942A60 hkpWorldExtension::hkpWorldExtension
WorldExtension::WorldExtension(int id) : m_id(id) {}

// @func 0x0092D2B8 hkpWorld::findWorldExtension
WorldExtension* findWorldExtension(const sly::physics::World* world, int id)
{
    const auto it = registry().find(world);
    if (it == registry().end())
        return nullptr;
    for (WorldExtension* extension : it->second)
        if (extension->id() == id)
            return extension;
    return nullptr;
}

// @func 0x0092DA48 hkpWorld::addWorldExtension
void addWorldExtension(sly::physics::World* world, WorldExtension* extension)
{
    registry()[world].push_back(extension);
    extension->addReference();
    extension->m_world = world;
    extension->performAttachments(world);
}

// The list is unordered: the last entry takes the removed one's place.
// @func 0x0092EF94 hkpWorld::removeWorldExtension
void removeWorldExtension(sly::physics::World* world, WorldExtension* extension)
{
    std::vector<WorldExtension*>& list = registry()[world];
    const auto it = std::find(list.begin(), list.end(), extension);
    extension->performDetachments(world);
    extension->m_world = nullptr;
    extension->removeReference();
    if (it != list.end()) {
        *it = list.back();
        list.pop_back();
    }
    if (list.empty())
        registry().erase(world);
}

void forgetWorldExtensions(sly::physics::World* world)
{
    const auto it = registry().find(world);
    if (it == registry().end())
        return;
    const std::vector<WorldExtension*> extensions = std::move(it->second);
    registry().erase(it);
    for (WorldExtension* extension : extensions) {
        extension->performDetachments(world);
        extension->m_world = nullptr;
        extension->removeReference();
    }
}

void CollisionCallbackUtil::require(sly::physics::World* world)
{
    WorldExtension* util = findWorldExtension(world, kWorldExtensionCollisionCallback);
    if (!util) {
        util = new CollisionCallbackUtil();
        addWorldExtension(world, util);
        util->removeReference();   // the world's reference keeps it alive
    }
    util->addAttachment();
}

void CollisionCallbackUtil::release(sly::physics::World* world)
{
    WorldExtension* util = findWorldExtension(world, kWorldExtensionCollisionCallback);
    if (util && util->removeAttachment() == 0)
        removeWorldExtension(world, util);
}

// @func 0x0097B4E4 hkpCollisionCallbackUtil::performAttachments
void CollisionCallbackUtil::performAttachments(sly::physics::World* world)
{
    addConstraintListener(world, this);
    addWorldPostSimulationListener(world, &m_endOfStepListener);
}

// @func 0x0097B488 hkpCollisionCallbackUtil::performDetachments
void CollisionCallbackUtil::performDetachments(sly::physics::World* world)
{
    removeWorldPostSimulationListener(world, &m_endOfStepListener);
    removeConstraintListener(world, this);
}

} // namespace hk

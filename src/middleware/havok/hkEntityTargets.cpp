// Body <-> EntityCallbackTarget mapping; see hkEntityTargets.h.
#include "middleware/havok/hkEntityTargets.h"

#include <memory>
#include <mutex>
#include <unordered_map>

#include "middleware/havok/hkConstraintInstance.h"
#include "middleware/havok/hkEntityCallbackUtil.h"
#include "sly/physics/PhysicsWorld.h"

namespace hk {

namespace {

struct TargetRegistry {
    std::mutex lock;
    std::unordered_map<const sly::physics::Body*, std::unique_ptr<EntityCallbackTarget>> byBody;
    // One reference held per entry; constraints add their own.
    std::unordered_map<const sly::physics::Body*, ConstrainedEntity*> entities;
};

TargetRegistry& registry()
{
    static TargetRegistry instance;
    return instance;
}

} // namespace

EntityCallbackTarget* callbackTargetOf(sly::physics::Body* body)
{
    if (!body)
        return nullptr;
    TargetRegistry& reg = registry();
    std::lock_guard<std::mutex> guard(reg.lock);
    std::unique_ptr<EntityCallbackTarget>& slot = reg.byBody[body];
    if (!slot) {
        slot = std::make_unique<EntityCallbackTarget>();
        slot->m_body = body;
    }
    return slot.get();
}

EntityCallbackTarget* findCallbackTarget(const sly::physics::Body* body)
{
    TargetRegistry& reg = registry();
    std::lock_guard<std::mutex> guard(reg.lock);
    auto it = reg.byBody.find(body);
    return it == reg.byBody.end() ? nullptr : it->second.get();
}

sly::physics::Body* bodyOf(const EntityCallbackTarget* target)
{
    return target ? target->m_body : nullptr;
}

ConstrainedEntity* constrainedEntityOf(sly::physics::Body* body)
{
    if (!body)
        return nullptr;
    TargetRegistry& reg = registry();
    std::lock_guard<std::mutex> guard(reg.lock);
    ConstrainedEntity*& slot = reg.entities[body];
    if (!slot) {
        slot = new ConstrainedEntity;
        slot->body = body;
    }
    // hkpMotion::MotionType: 5 fixed, 4 keyframed, otherwise a dynamic motion.
    slot->motionType = body->IsStatic() ? ConstrainedEntity::kMotionFixed : body->IsKeyframed() ? 4 : 1;
    return slot;
}

void forgetCallbackTarget(const sly::physics::Body* body)
{
    std::unique_ptr<EntityCallbackTarget> dropped;
    {
        TargetRegistry& reg = registry();
        std::lock_guard<std::mutex> guard(reg.lock);
        auto ent = reg.entities.find(body);
        if (ent != reg.entities.end()) {
            // Constraints still holding the entity keep it, but it no longer names a body.
            ent->second->body = nullptr;
            ent->second->removeReference();
            reg.entities.erase(ent);
        }
        auto it = reg.byBody.find(body);
        if (it == reg.byBody.end())
            return;
        dropped = std::move(it->second);
        reg.byBody.erase(it);
    }
    // Entity listeners hear about the deletion, as for a deleted hkpEntity.
    EntityCallbackUtil::fireEntityDeleted(dropped.get());
}

} // namespace hk

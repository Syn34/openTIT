// openTIT - Entity weapon swap (Entity virtual slot 18).
#include "sly/entity/Entity.h"

#include "sly/components/WeaponComponent.h"

#include <algorithm>

namespace sly {
namespace entity {

// @func 0x000D9648 Entity::SwapWeapon
bool Entity::SwapWeapon(uint32_t componentName, float speed, float intervalMin, float intervalMax, float field4D4,
                        bool forceReset)
{
    using components::WeaponComponent;
    auto* weapon = static_cast<WeaponComponent*>(GetComponent(kComp_Skin));

    // What carries over to the new weapon: how far the current shot
    // interval has run, the pending single shot and the ignored group.
    const bool keep = weapon && !forceReset;
    const float interval = keep ? weapon->interval : 0.0f;
    const float timer = keep ? weapon->timer : 0.0f;
    const bool fireOnce = keep && (weapon->flags & WeaponComponent::kFlag_FireOnce);
    float progress = 1.0f;
    if (interval > 0.0f)
        progress = std::clamp(timer / interval, 0.0f, 1.0f);
    const uint32_t group = weapon ? weapon->ownerGroup : GetRenderId();

    bool swapped = false;
    if (weapon && componentName != 0 && weapon->id == componentName) {
        swapped = true;
    } else if (componentName != 0) {
        ComponentDesc* desc = FindComponentTemplate(componentName);
        if (desc && desc->type == kComp_Skin) {
            if (weapon)
                RemoveComponent(weapon);
            AddComponent(desc, true);
            desc->owner = nullptr;
            swapped = true;
        }
    }

    weapon = static_cast<WeaponComponent*>(GetComponent(kComp_Skin));
    if (!weapon)
        return swapped;
    for (WeaponComponent::Weapon& slot : weapon->weapons)
        slot.speedOverride = speed;
    weapon->intervalMinOverride = intervalMin;
    weapon->intervalMaxOverride = intervalMax;
    weapon->interval = weapon->ComputeInterval();
    weapon->field_4D4 = field4D4;
    weapon->ownerGroup = group;
    weapon->flags = fireOnce ? (weapon->flags | WeaponComponent::kFlag_FireOnce)
                             : (weapon->flags & ~WeaponComponent::kFlag_FireOnce);
    weapon->timer = progress * weapon->interval;
    return swapped;
}

} // namespace entity
} // namespace sly

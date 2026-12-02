// openTIT - The gadget turret sound actor (SoundActorB17270, see
// ActorEntities.h): weapon swap, update, range checks and aiming.
#include "sly/entity/ActorEntities.h"

#include "sly/components/TargetingComponent.h"
#include "sly/entity/CharacterHooks.h"
#include "sly/entity/EntityHooks.h"
#include "sly/entity/GameEntityHooks.h"

#include <cmath>

namespace sly {
namespace entity {

namespace {
constexpr uint32_t kTypeBit_Trigger = 22;
constexpr uint32_t kTypeBit_Scripted = 1;
constexpr uint32_t kEvent_TurretSpotted = 3;   // NOTE: the event built by 0x00464F88
const ape::Vec3 kUp = {0.0f, 1.0f, 0.0f, 0.0f};   // 0x01164B60

ape::Vec3 Cross(const ape::Vec3& a, const ape::Vec3& b)
{
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x, 0.0f};
}

ape::Vec3 Normalized(const ape::Vec3& v)
{
    const float inv = 1.0f / std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z);
    return {v.x * inv, v.y * inv, v.z * inv, 0.0f};
}
} // namespace

// @func 0x001CC60C SoundActorB17270::SwapWeapon
bool SoundActorB17270::SwapWeapon(uint32_t componentName, float speed, float intervalMin, float intervalMax,
                                  float field4D4, bool forceReset)
{
    const bool swapped = Entity::SwapWeapon(componentName, speed, intervalMin, intervalMax, field4D4, forceReset);
    weapon = EntitySkin(this);
    return swapped;
}

// @func 0x001CC660 SoundActorB17270::Update
bool SoundActorB17270::Update(float dt)
{
    if (!SoundActor::Update(dt))
        return false;
    if (!def)
        return true;
    if (!(flags354 & 0x80)) {
        Entity* found = FindEntity(field_2F4);
        linked = found && found->HasTypeBit(kTypeBit_Trigger) ? found : nullptr;
        if (linked)
            linked->AddRef();
        flags354 |= 0x80;
    }
    // Players among the first kind of targets are told about the turret.
    if (EntityComponent* component = EntityComponent01(this)) {
        const auto* targeting = static_cast<const components::TargetingComponent*>(component);
        for (uint32_t kind = 0; kind < 2; ++kind) {
            Entity* target = targeting->NextTarget(kind, nullptr);
            if (target && target->HasTypeBit(kTypeBit_Scripted) && kind == 0 && (target->classBits & 1))
                GameWorldPostEntityEvent(uint8_t(target->flags >> 24), kEvent_TurretSpotted, this);
        }
    }
    return true;
}

// @func 0x001CCF40 SoundActorB17270::CheckRanges
void SoundActorB17270::CheckRanges(bool* inRange, bool* close) const
{
    if (!def)
        return;
    *inRange = rangeSq <= 0.0f;
    *close = rangeSq2 <= 0.0f;
    if (targets.Count() != 0) {
        *inRange = true;
        *close = true;
        return;
    }
    if (linked) {
        const bool occupied = TriggerOccupantCount(linked) != 0;
        *inRange = occupied;
        *close = occupied;
        return;
    }
    for (int i = 0; i < PlayerCount(); ++i) {
        const Entity* player = PlayerEntity(i);
        if (!player)
            continue;
        const ape::Vec3& p = player->transform.translation;
        const float dx = p.x - aimFrame.translation.x;
        const float dy = p.y - aimFrame.translation.y;
        const float dz = p.z - aimFrame.translation.z;
        const float distanceSq = dz * dz + dx * dx + dy * dy;
        if (distanceSq <= rangeSq) {
            *inRange = true;
            if (distanceSq <= rangeSq2)
                *close = true;
            return;
        }
    }
}

// @func 0x001CE094 SoundActorB17270::UpdateEngagement
void SoundActorB17270::UpdateEngagement()
{
    const int state = EntityGetState(this, 0);
    const bool wasInRange = field_355;
    const bool wasClose = engaged;
    // While engaged the firing states (2-4) run to their end first.
    if (wasClose && (state == 2 || state == 3 || state == 4))
        return;
    CheckRanges(&field_355, &engaged);
    const bool entered = !wasInRange && field_355;
    const bool left = wasInRange && !field_355;
    const bool closed = !wasClose && engaged;
    const bool opened = wasClose && !engaged;
    if (entered || left) {
        PlaySlot(entered ? 2 : 6, false);
        EntitySetState(this, 1, 1);
        EntitySetState(this, 2, 0);
    } else if (field_355 && (closed || opened)) {
        PlaySlot(closed ? 2 : 6, false);
    }
}

// @func 0x001CD8C0 SoundActorB17270::SetCurrentAim
void SoundActorB17270::SetCurrentAim(const ape::Vec3& direction)
{
    ape::Vec3 aim = {direction.x, (turretFlags & 0x80) ? 0.0f : direction.y, direction.z, 0.0f};
    const bool zero = std::fabs(aim.x) < 1e-5f && std::fabs(aim.y) < 1e-5f && std::fabs(aim.z) < 1e-5f;
    aim = zero ? ape::Vec3{aimFrame.zAxis.x, aimFrame.zAxis.y, aimFrame.zAxis.z, 0.0f} : Normalized(aim);

    // The aim frame looks along the aim; the base keeps the world up axis
    // and takes the aim's heading.
    const ape::Vec3 side = Normalized(Cross(kUp, aim));
    aimFrame.xAxis = {side.x, side.y, side.z, aimFrame.xAxis.pad};
    const ape::Vec3 up = Cross(aim, side);
    aimFrame.yAxis = {up.x, up.y, up.z, aimFrame.yAxis.pad};
    aimFrame.zAxis = {aim.x, aim.y, aim.z, aimFrame.zAxis.pad};
    baseTransform.xAxis = {side.x, side.y, side.z, baseTransform.xAxis.pad};
    baseTransform.yAxis = {kUp.x, kUp.y, kUp.z, baseTransform.yAxis.pad};
    const ape::Vec3 forward = Cross(side, kUp);
    baseTransform.zAxis = {forward.x, forward.y, forward.z, baseTransform.zAxis.pad};
    currentAim = {aim.x, aim.y, aim.z, currentAim.pad};
}

} // namespace entity
} // namespace sly

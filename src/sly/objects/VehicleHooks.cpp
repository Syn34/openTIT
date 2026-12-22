// openTIT - The vehicles' calls into other systems (see VehicleHooks.h).
#include "sly/components/AnimComponent.h"
#include "sly/components/WeaponComponent.h"
#include "sly/components/TargetingComponent.h"
#include "sly/objects/VehicleHooks.h"
#include "agl/AglRenderTarget.h"
#include "sly/components/CombatComponent.h"
#include "sly/components/FxComponent.h"
#include "sly/game/AppRuntime.h"
#include "sly/game/ObjectHelpers.h"
#include "sly/game/SlyGame.h"

namespace sly {
namespace objects {

bool VehicleComponent03Blocks(entity::EntityComponent* component)
{
    return (static_cast<const components::CombatComponent*>(component)->field_28 & 0x1000u) != 0;
}
void VehiclePlayClip(entity::Entity* entity, uint32_t clipHash)
{
    if (auto* anim = static_cast<components::AnimComponent*>(entity->GetCharacterComponent()))
        anim->PlayAnim(1.0f, 0.25f, 0.0f, 0.0f, clipHash, 0, false, -1);
    else
        entity->PlayClipByHash(1.0f, 0.25f, 0.0f, clipHash, 0, false);
}

uint32_t PlayerPadIndex(uint32_t player) { return g_game ? g_game->Player(int(player)).padIndex : player; }
uint32_t PadButtons(uint32_t pad) { return GetAppRuntime().players[pad].inputFlags; }
float PadAxis(uint32_t pad, int axis) { return GetAppRuntime().players[pad].GetAnalog(uint32_t(axis)); }
float PlayerPower(uint32_t player) { return g_game ? g_game->Player(int(player)).meter : 0.0f; }
void PlayerSetPower(uint32_t player, float power)
{
    if (g_game)
        g_game->Player(int(player)).meter = power;
}
void PlayerSetPowerRate(uint32_t player, float rate)
{
    if (g_game)
        g_game->Player(int(player)).meterRate = rate;
}
void PlayerMarkPowerUsed(uint32_t player)
{
    if (g_game)
        g_game->Player(int(player)).flags |= GamePlayer::kFlag_MeterHold;
}
void PlayerResetPower(uint32_t player)
{
    if (g_game)
        g_game->Player(int(player)).ResetMeter();
}
void CharacterPauseLayer(entity::EntityComponent* character, uint32_t layer)
{
    static_cast<components::AnimComponent*>(character)->StopLayer(layer);
}

void AnimDriverRequestState(entity::EntityComponent* driver, uint32_t state)
{
    static_cast<components::FxComponent*>(driver)->SetMode(state);
}
void SkinSetValue4D8(entity::EntityComponent* skin, uint32_t value)
{
    if (!skin)
        return;
    static_cast<components::WeaponComponent*>(skin)->ownerGroup = value;
    static_cast<components::WeaponComponent*>(skin)->RefreshAttachPoints();
}
void SkinSetFiring(entity::EntityComponent* skin, bool firing)
{
    if (!skin)
        return;
    auto* weapon = static_cast<components::WeaponComponent*>(skin);
    weapon->flags = firing ? (weapon->flags | components::WeaponComponent::kFlag_FireOnce)
                           : (weapon->flags & ~uint32_t(components::WeaponComponent::kFlag_FireOnce));
}
void SkinSetTarget(entity::EntityComponent* skin, entity::Entity* target)
{
    if (skin)
        static_cast<components::WeaponComponent*>(skin)->SetTarget(target, false);
}
entity::Entity* Component01Next(entity::EntityComponent* component, entity::Entity* previous)
{
    // The vehicles walk the targets of interaction kind 0.
    return static_cast<components::TargetingComponent*>(component)->NextTarget(0, previous);
}

void ObjectSetTechniqueConstant(ape::world::ApeObj* object, uint32_t technique, int constant, uint32_t value)
{
    SetGeomTechniqueConstant(object, technique, uint32_t(constant), value);
}

bool MainViewWorldToScreen(const ape::Vec3& position, float out[2])
{
    out[0] = out[1] = 0.0f;
    if (!g_game || !g_game->mainView)
        return false;
    float point[4] = {};
    g_game->mainView->WorldToScreen(point, position);
    out[0] = point[0];
    out[1] = point[1];
    return true;
}

} // namespace objects
} // namespace sly

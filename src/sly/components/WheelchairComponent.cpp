// openTIT - <Wheelchair> component bookkeeping (0x00254040-0x002549F8,
// 0x002C0D4C).
#include "sly/components/WheelchairComponent.h"

#include "ape/core/ApeString.h"
#include "sly/components/AnimComponent.h"
#include "sly/entity/Character.h"
#include "sly/entity/EntityDef.h"
#include "sly/components/ComponentTuning.h"
#include "sly/entity/Awards.h"
#include "sly/game/SlyGame.h"
#include "sly/game/goals/JobManager.h"

namespace sly {
namespace components {

namespace {

// Entity definitions of the six remote gadgets (0x00AD4828). NOTE: their
// names are not among the executable's strings.
constexpr uint32_t kRemoteDefs[WheelchairComponent::kRemoteTypeCount] = {
    0xEA654390u, 0x2B93D402u, 0x7982FFF2u, 0xA73CD3B1u, 0x46B4461Eu, 0xF3FF712Du,
};

// Animation layer of the arms on the owner's anim component.
constexpr uint32_t kArmLayer = 0xBB5106E1u;

// Abilities the chair blocks while busy (character ability bytes).
constexpr int kAbility_02 = 0x02;
constexpr int kAbility_03 = 0x03;
constexpr int kAbility_0F = 0x0F;
constexpr int kAbility_15 = 0x15;
constexpr int kAbility_2C = 0x2C;
constexpr int kAbility_2E = 0x2E;
constexpr int kAbility_36 = 0x36;

// Lets an entity go: its reference is dropped, and a live one is killed.
void LetGo(entity::Entity* e)
{
    e->Release(false);
    if (e->IsAlive())
        e->Release(true);
}

} // namespace

// @func 0x002549F8 WheelchairComponent::ResetArms
void WheelchairComponent::ResetArms(bool releaseLaunched)
{
    arms[1].valueB = 0.0f;
    arms[1].valueA = 0.0f;
    if (entity::EntityComponent* anim = owner->GetCharacterComponent())
        static_cast<AnimComponent*>(anim)->StopLayer(kArmLayer);
    SetMode(0);
    if (releaseLaunched) {
        for (entity::Entity* e : launched)
            LetGo(e);
        launched.Clear();
    }
    if (remote != nullptr) {
        LetGo(remote);
        remote = nullptr;
    }
    field_178 = 0;
    flags &= ~kFlag_UseMask;
    if (flags & kFlag_AbilitiesBlocked) {
        uint8_t* ability = static_cast<entity::Character*>(owner)->abilities.state;
        // Two abilities stay blocked while ability 0x2C is usable.
        const uint8_t gate = ability[kAbility_2C];
        if (!(gate & entity::kAbility_Available) || (gate & entity::kAbility_Blocked)) {
            ability[kAbility_02] &= ~entity::kAbility_Blocked;
            ability[kAbility_15] &= ~entity::kAbility_Blocked;
        }
        ability[kAbility_03] &= ~entity::kAbility_Blocked;
        ability[kAbility_2E] &= ~entity::kAbility_Blocked;
        ability[kAbility_0F] &= ~entity::kAbility_Blocked;
        ability[kAbility_36] &= ~entity::kAbility_Blocked;
        flags &= ~kFlag_AbilitiesBlocked;
    }
}

// @func 0x002C0D4C WheelchairComponent::ResetState
void WheelchairComponent::ResetState()
{
    ResetArms(true);
    remoteDef = nullptr;
    flags = (flags & ~(0xFFu << 23)) | (kNoRemote << 23);
}

// @func 0x00254040 WheelchairComponent::SetRemoteType
void WheelchairComponent::SetRemoteType(uint32_t type)
{
    remoteDef = nullptr;
    flags = (flags & ~(0xFFu << 23)) | ((type & 0xFF) << 23);
    if (type >= kRemoteTypeCount)
        return;
    const uint32_t defName = kRemoteDefs[type];
    entity::EntityDef* def = entity::FindEntityDef(defName);
    if (defName != 0 && def == nullptr)
        ape::TempFormat("Could not find specified entity def for remote type %d.", int(type));
    remoteDef = def;
}

// @func 0x00254168 WheelchairComponent::SetMode
void WheelchairComponent::SetMode(uint32_t mode)
{
    const uint32_t old = Mode();
    if (old >= 1 && old <= 3) {
        --arms[1].users;
        arms[1].valueB = 0.0f;
    }
    if (int32_t(mode) > 0 && int32_t(mode) < 4)
        ++arms[1].users;
    flags = (flags & ~(0xFFu << 15)) | ((mode & 0xFF) << 15);
}

// @func 0x00254108 WheelchairComponent::SetArmValue
void WheelchairComponent::SetArmValue(int arm, float value, bool both)
{
    arms[arm].valueB = value;
    if (both)
        arms[arm].valueA = value;
}

// @func 0x002BCA90 WheelchairComponent::SetArmTarget
void WheelchairComponent::SetArmTarget(int arm, const ape::Vec3& target, uint32_t value10, uint16_t value14)
{
    Arm& a = arms[arm];
    a.target[0] = target.x;
    a.target[1] = target.y;
    a.target[2] = target.z;
    a.field_10 = value10;
    a.field_14 = value14;
}

// @func 0x002BCADC WheelchairComponent::CountPocketedBomb
void WheelchairComponent::CountPocketedBomb() const
{
    const uint8_t profile = g_game->players[owner->PlayerSlot()].index;
    uint8_t& pocketed = game::ProfileProgress(profile).field_145;
    if (pocketed >= 0xFF)
        return;
    ++pocketed;
    constexpr uint32_t kAward_BombPocket = 0x41F10138u;
    if (pocketed >= g_wheelchairRemoteBombPocketAwardNumBombs.Get())
        AwardTrophyByName(kAward_BombPocket);
}

} // namespace components
} // namespace sly

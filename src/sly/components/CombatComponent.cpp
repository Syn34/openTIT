// openTIT - <Combat> component (0x0025FE94, 0x00274AC0-0x00274C94).
#include "sly/components/CombatComponent.h"

#include "ape/anim/ApeAnimScript.h"
#include "sly/entity/Character.h"
#include "sly/entity/CharacterHooks.h"
#include "sly/game/AudioSystem.h"
#include "ape/anim/ApeAnimScriptVars.h"
#include "sly/components/ComponentHooks.h"
#include "sly/game/AppRuntime.h"
#include "sly/game/SlyGame.h"

namespace sly {
namespace components {

namespace {
constexpr uint32_t kCharacterTypeBit = 0x8u;
} // namespace

// @func 0x0025FE94 CombatComponent::CombatComponent
// Names that are given but not registered only print a warning ("Combat
// Attack def '%s' not found." / "Combat Reaction def '%s' not found.").
CombatComponent::CombatComponent(const CombatComponentDesc* desc)
    : EntityComponent(desc)
    , value44(desc->value2C)
{
    for (int i = 0; i < kAttackCount; ++i)
        attacks[i] = *CombatAttacks().Find(desc->hashes[i]);
    auto& descReactions = const_cast<ape::ApeTSortedMap<uint32_t>&>(desc->reactions);
    for (uint16_t i = 0; i < descReactions.Count(); ++i) {
        const auto& entry = descReactions.Data()[i];
        reactions.Add(entry.key, *CombatReactions().Find(entry.value));
    }
}

// @func 0x00276978 CombatComponent::AttackSlot
uint8_t CombatComponent::AttackSlot(uint32_t kind) const
{
    static const uint8_t kSlots[8] = {0xFF, 0, 1, 0, 2, 0, 1, 0};
    static const uint8_t kMode2Slots[8] = {0xFF, 3, 4, 3, 5, 3, 4, 3};
    constexpr int kMovement_Mode2 = 2;
    if (owner && (owner->typeBits[0] & kCharacterTypeBit)) {
        entity::EntityComponent* physics = owner->GetComponent00();
        if (physics && entity::PhysicsCompMovementMode(physics) == kMovement_Mode2)
            return kMode2Slots[kind];
    }
    return kSlots[kind];
}



// @func 0x00274AC0 CombatComponent::~CombatComponent
// @func 0x00274C94 CombatComponent::~CombatComponent (deleting)
CombatComponent::~CombatComponent()
{
    if (script) {
        script->SetRemoveWhenFinished(true);
        script = nullptr;
    }
    audio::StopVoice(voice, true);
}

// @func 0x00274EB0 CombatComponent::PlayScript
ape::ApeAnimScriptInstance* CombatComponent::PlayScript(uint32_t scriptHash, bool restart)
{
    constexpr uint32_t kScriptState_End = 0x00010CBBu;   // "End"
    if (script && (scriptHash != 0 || restart)) {
        script->SetState(kScriptState_End);
        script->SetRemoveWhenFinished(true);
        script = nullptr;
    }
    if (scriptHash == 0)
        return script;
    script = owner->StartScript(scriptHash, 0, true);
    if (!script)
        return nullptr;
    constexpr uint32_t kVar_CollisionGroup = 0x25431D90u;   // NOTE: variable name not known
    ape::ApeAnimScriptVar* var = script->FindVar(kVar_CollisionGroup);
    if (var && var->GetType() == ape::AnimScriptVarType::Int) {
        if (entity::EntityComponent* physics = owner->GetComponent00())
            static_cast<ape::ApeAnimScriptIntVar*>(var)->SetInt(int32_t(PhysicsComponentFilterInfo(physics) >> 16));
    }
    script->SetRemoveWhenFinished(false);
    script->Update(0.0167f);
    return script;
}

// @func 0x00279414 CombatComponent::Rumble
void CombatComponent::Rumble(float strength, float duration) const
{
    constexpr uint32_t kType_Character = 0x08;
    constexpr uint64_t kClass_Player = 1;
    if (!owner || !(owner->typeBits[0] & kType_Character) || !(owner->classBits & kClass_Player))
        return;
    const uint8_t pad = g_game->players[owner->PlayerSlot()].padIndex;
    if (pad < kLocalPlayerCount)   // NOTE: the console indexes the pad table unchecked
        GetAppRuntime().players[pad].Rumble(strength, duration);
}

} // namespace components
} // namespace sly

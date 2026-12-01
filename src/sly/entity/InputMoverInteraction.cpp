// openTIT - Input mover: the end of an interaction (0x001DB784; see
// ActorVariants.h).
#include "sly/entity/ActorVariants.h"

#include "ape/anim/ApeAnimScript.h"
#include "sly/entity/ActorDefs.h"
#include "sly/entity/CharacterHooks.h"
#include "sly/entity/GameEntityHooks.h"
#include "sly/game/hud/HudManager.h"

namespace sly {
namespace entity {

namespace {
// Script states of the mover. NOTE: names unknown.
constexpr uint32_t kScript_Released = 0xA2334D4Fu;
constexpr uint32_t kScript_Held = 0x04A4252Fu;
constexpr uint32_t kScript_LetGo = 0x7FB3B232u;
constexpr int kState_Released = 5;
constexpr uint32_t kDefFlag_UserCarriesMover = 1u << 26;
} // namespace

// @func 0x001DB784 ActorB17990::InteractionEnd
void ActorB17990::InteractionEnd(bool completed)
{
    const auto* moverDef = static_cast<const ActorB17990Def*>(def);
    EntityComponent* interaction = EntityInteraction(this);
    if (Entity* user = InteractionUser(interaction)) {
        if (moverDef->moverFlags & kDefFlag_UserCarriesMover)
            DetachChild(user);
        else
            user->DetachChild(this);
        EntityComponent* userComponent = user->GetComponent0D();
        flags25C = (flags25C & ~0x10000000u) | (userComponent->enabled ? 0x10000000u : 0u);
        userComponent->SetOption(false);
    }
    if (EntityGetState(this, 0) < kState_Released) {
        EntitySetState(this, 0, kState_Released);
        if (scriptState != kScript_Released) {
            if (animScript) {
                if (scriptState == kScript_Held)
                    animScript->SetStateAndUpdate(kScript_LetGo);
                animScript->SetStateAndUpdate(kScript_Released);
            }
            scriptState = kScript_Released;
        }
        flags25C = (flags25C & ~0x08000000u) | (completed ? 0x08000000u : 0u);
    }
    hud::ShowByName(moverDef->field_1E8, true, false, false);
    InteractionClearFlag20(interaction);
}

} // namespace entity
} // namespace sly

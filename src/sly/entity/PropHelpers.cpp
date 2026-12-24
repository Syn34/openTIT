// openTIT - Small helpers of the prop and target classes (PropEntities.h).
#include "sly/entity/PropEntities.h"

#include "sly/entity/Awards.h"
#include "sly/game/SlyGame.h"
#include "sly/gameplay/MinigameClasses.h"

namespace sly {
namespace entity {

// @func 0x001882F8 MinigameFlagFigureHit
// The System Cracker game (the only one with flags1C bit 8) copies the
// level's effect settings into its layer views again after a figure was hit.
// NOTE: name from the caller (SystemCrackerShip slot 96).
void MinigameFlagFigureHit()
{
    gameplay::Minigame* minigame = g_game->minigame;
    if (minigame && (minigame->flags1C & 0x100u))
        static_cast<gameplay::SystemCrackerGame*>(minigame)->levelEffectsPending = true;
}

// @func 0x00175CF0 CompoundEntity::FinishMinigame
// NOTE: Damage clears the minigame's byte +0x105 when the Bentley's health
// runs out; the test here reads as given.
void CompoundEntity::FinishMinigame()
{
    if (propState == 16)
        return;
    propState = 16;
    if (gameplay::Minigame* minigame = g_game->minigame) {
        if (minigame->flags1C & 0x20u) {
            if (!minigame->field_105)
                AwardTrophyByName(0xB2308356u);
            minigame->field_105 = 0;
        }
    }
    g_game->progress.field_158 = 0;
}

} // namespace entity
} // namespace sly

// openTIT - CompoundEntity (Bentley) POW meter refresh (0x0016BA60; see
// PropEntities.h).
#include "sly/entity/PropEntities.h"

#include "ape/anim/ApeAnimScript.h"
#include "ape/world/ApeObj.h"
#include "sly/game/SlyGame.h"
#include "sly/game/hud/HudManager.h"
#include "sly/game/hud/HudMeter.h"

namespace sly {
namespace entity {

namespace {
// The POW scripts per part level (table 0x00F6495C: 0x1F247ABD and on).
constexpr uint32_t kPowScriptBase = 0x1F247ABDu;

void PlayPowScript(uint32_t level)
{
    if (ape::ApeAnimScriptInstance* script = ape::ApeAnimScriptInstance::Create(kPowScriptBase + level)) {
        script->Update(1.0f / 60.0f);
        script->SetRemoveWhenFinished(true);
    }
}
} // namespace

// @func 0x0016BA60 CompoundEntity::RefreshPowMeter
void CompoundEntity::RefreshPowMeter()
{
    hud::HudObject* meter = hud::Hud().powMeter;
    if (!meter)
        return;
    if (!meter->object || !meter->object->IsVisible()) {
        meter->SetActive(true);
        PlayPowScript(partLevel);
        meter->SetActive(false);
    } else {
        PlayPowScript(partLevel);
        static_cast<hud::HudPowMeter*>(meter)->SetPipCount(powPips);
    }
    if (g_game && g_game->menu != 0)
        meter->SetActive(false);
}

} // namespace entity
} // namespace sly

// openTIT - AlterEgoEntity: its two anim script slots (0x00177078-0x0017A2C8;
// see PropEntities.h).
#include "sly/entity/PropEntities.h"

#include "ape/anim/ApeAnimScript.h"
#include "sly/entity/GameEntityHooks.h"

namespace sly {
namespace entity {

namespace {
// Ends the instance in `slot` and starts the named director script there.
void ReplaceSlotScript(AlterEgoEntity* entity, void*& slot, uint32_t scriptName)
{
    if (slot)
        OrphanAndReleaseAnimScript(slot);
    slot = nullptr;
    ape::ApeAnimScriptInstance* script = entity->StartScript(scriptName, 0, true);
    slot = script;
    if (script)
        script->SetRemoveWhenFinished(false);
}
} // namespace

// @func 0x00177078 AlterEgoEntity::PlayScript1A0
void AlterEgoEntity::PlayScript1A0(uint32_t scriptName)
{
    ReplaceSlotScript(this, animScript1A0, scriptName);
}

// @func 0x001771DC AlterEgoEntity::PlayScript1A4
void AlterEgoEntity::PlayScript1A4(uint32_t scriptName)
{
    ReplaceSlotScript(this, animScript1A4, scriptName);
}

// @func 0x0017A2C8 AlterEgoEntity::ScriptHasEvent
bool AlterEgoEntity::ScriptHasEvent(uint32_t eventName, const void* script) const
{
    const auto* instance = static_cast<const ape::ApeAnimScriptInstance*>(script);
    if (!instance || !instance->GetScript())
        return false;
    ape::AnimScriptEventMap* events = instance->GetScript()->GetEvents();
    return events && events->Find(eventName) != nullptr;
}

} // namespace entity
} // namespace sly

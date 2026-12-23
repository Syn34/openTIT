// openTIT - ScriptedEntity::ShowMessages (0x000E1288; see ScriptedEntity.h).
#include "sly/entity/ScriptedEntity.h"
#include "ape/core/ApeString.h"

#include "ape/anim/ApeAnimScript.h"
#include "sly/entity/EntityHooks.h"
#include "sly/game/Upgrades.h"
#include "sly/gameplay/SequenceCommands2.h"

namespace sly {
namespace entity {

namespace {
constexpr uint32_t kScriptState_Message = ape::NameHash("Start");
constexpr uint32_t kState_PlacementValues = 0x00040000;  // state bit 18
constexpr uint32_t kState_RemoveScripts = 0x80000000u;   // state bit 31
} // namespace

// @func 0x000E1288 ScriptedEntity::ShowMessages
void ScriptedEntity::ShowMessages(const std::vector<TextField>& texts, ape::ApeAnimScriptInstance* caller)
{
    if (!script)
        return;
    ape::ApeAnimScriptInstance* instance = StartScript(script, 0, true);
    if (!instance)
        return;
    if ((stateFlags & kState_PlacementValues) && object)
        ApplyPlacementToScript(instance, object);
    gameplay::AnimScriptBindVariables(instance, texts, caller, false, false);
    instance->SetRemoveWhenFinished((stateFlags & kState_RemoveScripts) != 0);
    instance->SetStateAndUpdate(kScriptState_Message);
}

} // namespace entity
} // namespace sly

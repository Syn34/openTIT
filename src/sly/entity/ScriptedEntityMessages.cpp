// openTIT - ScriptedEntity::ShowMessages (0x000E1288; see ScriptedEntity.h).
#include "sly/entity/ScriptedEntity.h"

#include "ape/anim/ApeAnimScript.h"
#include "sly/entity/EntityHooks.h"
#include "sly/game/Upgrades.h"
#include "sly/gameplay/SequenceCommands2.h"

namespace sly {
namespace entity {

namespace {
constexpr uint32_t kScriptState_Message = 0x04B8CC42u;   // NOTE: name unknown
constexpr uint32_t kState_PlacementValues = 0x00040000;  // state bit 18
constexpr uint32_t kState_RemoveScripts = 0x80000000u;   // state bit 31
} // namespace

// @func 0x000E1288 ScriptedEntity::ShowMessages
// NOTE: the console hands the calling script instance to the variable
// binding (0x0049FCC0) as its parameter; the port's binding takes a word, so
// 0 is passed.
void ScriptedEntity::ShowMessages(const std::vector<TextField>& texts, ape::ApeAnimScriptInstance* caller)
{
    (void)caller;
    if (!script)
        return;
    ape::ApeAnimScriptInstance* instance = StartScript(script, 0, true);
    if (!instance)
        return;
    if ((stateFlags & kState_PlacementValues) && object)
        ApplyPlacementToScript(instance, object);
    gameplay::AnimScriptBindVariables(instance, texts, 0, false, false);
    instance->SetRemoveWhenFinished((stateFlags & kState_RemoveScripts) != 0);
    instance->SetStateAndUpdate(kScriptState_Message);
}

} // namespace entity
} // namespace sly

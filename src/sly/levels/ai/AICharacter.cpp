// openTIT - AI driven character and definition.
#include "sly/levels/ai/AICharacter.h"

#include "sly/levels/ai/AIController.h"

#include "ape/world/ApeInstances.h"

namespace sly {
namespace levels {
namespace ai {

// @func 0x0001CD40 AICharacter::GetComponent0D
entity::EntityComponent* AICharacter::GetComponent0D()
{
    if (entity::EntityComponent* comp = GetComponent(entity::kComp_0D))
        return comp;
    return GetComponent(0x30);
}

// @func 0x0001CB78 AICharacter::SetActive
void AICharacter::SetActive(bool active)
{
    if (entity::EntityComponent* ai = GetComponent0D())
        ai->SetOption(!active);
    entity::Character::SetActive(active);
}

// @func 0x0001BF4C AICharacterDef::~AICharacterDef
// @func 0x0001BF7C AICharacterDef::~AICharacterDef (deleting)
AICharacterDef::~AICharacterDef() = default;

namespace {
// TODO(0x0001CDA4 AI highlight draw callback): draws the object tinted with
// the highlight colour (console global 0x01164CA0) through 0x00572420, and
// removes itself while that colour is fully transparent.
void DrawAIHighlight(ape::world::ApeRenderObj* object, void* entity)
{
    (void)object;
    (void)entity;
}
} // namespace

// @func 0x0001CC30 SetAIHighlight
void SetAIHighlight(entity::Entity* entity, bool on, bool recurse)
{
    auto* object = static_cast<ape::world::ApeRenderObj*>(entity->object);
    if (!object)
        return;
    if (on)
        object->SetRenderCallback(0, &DrawAIHighlight, entity, recurse);
    else
        object->SetRenderCallback(0, nullptr, nullptr, recurse);
}

// @func 0x0001CCA8 SignalAIControllerOn
void SignalAIControllerOn(entity::Entity* entity)
{
    if (auto* controller = dynamic_cast<AIController*>(entity->listener))
        controller->OnEvent(1);
}

// @func 0x0001CCF4 SignalAIControllerOff
void SignalAIControllerOff(entity::Entity* entity)
{
    if (auto* controller = dynamic_cast<AIController*>(entity->listener))
        controller->OnEvent(0);
}

} // namespace ai
} // namespace levels
} // namespace sly

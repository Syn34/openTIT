// openTIT - Access to an entity's layered state machine.
//
// Every entity is a gameplay::StateMachine (the engine's game object base,
// vtable 0x00B219D0): the instance description gives the number of layers
// and the bytes of state data per layer. Gameplay code reads and changes the
// states through the virtual slots 7 (SetState) and 8 (GetState) at the call
// site; these helpers are those calls, guarded against entities that have no
// such layer.
#include "sly/entity/CharacterHooks.h"
#include "sly/entity/Entity.h"
#include "sly/entity/GameEntityHooks.h"

namespace sly {
namespace entity {

int EntityGetState(const Entity* entity, int layer)
{
    if (!entity || layer < 0 || uint32_t(layer) >= entity->LayerCount())
        return gameplay::StateMachine::kNoState;
    return entity->GetState(uint32_t(layer));
}

void EntitySetState(Entity* entity, int layer, int state)
{
    if (!entity || layer < 0 || uint32_t(layer) >= entity->LayerCount())
        return;
    entity->SetState(uint32_t(layer), state);
}

float EntityStateTime(Entity* entity, uint32_t layer)
{
    return entity ? entity->TimeInState(layer) : 0.0f;
}

void EntitySetStateTime(Entity* entity, uint32_t layer, float time)
{
    if (entity)
        entity->SetTimeInState(layer, time);
}

uint8_t* EntityStateData(Entity* entity, int layer)
{
    if (!entity || layer < 0)
        return nullptr;
    return entity->StateData(uint32_t(layer));
}

} // namespace entity
} // namespace sly

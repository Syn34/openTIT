// openTIT - Per-frame updates of the smaller sound actor classes
// (0x001C0000-0x001D0000; see ActorEntities.h).
#include "sly/entity/ActorEntities.h"

#include "sly/entity/ActorDefs.h"
#include "sly/entity/ActorHooks.h"
#include "sly/entity/EntityHooks.h"
#include "sly/game/GameMath.h"
#include "sly/objects/ObjectsHooks.h"

namespace sly {
namespace entity {

namespace {
constexpr uint32_t kGameEvent_SlotReached = 0x0B;   // GameEvent kind 0x0B (0x0046528C)
} // namespace

// @func 0x001C111C SoundActorB168E0::Update
bool SoundActorB168E0::Update(float dt)
{
    if (!SoundActor::Update(dt))
        return false;
    if (flags240 & 0x04) {
        const uint32_t name = static_cast<const SoundActorB168E0Def*>(def)->field_194;
        if (animScript)
            if (void* fromScript = ScriptVarSplineInstance(animScript, name))
                targetSpline = fromScript;
        if (!targetSpline)
            targetSpline = FindSplineInHierarchy(object, name);
        if (!targetSpline)
            targetSpline = objects::FindSplineDef(name);
        flags240 &= ~0x04;
    }
    if (!(flags240 & 0x10) && (flags240 & 0x80) && field_234 != -1) {
        if (flags240 & 0x40)
            flags240 |= 0x10;
        GameWorldPostEntityEvent(uint8_t(field_234), kGameEvent_SlotReached, this);
        flags240 &= ~0x80;
    }
    return true;
}

} // namespace entity
} // namespace sly

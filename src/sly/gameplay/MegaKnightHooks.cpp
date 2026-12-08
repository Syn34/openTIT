// openTIT - Mega knight hooks (TODO stubs, see MegaKnightHooks.h).
#include "sly/entity/Entity.h"
#include "sly/gameplay/MegaKnightHooks.h"
#include "sly/components/RadarComponent.h"
#include "sly/components/AnimComponent.h"
#include "sly/entity/EntityHooks.h"
#include "sly/entity/CharacterHooks.h"
#include "sly/game/GameMessages.h"

namespace sly {
namespace gameplay {

void MKPlayClip(entity::Entity* entity, uint32_t clip, float speed, float blend, bool loop)
{
    auto* anim = static_cast<components::AnimComponent*>(entity->GetCharacterComponent());
    if (anim)
        anim->PlayAnim(speed, blend, 0.0f, 0.0f, clip, 0, loop, -1);
}
bool MKClipDone(entity::Entity* entity)
{
    const auto* anim = static_cast<const components::AnimComponent*>(entity->GetCharacterComponent());
    return !anim || anim->IsDone(0, false);
}
bool MKRopeHeld(entity::Entity*) { return false; }
void MKRopeReset(entity::Entity*) {}
void MKRopeRelease(entity::Entity*) {}
void MKSetInteractionState(entity::Entity* entity, int state)
{
    auto* comp = static_cast<entity::InteractionComponent*>(entity->GetComponent(entity::kComp_Interaction));
    if (comp)
        comp->SetState(state);
}
entity::Entity* MKPlayerCharacter()
{
    entity::Entity* player = entity::PlayerEntity(0);
    return (player && player->HasTypeBit(3)) ? player : nullptr;
}
void MKAddTargetMarker(entity::Entity* player, entity::Entity* target, const ape::Vec3& offset)
{
    components::RadarComponent* radar = components::EntityRadar(player);
    goals::GoalMarker* marker = radar ? radar->AddMarker() : nullptr;
    if (!marker)
        return;
    marker->entity = target;
    marker->field_28 = 0x7DDC7E2Du;  // NOTE: marker definition, name unknown
    marker->kind = 1;
    marker->position[0] = offset.x;
    marker->position[1] = offset.y;
    marker->position[2] = offset.z;
    marker->flags78 &= ~(components::kMarkerOpt27 | components::kMarkerOpt25);
    marker->flags78 |= components::kMarkerOpt28 | components::kMarkerOpt26 | components::kMarkerOpt23;
}
void MKRemoveTargetMarker(entity::Entity* player, entity::Entity* target)
{
    if (components::RadarComponent* radar = components::EntityRadar(player))
        radar->RemoveMarker(target);
}
ape::ApeRefCounted* MKEntityScriptObject(entity::Entity*) { return nullptr; }
ape::world::ApeObj* MKGeometryObject(uint32_t) { return nullptr; }
ape::ApeRefCounted* MKObjectScriptRef(ape::world::ApeObj*) { return nullptr; }

} // namespace gameplay
} // namespace sly

namespace sly {
namespace gameplay {
ape::world::ApeSplineInstance* MKFindSplineInstance(uint32_t) { return nullptr; }
void MKQueueSequence(uint32_t) {}
} // namespace gameplay
} // namespace sly

namespace sly {
namespace gameplay {
void MKPlayerBeginFinishingMove(entity::Entity*) {}
void MKQueueSequenceBound(uint32_t, const MKSequenceBinding*, size_t) {}
bool MKFrameFrozen() { return false; }
bool MKSequenceQueued(uint32_t) { return false; }
entity::GameCamera* MKGameCamera() { return nullptr; }
void MKRippleKnock(entity::Entity*) {}
void MKCameraRemoveMode(entity::GameCamera*, void*) {}
void MKClearPlayerTargetingFlag(entity::Entity*) {}
void MKSetPlayerTargetingFlag(entity::Entity*) {}
void MKClearCharacterHooks(entity::Entity* boss)
{
    entity::CharacterCompSetPoseHook(boss->GetCharacterComponent(), nullptr, nullptr);
}
void MKStopListening(entity::Entity* boss) { UnregisterListener(boss, true); }
} // namespace gameplay
} // namespace sly

namespace sly {
namespace gameplay {
// TODO(world objects): spawn point instances are not modelled.
ape::Matrix34 MKSpawnPointTransform(const Spawner*)
{
    return ape::Matrix34{{1.0f, 0.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 1.0f, 0.0f},
                         {0.0f, 0.0f, 0.0f, 0.0f}};
}

bool MKListenerTakesBeamHits(entity::Entity* target)
{
    return target && target->listener && entity::ListenerSlot32(target->listener);
}
} // namespace gameplay
} // namespace sly

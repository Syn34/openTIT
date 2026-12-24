// openTIT - What the mega knight asks of other systems (see MegaKnightHooks.h).
#include "sly/entity/Entity.h"
#include "ape/core/ApeString.h"
#include "sly/gameplay/MegaKnightHooks.h"
#include "sly/components/RadarComponent.h"
#include "sly/components/AnimComponent.h"
#include "sly/entity/EntityHooks.h"
#include "sly/entity/CharacterHooks.h"
#include "sly/game/GameMessages.h"
#include "sly/game/SlyGame.h"
#include "sly/game/SpawnManager.h"
#include "sly/game/Upgrades.h"
#include "sly/entity/ActorEntities.h"
#include "sly/entity/GameCamera.h"
#include "sly/entity/GameEntityHooks.h"
#include "sly/entity/PropEntities.h"
#include "sly/entity/WorldObjectView.h"
#include "ape/world/ApeInstances.h"

#include <vector>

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
bool MKRopeHeld(entity::Entity* rope) { return static_cast<entity::TargetRangeActor*>(rope)->RopeShown(); }
void MKRopeReset(entity::Entity* rope) { static_cast<entity::TargetRangeActor*>(rope)->PutAwayProps(); }
void MKRopeRelease(entity::Entity* rope) { static_cast<entity::TargetRangeActor*>(rope)->ReleaseAllOwned(); }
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
    marker->field_28 = ape::NameHash("SlyGoalMarker");  // NOTE: marker definition, name unknown
    marker->kind = 1;
    marker->position[0] = offset.x;
    marker->position[1] = offset.y;
    marker->position[2] = offset.z;
    marker->flags78 &= ~(components::kMarkerHidden | components::kMarkerNoArrow);
    marker->flags78 |= components::kMarkerAlwaysShown | components::kMarkerNoFooter | components::kMarkerArrowAlwaysShown;
}
void MKRemoveTargetMarker(entity::Entity* player, entity::Entity* target)
{
    if (components::RadarComponent* radar = components::EntityRadar(player))
        radar->RemoveMarker(target);
}
ape::ApeRefCounted* MKEntityScriptObject(entity::Entity* entity) { return entity ? entity->object : nullptr; }
ape::world::ApeObj* MKGeometryObject(uint32_t geomName)
{
    constexpr uint32_t kCloneAll = 7;   // NOTE: ApeCloneFlags the console passes
    if (ape::world::ApeObj* placed = ape::world::FindGeomInstance(geomName))
        return placed->Clone(kCloneAll);
    ape::world::ApeDef* def = ape::world::FindDef(geomName, ape::world::kObjType_GeomDef);
    return def ? ape::world::CreateGeomInstance(def, false) : nullptr;
}
ape::ApeRefCounted* MKObjectScriptRef(ape::world::ApeObj* object) { return object; }

ape::world::ApeSplineInstance* MKFindSplineInstance(uint32_t nameHash)
{
    return static_cast<ape::world::ApeSplineInstance*>(
        ape::world::FindObject(nameHash, ape::world::kObjType_SplineInstance));
}
void MKQueueSequenceBound(uint32_t name, const MKSequenceBinding* bindings, size_t count)
{
    std::vector<TextField> fields;
    for (size_t i = 0; i < count; ++i)
        AddUIntBinding(fields, bindings[i].variable, bindings[i].value);
    if (g_game)
        g_game->QueueCutscene(name, 0, false, fields.data(), fields.size(), 0, nullptr, false, false, false);
}
void MKQueueSequence(uint32_t name) { MKQueueSequenceBound(name, nullptr, 0); }
bool MKFrameFrozen() { return entity::IsGameTimeFrozen(); }
bool MKSequenceQueued(uint32_t name) { return g_game && g_game->IsSequenceQueued(name); }
entity::GameCamera* MKGameCamera() { return entity::MainGameCamera(); }
void MKRippleKnock(entity::Entity* entity, const ape::Vec3& impulse)
{
    static_cast<entity::ItemBase*>(entity)->ApplyPointImpulse(impulse, entity->transform.translation);
}
void MKCameraRemoveMode(entity::GameCamera* camera, void* mode)
{
    auto* held = static_cast<entity::GameCamera::CameraMode*>(mode);
    if (camera && camera->HasMode(held))
        camera->RemoveMode(-1.0f, held);
}
void MKClearPlayerTargetingFlag(entity::Entity* player)
{
    if (components::RadarComponent* radar = components::EntityRadar(player))
        radar->flag922_3 = false;
}
void MKSetPlayerTargetingFlag(entity::Entity* player)
{
    if (components::RadarComponent* radar = components::EntityRadar(player))
        radar->flag922_3 = true;
}
void MKClearCharacterHooks(entity::Entity* boss)
{
    entity::CharacterCompSetPoseHook(boss->GetCharacterComponent(), nullptr, nullptr);
}
void MKStopListening(entity::Entity* boss) { UnregisterListener(boss, true); }
ape::Matrix34 MKSpawnPointTransform(const Spawner* spawner)
{
    const ape::world::ApeObj* point = AsSceneObject(spawner->spawnPoint);
    return point ? point->GetLocal() : ape::world::kWorldIdentity;
}

bool MKListenerTakesBeamHits(entity::Entity* target)
{
    return target && target->listener && entity::ListenerSlot32(target->listener);
}
} // namespace gameplay
} // namespace sly

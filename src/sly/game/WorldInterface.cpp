// openTIT - World-object API used by the game shell (WorldInterface.h):
// placed level objects are Ape scene objects, spawned ones game entities.
#include "sly/game/WorldInterface.h"

#include "ape/world/ApeDef.h"
#include "ape/world/ApeObj.h"
#include "agl/AglRenderTarget.h"
#include "sly/anim/AnimController.h"
#include "sly/entity/Entity.h"
#include "sly/entity/WorldObjectView.h"
#include "sly/game/ObjectHelpers.h"
#include "sly/game/SlyGame.h"
#include "sly/gameplay/Minigame.h"
#include "sly/levels/ai/AIController.h"

namespace sly {

const char* WorldObjectName(const WorldObject* object) { return object ? AsSceneObject(object)->GetName() : ""; }

// Inlined accessor of the original (e.g. 0x0077CF70 reads spawnPoint->+0xCC):
// the name hash stored in the scene object.
uint32_t WorldObjectKey(const WorldObject* object) { return object ? AsSceneObject(object)->GetNameHash() : 0; }

WorldObject* WorldObjectParent(const WorldObject* object)
{
    return object ? ToWorldObject(AsSceneObject(object)->GetParent()) : nullptr;
}
bool WorldObjectIsGroup(const WorldObject* object)
{
    return object && AsSceneObject(object)->GetType() == ape::world::kObjType_PointInstance;
}

// Name hash of a game entity (Entity +0xA8), inlined in the original.
uint32_t WorldObjectNameHash(const WorldObject* object) { return object ? AsEntity(object)->nameHash : 0; }
ape::Vec3 InstancePosition(const WorldObject* instance)
{
    return instance ? AsSceneObject(instance)->GetWorldPosition() : ape::Vec3{};
}
ape::Matrix34 InstanceTransform(const WorldObject* instance)
{
    return instance ? AsSceneObject(instance)->GetWorld() : ape::world::kWorldIdentity;
}
ape::Vec3 CharacterPosition(const WorldObject* character)
{
    return character ? AsEntity(character)->Position() : ape::Vec3{};
}

bool SpawnedIsAlive(const WorldObject* object) { return object && AsEntity(object)->IsAlive(); }
bool SpawnedIsPersistent(const WorldObject* object)
{
    return object && (AsEntity(object)->flags & entity::kEnt_00000001) != 0;
}
void SpawnedKill(WorldObject* object) { AsEntity(object)->SetVisible(false, true, true, true); }
void SpawnedRelease(WorldObject* object) { AsEntity(object)->Release(true); }

WorldObject* FindLevelInstance(uint32_t nameHash)
{
    return ToWorldObject(ape::world::FindObject(nameHash, ape::world::kObjType_PointInstance));
}
void ChildPointNameHashes(const WorldObject* object, std::vector<uint32_t>& out)
{
    if (!object)
        return;
    for (const ape::world::ApeObj* child = AsSceneObject(object)->GetFirstChild(); child;
         child = child->GetNextSibling())
        if (child->GetType() == ape::world::kObjType_PointInstance)
            out.push_back(child->GetNameHash());
}

bool IsPointInCameraView(const ape::Vec3& point)
{
    if (!g_game || !g_game->mainView)
        return false;
    // Normalised screen position (0..1), clip z and w.
    float screen[4];
    g_game->mainView->WorldToScreen(screen, point);
    return screen[3] > 0.0f && screen[0] >= 0.0f && screen[0] <= 1.0f && screen[1] >= 0.0f && screen[1] <= 1.0f;
}
bool SpawnGateAllows() { return !g_game || !g_game->minigame || g_game->minigame->AllowsSpawning(); }

bool SpawnedListenerQuery(const WorldObject* object, int slot)
{
    auto* controller = object ? dynamic_cast<levels::ai::AIController*>(AsEntity(object)->listener) : nullptr;
    if (!controller)
        return false;
    switch (slot) {
    case 31: return controller->IsAlly();
    case 34: return controller->IsBoss();
    case 35: return controller->HasNoSpawnClip();
    default: return false;
    }
}
void SpawnedDisableCulling(WorldObject* object)
{
    if (auto* controller = static_cast<anim::AnimController*>(AsEntity(object)->animController)) {
        controller->flags |= anim::AnimController::kFlag_AlwaysAnimate;
        controller->flags &= uint16_t(~anim::AnimController::kFlag_DistanceLod);
    }
}

} // namespace sly

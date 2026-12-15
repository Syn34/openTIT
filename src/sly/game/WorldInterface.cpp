// openTIT - TODO stubs for the world-object API used by the game shell.
// Each returns the value the original produces for a missing object.
#include "sly/game/WorldInterface.h"

#include "ape/world/ApeObj.h"
#include "sly/entity/Entity.h"

namespace sly {

namespace {
// Placed level objects (spawn points, groups, instances) are Ape scene objects.
const ape::world::ApeObj* AsApeObj(const WorldObject* object)
{
    return reinterpret_cast<const ape::world::ApeObj*>(object);
}
} // namespace

const char* WorldObjectName(const WorldObject* object) { (void)object; return ""; }

// Inlined accessor of the original (e.g. 0x0077CF70 reads spawnPoint->+0xCC):
// the name hash stored in the scene object.
uint32_t WorldObjectKey(const WorldObject* object)
{
    return object ? AsApeObj(object)->GetNameHash() : 0;
}

WorldObject* WorldObjectParent(const WorldObject* object)
{
    if (!object)
        return nullptr;
    return reinterpret_cast<WorldObject*>(AsApeObj(object)->GetParent());
}
bool WorldObjectIsGroup(const WorldObject* object) { (void)object; return false; }

// Name hash of a game entity (Entity +0xA8), inlined in the original.
uint32_t WorldObjectNameHash(const WorldObject* object)
{
    return object ? reinterpret_cast<const entity::Entity*>(object)->nameHash : 0;
}
ape::Vec3 InstancePosition(const WorldObject* instance) { (void)instance; return ape::Vec3{}; }
ape::Matrix34 InstanceTransform(const WorldObject* instance)
{
    ape::Matrix34 m{};
    m.xAxis.x = m.yAxis.y = m.zAxis.z = 1.0f;
    m.translation = InstancePosition(instance);
    return m;
}
ape::Vec3 CharacterPosition(const WorldObject* character) { (void)character; return ape::Vec3{}; }

bool SpawnedIsAlive(const WorldObject* object) { (void)object; return false; }
bool SpawnedIsPersistent(const WorldObject* object) { (void)object; return false; }
void SpawnedKill(WorldObject* object) { (void)object; }
void SpawnedRelease(WorldObject* object) { (void)object; }

WorldObject* FindLevelInstance(uint32_t nameHash) { (void)nameHash; return nullptr; }
void ChildPointNameHashes(const WorldObject* object, std::vector<uint32_t>& out) { (void)object; (void)out; }

bool IsPointInCameraView(const ape::Vec3& point) { (void)point; return false; }
bool SpawnGateAllows() { return true; }

// TODO: the listener classes' slots 31/34/35 and the animation node flags
// are not reconstructed.
bool SpawnedListenerQuery(const WorldObject* object, int slot) { (void)object; (void)slot; return false; }
void SpawnedDisableCulling(WorldObject* object) { (void)object; }

} // namespace sly

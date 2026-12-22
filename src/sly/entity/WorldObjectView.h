// openTIT - sly::WorldObject as the class it really is.
//
// The script, sequencer and spawner code passes game objects around as opaque
// sly::WorldObject pointers. Such a pointer is either a game entity
// (entity::Entity) or a placed level object (ape::world::ApeObj: point and
// camera instances, group objects); the function taking it knows which.
#pragma once

#include "ape/memory/ApeRefCounted.h"
#include "ape/world/ApeObj.h"
#include "sly/entity/Entity.h"

namespace sly {

class WorldObject;

inline entity::Entity* AsEntity(WorldObject* object) { return reinterpret_cast<entity::Entity*>(object); }
inline const entity::Entity* AsEntity(const WorldObject* object)
{
    return reinterpret_cast<const entity::Entity*>(object);
}
inline WorldObject* ToWorldObject(entity::Entity* entity) { return reinterpret_cast<WorldObject*>(entity); }

inline ape::world::ApeObj* AsSceneObject(WorldObject* object)
{
    return reinterpret_cast<ape::world::ApeObj*>(object);
}
inline const ape::world::ApeObj* AsSceneObject(const WorldObject* object)
{
    return reinterpret_cast<const ape::world::ApeObj*>(object);
}
inline WorldObject* ToWorldObject(ape::world::ApeObj* object) { return reinterpret_cast<WorldObject*>(object); }

// The world object behind an anim script reference (null for other objects).
inline ape::world::ApeObj* AsSceneObject(ape::ApeRefCounted* object)
{
    return dynamic_cast<ape::world::ApeObj*>(object);
}
inline const ape::world::ApeObj* AsSceneObject(const ape::ApeRefCounted* object)
{
    return dynamic_cast<const ape::world::ApeObj*>(object);
}

} // namespace sly

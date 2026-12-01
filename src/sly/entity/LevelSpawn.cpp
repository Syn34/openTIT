// openTIT - Entities spawned when a level has loaded (0x000D4D30, 0x000D49BC).
#include "sly/entity/EntityDef.h"

#include "ape/core/ApeString.h"
#include "sly/entity/Entity.h"
#include "sly/entity/SoundEntity.h"
#include "sly/objects/ObjectsHooks.h"
#include "sly/objects/Trigger.h"
#include "sly/physics/PhysicsWorld.h"
#include "ape/sys/ApeGeometry.h"
#include "ape/world/ApeBase.h"
#include "ape/world/ApeDef.h"
#include "ape/world/ApeInstances.h"
#include "ape/world/ApeObj.h"

#include <cstring>

namespace sly {
namespace entity {

namespace {

constexpr uint32_t kDefFlag_Disabled = 0x80000000u;   // EntityDef::flags bit 31: never spawned
constexpr uint32_t kUserTag_Entity = 0x02235C33u;      // HashNameNoCase("pEntity")

// Spawns the entity `def` describes for a placed level object (0x000D4270).
// An object whose geometry is the "STATIC_" variant of its name (the name
// after its five-character prefix) is only hidden, unless the definition
// asks for entities anyway (kDefFlag_Desc2); an object that already belongs
// to an entity is left alone. Otherwise the object is placed with its
// normalised world transform and its scale, through the level's placement
// of the same name when there is one.
// @func 0x000D4270 SpawnObjectEntity
void SpawnObjectEntity(ape::world::ApeObj* object, EntityDef* def)
{
    const char* objectName = object->GetName();
    const char* baseName = std::strlen(objectName) >= 5 ? objectName + 5 : "";
    const uint32_t staticName = ape::HashNameNoCase(ape::TempFormat("STATIC_%s", baseName));
    if (object->GetDef()->GetNameHash() == staticName && !def->HasFlag(EntityDef::kDefFlag_Desc2)) {
        object->SetVisible(false, true);
        return;
    }
    if (reinterpret_cast<uintptr_t>(object->field_114) == kUserTag_Entity && object->field_118)
        return;   // NOTE: the console only asks for the object's name here when the entity is not attached

    ape::Matrix34 transform;
    ape::Matrix34NormalizeAxes(transform, object->GetWorld());
    EntityPlacement fresh(object->GetName(), def, object, transform, object->GetScale(), true, false, 0);
    EntityPlacement* placement = &fresh;
    if (EntityPlacement* registered = FindEntityPlacement(object->GetNameHash())) {
        registered->sourceObject = object;
        registered->transform = transform;
        registered->field_60 = object->GetScale();
        registered->def = def;
        placement = registered;
    }
    def->Spawn(placement);
}

// Definition objects that place entities: placed copies of the definition's
// geometry (or spline) whose name differs from the definition's own, unless
// the definition spawns from the master too (kDefFlag_Desc2).
bool ObjectSpawnsEntity(const ape::world::ApeObj* object, const ape::world::ApeDef* key, const EntityDef* def)
{
    return object->GetDef() == key &&
           (key->GetNameHash() != object->GetNameHash() || def->HasFlag(EntityDef::kDefFlag_Desc2));
}

// Entities for the level objects that carry a definition (0x000D46F8):
// definitions modelled on a spline spawn from their template object, then
// every geometry instance spawns the first definition of its geometry.
// @func 0x000D46F8 SpawnGeometryEntities
void SpawnGeometryEntities()
{
    const std::vector<EntityDef*> defs = SortedEntityDefs();
    // The geometry (or spline) that identifies a definition's objects.
    auto keyOf = [](const EntityDef* def, bool splinesOnly) -> ape::world::ApeDef* {
        if (def->geomDef)
            return def->geomDef;
        if (!def->templateObject)
            return nullptr;
        ape::world::ApeDef* templateDef = def->templateObject->GetDef();
        if (templateDef && splinesOnly && templateDef->GetType() != ape::world::kObjType_SplineDef)
            return nullptr;
        return templateDef;
    };
    for (EntityDef* def : defs) {
        if (!def || (def->flags & kDefFlag_Disabled))
            continue;
        ape::world::ApeDef* key = keyOf(def, true);
        if (key && def->templateObject && ObjectSpawnsEntity(def->templateObject, key, def))
            SpawnObjectEntity(def->templateObject, def);
    }

    auto& geoms = ape::ApeTListAllocator<ape::world::ApeGeomInstance>::GetAllocator();
    for (ape::ApeFreeList::Node* node = geoms.First(); node; node = node->next) {
        auto* geom = static_cast<ape::world::ApeGeomInstance*>(ape::ApeFreeList::NodeData(node));
        for (EntityDef* def : defs) {
            if (!def || (def->flags & kDefFlag_Disabled))
                continue;
            ape::world::ApeDef* key = keyOf(def, false);
            if (key && ObjectSpawnsEntity(geom, key, def)) {
                SpawnObjectEntity(geom, def);
                break;
            }
        }
    }
}

// Rope entities for the "Rope_" splines (0x000D06B0).
// TODO(0x000D06B0 SpawnRopes)
void SpawnRopes() {}

// The sound triggers set up their shapes once everything exists (0x00225E8C,
// sound trigger module).
// TODO(0x00225E8C sound trigger shape set-up)
void SetUpSoundTriggerShapes() {}

} // namespace

// Trigger definitions claim the level's phantoms whose names start with their
// object prefix: each unclaimed phantom becomes a trigger, placed by the
// level's placement of the same name when there is a trigger placement of
// that name, otherwise by a fresh one.
// @func 0x000D49BC SpawnTriggerVolumes
void SpawnTriggerVolumes()
{
    physics::World* world = physics::CurrentWorld();
    if (!world)
        return;
    for (EntityDef* def : SortedEntityDefs()) {
        if (!def || (def->flags & kDefFlag_Disabled) || !(def->classBits & kDefClass_Trigger))
            continue;
        const auto* triggerDef = static_cast<const objects::TriggerDef*>(def);
        const size_t prefixLength = std::strlen(triggerDef->objPrefix);
        // A copy: spawning may add phantoms to the world.
        const std::vector<physics::Phantom*> phantoms = world->Phantoms();
        for (physics::Phantom* phantom : phantoms) {
            const char* name = phantom->Name();
            if (!name[0] || std::strncmp(name, triggerDef->objPrefix, prefixLength) != 0)
                continue;
            if (phantom->GetProperty(objects::kVolumeProp_OwnerPtr, 0) != 0)
                continue;   // already a trigger's
            objects::TriggerVolume* volume = objects::VolumeHandle(phantom);
            const bool aabb = objects::VolumeGetType(volume) == 0;
            objects::TriggerPlacement fresh(name, def, volume, aabb, false, true, false, false, false);
            EntityPlacement* placement = &fresh;
            EntityPlacement* registered = FindEntityPlacement(ape::HashNameNoCase(name));
            if (registered && (registered->flags & EntityPlacement::kPlace_Trigger)) {
                auto* trigger = static_cast<objects::TriggerPlacement*>(registered);
                trigger->volume = volume;
                trigger->def = def;
                trigger->aabbVolume = aabb;
                // NOTE: the console also sets bit 2 of the flag byte here.
                trigger->skipOptional = true;
                placement = trigger;
            }
            def->Spawn(placement);
        }
    }
}

// @func 0x000D4D30 SpawnLevelEntities
void SpawnLevelEntities()
{
    SpawnTriggerVolumes();
    SpawnGeometryEntities();
    SpawnSoundEntities();
    SpawnRopes();
    // Deferred events carry a callback taking the target and the event.
    using Callback = void (*)(void*, uint32_t);
    const uint32_t count = DeferredEventCount();
    for (uint32_t i = 0; i < count; ++i) {
        const DeferredEntityEvent& event = DeferredEvents()[i];
        reinterpret_cast<Callback>(event.data)(event.target, event.event);
    }
    SetUpSoundTriggerShapes();
}

} // namespace entity
} // namespace sly

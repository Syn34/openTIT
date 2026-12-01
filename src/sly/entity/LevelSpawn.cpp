// openTIT - Entities spawned when a level has loaded (0x000D4D30, 0x000D49BC).
#include "sly/entity/EntityDef.h"

#include "ape/core/ApeString.h"
#include "sly/entity/Entity.h"
#include "sly/entity/SoundEntity.h"
#include "sly/objects/ObjectsHooks.h"
#include "sly/objects/Trigger.h"
#include "sly/physics/PhysicsWorld.h"

#include <cstring>

namespace sly {
namespace entity {

namespace {

constexpr uint32_t kDefFlag_Disabled = 0x80000000u;   // EntityDef::flags bit 31: never spawned

// Entities for the geometry instances that name a definition (0x000D46F8).
// TODO(0x000D46F8 / 0x000D4270): the per-instance spawn builds its placement
// with an inlined constructor not decoded yet; nothing is spawned.
void SpawnGeometryEntities() {}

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

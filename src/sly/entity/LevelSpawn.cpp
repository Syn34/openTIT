// openTIT - Entities spawned when a level has loaded (0x000D4D30, 0x000D49BC).
#include "sly/entity/EntityDef.h"

#include "ape/memory/ApeTFreeList.h"
#include "ape/world/ApeTags.h"
#include "sly/entity/ActorDefs.h"
#include "sly/entity/RopeEntity.h"
#include "sly/objects/EntityPlacements.h"

#include "ape/core/ApeString.h"
#include "sly/entity/Entity.h"
#include "sly/entity/SoundEntity.h"
#include "sly/objects/ObjectsHooks.h"
#include "sly/objects/Trigger.h"
#include "sly/objects/TriggerCamera.h"
#include "sly/objects/TriggerSound.h"
#include "sly/objects/TriggerTypes.h"
#include "sly/physics/PhysicsWorld.h"
#include "ape/sys/ApeGeometry.h"
#include "ape/world/ApeBase.h"
#include "ape/world/ApeDef.h"
#include "ape/world/ApeInstances.h"
#include "ape/world/ApeObj.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <vector>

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

constexpr uint32_t kTypeBit_Rope = 0x1000;
constexpr uint32_t kTagSet_Rope = 0x002678F2u;     // "Rope"
constexpr uint32_t kTag_Def = 0x79F40122u;
constexpr uint32_t kTag_Length = 0x85A12EE6u;      // "Length"
constexpr uint32_t kTag_Raycast = 0x65AF9A49u;     // "Raycast"
constexpr uint32_t kTag_89962D6F = 0x89962D6Fu;    // NOTE: names unknown for the next three
constexpr uint32_t kTag_A78B0427 = 0xA78B0427u;
constexpr uint32_t kTag_8B3AAEC9 = 0x8B3AAEC9u;

// Value of `key` in a packed tag table (keys sorted ascending), or null.
const uint8_t* FindTagValue(const ape::world::ApeTagData* table, uint32_t key)
{
    for (uint16_t i = 0; i < table->count; ++i) {
        if (table->keys[i] == key)
            return table->values + table->valueOffsets[i];
        if (table->keys[i] > key)
            break;
    }
    return nullptr;
}

const ape::world::ApeTagData* FindTagSet(const ape::world::ApeObj* object, uint32_t id)
{
    const ape::world::ApeTagBlock* tags = object->GetTags();
    if (!tags)
        return nullptr;
    for (int i = 0; i < ape::world::ApeTagBlock::kMaxEntries && tags->entries[i]; ++i) {
        if (tags->entries[i]->id == id)
            return tags->entries[i];
    }
    return nullptr;
}

// Position of the last "_<number>" in `name` (its length up to the '_')
// and the number, or -1.
int TrailingIndex(const char* name, int* number)
{
    for (int i = int(std::strlen(name)) - 1; i >= 0; --i) {
        if (name[i] == '_' && std::sscanf(name + i, "_%d", number) == 1)
            return i;
    }
    return -1;
}

// Rope entities for the "Rope_" points (0x000D06B0). The points are taken
// in name order; each unclaimed one starts a rope of the first rope
// definition, or the one its "Rope" tags name, with the tags' length (in
// segments of the definition), spline settings and raycast flag. A point
// named like the next one with the following number ("Rope_A_1" then
// "Rope_A_2") is the rope's end object.
// @func 0x000D06B0 SpawnRopes
void SpawnRopes()
{
    EntityDef* defaultDef = FirstEntityDefOfType(kTypeBit_Rope);
    if (!defaultDef)
        return;
    static const char kPrefix[] = "Rope_";

    std::vector<ape::world::ApeObj*> points;
    ape::ApeTListAllocator<ape::world::ApePointInstance>::GetAllocator().ForEach(
        [&points](ape::world::ApePointInstance* point) { points.push_back(point); });
    if (points.empty())
        return;
    std::sort(points.begin(), points.end(), [](ape::world::ApeObj* a, ape::world::ApeObj* b) {
        return CompareObjectNames(&a, &b) < 0;
    });

    for (size_t index = 0; index < points.size(); ++index) {
        ape::world::ApeObj* point = points[index];
        const char* name = point->GetName();
        if (std::strncmp(name, kPrefix, sizeof kPrefix - 1) != 0)
            continue;
        if (reinterpret_cast<uintptr_t>(point->field_114) == RopeEntity::kObjectTag && point->field_118)
            continue;   // already part of a rope

        // The point's "Rope" tags.
        EntityDef* def = defaultDef;
        float length = -1.0f;
        uint8_t tag89962D6F = 0, tagA78B0427 = 0, tag8B3AAEC9 = 0, raycast = 0;
        if (const ape::world::ApeTagData* tags = FindTagSet(point, kTagSet_Rope)) {
            if (const uint8_t* value = FindTagValue(tags, kTag_Def)) {
                uint32_t defName;
                std::memcpy(&defName, value, sizeof defName);
                EntityDef* named = defName ? FindEntityDef(defName) : nullptr;
                if (named && (named->typeBits & kTypeBit_Rope))
                    def = named;
                else if (defName)
                    ape::TempFormat("Dynamic Rope instance '%s': missing/bad Rope entity definition from tagging, "
                                    "using '%s'",
                                    name, defaultDef->name);
            }
            if (const uint8_t* value = FindTagValue(tags, kTag_Length))
                std::memcpy(&length, value, sizeof length);
            if (const uint8_t* value = FindTagValue(tags, kTag_89962D6F))
                tag89962D6F = *value;
            if (const uint8_t* value = FindTagValue(tags, kTag_A78B0427))
                tagA78B0427 = *value;
            if (const uint8_t* value = FindTagValue(tags, kTag_8B3AAEC9))
                tag8B3AAEC9 = *value;
            if (const uint8_t* value = FindTagValue(tags, kTag_Raycast))
                raycast = *value;
        }
        const auto* ropeDef = static_cast<const EntityDefRope*>(def);

        // NOTE: the console passes a global of the entity module (0x00B13880)
        // as field 0x28; the port passes null.
        objects::RopeInstanceDesc desc(-1.0f, -1.0f, 0, 0, name, def, point, nullptr, ape::world::kWorldIdentity,
                                       ape::world::kWorldUnitScale, false, false, true, true, false, false, false,
                                       false, 0, 0xFF, 0);
        desc.typeBits[1] |= kTypeBit_Rope;
        desc.flags |= EntityInstanceDesc::kDesc_NoObjectSync;
        desc.field_B8 = 1;
        desc.field_B9 = tag89962D6F;
        desc.field_BA = tagA78B0427;
        desc.field_BB = tag8B3AAEC9;
        desc.field_BC = raycast != 0;
        if (length >= 0.0f)
            desc.field_B4 = uint32_t(std::max(int(length / ropeDef->segmentLength + 0.5f), 1));

        // The next point in name order holds the end when it continues the
        // numbering. NOTE: the console also reads one entry past the last point.
        if (index + 1 < points.size()) {
            ape::world::ApeObj* next = points[index + 1];
            int number = 0;
            const int prefixLength = TrailingIndex(name, &number);
            int nextNumber = 0;
            if (prefixLength >= 0 && std::strncmp(next->GetName(), name, size_t(prefixLength)) == 0 &&
                std::sscanf(next->GetName() + prefixLength, "_%d", &nextNumber) == 1 && nextNumber == number + 1) {
                desc.field_B0 = next;
                const ape::Vec3& a = next->GetWorld().translation;
                const ape::Vec3& b = point->GetWorld().translation;
                const float dx = a.x - b.x, dy = a.y - b.y, dz = a.z - b.z;
                const float distance = std::sqrt(dx * dx + dy * dy + dz * dz);
                // NOTE: the span is measured in segment lengths times the
                // definition's tension.
                desc.field_B4 = uint32_t(
                    std::max(int(distance / (ropeDef->segmentLength * ropeDef->tension) + 0.5f), 1));
            }
        }

        auto* rope = new RopeEntity(desc);
        rope->OnSpawn();
    }
}

// @func 0x00225E8C SetUpSoundTriggerShapes
// The sound triggers set up their shapes once everything exists: the
// ambient sounds' volumes grow by their falloff, the zones' by their fade,
// the ambient sounds find the zone they play in (with the zones' final
// volumes), then both read their polling shapes.
void SetUpSoundTriggerShapes()
{
    ape::ApeTArray<Entity*> sounds(4);
    ape::ApeTArray<Entity*> zones(4);
    CollectEntitiesOfType(0x19, sounds);
    CollectEntitiesOfType(0x1A, zones);
    for (Entity* sound : sounds)
        static_cast<objects::AmbientSoundTrigger*>(sound)->SetUpShape();
    for (Entity* zone : zones)
        static_cast<objects::SoundZoneTrigger*>(zone)->SetUpShape();
    for (Entity* sound : sounds)
        static_cast<objects::AmbientSoundTrigger*>(sound)->FindSoundVolume();
    for (Entity* sound : sounds)
        static_cast<objects::AmbientSoundTrigger*>(sound)->SetupShape();
    for (Entity* zone : zones)
        static_cast<objects::SoundZoneTrigger*>(zone)->SetupShape();
}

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

namespace {

// A copy of a level phantom that is in no world yet (hkpPhantom::clone).
physics::Phantom* ClonePhantom(const physics::Phantom& source)
{
    auto* copy = source.Kind() == physics::PhantomKind::Aabb
                     ? new physics::Phantom(source.Box())
                     : new physics::Phantom(source.GetShape(), source.Transform());
    copy->SetFilterInfo(source.FilterInfo());
    for (const auto& [key, value] : source.Properties())
        copy->SetProperty(key, value);
    copy->SetName(source.Name());
    return copy;
}

// The first trigger definition whose object prefix starts `name`.
EntityDef* FindTriggerDefFor(const char* name)
{
    for (EntityDef* def : SortedEntityDefs()) {
        if (!def || !(def->classBits & kDefClass_Trigger))
            continue;
        const char* prefix = static_cast<const objects::TriggerDef*>(def)->objPrefix;
        if (ape::StrNCaseCompare(name, prefix, std::strlen(prefix)) == 0)
            return def;
    }
    return nullptr;
}

Entity* SpawnFromPlacement(EntityDef* def, objects::TriggerPlacement& placement, const char* overrideName)
{
    if (overrideName[0])
        ape::StrCopyBounded(placement.name, overrideName, sizeof(placement.name));
    return def->Spawn(&placement);
}

} // namespace

Entity* SpawnAttachedTrigger(Entity* parent, const char* name, const char* overrideName)
{
    physics::World* world = physics::CurrentWorld();
    if (!world)
        return nullptr;
    const physics::Phantom* source = nullptr;
    for (const physics::Phantom* phantom : world->Phantoms()) {
        if (phantom->Name()[0] && ape::StrNCaseCompare(phantom->Name(), name, std::strlen(name)) == 0) {
            source = phantom;
            break;
        }
    }
    EntityDef* def = source ? FindTriggerDefFor(name) : nullptr;
    if (!def)
        return nullptr;

    // The trigger owns the copy: it enters the world with the trigger.
    objects::TriggerVolume* volume = objects::VolumeHandle(ClonePhantom(*source));
    const bool aabb = objects::VolumeGetType(volume) == 0;
    auto claim = [&](objects::TriggerPlacement& placement) {
        placement.def = def;
        placement.volume = volume;
        placement.aabbVolume = aabb;
        placement.ownsVolume = true;
    };

    Entity* trigger = nullptr;
    EntityPlacement* named = FindEntityPlacement(ape::HashNameNoCase(name));
    if (named && (named->flags & EntityPlacement::kPlace_Trigger)) {
        // Copies of the level's placement. NOTE: they share its attachment
        // records, which stay the level placement's to free (the console
        // frees them with the copy).
        if (named->flags & objects::kPlace_Camera) {
            objects::CameraTriggerPlacement placement(*static_cast<objects::CameraTriggerPlacement*>(named));
            claim(placement);
            trigger = SpawnFromPlacement(def, placement, overrideName);
            placement.attachments = nullptr;
        } else {
            objects::TriggerPlacement placement(*static_cast<objects::TriggerPlacement*>(named));
            claim(placement);
            trigger = SpawnFromPlacement(def, placement, overrideName);
            placement.attachments = nullptr;
        }
    } else {
        objects::TriggerPlacement placement(source->Name(), def, volume, aabb, true, true, false, false, false);
        trigger = SpawnFromPlacement(def, placement, overrideName);
    }
    if (!trigger) {
        objects::VolumeRelease(volume);
        return nullptr;
    }
    trigger->SetTransform(parent->transform);
    return trigger;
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

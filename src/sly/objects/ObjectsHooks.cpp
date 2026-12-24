// openTIT - Calls from the world object classes into systems outside this directory.
// The physics volumes run on the PC physics world.
#include "ape/world/ApeInstances.h"
#include "ape/core/ApeString.h"
#include "sly/objects/ObjectsHooks.h"

#include "ape/anim/ApeAnimScript.h"
#include "sly/camera/FollowCameraMode.h"
#include "sly/entity/EntityDef.h"
#include "sly/entity/EntityHits.h"
#include "sly/entity/GameCamera.h"
#include "sly/entity/PhysicalEntity.h"
#include "sly/entity/ScriptedEntity.h"
#include "sly/entity/WorldObjectView.h"
#include "sly/game/GameEvent.h"
#include "sly/game/GameScripts.h"
#include "sly/game/Upgrades.h"
#include "sly/game/goals/JobManager.h"
#include "sly/levels/ai/AIController.h"
#include "sly/levels/script/ScriptVars.h"
#include "sly/objects/TriggerFx.h"
#include "ape/anim/ApeAnimScriptVars.h"

#include "sly/camera/CameraModes.h"
#include "sly/objects/Trigger.h"
#include "sly/physics/PhysicsWorld.h"

#include <memory>
#include <unordered_map>
#include "sly/entity/Character.h"

#include "sly/game/AudioVoices.h"

#include "sly/game/AudioSystem.h"
#include "sly/game/SlyGame.h"
#include "sly/game/SoundZones.h"
#include "sly/game/Wind.h"
#include "sly/components/ComponentHooks.h"
#include "sly/objects/TriggerEnv.h"

#include "ape/world/ApeBase.h"
#include "ape/world/ApeEmitterCull.h"
#include "ape/world/ApeVisibility.h"
#include "ape/world/ApeRenderPasses.h"
#include "sly/game/GameScripts.h"
#include "sly/game/goals/JobManager.h"
#include "sly/levels/nav/NavGraph.h"

namespace sly {
namespace objects {

// --- physics volumes -------------------------------------------------------
// The volumes are objects of the PC physics world (sly/physics/PhysicsWorld.h):
// phantoms for trigger volumes, bodies for the collidables they report.
physics::WorldObject* VolumeObject(const TriggerVolume* volume)
{
    return reinterpret_cast<physics::WorldObject*>(const_cast<TriggerVolume*>(volume));
}

TriggerVolume* VolumeHandle(physics::WorldObject* object)
{
    return reinterpret_cast<TriggerVolume*>(object);
}

namespace {

physics::Phantom* VolumePhantom(const TriggerVolume* volume)
{
    physics::WorldObject* object = VolumeObject(volume);
    return object ? object->AsPhantom() : nullptr;
}

// The trigger's phantom listener: entities whose collidables enter or leave
// the volume are reported to the global report queue, applied after the
// physics step (console listener 0x0075A79C & co.).
class TriggerPhantomListener : public physics::PhantomListener {
public:
    explicit TriggerPhantomListener(TriggerBase* trigger) : m_trigger(trigger) {}
    // Console listener vtables 0x00B19AF0 (reference counted object) and
    // 0x00B19B10 (phantom listener interface, +8).
    // @func 0x0075A668 TriggerPhantomListener::~TriggerPhantomListener
    // @func 0x0075A684 TriggerPhantomListener::~TriggerPhantomListener (deleting)
    // @func 0x0075A778 TriggerPhantomListener::~TriggerPhantomListener (listener thunk)
    // @func 0x0075A6FC TriggerPhantomListener::~TriggerPhantomListener (listener thunk, deleting)
    ~TriggerPhantomListener() override = default;
    // Console collidable-added callback (two identical copies, one per
    // listener interface): the owner entity of the collidable is reported
    // as entering when the trigger (the phantom's "OwnerPtr") listens; the
    // event remembers whether it was accepted so that only accepted
    // overlaps report a leave.
    // @func 0x0075A79C TriggerPhantomListener::OverlapAdded
    // @func 0x0075A940 TriggerPhantomListener::OverlapAdded (listener copy)
    void OverlapAdded(physics::Phantom&, physics::WorldObject& other) override
    {
        if (Entity* entity = CollidableOwner(&other))
            PostTriggerReport(m_trigger, entity, true);
    }
    // Console collidable-removed callback (two identical copies): the owner
    // is reported as leaving.
    // @func 0x0075AAE4 TriggerPhantomListener::OverlapRemoved
    // @func 0x0075AC7C TriggerPhantomListener::OverlapRemoved (listener copy)
    void OverlapRemoved(physics::Phantom&, physics::WorldObject& other) override
    {
        if (Entity* entity = CollidableOwner(&other))
            PostTriggerReport(m_trigger, entity, false);
    }

private:
    TriggerBase* m_trigger;
};

} // namespace

void VolumeAddRef(TriggerVolume* volume)
{
    if (physics::WorldObject* object = VolumeObject(volume))
        object->AddReference();
}
void VolumeRelease(TriggerVolume* volume)
{
    if (physics::WorldObject* object = VolumeObject(volume))
        object->RemoveReference();
}
bool VolumeIsInWorld(const TriggerVolume* volume)
{
    physics::WorldObject* object = VolumeObject(volume);
    return object && object->InWorld();
}
void VolumeAddToWorld(TriggerVolume* volume)
{
    if (physics::WorldObject* object = VolumeObject(volume))
        physics::EnsureWorld().Add(object);
}
void VolumeRemoveFromWorld(TriggerVolume* volume)
{
    physics::WorldObject* object = VolumeObject(volume);
    if (object && object->GetWorld())
        object->GetWorld()->Remove(object);
}
void VolumeSetCollisionFilter(TriggerVolume* volume, uint32_t filterInfo)
{
    if (physics::WorldObject* object = VolumeObject(volume))
        object->SetFilterInfo(filterInfo);
}
uint64_t VolumeGetProperty(const TriggerVolume* volume, uint32_t key, uint64_t fallback)
{
    physics::WorldObject* object = VolumeObject(volume);
    return object ? object->GetProperty(key, fallback) : fallback;
}
bool VolumeHasProperty(const TriggerVolume* volume, uint32_t key)
{
    physics::WorldObject* object = VolumeObject(volume);
    return object && object->HasProperty(key);
}
void VolumeRemoveProperty(TriggerVolume* volume, uint32_t key)
{
    if (physics::WorldObject* object = VolumeObject(volume))
        object->RemoveProperty(key);
}
void VolumeAddProperty(TriggerVolume* volume, uint32_t key, uint64_t value)
{
    if (physics::WorldObject* object = VolumeObject(volume))
        object->SetProperty(key, value);
}
void VolumeInstallListener(TriggerVolume* volume, Entity* trigger)
{
    physics::Phantom* phantom = VolumePhantom(volume);
    if (!phantom || !trigger)
        return;
    phantom->RemoveAllListeners();
    phantom->SetListener(trigger, std::make_unique<TriggerPhantomListener>(static_cast<TriggerBase*>(trigger)));
}
void VolumeRemoveListener(TriggerVolume* volume, Entity* trigger)
{
    if (physics::Phantom* phantom = VolumePhantom(volume))
        phantom->RemoveListener(trigger);
}
ape::Aabb VolumeGetAabb(const TriggerVolume* volume)
{
    if (physics::WorldObject* object = VolumeObject(volume))
        return object->WorldBounds();
    ape::Aabb box;
    ape::AabbFromPoint(box, ape::world::kWorldZero);
    return box;
}
void VolumeSetAabb(TriggerVolume* volume, const ape::Aabb& box)
{
    physics::Phantom* phantom = VolumePhantom(volume);
    if (phantom && phantom->Kind() == physics::PhantomKind::Aabb)
        phantom->SetBox(box);
}
int VolumeGetType(const TriggerVolume* volume)
{
    physics::Phantom* phantom = VolumePhantom(volume);
    if (!phantom)
        return -1;
    return phantom->Kind() == physics::PhantomKind::Aabb ? 0 : 1;
}
void VolumeSetTransform(TriggerVolume* volume, const ape::Matrix34& m)
{
    physics::Phantom* phantom = VolumePhantom(volume);
    if (phantom && phantom->Kind() == physics::PhantomKind::Shape)
        phantom->SetTransform(m);
}
VolumeShapeKind VolumeGetShapeKind(const TriggerVolume* volume)
{
    physics::WorldObject* object = VolumeObject(volume);
    if (!object)
        return kVolumeShape_None;
    switch (object->GetShape().kind) {
    case physics::ShapeKind::Sphere: return kVolumeShape_Sphere;
    case physics::ShapeKind::Box: return kVolumeShape_Box;
    default: return kVolumeShape_None;
    }
}
float VolumeGetSphereRadius(const TriggerVolume* volume)
{
    physics::WorldObject* object = VolumeObject(volume);
    return object ? object->GetShape().radius : 0.0f;
}
ape::Vec3 VolumeGetBoxHalfExtents(const TriggerVolume* volume)
{
    physics::WorldObject* object = VolumeObject(volume);
    return object ? object->GetShape().halfExtents : ape::world::kWorldZero;
}
const char* VolumeGetName(const TriggerVolume* volume)
{
    physics::WorldObject* object = VolumeObject(volume);
    return object ? object->Name() : "";
}
ape::Matrix34 VolumeGetTransform(const TriggerVolume* volume)
{
    physics::WorldObject* object = VolumeObject(volume);
    if (!object)
        return ape::world::kWorldIdentity;
    if (physics::Phantom* phantom = object->AsPhantom())
        return phantom->Transform();
    return object->AsBody()->Transform();
}
int VolumeGetOverlaps(TriggerVolume* volume, const void** out, int capacity)
{
    physics::Phantom* phantom = VolumePhantom(volume);
    if (!phantom)
        return 0;
    int count = 0;
    for (physics::WorldObject* other : phantom->Overlaps()) {
        if (count == capacity)
            break;
        out[count++] = other;
    }
    return count;
}
TriggerVolume* CollidableWorldObject(const void* collidable, int* type)
{
    auto* object = const_cast<physics::WorldObject*>(static_cast<const physics::WorldObject*>(collidable));
    if (type)
        *type = object ? (int)object->Type() : 0;
    return VolumeHandle(object);
}

// --- navigation ------------------------------------------------------------
// 0x000110EC levels::AddNavObstacle on the level's nav manager.
NavObstacleHandle NavAddObstacle(const ape::Matrix34& transform, const ape::Vec3& size,
                                 const char* name)
{
    levels::NavManager* nav = levels::GetNavManager();
    if (!nav)
        return {};
    levels::NavObstacleDesc desc;
    desc.transform = transform;
    desc.extents = size;
    desc.name = name;
    desc.mask = 0xFFFF;
    return { levels::AddNavObstacle(*nav, desc) };
}
// 0x000112D8 levels::RemoveNavObstacle.
void NavRemoveObstacle(NavObstacleHandle& handle)
{
    if (handle.obstacle) {
        if (levels::NavManager* nav = levels::GetNavManager())
            levels::RemoveNavObstacle(*nav, handle.obstacle);
    }
    handle.obstacle = nullptr;
}
// Characters keep a list of watchers (Character::AddCharacterWatcher
// 0x0012E824 / RemoveCharacterWatcher 0x0012E8B0) and, when they go away,
// call each watcher's ForgetCharacter. On the PS3 the trigger itself is the
// watcher: its slot 75 (TriggerBase::ForgetEntity) doubles as ForgetCharacter.
// The port's triggers are not CharacterWatchers, so each trigger gets a small
// adapter object, created when it first queues a character and destroyed with
// the trigger (ReleaseTriggerWatcher).
namespace {
class TriggerCharacterWatcher : public entity::CharacterWatcher {
public:
    explicit TriggerCharacterWatcher(TriggerBase* trigger) : m_trigger(trigger) {}
    void ForgetCharacter(entity::Character* character) override
    {
        // ForgetEntity ends in EntityUntrackTrigger, which takes this watcher
        // off the character's list (the character loops until it is empty).
        m_trigger->ForgetEntity(character);
    }

private:
    TriggerBase* m_trigger;
};

std::unordered_map<Entity*, std::unique_ptr<TriggerCharacterWatcher>>& TriggerWatchers()
{
    static std::unordered_map<Entity*, std::unique_ptr<TriggerCharacterWatcher>> watchers;
    return watchers;
}

entity::Character* AsTrackableCharacter(Entity* entity)
{
    if (!entity || !entity->HasTypeBit(kType_Character))
        return nullptr;
    return static_cast<entity::Character*>(entity);
}
} // namespace

void EntityTrackTrigger(Entity* entity, Entity* trigger)
{
    entity::Character* character = AsTrackableCharacter(entity);
    if (!character || !trigger)
        return;
    std::unique_ptr<TriggerCharacterWatcher>& watcher = TriggerWatchers()[trigger];
    if (!watcher)
        watcher = std::make_unique<TriggerCharacterWatcher>(static_cast<TriggerBase*>(trigger));
    character->AddCharacterWatcher(watcher.get());
}

void EntityUntrackTrigger(Entity* entity, Entity* trigger)
{
    entity::Character* character = AsTrackableCharacter(entity);
    if (!character)
        return;
    auto it = TriggerWatchers().find(trigger);
    if (it != TriggerWatchers().end())
        character->RemoveCharacterWatcher(it->second.get());
}

void ReleaseTriggerWatcher(Entity* trigger)
{
    TriggerWatchers().erase(trigger);
}

// --- game events -------------------------------------------------------------
void PostTriggerEvent(TriggerEventKind kind, Entity* trigger, uint8_t playerIndex)
{
    if (!g_game)
        return;
    GameEvent event{};
    WorldObject* source = ToWorldObject(trigger);
    switch (kind) {
    case kTriggerEvent_Entered: InitEvent04(event, source, 0, 0); break;
    case kTriggerEvent_AllPlayersEntered: InitEvent1F(event, source, 0, 0); break;
    case kTriggerEvent_Left: InitEvent05(event, source, 0, 0); break;
    case kTriggerEvent_Alert: InitEvent03(event, source, 0, 0, 0); break;
    }
    g_game->RecordEvent(playerIndex, event);
}
int GetPlayerCount() { return g_game ? g_game->localPlayerCount : 1; }

// --- characters, jobs, world lookups ----------------------------------------
bool IsCharacterDisguised(const Entity* character)
{
    return static_cast<const entity::Character*>(character)->IsDisguised();
}
void* FindSplineDef(uint32_t nameHash)
{
    return ape::world::ApeTInstanceList<ape::world::ApeSplineInstance>::Find(nameHash);
}
// 0x002E1220 JobManager::FindEpisode: a job trigger names an episode.
void* FindJob(uint32_t jobNameHash)
{
    game::JobManager* jobs = game::GetJobManager();
    return jobs ? jobs->FindEpisode(jobNameHash) : nullptr;
}

// --- audio -------------------------------------------------------------------
audio::SoundName* FindSoundName(uint32_t soundHash, uint32_t bankHash)
{
    return audio::CreateSoundName(soundHash, bankHash);
}

uint32_t PlaySound3D(audio::SoundName* sound, const ape::Vec3& position, float volume,
                     audio::AudioBus* soundVolume, Entity* attenuator)
{
    const float at[3] = { position.x, position.y, position.z };
    return audio::PlaySound(sound, at, &volume, 0, false, 0, soundVolume,
                            audio::EntityAudioBus(attenuator), nullptr, nullptr);
}
void SetVoice3D(uint32_t voice, const ape::Vec3& position, float volume, float spread)
{
    const float at[3] = { position.x, position.y, position.z };
    audio::SetVoicePosition(voice, at, volume, static_cast<int32_t>(spread));
}
ape::Vec3 GetListenerPosition() { return ape::world::kWorldZero; }
Entity* GetPlayerEntity() { return g_game ? g_game->PlayerCharacter(0) : nullptr; }

SoundZone* FindSoundZone(uint32_t nameHash) { return audio::FindSoundZone(nameHash); }
MixState* FindMixState(uint32_t nameHash) { return audio::FindMixState(nameHash); }
float SoundZoneFadeDistance(const SoundZone* zone) { return zone->fadeDistance; }
float SoundZoneRadius(const SoundZone* zone) { return zone->radius; }
float SoundZoneFadeCurve(const SoundZone* zone) { return zone->fadeCurve; }
void* SoundZoneActiveTrigger(const SoundZone* zone) { return zone->activeTriggers; }
void SetSoundZoneActiveTrigger(SoundZone* zone, void* trigger) { zone->activeTriggers = trigger; }
void SoundZoneActivate(SoundZone* zone) { audio::ActivateSoundZone(zone); }
void SoundZoneDeactivate(SoundZone* zone) { audio::DeactivateSoundZone(zone); }
void SoundZoneSetWeight(SoundZone* zone, float weight) { audio::SetSoundZoneWeight(zone, weight); }
// 0x0044D5BC audio::PushMixState.
void MixStatePush(MixState* mix, float fadeTime) { audio::PushMixState(mix, fadeTime); }
// 0x0044D614 audio::RemoveMixState.
void MixStatePop(MixState* mix, float fadeTime) { audio::RemoveMixState(mix, fadeTime); }

// 0x000DCA20 Entity::StartScript (bone 0, started at once).
void* EntityStartScript(Entity* entity, void* script)
{
    if (!entity)
        return nullptr;
    return entity->StartScript(static_cast<ape::ApeAnimScript*>(script), 0, true);
}

void EmitterSetCameraList(ape::world::ApeObj* emitter, const ape::world::ApeEmitterCullList* list)
{
    static_cast<ape::world::ApeEmitterInstance*>(emitter)->SetCullList(list);
}

// The level's particle cull boxes (0x01193088), refreshed by the render passes.
const ape::world::ApeEmitterCullList* LevelEmitterCullList()
{
    return &ape::world::GetLevelCullBoxes();
}

bool LevelHasCameraInstances() { return !ape::world::CameraInstanceList().empty(); }

void ScriptInstanceSetPaused(void* instance, bool paused)
{
    static_cast<ape::ApeAnimScriptInstance*>(instance)->SetRemoveWhenFinished(paused);
}

void ScriptInstanceSetStateAndUpdate(void* instance, uint32_t stateHash)
{
    static_cast<ape::ApeAnimScriptInstance*>(instance)->SetStateAndUpdate(stateHash);
}

Entity* ScriptGetEntityVar(void* instance, uint32_t varName)
{
    return GetScriptEntityVar(static_cast<ape::ApeAnimScriptInstance*>(instance), varName);
}
void ScriptSetEntityVar(void* instance, uint32_t varName, Entity* entity)
{
    SetScriptObjectVar(static_cast<ape::ApeAnimScriptInstance*>(instance), varName, entity ? entity->object : nullptr);
}
void ScriptSetState(void* instance, uint32_t stateName) { static_cast<ape::ApeAnimScriptInstance*>(instance)->SetStateAndUpdate(stateName); }
void ScriptSetTriggerVar(void* instance, Entity* trigger)
{
    constexpr uint32_t kVar_Trigger = ape::NameHash("ThisTrigger");
    ape::ApeAnimScriptVar* var = static_cast<ape::ApeAnimScriptInstance*>(instance)->FindVar(kVar_Trigger);
    if (var && var->GetType() == ape::AnimScriptVarType(levels::kVarType_Trigger))
        static_cast<levels::ScriptTriggerVar*>(var)->SetValue(ToWorldObject(trigger));
}
int VolumeShapeType(const TriggerVolume* volume) { return VolumeGetType(volume); }
ape::Matrix34 VolumeWorldTransform(const TriggerVolume* volume) { return VolumeGetTransform(volume); }
// The wind field of a wind trigger (inline in the trigger's constructor
// 0x00224448): its definition's group, type, strength and ramps; the air
// dampening is on when either of its values is set.
WindSystem* WindFieldCreate(const ape::Matrix34& transform, const EntityDef* def)
{
    const auto* wind = static_cast<const WindTriggerDef*>(def);
    WindFieldDesc desc;
    desc.name = wind->windGroup;
    desc.kind = wind->windType;
    desc.frame = transform;
    desc.strength = wind->strength;
    desc.rampUp = wind->windRampUp;
    desc.rampDown = wind->windRampDown;
    desc.resistance = wind->resistance;
    desc.airDampeningTime = wind->airDampeningTime;
    desc.airDampeningPercent = wind->airDampening;
    desc.field_68 = wind->airDampening != 0.0f || wind->airDampeningTime != 0.0f;
    return new WindSystem(desc);
}
WindSystem* WindFieldCreate(const ape::Matrix34& transform, uint32_t group, uint32_t type, float strength,
                            float rampUp, float rampDown, float field5C)
{
    WindFieldDesc desc;
    desc.name = group;
    desc.kind = type;
    desc.frame = transform;
    desc.strength = strength;
    desc.rampUp = rampUp;
    desc.rampDown = rampDown;
    desc.resistance = field5C;
    return new WindSystem(desc);
}
namespace {
// Fade times handed to the instances of each field. On the console the
// instance reads them straight out of the field (+0x64 ramp up, +0x68 ramp
// down); the port keeps one WindDef per field.
std::unordered_map<const WindSystem*, WindDef>& WindFieldDefs()
{
    static std::unordered_map<const WindSystem*, WindDef> defs;
    return defs;
}

const WindDef* WindFieldDef(WindSystem* field)
{
    WindDef& def = WindFieldDefs()[field];
    def.fadeInTime = field->rampUp;
    def.fadeOutTime = field->rampDown;
    return &def;
}

// Takes the instance of `entity` out of `list`; null if it has none.
WindInstance* TakeInstance(std::vector<WindInstance*>& list, const Entity* entity)
{
    for (auto it = list.begin(); it != list.end(); ++it) {
        if ((*it)->owner == entity) {
            WindInstance* wind = *it;
            *it = list.back();          // unordered removal, as on the console
            list.pop_back();
            return wind;
        }
    }
    return nullptr;
}
} // namespace

void WindFieldDestroy(WindSystem* field)
{
    WindFieldDefs().erase(field);
    delete field;
}
void WindFieldSetTransform(WindSystem* field, const ape::Matrix34& transform) { field->SetTransform(transform); }
void WindFieldUpdate(WindSystem* field, float dt) { field->Update(dt); }
// @func 0x004ADAF8 TransferWindEntity
// Moves the wind instance of `entity` (active or fading) from `from` to the
// active list of `to`, where it fades in under the new field's settings.
// False when `from` has no instance for it.
static bool TransferWindEntity(WindSystem* from, Entity* entity, WindSystem* to)
{
    WindInstance* wind = TakeInstance(from->active, entity);
    if (!wind)
        wind = TakeInstance(from->fading, entity);
    if (!wind)
        return false;
    wind->field = to;
    wind->def = WindFieldDef(to);
    wind->SetState(kWind_FadingIn);
    to->active.push_back(wind);
    return true;
}

// @func 0x004ADD68 WindFieldAddEntity
// Puts `entity` under the field. An instance still fading out of this field
// fades back in; one already active is refused. Entities without a rigid
// body are refused. An instance owned by another field of the same group
// moves over (0x004ADAF8). Otherwise a new instance is made on the body (its
// coefficients and gust settings come from the field) and fades in.
// NOTE: entities without the physics component flag (+0xC0 bit 3) ask the
// entity for its body directly on the console (vtable slot 36, refused when
// +0xC0 bit 13 is set); the port only takes bodies from the physics component.
bool WindFieldAddEntity(WindSystem* field, Entity* entity)
{
    if (!field || !entity)
        return false;
    for (const WindInstance* wind : field->active)
        if (wind->owner == entity)
            return false;

    if (WindInstance* wind = TakeInstance(field->fading, entity)) {
        wind->def = WindFieldDef(field);
        wind->SetState(kWind_FadingIn);
        field->active.push_back(wind);
        return true;
    }

    entity::EntityComponent* physicsComponent = entity->GetComponent00();
    auto* body = static_cast<physics::Body*>(physicsComponent ? components::PhysicsComponentBody(physicsComponent) : nullptr);
    if (!body)
        return false;

    if (field->group) {
        for (WindSystem* other : field->group->fields) {
            if (other == field || !other->HasSourceFor(entity))
                continue;
            if (TransferWindEntity(other, entity, field))
                return true;
            break;
        }
    }

    auto* wind = new WindInstance(entity, field, WindFieldDef(field), field->resistance, 0.0f, field->airDampeningTime,
                                  field->airDampeningPercent, field->field_78);
    wind->AttachBody(body);   // activates the body's world action (hkpWorld::addAction)
    field->active.push_back(wind);
    return true;
}

// @func 0x004AE160 WindFieldRemoveEntity
// Takes `entity` out of the field: an active instance is deleted at once when
// `immediate`, else it starts fading out and waits in the fading list (the
// field's Update drops it once done); a fading instance is deleted.
void WindFieldRemoveEntity(WindSystem* field, Entity* entity, bool immediate)
{
    if (!field)
        return;
    auto find = [entity](const std::vector<WindInstance*>& list) -> WindInstance* {
        for (WindInstance* wind : list)
            if (wind->owner == entity)
                return wind;
        return nullptr;
    };
    if (WindInstance* wind = find(field->active)) {
        if (!immediate) {
            TakeInstance(field->active, entity);
            wind->SetState(kWind_FadingOut);
            field->fading.push_back(wind);
            return;
        }
        field->DetachInstance(wind);
        delete wind;   // also takes its action out of the body's world
        return;
    }
    if (WindInstance* wind = find(field->fading)) {
        field->DetachInstance(wind);
        delete wind;
    }
}

bool WindFieldHasEntity(const WindSystem* field, const Entity* entity)
{
    return field && field->HasSourceFor(entity);
}
void WindFieldSetEnabled(WindSystem* field, bool enabled) { field->SetEnabled(enabled); }
// A wind field from a parameter block (the dragon's breath; 0x004ACD68 is
// the field's constructor, sly/game/Wind.h).
WindSystem* WindFieldCreate(const WindFieldParams& params)
{
    WindFieldDesc desc;
    desc.name = params.name;
    desc.kind = params.field_04;
    desc.frame = params.frame;
    desc.strength = params.strength;
    desc.rampUp = params.rampUp;
    desc.rampDown = params.rampDown;
    desc.resistance = params.field_5C;
    desc.airDampeningTime = params.airDampeningTime;
    desc.airDampeningPercent = params.airDampeningPercent;
    desc.field_68 = params.field_68;
    return new WindSystem(desc);
}

// @func 0x00767F08 WindFieldParams::WindFieldParams
WindFieldParams::WindFieldParams(uint32_t nameHash, uint32_t field04, const ape::Matrix34& frameIn, float strengthIn,
                                 float rampUpIn, float rampDownIn, float field5C, float airDampeningTimeIn,
                                 float airDampeningPercentIn, bool field68)
    : name(nameHash), field_04(field04), strength(strengthIn), rampUp(rampUpIn), rampDown(rampDownIn),
      field_5C(field5C), airDampeningTime(airDampeningTimeIn), airDampeningPercent(airDampeningPercentIn),
      field_68(field68)
{
    frame.xAxis = {frameIn.xAxis.x, frameIn.xAxis.y, frameIn.xAxis.z, frame.xAxis.pad};
    frame.yAxis = {frameIn.yAxis.x, frameIn.yAxis.y, frameIn.yAxis.z, frame.yAxis.pad};
    frame.zAxis = {frameIn.zAxis.x, frameIn.zAxis.y, frameIn.zAxis.z, frame.zAxis.pad};
    frame.translation = {frameIn.translation.x, frameIn.translation.y, frameIn.translation.z, frame.translation.pad};
}
uint16_t WindTriggerCapacity() { return 0x20; }

void EntitySetVisibilityDeferred(Entity* entity, bool visible, bool deferred)
{
    entity->SetVisibilityDeferred(visible, deferred);
}
float EntityHealth(const Entity* entity) { return static_cast<const entity::ScriptedEntity*>(entity)->health; }

int JobState(const void* job) { return job ? static_cast<const game::Episode*>(job)->State() : 0; }
bool GameStateHasActiveJob()
{
    const game::JobManager* jobs = game::GetJobManager();
    return jobs && jobs->instance;
}
bool GameStateJobsBlocked()
{
    const game::JobManager* jobs = game::GetJobManager();
    return jobs && (jobs->streamFlags & 0x20000000u);
}
bool GameStateCanStartJob(Entity* entity, void* job)
{
    const game::JobManager* jobs = game::GetJobManager();
    return jobs && jobs->IsJobCharacter(entity, static_cast<const game::Episode*>(job));
}
void GameStateStartJob(Entity* entity, void* job, uint32_t startGoal)
{
    if (game::JobManager* jobs = game::GetJobManager())
        jobs->RequestJobStart(entity, static_cast<game::Episode*>(job), startGoal, false, false);
}
uint8_t CharacterAbilityState(const Entity* character, int ability)
{
    return static_cast<const entity::Character*>(character)->abilities.state[ability];
}
// Yes leads back to the hideout, where the ability can be had.
void ShowJobPrompt(Entity* entity, const char* text, const char* buttons)
{
    if (g_game)
        g_game->ShowPrompt(entity, text, buttons, [](void*) { SlyGame::ReturnToHideout(); }, nullptr, nullptr, nullptr,
                           true, true);
}

bool TextDisplayHasSeen(uint32_t messageId)
{
    const game::JobManager* jobs = game::GetJobManager();
    if (!jobs || !jobs->instance)
        return false;
    TextField seen;
    seen.Reset(messageId);
    return jobs->instance->LoadText(seen) && seen.flagA == kBinding_UInt && seen.uintValue != 0;
}
void TextDisplayMarkSeen(uint32_t messageId)
{
    game::JobManager* jobs = game::GetJobManager();
    if (!jobs || !jobs->instance)
        return;
    TextField seen;
    seen.Reset(messageId);
    seen.flagA = kBinding_UInt;
    seen.uintValue = 1;
    jobs->instance->StoreText(seen);
}
void ScriptSetIntVar(void* instance, uint32_t varName, int32_t value)
{
    auto* script = static_cast<ape::ApeAnimScriptInstance*>(instance);
    if (!script)
        return;
    ape::ApeAnimScriptVar* var = script->FindVar(varName);
    if (var && var->GetType() == ape::AnimScriptVarType::Int)
        static_cast<ape::ApeAnimScriptIntVar*>(var)->SetInt(value);
}
void ScriptApplyNamedPlacement(void* instance, uint32_t nameHash)
{
    const entity::EntityPlacement* placement = entity::FindEntityPlacement(nameHash);
    if (!placement || !(placement->flags & 0x80000000u))
        return;
    const std::vector<TextField>& texts = static_cast<const FxTriggerPlacement*>(placement)->texts;
    ApplyScriptBindings(static_cast<ape::ApeAnimScriptInstance*>(instance), texts.data(), texts.size(), nullptr, false, false);
}

uint32_t EntityClass2(const Entity* entity) { return entity ? entity->typeBits[2] : 0; }

void CameraRemoveMode(void* mode, float blendTime)
{
    if (g_game && g_game->camera)
        g_game->camera->RemoveMode(blendTime, static_cast<camera::CameraMode*>(mode));
}
void CameraModeDelete(void* mode) { delete static_cast<camera::CameraMode*>(mode); }

void EntityTakeHit(Entity* target, EntityHit& hit)
{
    if (!target->HasTypeBit(1))
        return;
    entity::EntityHitRecord record;
    record.source = hit.source;
    record.reaction = hit.reactType;
    record.damageBits = hit.field_0C;
    record.flags = uint16_t((hit.kind << 13) | (hit.fromPlayer ? 1u << 12 : 0u) | (hit.flag11 ? 1u << 11 : 0u) |
                            (hit.flag10 ? 1u << 10 : 0u));
    record.vec10 = hit.direction;
    record.data.knock.amount = hit.amount;
    record.data.knock.knockback = hit.knockback;
    static_cast<entity::ScriptedEntity*>(target)->OnHitCategory3(record);   // slot 86 (+0x158)
    hit.accepted = (record.flags & entity::EntityHitRecord::kHit_Fatal) != 0;
}
bool ListenerHasDeathReactions(entity::EntityListener* listener)
{
    auto* controller = dynamic_cast<levels::ai::AIController*>(listener);
    return controller && controller->IsListedActive();
}
void ListenerPlayReaction(entity::EntityListener* listener, uint32_t reaction, float value)
{
    if (auto* controller = dynamic_cast<levels::ai::AIController*>(listener))
        controller->OnScriptCommand(reaction, 0, 0, value);
}
void CharacterSetDeathParams(Entity* character, float surfaceHeight, const bool flags[5], float damage, bool fall)
{
    (void)fall;   // the hurt state's layer 1 state already tells water from cliff
    static_cast<entity::Character*>(character)->SetDeathTriggerParams(surfaceHeight, flags, damage);
}
bool VolumeCastRay(const TriggerVolume* volume, const ape::Vec3& from, const ape::Vec3& to, float* hitFraction)
{
    physics::WorldObject* object = VolumeObject(volume);
    if (!object)
        return false;
    float fraction = 1.0f;
    ape::Vec3 normal;
    if (!physics::RayShape(from, to, object->GetShape(), VolumeGetTransform(volume), fraction, normal))
        return false;
    *hitFraction = fraction;
    return true;
}
// Damage bit 8 of the definition's hit mask.
bool EntityDefFlagBC100(const Entity* entity)
{
    return (static_cast<const entity::ScriptedEntityDef*>(entity->def)->hitMask & 0x100u) != 0;
}
// The contact stage of a projectile.
void EntitySetField254(Entity* entity, uint32_t value)
{
    static_cast<entity::PhysicalEntity*>(entity)->contactStage = int32_t(value);
}

void CameraModeType1Reset(camera::CameraMode* mode) { static_cast<camera::FollowCameraMode*>(mode)->LoadTargetSettings(); }

// The "Spline" camera mode's full constructor (0x00108AF8, camera module)
// reads the per-spline tags itself.
camera::CameraMode* NewSplineCameraMode(entity::GameCamera* camera, Entity* target,
                                        ape::world::ApeObj* positionSpline, ape::world::ApeObj* targetSpline)
{
    return new camera::SplineCameraMode(camera, target, positionSpline, targetSpline);
}

} // namespace objects
} // namespace sly

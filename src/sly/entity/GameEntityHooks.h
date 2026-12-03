// openTIT - Calls from the entity classes of 0x000F0000-0x00200000 into
// systems that are not ported yet (audio requests, entity base slots that
// Entity.h does not declare yet, physics). TODO stubs live in
// GameEntityHooks.cpp; each names the console function or slot.
#pragma once

#include <vector>

#include "ape/math/ApeMath.h"
#include "sly/game/AudioSystem.h"

#include <cstdint>

namespace ape::world { class ApeObj; }

namespace sly {
namespace entity {

class Entity;
class EntityComponent;
class EntityDef;

// Engine game object virtual slot 3 (0x00464B90): leaves the world.
void EntityShutdown(Entity* entity);
// Marks an anim script as orphaned (its flag word +0x88 gets bit 9).
void DetachAnimScript(void* script);
// Orphans an anim script instance (flags +0x88: set bit 9, clear bit 10) and
// hands it to the deferred release list (0x004D0280).
void OrphanAndReleaseAnimScript(void* script);
// Bit 8 of an anim script instance's flag word (+0x88): paused.
void SetAnimScriptPaused(void* script, bool paused);
// Render object of an entity's character/physics component (0x00252940).
ape::world::ApeObj* ComponentRenderObject(EntityComponent* component);
// The active minigame (game world +0x1281F4) has bit 30 of its word +0x34 set.
bool MinigameFlag30();
// The game camera (game world +0x1281E0).
class GameCamera;
GameCamera* MainGameCamera();
// Name hash of the running level (game world +0x128114).
uint32_t GameWorldCurrentLevel();
// A trip asked for by a teleporter: game state layer 1 enters state 7
// (0x004665C0) and its state data takes the request (the travel dialog
// record: name +0x00, player +0x44, level +0x48, respawn point +0x4C,
// object +0x50, object instance +0x54, keep-name flag +0x58, the asking
// interaction +0x5C).
struct TravelRequest {
    const char* destControllable = nullptr;
    int32_t player = -1;
    uint32_t level = 0;
    uint32_t respawnPoint = 0;
    uint32_t destObj = 0;
    ape::world::ApeObj* destObject = nullptr;
    bool keepCharacterName = false;
    EntityComponent* interaction = nullptr;
};
void GameWorldRequestTravel(const TravelRequest& request);
// 0x002B81FC: the interaction component follows its enabled state.
void InteractionSetActive(EntityComponent* interaction, bool active);
// Interaction component flag word +0x7C bit 19: the contextual prompt stays hidden.
void InteractionSetAlwaysHideContextual(EntityComponent* interaction, bool hide);
// Word +0x3D4 of a character definition: its disguise episode.
uint32_t CharacterDefWord3D4(const EntityDef* def);
// FX component (type 0x17, components::FxComponent): current mode (bits
// 25-29 of +0x18; 1 cloak, 6 glow, 7 slow time, ...) and a mode request
// (0x00276558).
uint32_t FxCurrentMode(EntityComponent* fx);
void FxSetMode(EntityComponent* fx, uint32_t mode);
// Word +0x1C of a component of type 0x0E.
void SetComponentWord1C(EntityComponent* component, uint32_t value);
// 0x002B7704 on an interaction component: the use is over (the component
// lets its user go). NOTE: name from the callers.
void InteractionFinish(EntityComponent* interaction);
// Entity virtual slot 8 (+0x20): script state of a layer.
int EntityGetState(const Entity* entity, int layer);
// Trigger entities (objects::TriggerBase, slot 76): switch reporting on or
// off. NOTE: the triggers live in the objects model, which the entity
// pointers here cannot reach yet.
void TriggerSetEnabled(Entity* trigger, bool enabled);
// Number of entities inside a trigger (objects::TriggerBase, +0x160).
int TriggerOccupantCount(const Entity* trigger);
// Occupant `index` of a trigger (objects::TriggerBase, list +0x158).
Entity* TriggerOccupant(const Entity* trigger, int index);
// State data of a layer (state machine +0x14), null without any.
uint8_t* EntityStateData(Entity* entity, int layer);

// Starts a sound at a position (3D) or, without one, as a 2D sound at
// `volume` (0x0044C474 with the remaining parameters zero); returns the
// voice (0 when nothing played).
audio::VoiceId PlayEntitySound(audio::SoundName* sound, const ape::Vec3* position, const float* volume);

// Takes the entity's transform callback (0x000DD778) off the game world's
// phase-0 callback list again (0x0046B7A4).
void DequeueEntityTransformCallback(Entity* entity);

// Storage of the Havok heap allocator (0x011DF31C, slots 4/5).
void* HavokAlloc(uint32_t bytes);
void HavokFree(void* data, uint32_t bytes);

// Havok's growable pointer array (data, size, capacity with the
// "do not free" flag in bit 31), as embedded in some entities.
template <class T>
struct HkArray {
    static constexpr uint32_t kDontFree = 0x80000000u;
    T* data = nullptr;
    int32_t size = 0;
    uint32_t capacityAndFlags = kDontFree;

    int32_t Capacity() const { return int32_t(capacityAndFlags & 0x3FFFFFFFu); }
    // Appends, doubling the storage when it is full (hkArrayUtil::reserveMore
    // 0x007CCD60 on the Havok heap).
    void PushBack(const T& value)
    {
        if (size == Capacity()) {
            const int32_t capacity = size ? size * 2 : 1;
            T* grown = static_cast<T*>(HavokAlloc(uint32_t(capacity) * uint32_t(sizeof(T))));
            for (int32_t i = 0; i < size; ++i)
                grown[i] = data[i];
            if (!(capacityAndFlags & kDontFree))
                HavokFree(data, uint32_t(Capacity()) * uint32_t(sizeof(T)));
            data = grown;
            capacityAndFlags = uint32_t(capacity);
        }
        data[size++] = value;
    }

    ~HkArray()
    {
        size = 0;
        if (!(capacityAndFlags & kDontFree))
            HavokFree(data, capacityAndFlags * uint32_t(sizeof(T)));
        data = nullptr;
        capacityAndFlags = kDontFree;
    }
};

// -- entity selection jobs (see EntityUpdateJobs.cpp) ---------------------------
// Inputs of the suspension job.
struct EntitySuspendJobParams {
    float distanceSq = 0.0f;   // squared suspension distance
    ape::Matrix34 camera{};    // view transform of the game camera
    ape::Matrix34 player{};    // transform of the local player (the camera without one)
};
// The SPU selection programs (0x00456918, 0x00456A60, 0x00456BA8,
// 0x00456CF0): indices (into the global entity list) of the entities to
// suspend and to resume, of the dead entities to destroy, and the entities
// to run the update / post-update steps on.
void EntityJobSelectSuspended(const EntitySuspendJobParams& params, std::vector<uint16_t>& suspend,
                              std::vector<uint16_t>& resume);
void EntityJobSelectDead(std::vector<uint16_t>& dead);
void EntityJobSelectForUpdate(std::vector<Entity*>& out);
void EntityJobSelectForPostUpdate(std::vector<Entity*>& out);
// Trigger enter/exit reports queued during the frame (0x0020F400).
void FlushTriggerReports();
// After the post-update pass (0x0026F798). NOTE: purpose unknown.
void EntityPostUpdateDone();
// Rest of the entity module's level start (0x0028BDB0, and the byte
// 0x01056F1E it clears). NOTE: purpose unknown.
void EntityModuleLevelStartHooks();

// After the instance render lists ran (0x0028D7B0) and before list D runs
// (0x0028E320). NOTE: purposes unknown.
void InstanceRenderPassDone(void* renderContext);
void ListDPassBegin();

// Queues a render data refresh of a geometry instance (or kind 10 object)
// on the render call buffer, optionally for its child objects too
// (0x004A6DF0).
void QueueObjectRenderRefresh(ape::world::ApeObj* object, bool recurse);

} // namespace entity
} // namespace sly

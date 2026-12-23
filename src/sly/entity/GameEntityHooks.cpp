// openTIT - Calls of the entity classes into the systems around them (see GameEntityHooks.h).
#include "sly/game/AudioVoices.h"
#include "sly/entity/GameEntityHooks.h"
#include "sly/entity/Character.h"

#include "ape/anim/ApeAnimScript.h"
#include "ape/core/ApeString.h"
#include "sly/game/SlyGameStateData.h"

#include <cstdlib>

#include "sly/components/Components.h"
#include "sly/components/DeferredReleases.h"
#include "sly/components/FxComponent.h"
#include "sly/components/ProjectorComponent.h"
#include "sly/game/hud/HudHooks.h"

#include "sly/game/SlyGame.h"
#include "sly/objects/Trigger.h"
#include "sly/gameplay/Minigame.h"

namespace sly {
namespace entity {

void EntityShutdown(Entity* entity) { entity->Stop(); }

// The script runs on by itself and goes away once it is finished.
void DetachAnimScript(void* script)
{
    static_cast<ape::ApeAnimScriptInstance*>(script)->SetRemoveWhenFinished(true);
}
void InteractionFinish(EntityComponent* interaction) { static_cast<InteractionComponent*>(interaction)->Stop(); }
void OrphanAndReleaseAnimScript(void* script)
{
    auto* instance = static_cast<ape::ApeAnimScriptInstance*>(script);
    instance->SetRemoveWhenFinished(true);
    instance->SetKeepAlive(false);
    ape::ApeAnimScriptInstance::DestroyInstance(instance);
}
void SetAnimScriptPaused(void* script, bool paused)
{
    static_cast<ape::ApeAnimScriptInstance*>(script)->SetActive(!paused);
}
bool MinigameFlag30()
{
    const gameplay::Minigame* minigame = g_game ? g_game->minigame : nullptr;
    return minigame && (minigame->runFlags & gameplay::Minigame::kRun_Started);
}
GameCamera* MainGameCamera() { return g_game ? g_game->camera : nullptr; }
uint32_t CharacterDefWord3D4(const EntityDef* def)
{
    return static_cast<const CharacterDef*>(def)->disguise.episode;
}
uint32_t FxCurrentMode(EntityComponent* fx)
{
    return static_cast<components::FxComponent*>(fx)->CurrentMode();
}
void FxSetMode(EntityComponent* fx, uint32_t mode)
{
    static_cast<components::FxComponent*>(fx)->SetMode(mode);
}
void SetComponentWord1C(EntityComponent* component, uint32_t value)
{
    static_cast<components::AnimMapComponent*>(component)->animSet = value;
}
// The attached entities are trigger volumes (TriggerBase slot 76 / the
// occupant list).
void TriggerSetEnabled(Entity* trigger, bool enabled)
{
    static_cast<objects::TriggerBase*>(trigger)->SetEnabled(enabled);
}
int TriggerOccupantCount(const Entity* trigger)
{
    return static_cast<const objects::TriggerBase*>(trigger)->OccupantCount();
}
Entity* TriggerOccupant(const Entity* trigger, int index)
{
    return static_cast<const objects::TriggerBase*>(trigger)->Occupant(index);
}

audio::VoiceId PlayEntitySound(audio::SoundName* sound, const ape::Vec3* position, const float* volume)
{
    const float at[3] = { position ? position->x : 0.0f, position ? position->y : 0.0f,
                          position ? position->z : 0.0f };
    return audio::PlaySound(sound, position ? at : nullptr, volume, 0, false, 0, nullptr,
                            nullptr, nullptr, nullptr);
}

void DequeueEntityTransformCallback(Entity* entity)
{
    if (g_game)
        g_game->RemoveCallback(0, entity, entity);
}
// The Havok heap is the host heap on the PC.
void* HavokAlloc(uint32_t bytes) { return std::malloc(bytes ? bytes : 1); }
void HavokFree(void* data, uint32_t bytes)
{
    (void)bytes;
    std::free(data);
}

} // namespace entity
} // namespace sly

namespace sly {
namespace entity {

// The selection jobs. On the console each of these starts an SPU program
// (0x00456918 .. 0x00456CF0 fill a job descriptor with the parameter block
// and push it on the engine job chain); the rules below are inferred from
// the parameter blocks and from how the results are applied
// (EntityUpdateJobs.cpp). The PC runs them on the calling thread.
namespace {
float DistanceSq(const ape::Vec3& a, const ape::Vec3& b)
{
    const float dx = a.x - b.x;
    const float dy = a.y - b.y;
    const float dz = a.z - b.z;
    return dx * dx + dy * dy + dz * dz;
}

// Entities the frame passes run on: alive and not suspended.
bool RunsThisFrame(const Entity* entity)
{
    return entity && entity->IsAlive() && !(entity->flags & kEnt_Suspended);
}
} // namespace

// @func 0x00456918 EntityJobSelectSuspended
// An entity is near when it is within its suspension distance of the camera
// or of the local player. The distance is the instance's own (+0xD0, already
// squared; negative for none; NOTE: inferred from its setup) or the level's. Players and entities whose
// transform is driven by someone else (kEnt_08) always count as near. Far
// entities that run are suspended, near ones that are suspended resume.
// NOTE: the job also receives the camera's axes; whether it uses them (a
// view cone) is not known, only the distances are used here.
void EntityJobSelectSuspended(const EntitySuspendJobParams& params, std::vector<uint16_t>& suspend,
                              std::vector<uint16_t>& resume)
{
    suspend.clear();
    resume.clear();
    const uint32_t count = EntityCount(kList_All);
    for (uint32_t i = 0; i < count; ++i) {
        const Entity* entity = EntityAt(kList_All, i);
        if (!entity || !entity->IsAlive())
            continue;
        // A distance of zero means never: the game camera and the players have it.
        bool near = (entity->classBits & 1) || (entity->flags & kEnt_08) || entity->field_D0 == 0.0f;
        if (!near) {
            const float limit = entity->field_D0 > 0.0f ? entity->field_D0 : params.distanceSq;
            const ape::Vec3& at = entity->Position();
            near = DistanceSq(at, params.camera.translation) <= limit ||
                   DistanceSq(at, params.player.translation) <= limit;
        }
        const bool suspended = (entity->flags & kEnt_Suspended) != 0;
        if (!near && !suspended)
            suspend.push_back(uint16_t(i));
        else if (near && suspended)
            resume.push_back(uint16_t(i));
    }
}

// @func 0x00456A60 EntityJobSelectDead
// Entities that were killed (no longer alive) and that nobody references any
// more. The list is in ascending index order; the destroyer walks it
// backwards so its swap-removals do not disturb the indices still to come.
void EntityJobSelectDead(std::vector<uint16_t>& dead)
{
    dead.clear();
    const uint32_t count = EntityCount(kList_All);
    for (uint32_t i = 0; i < count; ++i) {
        const Entity* entity = EntityAt(kList_All, i);
        if (entity && !entity->IsAlive() && entity->interactionCount <= 0)
            dead.push_back(uint16_t(i));
    }
}

// @func 0x00456BA8 EntityJobSelectForUpdate
void EntityJobSelectForUpdate(std::vector<Entity*>& out)
{
    const uint32_t count = EntityCount(kList_All);
    for (uint32_t i = 0; i < count; ++i)
        if (Entity* entity = EntityAt(kList_All, i); RunsThisFrame(entity))
            out.push_back(entity);
}

// @func 0x00456CF0 EntityJobSelectForPostUpdate
// Same selection, taken again after the update pass (entities killed or
// suspended during it drop out).
void EntityJobSelectForPostUpdate(std::vector<Entity*>& out)
{
    const uint32_t count = EntityCount(kList_All);
    for (uint32_t i = 0; i < count; ++i)
        if (Entity* entity = EntityAt(kList_All, i); RunsThisFrame(entity))
            out.push_back(entity);
}
// The trigger report queue lives in sly/objects/Trigger.cpp.
void FlushTriggerReports() { objects::FlushTriggerReports(); }
void EntityPostUpdateDone() { components::FlushDeferredReleases(); }
// The projectors' light volume renderer (0x0028BDB0): its draw callback on
// the world renderer's callback list and its draw/release call buffers.
// (The deferred releases are emptied by ResetEntityModule, 0x000CE110.)
void EntityModuleLevelStartHooks() { components::LightVolumeLevelStart(); }

// Places the projectors' light volumes for the view (0x0028D7B0).
void InstanceRenderPassDone(void* renderContext)
{
    components::PlaceLightVolumes(static_cast<const agl::AglRenderTarget*>(renderContext));
}
// Frame start of the projectors' light volumes (0x0028E320).
void ListDPassBegin() { components::QueueLightVolumes(); }

// The game world's second draw queue (0x004A6DF0).
void QueueObjectRenderRefresh(ape::world::ApeObj* object, bool recurse)
{
    hud::HudQueueObjectDraw2(object, recurse);
}

uint32_t GameWorldCurrentLevel() { return g_game ? g_game->pendingLevelHash : 0; }

// The travel sub state (SlyGameStates.cpp, UpdateTravel) carries the trip out.
void GameWorldRequestTravel(const TravelRequest& request)
{
    if (!g_game)
        return;
    g_game->ChangeState(1, 7);
    auto* data = reinterpret_cast<TravelDialogData*>(g_game->StateData(1));
    if (!data)
        return;
    data->spawnSlot = static_cast<uint32_t>(request.player);
    data->level = request.level;
    data->respawnPoint = request.respawnPoint;
    data->objectName = request.destObj;
    data->spawnObject = request.destObject;
    data->keepCharacterName = request.keepCharacterName;
    if (request.destControllable)
        ape::StrNCopy(data->levelName, request.destControllable, 0x40);
    else
        data->levelName[0] = '\0';
    data->interaction = static_cast<InteractionComponent*>(request.interaction);
}
void InteractionSetActive(EntityComponent* interaction, bool active)
{
    static_cast<InteractionComponent*>(interaction)->SetMarkerVisible(active);
}
void InteractionSetAlwaysHideContextual(EntityComponent* interaction, bool hide)
{
    auto* comp = static_cast<InteractionComponent*>(interaction);
    comp->interactFlags = hide ? (comp->interactFlags | InteractionComponent::kFlag_MarkerHidden)
                               : (comp->interactFlags & ~InteractionComponent::kFlag_MarkerHidden);
}

} // namespace entity
} // namespace sly

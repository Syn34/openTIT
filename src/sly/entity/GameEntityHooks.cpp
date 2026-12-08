// openTIT - Stubs for GameEntityHooks.h.
#include "sly/game/AudioVoices.h"
#include "sly/entity/GameEntityHooks.h"
#include "sly/entity/Character.h"

#include <cstdlib>

#include "sly/components/DeferredReleases.h"
#include "sly/components/FxComponent.h"
#include "sly/components/ProjectorComponent.h"
#include "sly/game/hud/HudHooks.h"

#include "sly/game/SlyGame.h"
#include "sly/objects/Trigger.h"
#include "sly/gameplay/Minigame.h"

namespace sly {
namespace entity {

void EntityShutdown(Entity* entity) { (void)entity; }
void DetachAnimScript(void* script) { (void)script; }
// TODO(0x002B7704)
void InteractionFinish(EntityComponent* interaction) { (void)interaction; }
void OrphanAndReleaseAnimScript(void* script) { (void)script; }
void SetAnimScriptPaused(void* script, bool paused) { (void)script; (void)paused; }
ape::world::ApeObj* ComponentRenderObject(EntityComponent* component) { (void)component; return nullptr; }
bool MinigameFlag30()
{
    const gameplay::Minigame* minigame = g_game ? g_game->minigame : nullptr;
    return minigame && (minigame->runFlags & gameplay::Minigame::kRun_Started);
}
GameCamera* MainGameCamera() { return nullptr; }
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
void SetComponentWord1C(EntityComponent* component, uint32_t value) { (void)component; (void)value; }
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

void DequeueEntityTransformCallback(Entity* entity) { (void)entity; }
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

// TODO(0x00456918): the suspension selection job; nothing changes state.
void EntityJobSelectSuspended(const EntitySuspendJobParams&, std::vector<uint16_t>& suspend,
                              std::vector<uint16_t>& resume)
{
    suspend.clear();
    resume.clear();
}
// TODO(0x00456A60): the deletion selection job; nothing is destroyed.
void EntityJobSelectDead(std::vector<uint16_t>& dead) { dead.clear(); }
// TODO(0x00456BA8 / 0x00456CF0): the update selection jobs. NOTE: every live
// entity is selected until the job's filter is known.
void EntityJobSelectForUpdate(std::vector<Entity*>& out)
{
    for (uint32_t i = 0; i < EntityCount(kList_All); ++i)
        if (Entity* entity = EntityAt(kList_All, i); entity && entity->IsAlive())
            out.push_back(entity);
}
void EntityJobSelectForPostUpdate(std::vector<Entity*>& out) { EntityJobSelectForUpdate(out); }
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

uint32_t GameWorldCurrentLevel() { return 0; }
void GameWorldRequestTravel(const TravelRequest& request) { (void)request; }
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

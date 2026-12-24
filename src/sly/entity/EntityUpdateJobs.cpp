// openTIT - The entity module's per-frame jobs.
//
// Each frame the game sorts the global entity list (Entity.cpp, list 0) with
// four selection jobs. On the console they are SPU programs started through
// 0x00456918 / 0x00456A60 / 0x00456BA8 / 0x00456CF0: the job reads the entity
// list, writes the indices or pointers of the entities it selects to an output
// list and clears a busy word when done; the game thread spins on the busy
// word before it walks the output. The port runs the selection on the calling
// thread (EntityJobSelect* in GameEntityHooks), so the waits disappear.
//
//   * suspension: entities to suspend / resume by distance (0x000CFBD0,
//     results applied by 0x000CFF4C);
//   * deletion: dead entities to destroy (0x000CF97C, 0x000CFA24);
//   * update: entities to run the update step on (0x000CE5D4, 0x000CF398);
//   * post-update: entities to run the post-update step on (0x000CF480,
//     0x000CF898).
#include "sly/entity/Entity.h"
#include "sly/entity/EntityHooks.h"
#include "sly/entity/EntityTuning.h"
#include "sly/entity/GameEntityHooks.h"
#include "sly/anim/AnimController.h"
#include "sly/components/CombatDefs.h"
#include "sly/components/Components.h"
#include "sly/components/DeferredReleases.h"
#include "sly/components/IKSolverDefs.h"
#include "sly/components/InventoryDescs.h"
#include "sly/components/ProjectorComponent.h"
#include "sly/objects/Trigger.h"
#include "sly/objects/WheeledVehicleParts.h"
#include "sly/game/SlyGame.h"

#include <algorithm>
#include <vector>

namespace sly {
namespace entity {

void FlushDeferredHits();
void ResetEntityLoadScopes();
void EntityUpdateStep(Entity* entity, float dt);
void EntityPostUpdateStep(Entity* entity, float dt);
void ClearDeferredHits();                 // ScriptedEntity.cpp
bool NamedInDeferredHits(const Entity* entity);
void DestroyEntityDefs();                 // EntityDefs.cpp
void ResetEntityDefInstanceCounters();    // EntityDefs.cpp
void DestroyEntityPlacements();           // EntityDefs.cpp
void ClearDeferredEntityEvents();         // EntityDefs.cpp
void DestroyComponentTemplates();         // Entity.cpp
void DestroySpawnDefs();                  // SpawnDefs.cpp

namespace {

// Distance beyond which entities are suspended (0x00F64734; negative: the
// default, Entity.CullDistDefault).
// NOTE: the console default comes from a tuning value at 0x01021C84,
// assumed to be Entity.CullDistDefault.
float g_suspendDistance = -1.0f;

// Output lists of the jobs (0x01015BC0/0x01017BD0 index lists for the
// suspension job, 0x01013BB0 for deletion, 0x01019BE0 / 0x0101DBF0 entity
// lists for the update passes).
std::vector<uint16_t> g_toSuspend;
std::vector<uint16_t> g_toResume;
std::vector<uint16_t> g_toDelete;
std::vector<Entity*> g_toUpdate;
std::vector<Entity*> g_toPostUpdate;

} // namespace

void SetEntitySuspendDistance(float distance) { g_suspendDistance = distance; }

// @func 0x000CE0A8 EntityModuleLevelStart
// Level start: empty entity list, fresh load scopes, the default suspension
// distance.
bool EntityModuleLevelStart()
{
    while (EntityCount(kList_All) != 0)
        RemoveEntityAt(kList_All, EntityCount(kList_All) - 1);
    ResetEntityLoadScopes();
    g_suspendDistance = -1.0f;
    EntityModuleLevelStartHooks();
    return true;
}

// @func 0x000CFBD0 StartEntitySuspendJob
// The job compares every entity with the camera view and the local player
// (the camera when there is no player) against the suspension distance.
void StartEntitySuspendJob()
{
    if (EntityCount(kList_All) == 0)
        return;
    EntitySuspendJobParams params;
    params.camera = GameCameraTransform();
    // The local player's character (game world +0x1070 block, +0x08).
    const Entity* player = g_game ? g_game->PlayerCharacter(0) : nullptr;
    params.player = player ? player->transform : params.camera;
    const float distance = g_suspendDistance < 0.0f ? g_entityCullDistDefault.Get() : g_suspendDistance;
    params.distanceSq = distance * distance;
    EntityJobSelectSuspended(params, g_toSuspend, g_toResume);
}

// @func 0x000CFF4C ApplyEntitySuspendJob
void ApplyEntitySuspendJob()
{
    for (uint16_t index : g_toSuspend) {
        Entity* entity = EntityAt(kList_All, index);
        if (entity && !(entity->flags & kEnt_Suspended)) {
            entity->flags |= kEnt_Suspended;
            entity->OnSuspend();
        }
    }
    g_toSuspend.clear();
    for (uint16_t index : g_toResume) {
        Entity* entity = EntityAt(kList_All, index);
        if (entity && (entity->flags & kEnt_Suspended)) {
            entity->flags &= ~kEnt_Suspended;
            entity->OnResume();
        }
    }
    g_toResume.clear();
}

// @func 0x000CF97C StartEntityDeleteJob
void StartEntityDeleteJob()
{
    if (EntityCount(kList_All) != 0)
        EntityJobSelectDead(g_toDelete);
}

// @func 0x000CFA24 FinishEntityDeleteJob
// Destroys the selected entities, last index first, swap-removing each
// from the list. An entity whose reference count went negative gets its
// slot 19 call first. NOTE: the role of that call is not known.
void FinishEntityDeleteJob()
{
    for (size_t i = g_toDelete.size(); i-- > 0 && EntityCount(kList_All) != 0;) {
        const uint16_t index = g_toDelete[i];
        Entity* entity = EntityAt(kList_All, index);
        if (NamedInDeferredHits(entity))
            continue;   // PC: goes in the next frame, once its hits are delivered
        if (entity->interactionCount < 0)
            entity->GetDebugName();
        entity->interactionCount = 0;
        delete entity;
        RemoveEntityAt(kList_All, index);
    }
    g_toDelete.clear();
}

// A released entity leaves the update lists (part of Entity::Release).
void ForgetQueuedEntity(Entity* entity)
{
    std::replace(g_toUpdate.begin(), g_toUpdate.end(), entity, static_cast<Entity*>(nullptr));
    std::replace(g_toPostUpdate.begin(), g_toPostUpdate.end(), entity, static_cast<Entity*>(nullptr));
}

// @func 0x000CE5D4 StartEntityUpdateJob
void StartEntityUpdateJob()
{
    g_toUpdate.clear();
    if (EntityCount(kList_All) != 0)
        EntityJobSelectForUpdate(g_toUpdate);
}

// @func 0x000CF398 RunEntityUpdates
// Deferred hits and trigger reports first, then the update step of every
// selected entity.
void RunEntityUpdates(float dt)
{
    FlushDeferredHits();
    FlushTriggerReports();
    // An update may release other entities (ForgetQueuedEntity).
    for (size_t i = 0; i < g_toUpdate.size(); ++i)
        if (Entity* entity = g_toUpdate[i])
            EntityUpdateStep(entity, dt);
    g_toUpdate.clear();
}

// @func 0x000CF480 StartEntityPostUpdateJob
void StartEntityPostUpdateJob()
{
    g_toPostUpdate.clear();
    if (EntityCount(kList_All) != 0)
        EntityJobSelectForPostUpdate(g_toPostUpdate);
}

// @func 0x000CF898 RunEntityPostUpdates
void RunEntityPostUpdates(float dt)
{
    for (size_t i = 0; i < g_toPostUpdate.size(); ++i)
        if (Entity* entity = g_toPostUpdate[i])
            EntityPostUpdateStep(entity, dt);
    g_toPostUpdate.clear();
    EntityPostUpdateDone();
}

// @func 0x000CE110 ResetEntityModule
// Empties the entity module for a level change: referenced entities still
// alive are released, then every entity is destroyed (a warning names those
// still held), and the per-frame queues are emptied. With `unload` the
// level's definitions, placements, spawn tables, component templates and
// the definition tables of the components go too; otherwise only the
// instance name counters start over.
void ResetEntityModule(bool unload)
{
    ClearDeferredHits();
    objects::ClearTriggerReports();
    components::ResetDeferredReleases();
    components::ProjectorComponent::ResetDrawList();

    for (uint32_t i = 0; i < EntityCount(kList_All); ++i) {
        Entity* entity = EntityAt(kList_All, i);
        if (entity && entity->interactionCount > 0 && (entity->flags & kEnt_Alive))
            entity->Release(true);
    }
    // PC: dying triggers have just reported who left them. The entities of those
    // reports go now, so nothing of it may wait for the next frame (the console
    // reads the freed entities then).
    objects::ClearTriggerReports();
    for (uint32_t i = 0; i < EntityCount(kList_All); ++i) {
        Entity* entity = EntityAt(kList_All, i);
        if (!entity)
            continue;
        if (entity->interactionCount != 0)
            (void)entity->GetDebugName();   // for the "still referenced" warning (stripped)
        entity->interactionCount = 0;
        delete entity;
    }
    ClearEntityList(kList_All);
    objects::DropTriggerReports();
    components::LiveComponents().clear();

    if (unload) {
        ClearDeferredEntityEvents();
        DestroyEntityDefs();
        DestroyEntityPlacements();
        DestroySpawnDefs();
        components::ClearCombatDefs();
        anim::ClearAnimMaps();
        components::ClearInventoryDescs();
        components::ClearIKSolverDefs();
        objects::ClearWheelDescRegistry();
        ClearDefsE452FC60();
        ClearDefs1F7B9E20();
        components::LiveComponents().clear();
        DestroyComponentTemplates();
        components::ClearShootingAttacks();
    } else {
        ResetEntityDefInstanceCounters();
    }

    g_toDelete.clear();
    g_toSuspend.clear();
    g_toResume.clear();
    g_toUpdate.clear();
    g_toPostUpdate.clear();
    ResetEntityLoadScopes();
    g_suspendDistance = -1.0f;
}

// @func 0x000CE5B0 ShutDownEntityModule
// The game's destructor: everything goes.
void ShutDownEntityModule()
{
    ResetEntityModule(true);
}

} // namespace entity
} // namespace sly

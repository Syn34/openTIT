// openTIT - Game world: spawning the players and their companions at level
// start.
//
// The tracked goal names a character for every checkpoint. The local players
// switch to their checkpoint's character; the other characters are spawned
// as "paused" companions (SlyGame::pausedEntities) that the player can swap
// to later, driven by the AI meanwhile.
#include "sly/tuning/GameTuning.h"
#include "sly/game/SlyGame.h"

#include <cstdio>
#include <vector>

#include "ape/world/ApeBase.h"
#include "ape/world/ApeObj.h"
#include "ape/core/ApeString.h"
#include "sly/anim/AnimController.h"
#include "sly/entity/Character.h"
#include "sly/entity/Entity.h"
#include "sly/entity/EntityDef.h"
#include "sly/camera/CameraModes.h"
#include "sly/entity/CharacterHooks.h"
#include "sly/entity/GameCamera.h"
#include "sly/entity/ScriptedEntity.h"
#include "sly/game/AudioSystem.h"
#include "sly/game/hud/HudManager.h"
#include "sly/objects/SimpleWheeledVehicle.h"
#include "sly/objects/TriggerCamera.h"
#include "sly/objects/WheeledVehicle.h"
#include "sly/game/FileStreaming.h"
#include "sly/game/GamePlayer.h"
#include "sly/game/LevelParams.h"
#include "sly/game/goals/Goal.h"
#include "sly/game/goals/JobManager.h"
#include "sly/game/GameShellHooks.h"
#include "sly/levels/GameServices.h"
#include "sly/levels/LevelServices.h"
#include "sly/levels/ScriptServices.h"

namespace sly {

namespace {

// Goal flag (+0x14) of goals whose checkpoints carry companion characters.
// NOTE: name guessed from its only use here.
constexpr uint32_t kGoalFlag_SpawnsCompanions = 0x20;
// LevelParams::flags bit 26 (attribute 0x2A535E79): resolve the sound names
// again once the character packs are in.
constexpr uint32_t kLevelFlag_ResolveSounds = 1u << 26;
// Definition class bit (+0x14) of character definitions.
constexpr uint32_t kDefClass_Character = 0x08;
// Placement bits (+0x84) the companion spawn clears after construction.
constexpr uint32_t kPlacementClearBits = 0x1FE00000;
// Entity class bit cleared once a companion is configured.
// NOTE: meaning unknown.
constexpr uint64_t kClass_01 = 0x01;
// Light groups of the silhouette characters' render instances.
constexpr uint32_t kSilhouetteLightGroups = 0xD000;
// Entity type bit (+0xC0 word 0, bit 3) of player-controllable characters.
constexpr uint32_t kTypeBit_Controllable = 3;

// The character definition's four "linked" slots hold the stream group ids of
// its character packs (the console passes them straight to the streamer).
uint32_t CharacterPackGroup(entity::EntityDef* def, uint32_t index)
{
    auto* character = static_cast<entity::CharacterDef*>(def);
    return character->LinkedName(index);
}

// World transform of the goal's checkpoint point for `index`, if the goal
// names one that exists in the level.
// NOTE: the console takes the point's local transform (+0x10) here.
bool CheckpointPointTransform(goals::Goal* goal, int index, ape::Matrix34* out)
{
    if (!goal->Field8F4(index))
        return false;
    ape::world::ApeObj* point =
        ape::world::FindObject(goal->Field8F4(index), ape::world::kObjType_PointInstance);
    if (!point)
        return false;
    *out = point->m_local;
    return true;
}

} // namespace

// @func 0x00486854 SlyGame::SpawnPlayers
void SlyGame::SpawnPlayers()
{
    goals::Goal* goal = nullptr;
    if (levelParams && !levelParams->players.empty())
        goal = game::GetJobManager()->trackedGoal;

    if (goal && (goal->flags & kGoalFlag_SpawnsCompanions)) {
        // Load the character packs at once.
        for (int i = 0; i < 9; ++i) {
            if (!goal->checkpoints[i])
                continue;
            // NOTE: the console looks up the first checkpoint's definition on
            // every pass, not checkpoint i's.
            entity::EntityDef* def = entity::FindEntityDef(goal->checkpoints[0]);
            if (!def || !(def->classBits & kDefClass_Character))
                continue;
            for (uint32_t pack = 0; pack < 4; ++pack)
                game::LoadStreamGroupNow(CharacterPackGroup(def, pack));
        }
        if (levelParams->flags & kLevelFlag_ResolveSounds)
            audio::ResolveSoundNames();

        // Spawn a paused companion per checkpoint character.
        int slot = 0;
        for (int i = 0; i < 9; ++i) {
            if (!goal->checkpoints[i])
                continue;
            ape::Matrix34 transform;
            DefaultSpawnTransform(slot, &transform);
            CheckpointPointTransform(goal, i, &transform);
            // NOTE: the definition comes from the spawn counter's checkpoint,
            // the point from the scanned one; they agree while the goal's
            // checkpoints are filled from the front.
            entity::EntityDef* def = entity::FindEntityDef(goal->checkpoints[slot]);
            if (!def)
                continue;
            char name[0x28];
            std::snprintf(name, sizeof(name), "Player%02d_Controllable", slot + 1);
            entity::EntityPlacement placement(name, def, nullptr, transform, ape::world::kWorldUnitScale,
                                              true, false, 0);
            placement.bits84 &= ~kPlacementClearBits;
            pausedEntities[slot] = def->Spawn(&placement);
            ConfigureCompanion(slot, false);
            ++slot;
        }
    }

    // Place the local players.
    goal = game::GetJobManager()->trackedGoal;
    for (int i = 0; i < localPlayerCount; ++i) {
        GamePlayer& player = players[i];
        player.field_02 = static_cast<uint8_t>(i);
        DefaultSpawnTransform(i, &player.spawnTransform);
        if (goal && goal->checkpoints[i])
            CheckpointPointTransform(goal, i, &player.spawnTransform);
        SwitchPlayerCharacter(player, player.characterDef, &player.spawnTransform, false, false, false, false);
        player.meter = player.meterMax;
        player.flags |= GamePlayer::kFlag_MeterHold;
    }
}

// @func 0x004865EC SlyGame::ConfigureCompanion
void SlyGame::ConfigureCompanion(int slot, bool enable)
{
    entity::Entity* entity = pausedEntities[slot];
    if (!entity)
        return;

    // The level's player record for the character.
    // NOTE: with class bit 0x20 set the console looks for the constant
    // 0x14120 instead of the definition's name; no record has it.
    uint32_t key = 0;
    if (entity->classBits & entity::kClass_20)
        key = 0x14120;
    else if (entity->def)
        key = entity->def->nameHash;
    const LevelParams::PlayerDef* record = nullptr;
    for (const LevelParams::PlayerDef& candidate : levelParams->players) {
        if (candidate.defNameHash == key) {
            record = &candidate;
            break;
        }
    }

    if (record && entity->HasTypeBit(kTypeBit_Controllable)) {
        auto* character = static_cast<entity::Character*>(entity);
        if (record->flag38) {
            // Hand the character to its AI controller.
            if (character->field_17C)
                character->field_17C->SetOption(false);
            character->UseAIController();
            if (character->field_17C)
                character->field_17C->SetOption(true);
        } else {
            character->field_17C = character->controller;
            if (character->field_17C)
                character->field_17C->SetOption(false);
        }
    }

    if (entity::EntityComponent* targeting = entity::EntityTargeting(entity)) {
        targeting->SetOption(enable);
        if (!enable)
            game::TargetingClearTargets(targeting);
    }
    if (entity::EntityComponent* component = entity::EntityComponent01(entity))
        component->SetOption(enable);
    entity->classBits &= ~kClass_01;
}

// @func 0x0046B9F8 SlyGame::SetUpWindowSilhouettes
void SlyGame::SetUpWindowSilhouettes()
{
    ReleaseBorrowedEntities();
    if (!levelParams || levelParams->silhouettes.empty())
        return;

    // NOTE: the console has room for four records and does not check.
    size_t count = levelParams->silhouettes.size();
    if (count > 4)
        count = 4;
    borrowedCount = static_cast<uint8_t>(count);
    for (size_t i = 0; i < count; ++i) {
        const LevelParams::WindowSilhouette& silhouette = levelParams->silhouettes[i];
        BorrowedEntities& record = borrowed[i];
        // NOTE: the console walks the geometry instance pool comparing names.
        record.geometry = silhouette.meshName ? ape::world::FindGeomInstance(silhouette.meshName) : nullptr;
        record.material = silhouette.materialName ? levels::FindLiveMaterial(silhouette.materialName) : nullptr;
        record.camera = levels::FindCameraInstance(silhouette.camera);
        record.bgColor0 = silhouette.bgColor0;
        record.bgColor1 = silhouette.bgColor1;

        for (int c = 0; c < 4; ++c) {
            const LevelParams::SilhouetteCharacter& character = silhouette.characters[c];
            record.entities[c] = nullptr;
            if (!character.name)
                continue;
            entity::EntityPlacement placement("", nullptr);
            if (!character.text.empty())
                ape::StrCopyBounded(placement.name, character.text.c_str(), sizeof(placement.name) - 1);
            if (character.spawnPoint) {
                // The point's world transform.
                if (ape::world::ApeObj* point =
                        ape::world::FindObject(character.spawnPoint, ape::world::kObjType_PointInstance))
                    placement.transform = point->m_world;
            }
            entity::Entity* spawned = entity::SpawnEntity(character.name, placement);
            record.entities[c] = spawned;
            if (!spawned)
                continue;

            // Kept out of the world until the silhouette view shows it.
            ++spawned->interactionCount;
            spawned->SetBusyFlag(true);
            spawned->SetVisible(false, true, true, true);
            ape::ApeRefCounted* node = reinterpret_cast<ape::ApeRefCounted*>(spawned->object);
            if (node && levels::ObjectIsRenderInstance(node)) {
                levels::RenderInstanceSetLightGroupMask(node, kSilhouetteLightGroups);
                if (levels::RenderInstanceShown(node)) {
                    levels::RenderInstanceSetShown(node, false);
                    levels::RenderInstanceRefresh(node);
                }
            }
            if (character.idleAnim)
                spawned->PlayClipByHash(1.0f, 0.25f, 0.0f, character.idleAnim, 0, true);
            // Animate every frame regardless of distance.
            if (auto* anim = static_cast<anim::AnimController*>(spawned->animController))
                anim->flags &= ~anim::AnimController::kFlag_DistanceLod;
        }
    }
}

namespace {

// Entity type bits the switch looks at.
constexpr uint32_t kTypeBit_Health = 1;        // ScriptedEntity: health (+0x158/+0x15C)
constexpr uint32_t kTypeBit_Character = 3;
constexpr uint32_t kTypeBit_08 = 8;            // NOTE: a third kind of followed entity
constexpr uint32_t kTypeBit_Vehicle = 74;
// Camera mode type of FollowCameraMode (its SetTarget is 0x001088E4).
constexpr int32_t kCamMode_Type1 = 1;

uint32_t DefName(const entity::Entity* e)
{
    return (e && e->def) ? e->def->nameHash : 0;
}

// Vehicle camera kind of a vehicle definition (+0xF0).
int VehicleKind(const entity::Entity* e)
{
    return VehicleDefCameraKind(e->def);
}

// The camera modes from the top down whose target is `from` follow `to`.
// `vehicles`: vehicle modes too; `fixed`: fixed modes too; default modes
// without a target also take `to` when `adoptFree` is set.
void RetargetCameraModes(entity::GameCamera* camera, entity::Entity* from, entity::Entity* to, bool vehicles,
                         bool fixed, bool adoptFree)
{
    for (camera::CameraMode* mode = camera->TopMode(); mode; mode = camera->ModeBelow(mode)) {
        const int32_t type = mode->GetType();
        entity::Entity* target = mode->GetTarget();
        if (vehicles && type == camera::kCamMode_Vehicle) {
            if (target == from)
                static_cast<camera::VehicleCameraMode*>(mode)->SetTarget(to);
        } else if (vehicles && type == camera::kCamMode_HavokVehicle) {
            if (target == from)
                static_cast<camera::HavokVehicleCameraMode*>(mode)->SetTarget(to);
        } else if (type == kCamMode_Type1) {
            if (target == from)
                CameraMode1SetTarget(mode, to);
        } else if (type == camera::kCamMode_Default) {
            if (target == from || (adoptFree && !target))
                static_cast<camera::DefaultCameraMode*>(mode)->SetTarget(to);
        } else if (type == camera::kCamMode_Spline) {
            if (target == from)
                static_cast<camera::SplineCameraMode*>(mode)->SetTarget(to);
        } else if (fixed && type == camera::kCamMode_Fixed) {
            if (target == from) {
                auto* fixedMode = static_cast<camera::FixedCameraMode*>(mode);
                if (fixedMode->target)
                    fixedMode->target->Release(false);
                fixedMode->target = to;
                if (to)
                    ++to->interactionCount;
            }
        }
    }
}

} // namespace

// @func 0x00484BE0 SlyGame::SwitchPlayerCharacter
void SlyGame::SwitchPlayerCharacter(GamePlayer& player, uint32_t defName, const ape::Matrix34* transform,
                                    bool keepCamera, bool moveWatchers, bool keepHealth, bool snapToGround,
                                    bool refreshMarker)
{
    if (!defName)
        defName = player.characterDef;
    if (player.character && DefName(player.character) == defName)
        return;
    if (!defName)
        return;
    entity::EntityDef* def = entity::FindEntityDef(defName);
    if (!def)
        return;

    entity::Entity* old = player.character;
    const bool oldCharacter = old && old->HasTypeBit(kTypeBit_Character);
    const bool oldVehicle = old && old->HasTypeBit(kTypeBit_Vehicle);
    const bool oldBit8 = old && old->HasTypeBit(kTypeBit_08);
    const int oldVehicleKind = oldVehicle ? VehicleKind(old) : 4;
    const bool oldHealth = old && old->HasTypeBit(kTypeBit_Health);
    float healthShare = 1.0f;
    if (oldHealth) {
        auto* scripted = static_cast<entity::ScriptedEntity*>(old);
        if (scripted->maxHealth > 0.0f)
            healthShare = scripted->health / scripted->maxHealth;
    }

    // The triggers watching the old character: camera triggers let go of
    // it, or (moveWatchers) every watcher leaves it to watch the new one.
    std::vector<objects::TriggerBase*> movedWatchers;
    if (old && old->watchers) {
        auto& watchers = *old->watchers;
        if (!moveWatchers) {
            for (uint32_t i = 0; i < watchers.Count(); ++i) {
                auto* trigger = dynamic_cast<objects::CameraTrigger*>(static_cast<entity::Entity*>(watchers[i]));
                if (trigger) {
                    trigger->ReleaseCameraMode();
                    trigger->OnExit(old);
                }
            }
        } else {
            while (watchers.Count() != 0) {
                void* watcher = watchers[0];
                auto* trigger = dynamic_cast<objects::TriggerBase*>(static_cast<entity::Entity*>(watcher));
                if (trigger) {
                    trigger->OnExit(old);
                    movedWatchers.push_back(trigger);
                }
                // NOTE: leaving takes the watcher off the list on the console.
                if (watchers.Count() != 0 && watchers[0] == watcher)
                    old->RemoveWatcher(watcher);
            }
        }
    }

    // Character packs: the new character's are loaded, the old one's that
    // the new one does not share are dropped.
    if (levelParams && (levelParams->flags & kLevelFlag_ResolveSounds)) {
        entity::EntityDef* oldDef =
            (oldCharacter && old->def && (old->def->classBits & kDefClass_Character)) ? old->def : nullptr;
        entity::EntityDef* newDef = (def->classBits & kDefClass_Character) ? def : nullptr;
        if (oldDef && newDef) {
            auto* newCharacterDef = static_cast<entity::CharacterDef*>(newDef);
            for (uint32_t i = 0; i < 4; ++i) {
                uint32_t group = CharacterPackGroup(oldDef, i);
                if (group && newCharacterDef->FindLinkedName(static_cast<entity::CharacterDef*>(oldDef)->LinkedName(i)) == -1)
                    game::CancelStreamGroup(group);
            }
            PhysicsMemoryGarbageCollect();
            for (uint32_t i = 0; i < 4; ++i)
                game::LoadStreamGroupNow(CharacterPackGroup(newDef, i));
        } else if (newDef) {
            for (uint32_t i = 0; i < 4; ++i)
                game::LoadStreamGroupNow(CharacterPackGroup(newDef, i));
        } else if (oldDef) {
            for (uint32_t i = 0; i < 4; ++i)
                game::CancelStreamGroup(CharacterPackGroup(oldDef, i));
            PhysicsMemoryGarbageCollect();
        }
        audio::ResolveSoundNames();
    }

    // The old character's restore point carries over to a new character.
    ape::Matrix34 restoreTransform = ape::world::kWorldIdentity;
    uint8_t restoreStates[2] = {};
    ape::world::ApeSplineInstance* restoreSpline = nullptr;
    float restoreSplineT = 0.0f;
    if (oldCharacter) {
        auto* character = static_cast<entity::Character*>(old);
        restoreTransform = character->restoreTransform;
        restoreStates[0] = character->restoreStates[0];
        restoreStates[1] = character->restoreStates[1];
        restoreSpline = character->restoreSpline;
        restoreSplineT = character->restoreSplineT;
    }

    const ape::Matrix34 placeAt = transform ? *transform : (old ? old->transform : ape::world::kWorldIdentity);
    const uint8_t slotByte = old ? uint8_t(old->flags >> 24) : player.index;

    if (old) {
        old->SetVisible(false, true, true, true);
        old->Release(false);
        old->Release(true);
    }

    // Take over the paused companion of that definition, or spawn one.
    const uint8_t slot = player.field_02;
    entity::Entity* spawned = pausedEntities[slot];
    if (!spawned || DefName(spawned) != def->nameHash) {
        char name[0x28];
        std::snprintf(name, sizeof(name), "Player%02d_Controllable", slot + 1);
        entity::EntityPlacement placement(name, def, nullptr, placeAt, ape::world::kWorldUnitScale, true, false, 0);
        // The player slot goes into the entity's flags.
        placement.bits84 = (placement.bits84 & ~kPlacementClearBits) | ((uint32_t(slotByte) << 21) & kPlacementClearBits);
        spawned = def->Spawn(&placement);
    }

    if (spawned) {
        player.character = spawned;
        pausedEntities[slot] = spawned;
        ++spawned->interactionCount;
        spawned->ResetState();
        spawned->classBits |= kClass_01;
        if (spawned->HasTypeBit(kTypeBit_Character)) {
            auto* character = static_cast<entity::Character*>(spawned);
            if (!snapToGround)
                // NOTE: the console leaves the second argument unset.
                entity::CharacterSettleAfterMove(spawned, 3.0f, 0, 0x10000);
            else
                game::CharacterSnapToGround(spawned);
            if (oldCharacter) {
                character->restoreStates[0] = restoreStates[0];
                character->restoreStates[1] = restoreStates[1];
                character->restoreTransform = restoreTransform;
                character->restoreSpline = restoreSpline;
                character->restoreSplineT = restoreSplineT;
            }
            if (entity::EntityComponent* targeting = entity::EntityTargeting(spawned)) {
                targeting->SetOption(true);
                game::TargetingSetEnabled(targeting, false);
            }
            if (entity::EntityComponent* component = character->GetComponent194())
                component->SetOption(true);
            character->field_17C = character->controller;
            if (character->field_17C)
                character->field_17C->SetOption(true);
        }
        const char* displayName = spawned->def->GetDisplayName();
        if (displayName && displayName[0] != '\0') {
            hud::RequestScreen(slot != 0, displayName);
            if (refreshMarker)
                RefreshContextualMarker(slot);
        }
    }

    // The camera.
    entity::Entity* current = player.character;
    if (current && uint8_t(current->flags >> 24) == 0) {
        const bool sameCharacter = oldCharacter && current->HasTypeBit(kTypeBit_Character);
        const bool sameVehicle = oldVehicle && current->HasTypeBit(kTypeBit_Vehicle);
        const bool sameBit8 = oldBit8 && current->HasTypeBit(kTypeBit_08);
        if (keepCamera && sameCharacter) {
            if (camera)
                RetargetCameraModes(camera, old, current, false, false, true);
        } else if (keepCamera && sameVehicle) {
            if (oldVehicleKind == VehicleKind(current)) {
                if (camera)
                    RetargetCameraModes(camera, old, current, true, false, false);
            } else {
                AttachCameraTo(player);
            }
        } else if (keepCamera && sameBit8) {
            if (camera)
                RetargetCameraModes(camera, old, current, false, true, false);
        } else {
            AttachCameraTo(player);
        }
    }

    if (old) {
        if (moveWatchers) {
            for (objects::TriggerBase* trigger : movedWatchers)
                if (player.character)
                    trigger->OnEnter(player.character);
        }
        if (keepHealth) {
            entity::Entity* now = player.character;
            if (now && now->HasTypeBit(kTypeBit_Health) && oldHealth) {
                auto* scripted = static_cast<entity::ScriptedEntity*>(now);
                const float health = healthShare * scripted->maxHealth;
                const float clamped = health < scripted->maxHealth ? health : scripted->maxHealth;
                scripted->health = clamped > 0.0f ? clamped : 0.0f;
            }
        }
        if (old == pausedEntities[slot])
            pausedEntities[slot] = player.character;
    }
}

// @func 0x00486FF4 SlyGame::SwapToCompanion
void SlyGame::SwapToCompanion(uint32_t playerIndex, uint32_t slot)
{
    GamePlayer& player = players[playerIndex];
    entity::Entity* companion = pausedEntities[slot];
    if (!companion || player.character == companion) {
        // Nothing to swap: the current character is the player's again.
        if (entity::Entity* character = player.character) {
            ConfigureCompanion(player.field_02, true);
            character->classBits |= kClass_01;
            if (character->HasTypeBit(kTypeBit_Controllable)) {
                auto* c = static_cast<entity::Character*>(character);
                c->field_17C = c->controller;
                if (c->field_17C)
                    c->field_17C->SetOption(true);
                c->SetFlag3C8Bit1();
            }
        }
        return;
    }

    entity::Entity* old = player.character;
    const bool hadOld = old != nullptr;
    bool oldCharacter = false;
    if (old) {
        if (old->HasTypeBit(kTypeBit_Controllable)) {
            oldCharacter = true;
            if (entity::EntityComponent* component = entity::EntityComponent25(old))
                component->ResetState();
            static_cast<entity::Character*>(old)->HideHudPrompts();
            static_cast<entity::Character*>(old)->DropAbilityPrompts();   // PC: see there
        }
        old->Release(false);
    }

    ConfigureCompanion(int(slot), false);
    player.field_02 = static_cast<uint8_t>(slot);
    if (pausedEntities[slot])
        player.character = pausedEntities[slot];
    entity::Entity* current = player.character;
    ++current->interactionCount;
    current->classBits |= kClass_01;

    bool newCharacter = false;
    if (current->HasTypeBit(kTypeBit_Controllable)) {
        newCharacter = true;
        auto* c = static_cast<entity::Character*>(current);
        if (entity::EntityComponent* targeting = entity::EntityTargeting(current)) {
            targeting->SetOption(true);
            game::TargetingSetEnabled(targeting, false);
        }
        if (entity::EntityComponent* component = c->GetComponent194())
            component->SetOption(true);
        c->field_17C = c->controller;
        if (c->field_17C)
            c->field_17C->SetOption(true);
        c->SetFlag3C8Bit1();
    } else if (current->HasTypeBit(kTypeBit_Vehicle)) {
        if (entity::EntityComponent* targeting = entity::EntityTargeting(current)) {
            targeting->SetOption(true);
            game::TargetingSetEnabled(targeting, false);
        }
        if (entity::EntityComponent* component = entity::EntityComponent01(current))
            component->SetOption(true);
        // The two wheeled vehicle kinds hand control back to the pad.
        if (auto* wheeled = dynamic_cast<objects::WheeledVehicle*>(current)) {
            wheeled->GiveControlToPlayer();
            if (wheeled->controller)
                wheeled->controller->SetOption(true);
        }
        if (auto* simple = dynamic_cast<objects::SimpleWheeledVehicle*>(current)) {
            simple->GiveControlToPlayer();
            if (simple->controller)
                simple->controller->SetOption(true);
        }
    }

    const char* displayName = current->def->GetDisplayName();
    if (displayName && displayName[0] != '\0') {
        hud::RequestScreen((playerIndex & 0xFF) != 0, displayName);
        RefreshContextualMarker(playerIndex);
    }

    // A change between character and non-character needs a new camera.
    if (hadOld && oldCharacter != newCharacter) {
        AttachCameraTo(player);
        return;
    }
    if (!playerCameraMode)
        return;
    const int32_t type = playerCameraMode->GetType();
    if (type == kCamMode_Type1)
        CameraMode1SetTarget(playerCameraMode, current);
    else if (type == camera::kCamMode_Default)
        static_cast<camera::DefaultCameraMode*>(playerCameraMode)->SetTarget(current);
    else if (type == camera::kCamMode_Spline)
        static_cast<camera::SplineCameraMode*>(playerCameraMode)->SetTarget(current);
    playerCameraMode->Activate();
}

// @func 0x00487670 SlyGame::UseGoalCharacters
void SlyGame::UseGoalCharacters(goals::Goal* goal)
{
    if (!goal)
        return;

    // Load the packs of the goal's characters.
    std::vector<uint32_t> packs;
    for (int i = 0; i < 9; ++i) {
        if (!goal->checkpoints[i])
            continue;
        entity::EntityDef* def = entity::FindEntityDef(goal->checkpoints[i]);
        if (!def || !(def->classBits & kDefClass_Character))
            continue;
        for (uint32_t pack = 0; pack < 4; ++pack) {
            const uint32_t group = CharacterPackGroup(def, pack);
            game::LoadStreamGroupNow(group);
            if (group)
                packs.push_back(group);
        }
    }
    if (levelParams && (levelParams->flags & kLevelFlag_ResolveSounds))
        audio::ResolveSoundNames();

    // The characters in checkpoint order: companions of the definition are
    // reused, the others spawn at their checkpoint point (or the default).
    std::vector<entity::Entity*> characters;
    for (int i = 0; i < 9; ++i) {
        const uint32_t name = goal->checkpoints[i];
        if (!name)
            continue;
        entity::Entity* existing = nullptr;
        for (entity::Entity* paused : pausedEntities) {
            if (paused && (DefName(paused) == name || (name == 0x14120 && (paused->classBits & entity::kClass_20)))) {
                existing = paused;
                break;
            }
        }
        if (existing) {
            characters.push_back(existing);
            continue;
        }
        ape::Matrix34 transform;
        DefaultSpawnTransform(i, &transform);
        const int index = goal->CheckpointIndex(name);
        if (index != -1)
            CheckpointPointTransform(goal, index, &transform);
        entity::EntityDef* def = entity::FindEntityDef(name);
        if (!def)
            continue;
        char placementName[0x28];
        std::snprintf(placementName, sizeof(placementName), "Player%02d_Controllable", i + 1);
        entity::EntityPlacement placement(placementName, def, nullptr, transform, ape::world::kWorldUnitScale,
                                          true, false, 0);
        placement.bits84 &= ~kPlacementClearBits;
        characters.push_back(def->Spawn(&placement));
    }

    // Swap the companion slots over.
    for (uint32_t i = 0; i < 9; ++i) {
        entity::Entity* previous = pausedEntities[i];
        bool kept = false;
        bool dropRef = false;
        if (previous) {
            for (entity::Entity* character : characters) {
                if (character == previous) {
                    kept = true;
                    break;
                }
            }
            if (!kept) {
                // Its packs go unless a goal character shares them.
                if (previous->HasTypeBit(kTypeBit_Controllable)) {
                    for (uint32_t pack = 0; pack < 4; ++pack) {
                        const uint32_t group = CharacterPackGroup(previous->def, pack);
                        if (!group)
                            continue;
                        bool shared = false;
                        for (uint32_t other : packs)
                            shared = shared || other == group;
                        if (!shared)
                            game::CancelStreamGroup(group);
                    }
                }
                previous->Release(true);
                dropRef = true;
                pausedEntities[i] = nullptr;
            }
        }
        if (i < characters.size()) {
            entity::Entity* character = characters[i];
            pausedEntities[i] = character;
            char placementName[0x28];
            std::snprintf(placementName, sizeof(placementName), "Player%02d_Controllable", i + 1);
            if (character)
                character->SetName(placementName);
            if (i == 0) {
                SwapToCompanion(0, 0);
                dropRef = false;
            } else {
                ConfigureCompanion(int(i), true);
                dropRef = !kept;
            }
        }
        if (dropRef && previous)
            previous->Release(false);
    }
    PhysicsMemoryGarbageCollect();
}

// @func 0x004883C0 CharacterHudColor
ape::xml::Color8 CharacterHudColor(uint32_t nameHash, ape::xml::Color8 fallback)
{
    struct Entry {
        uint32_t name;
        const ape::TuningColor* color;
    };
    static const Entry kColors[] = {
        {0x00014120u, &g_gameColorSly},           {ape::NameHash("Murray"), &g_gameColorMurray},
        {ape::NameHash("Bentley"), &g_gameColorBentley},       {ape::NameHash("Rioichi"), &g_gameColorRioichi},
        {ape::NameHash("KidCooper"), &g_gameColorKidCooper},     {ape::NameHash("CavemanCooper"), &g_gameColorCavemanCooper},
        {ape::NameHash("SirGalleth"), &g_gameColorSirGalleth},    {ape::NameHash("Salim"), &g_gameColorSalim},
        {ape::NameHash("CarmelitaFox"), &g_gameColorCarmelita},
        {ape::NameHash("SafeHouse"), &g_gameColorSafehouse},     {ape::NameHash("Safe"), &g_gameColorSafe},
        {ape::NameHash("ElJefe"), &g_gameColorElJefe},        {ape::NameHash("ToothPick"), &g_gameColorToothpick},
        {ape::NameHash("Grizz"), &g_gameColorGrizz},         {ape::NameHash("BlackKnight"), &g_gameColorBlackKnight},
        {ape::NameHash("MissDecibel"), &g_gameColorMissDecibel},   {ape::NameHash("Paradox"), &g_gameColorParadox},
    };
    for (const Entry& entry : kColors) {
        if (entry.name == nameHash)
            return entry.color->Get();
    }
    return fallback;
}

} // namespace sly

// openTIT - Game world: spawning the players and their companions at level
// start.
//
// The tracked goal names a character for every checkpoint. The local players
// switch to their checkpoint's character; the other characters are spawned
// as "paused" companions (SlyGame::pausedEntities) that the player can swap
// to later, driven by the AI meanwhile.
#include "sly/game/SlyGame.h"

#include <cstdio>

#include "ape/world/ApeBase.h"
#include "ape/world/ApeObj.h"
#include "ape/core/ApeString.h"
#include "sly/anim/AnimController.h"
#include "sly/entity/Character.h"
#include "sly/entity/Entity.h"
#include "sly/entity/EntityDef.h"
#include "sly/game/AudioSystem.h"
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
    return static_cast<uint32_t>(reinterpret_cast<uintptr_t>(character->LinkedDef(index)));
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
        record.geometry = silhouette.field_00 ? ape::world::FindGeomInstance(silhouette.field_00) : nullptr;
        record.material = silhouette.field_04 ? levels::FindLiveMaterial(silhouette.field_04) : nullptr;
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
            if (character.field_0C) {
                // The point's world transform.
                if (ape::world::ApeObj* point =
                        ape::world::FindObject(character.field_0C, ape::world::kObjType_PointInstance))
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
            if (character.field_08)
                spawned->PlayClipByHash(1.0f, 0.25f, 0.0f, character.field_08, 0, true);
            // Animate every frame regardless of distance.
            if (auto* anim = static_cast<anim::AnimController*>(spawned->animController))
                anim->flags &= ~anim::AnimController::kFlag_DistanceLod;
        }
    }
}

} // namespace sly

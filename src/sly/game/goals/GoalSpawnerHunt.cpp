// openTIT - Goal type 0x22, see GoalSpawnerHunt.h.
#include "sly/game/goals/GoalSpawnerHunt.h"

#include "sly/entity/Entity.h"
#include "sly/game/SpawnManager.h"
#include "sly/game/goals/GoalHooks.h"
#include "sly/game/goals/JobManager.h"
#include "sly/entity/SpawnDefs.h"
#include "sly/game/GameMessages.h"
#include "sly/game/hud/HudManager.h"
#include "sly/levels/LevelServices.h"
#include "sly/levels/ai/AIController.h"
#include "sly/game/GameEvent.h"
#include "sly/game/SlyGame.h"
#include "sly/entity/ActorVariants.h"
#include "sly/entity/GameCamera.h"
#include "sly/components/PhysicsComponent.h"
#include "sly/components/RadarComponent.h"
#include "ape/anim/ApeAnimScript.h"
#include "ape/world/ApeObj.h"

#include "ape/core/ApeString.h"
#include "ape/xml/ApeXml.h"

#include <cstdio>

namespace sly {
namespace goals {

namespace {

namespace attr {
constexpr uint32_t kPenguinDef = ape::NameHash("PenguinDef");
constexpr uint32_t kSpawnerBase = 0x268C74EFu;
constexpr uint32_t kField_AB0 = 0x0A1A79FBu;
constexpr uint32_t kMarkerBase = 0xBFB1D754u;
constexpr uint32_t kField_A4C = ape::NameHash("MarkerDef");
constexpr uint32_t kOffset = ape::NameHash("MarkerOffset");
constexpr uint32_t kField_A60 = ape::NameHash("HideMarkerFooter");
} // namespace attr

constexpr uint32_t kDefaultField_A2C = ape::NameHash("PenguinCog");
constexpr uint32_t kDefaultSpawnerBase = ape::NameHash("Spawn_COGPenguin_01");
constexpr int kSpawnerCount = 5;
constexpr int kMaxMarkerObjects = 32;

// Message group the running hunt listens to. NOTE: name unknown.
constexpr uint32_t kHuntMessageGroup = 0x425B9576u;
// Type bit 64: the entity has a physics body that is reset before a move.
constexpr uint32_t kPhysicalTypeBit = 64;

// The spawners an entity may move to from the previous one (the console
// table 0x00F64C48, -1 unused).
constexpr int32_t kNextSpawner[kSpawnerCount][3] = {
    {3, 4, -1}, {2, 4, -1}, {1, 4, -1}, {0, -1, -1}, {0, 1, 2},
};
constexpr int32_t kNextSpawnerCount[kSpawnerCount] = {2, 2, 2, 1, 3};

Spawner* FindHuntSpawner(uint32_t base, int index)
{
    return g_spawnManager ? g_spawnManager->FindSpawner(base + uint32_t(index)) : nullptr;
}

} // namespace

namespace {
// Messages the hunt handles.
constexpr uint32_t kMsg_Caught = ape::NameHash("StartPenguinSqueeze");  // sender: the hidden entity
constexpr uint32_t kMsg_PlacePlayer = ape::NameHash("StartIGC");
constexpr uint32_t kMsg_DropPrompt = ape::NameHash("HidePrompt");
// Camera message after the snap behind the player. NOTE: name unknown.
constexpr uint32_t kMsg_CameraSnapped = ape::NameHash("Activate");
// The hint script's state is this minus the entities still hidden.
constexpr uint32_t kHintStateBase = 0xAE7BA83Fu;
// Type bit 64: actors that take button presses (InputMoverActor).
constexpr uint32_t kPressButtonsTypeBit = 64;
constexpr uint32_t kFirstPressButton = 0x10;
// The four button prompts (HUD element, state animation) and their buttons.
constexpr uint32_t kPromptElements[4] = {ape::NameHash("ButtonTriangle"), ape::NameHash("ButtonSquare"), ape::NameHash("ButtonCircle"), ape::NameHash("ButtonX")};
constexpr uint32_t kPromptClips[4] = {ape::NameHash("ButtonTriangle_Mash"), ape::NameHash("ButtonSquare_Mash"), ape::NameHash("ButtonCircle_Mash"), ape::NameHash("ButtonX_Mash")};
constexpr int kPromptState = 3;
const uint8_t kNoTint[4] = {0, 0, 0, 0};   // 0x01164CA4
} // namespace

// @func 0x00336AE8 GoalSpawnerHunt::HandleMessage
void GoalSpawnerHunt::HandleMessage(const GoalMessage& msg)
{
    entity::Entity* player = g_game ? g_game->PlayerCharacter(0) : nullptr;

    if (msg.id == kMsg_PlacePlayer) {
        if (player)
            levels::EntityPlace(reinterpret_cast<WorldObject*>(player), playerTransform, nullptr);
        return;
    }
    if (msg.id == kMsg_DropPrompt) {
        if (hudElement) {
            hudElement->SetStateAnim(kPromptState, 0, false);
            hudElement->PlayIntro(false, false);
            hudElement = nullptr;
        }
        return;
    }
    if (msg.id != kMsg_Caught) {
        Goal::HandleMessage(msg);
        return;
    }
    if (status != kGoal_Active)
        return;

    auto* sender = static_cast<entity::Entity*>(msg.sender);
    if (sender && !caught) {
        auto* targeting = player ? static_cast<components::RadarComponent*>(entity::EntityTargeting(player)) : nullptr;
        for (int i = 0; i < remaining; ++i) {
            if (spawned[i] == sender) {
                caught = sender;
                break;
            }
        }
        if (caught) {
            if (entity::EntityComponent* physics = caught->GetComponent00())
                static_cast<components::PhysicsComponent*>(physics)->SetBodyEnabled(false);
            caught->AddRef();
        }
        // The radar stops pointing at the hidden entities.
        if (targeting) {
            for (int i = 0; i < remaining; ++i)
                targeting->RemovePathsFor(spawned[i]->nameHash);
        }
    }
    if (!caught)
        return;

    auto* presser = caught->HasTypeBit(kPressButtonsTypeBit) ? static_cast<entity::InputMoverActor*>(caught) : nullptr;
    const int prompt = ape::RandomInt(ape::g_gameRandom, 0, 3);

    if (!hudTaken) {
        if (player && entity::EntityTargeting(player))
            PlayerTargeting29F428(true);
        if (game::JobManager* jobs = game::GetJobManager())
            jobs->SetGoalCountersSuppressed(false);
        g_game->ResetPlayerHud();
        hudTaken = true;
    }

    if (player) {
        // The player stands at the marker object nearest to the catch (or
        // at the catch itself) and the camera snaps behind.
        caughtTransform = caught->transform;
        const ape::Vec3& at = caughtTransform.translation;
        const ape::world::ApeObj* nearest = nullptr;
        float best = 3.4028235e38f;
        for (int i = 0; i < markerCount; ++i) {
            const auto* marker = static_cast<const ape::world::ApeObj*>(markerObjects[i]);
            const ape::Vec3& p = marker->GetWorld().translation;
            const float dx = p.x - at.x, dy = p.y - at.y, dz = p.z - at.z;
            const float distanceSq = dx * dx + dy * dy + dz * dz;
            if (distanceSq < best) {
                best = distanceSq;
                nearest = marker;
            }
        }
        playerTransform = caughtTransform;
        if (nearest) {
            playerTransform = nearest->GetWorld();
            levels::EntityPlace(reinterpret_cast<WorldObject*>(player), playerTransform, nullptr);
        }

        entity::GameCamera* camera = g_game->camera;
        entity::EntityChildLink link;
        link.child = camera;
        player->AttachChild(link);
        player->UpdateChildTransforms();
        if (camera) {
            camera->RestartBlend(-1.0f);
            camera->resetTimer = 0.1f;
            PostGameMessage(player, camera, kMsg_CameraSnapped, 0, true);
        }
        player->DetachChild(camera);
    }

    if (hintScript)
        hintScript->SetStateAndUpdate(kHintStateBase - uint32_t(remaining));
    if (g_spawnManager)
        g_spawnManager->DeactivateOutOfRange();
    if (presser)
        presser->SetPressButtons(kFirstPressButton << prompt);
    hudElement = hud::Find(kPromptElements[prompt]);
    if (hudElement) {
        hudElement->stateFlags |= hud::HudObject::kState_Shown;
        hudElement->SetStateAnim(kPromptState, kPromptClips[prompt], true);
        hudElement->ShowTimed(-1.0f, nullptr, false, nullptr, kNoTint);
    }
}

// @func 0x003373E8 GoalSpawnerHunt::Create
Goal* GoalSpawnerHunt::Create(ape::xml::XmlElement* xml, const GoalDesc* desc)
{
    uint32_t fieldA2C = 0, spawnerBase = 0, fieldA4C = 0;
    float fieldAB0 = 0.0f;
    float offset[3] = {};
    const float zero[3] = {0.0f, 0.0f, 0.0f};
    bool fieldA60 = false;
    xml->GetHash(attr::kPenguinDef, &fieldA2C, kDefaultField_A2C);
    xml->GetHash(attr::kSpawnerBase, &spawnerBase, kDefaultSpawnerBase);
    xml->GetFloat(attr::kField_AB0, &fieldAB0, 8.0f);
    const char* markerBase = xml->GetString(attr::kMarkerBase);
    xml->GetHash(attr::kField_A4C, &fieldA4C, 0);
    xml->GetVec3(attr::kOffset, offset, zero);
    xml->GetBool(attr::kField_A60, &fieldA60, false);

    auto* goal = new GoalSpawnerHunt(desc);
    goal->spawnerBase = spawnerBase;
    goal->offset = {offset[0], offset[1], offset[2], 0.0f};
    goal->field_A24 = -1;
    goal->field_A28 = false;
    goal->field_A2C = fieldA2C;
    goal->field_A48 = false;
    goal->field_A49 = false;
    goal->field_A4A = false;
    goal->field_A4C = fieldA4C;
    goal->hudElement = nullptr;
    goal->caught = nullptr;
    goal->hudTaken = false;
    goal->markerCount = 0;
    goal->field_AB0 = fieldAB0;
    goal->field_A60 = fieldA60;
    for (int i = 0; i < kSpawnerCount; ++i) {
        goal->spawned[i] = nullptr;
        goal->spawners[i] = FindHuntSpawner(spawnerBase, i);
    }
    if (markerBase)
        ape::StrCopyBounded(goal->markerBase, markerBase, sizeof goal->markerBase);
    else
        goal->markerBase[0] = '\0';
    return goal;
}

void GoalSpawnerHunt::GiveHudBack()
{
    if (!hudTaken)
        return;
    if (game::JobManager* jobs = game::GetJobManager())
        jobs->SetGoalCountersSuppressed(true);
    hud::SetAllEnabled(true, false);
    PlayerTargeting29F428(false);
    hudTaken = false;
}

// @func 0x003366F0 GoalSpawnerHunt::~GoalSpawnerHunt
// @func 0x00336A80 GoalSpawnerHunt::~GoalSpawnerHunt (deleting)
GoalSpawnerHunt::~GoalSpawnerHunt()
{
    for (entity::Entity*& entity : spawned) {
        if (entity)
            entity->Release(true);
        entity = nullptr;
    }
    GoalStopListening(this);
    GiveHudBack();
}

// @func 0x0033876C GoalSpawnerHunt::ResetHints
void GoalSpawnerHunt::ResetHints(bool stopHintScript)
{
    if (caught) {
        EntityComponent16Set(caught, true);
        caught->Release(false);
        caught = nullptr;
    }
    for (entity::Entity*& entity : spawned) {
        if (entity)
            entity->Release(true);
        entity = nullptr;
    }
    GiveHudBack();
    Goal::ResetHints(stopHintScript);
}

// @func 0x00338560 GoalSpawnerHunt::CollectMarkerObjects
void GoalSpawnerHunt::CollectMarkerObjects()
{
    markerCount = 0;
    while (markerCount < kMaxMarkerObjects) {
        char name[0x40];
        std::snprintf(name, sizeof name, "%s%02d", markerBase, markerCount + 1);
        void* found = FindLevelTableObject(ape::HashNameNoCase(name));
        if (!found)
            break;
        markerObjects[markerCount++] = found;
    }
}

// @func 0x003386C0 GoalSpawnerHunt::ReapplyHints
void GoalSpawnerHunt::ReapplyHints(Goal* owner)
{
    // The spawners may only exist once the level is loaded.
    for (int i = 0; i < kSpawnerCount; ++i)
        spawners[i] = FindHuntSpawner(spawnerBase, i);
    CollectMarkerObjects();
    Goal::ReapplyHints(owner);
}

// @func 0x0033891C GoalSpawnerHunt::GetProgress
bool GoalSpawnerHunt::GetProgress(GoalProgress* out)
{
    if (progressName == 0)
        return false;
    out->name = progressName;
    out->total = kSpawnerCount;
    out->done = kSpawnerCount - remaining;
    return true;
}

// @func 0x00337690 GoalSpawnerHunt::PlaceSpawned
void GoalSpawnerHunt::PlaceSpawned()
{
    if (field_A24 >= 0 && field_A24 < kSpawnerCount) {
        const int32_t choice = ape::RandomInt(ape::g_gameRandom, 0, kNextSpawnerCount[field_A24] - 1);
        field_A24 = kNextSpawner[field_A24][choice];
    } else {
        field_A24 = kSpawnerCount - 1;
    }
    Spawner* spawner = spawners[field_A24];
    if (!spawner)
        return;
    for (int i = 0; i < remaining; ++i) {
        entity::Entity* entity = spawned[i];
        ape::Matrix34 transform = levels::IdentityTransform();
        const bool found = levels::SpawnerRandomFieldPoint(spawner, transform.translation);
        if (entity && entity->HasTypeBit(kPhysicalTypeBit))
            entity->ResetState();
        if (found)
            levels::EntityPlace(reinterpret_cast<WorldObject*>(entity), transform, nullptr);
    }
}

// @func 0x00338950 GoalSpawnerHunt::CollectMarkers
void GoalSpawnerHunt::CollectMarkers(GoalMarkerList* list)
{
    if (status != kGoal_Active || caught)
        return;
    for (int i = 0; i < remaining; ++i) {
        GoalMarker marker;
        marker.field_00 = 0;   // no tint (0x01164CA4)
        marker.entity = spawned[i];
        marker.position[0] = offset.x;
        marker.position[1] = offset.y;
        marker.position[2] = offset.z;
        marker.kind = 1;
        marker.field_28 = field_A4C;
        marker.flags78 = 0x80000000u | (field_A60 ? 0x04000000u : 0u);
        marker.radarPathWidth = 1.0f;
        list->markers.PushBack(marker);
    }
}

void GoalSpawnerHunt::SpawnHuntedEntities()
{
    for (int i = 0; i < remaining; ++i) {
        entity::SpawnRequest request;
        request.group.defName = field_A2C;
        request.group.minCount = 1;
        request.group.maxCount = 1;
        entity::SpawnedEntities made(4);
        entity::SpawnRequestAt(levels::IdentityTransform(), request, 0, &made);
        spawned[i] = made.Count() != 0 ? made[0] : nullptr;   // NOTE: the console reads entry 0 unchecked
    }
    if (field_A24 > 0)
        field_A24 = kSpawnerCount - 1;
    PlaceSpawned();
}

void GoalSpawnerHunt::ReleaseCaught()
{
    if (caught) {
        if (entity::EntityComponent* physics = caught->GetComponent00())
            static_cast<components::PhysicsComponent*>(physics)->SetBodyEnabled(true);
        caught->Release(false);
        caught = nullptr;
    }
    if (g_spawnManager)
        g_spawnManager->ReactivatePending();
    GiveHudBack();
}

namespace {
constexpr uint32_t kEvent_Tick = 6;
constexpr uint32_t kEvent_Message = 0x1C;
constexpr uint32_t kEventMsg_Escaped = ape::NameHash("LosePenguinSqueeze");
constexpr uint32_t kEventMsg_Counted = ape::NameHash("WinPenguinSqueeze");
// Hint script states (the first two minus the entities still hidden).
constexpr uint32_t kHintStateEscapedBase = 0x572A9DCEu;
constexpr uint32_t kHintStateCountedBase = 0x6AD2BD20u;
constexpr uint32_t kHintStateAlerted = 0xF6F9BFE9u;
// AI controller state of a hidden entity that noticed the player.
constexpr int32_t kAIState_Alerted = 12;
// Voice lines for 1..4 entities left (slot 32 of the player).
constexpr uint32_t kRemainingLines[kSpawnerCount] = {ape::NameHash("StartWith4Cogs"), ape::NameHash("StartWith3Cogs"), ape::NameHash("StartWith2Cogs"), ape::NameHash("StartWith1Cog"), 0};
constexpr uint32_t kCaughtLine = ape::NameHash("AddCog");
} // namespace

// @func 0x003379A0 GoalSpawnerHunt::Update
uint8_t GoalSpawnerHunt::Update(int playerIndex, const GameEvent& e)
{
    if (status != kGoal_Active)
        return Goal::Update(playerIndex, e);
    entity::Entity* player = g_game ? g_game->PlayerCharacter(0) : nullptr;

    if (e.type == kEvent_Tick) {
        if (field_A49) {
            SpawnHuntedEntities();
            field_A49 = false;
        }
        if (field_A4A) {
            if (remaining > 0 && kRemainingLines[remaining - 1] && player)
                player->SetTimeScale(kRemainingLines[remaining - 1], true);
            field_A4A = false;
        }
        if (field_A48) {
            // The entity caught last frame leaves the hunt.
            auto* targeting = player ? static_cast<components::RadarComponent*>(entity::EntityTargeting(player)) : nullptr;
            --remaining;
            entity::Entity* found = spawned[remaining];
            if (targeting)
                targeting->RemovePathsFor(found->nameHash);
            found->Release(true);
            spawned[remaining] = nullptr;
            PlaceSpawned();
            field_A48 = false;
            if (remaining == 0)
                SetStatus(kGoal_Complete, false);
        }
        for (int i = 0; i < remaining; ++i) {
            entity::Entity* hidden = spawned[i];
            auto* ai = hidden ? dynamic_cast<levels::ai::AIController*>(hidden->listener) : nullptr;
            if (ai && ai->state == kAIState_Alerted && hintScript)
                hintScript->SetStateAndUpdate(kHintStateAlerted);
        }
    } else if (e.type == kEvent_Message && caught) {
        entity::GameCamera* camera = g_game->camera;
        if (uint32_t(e.arg0) == kEventMsg_Escaped) {
            // The entity runs off ahead of where it was caught (snapped to
            // the navigation mesh) and the player is put back.
            if (auto* ai = dynamic_cast<levels::ai::AIController*>(caught->listener)) {
                ape::Matrix34 ahead = caughtTransform;
                const ape::Vec3& forward = caughtTransform.zAxis;
                const ape::Vec3 point = {caughtTransform.translation.x + forward.x * field_AB0,
                                         caughtTransform.translation.y + forward.y * field_AB0,
                                         caughtTransform.translation.z + forward.z * field_AB0, 0.0f};
                const ape::Vec3 snapped = ai->NavSnapPoint(point);
                ahead.translation = {snapped.x, snapped.y, snapped.z, ahead.translation.pad};
                levels::EntityPlace(reinterpret_cast<WorldObject*>(caught), ahead, nullptr);
            }
            if (player) {
                levels::EntityPlace(reinterpret_cast<WorldObject*>(player), caughtTransform, nullptr);
                player->UpdateChildTransforms();
                if (camera) {
                    camera->RestartBlend(-1.0f);
                    camera->resetTimer = 0.1f;
                    PostGameMessage(player, camera, kMsg_CameraSnapped, 0, true);
                }
                player->DetachChild(camera);
            }
            if (hintScript)
                hintScript->SetStateAndUpdate(kHintStateEscapedBase - uint32_t(remaining));
            ReleaseCaught();
        } else if (uint32_t(e.arg0) == kEventMsg_Counted) {
            if (player) {
                player->SetTimeScale(kCaughtLine, true);
                levels::EntityPlace(reinterpret_cast<WorldObject*>(player), caughtTransform, nullptr);
                player->UpdateChildTransforms();
                player->DetachChild(camera);
                g_game->AttachCameraToPlayer(0);
                if (camera) {
                    camera->RestartBlend(-1.0f);
                    camera->resetTimer = 0.1f;
                }
            }
            if (hintScript)
                hintScript->SetStateAndUpdate(kHintStateCountedBase - uint32_t(remaining));
            caught->SetVisible(true, true, true, true);
            if (entity::EntityComponent* component = caught->GetComponent0D())
                component->SetOption(true);
            field_A48 = true;   // removed on the next frame
            ReleaseCaught();
        }
    }
    return Goal::Update(playerIndex, e);
}

// @func 0x00338ABC GoalSpawnerHunt::SetStatus
void GoalSpawnerHunt::SetStatus(uint8_t newStatus, bool force)
{
    if (status == kGoal_Active)
        UnregisterListener(static_cast<GameEventListener*>(this), false);
    if (newStatus == kGoal_Active) {
        RegisterListener(static_cast<GameEventListener*>(this), kHuntMessageGroup, false);
        if (status != newStatus)
            remaining = kSpawnerCount;
        field_A4A = true;
        if (!field_A28)
            field_A49 = true;
        else
            SpawnHuntedEntities();
        field_A48 = false;
    }
    Goal::SetStatus(newStatus, force);
}

} // namespace goals
} // namespace sly

// The hacking shooter minigame (level mode 4, vtable 0x00B20748).
#include "sly/gameplay/MinigameClasses.h"

#include "agl/AglResources.h"
#include "ape/memory/ApeBucketAlloc.h"
#include "ape/world/ApeInstances.h"
#include "ape/world/ApeObj.h"
#include "agl/AglRenderTarget.h"
#include "sly/entity/GameCamera.h"
#include "sly/entity/PropEntities.h"
#include "sly/game/GamePlayer.h"
#include "sly/game/ObjectHelpers.h"
#include "sly/game/SlyGame.h"
#include "sly/game/goals/JobManager.h"
#include "sly/game/hud/HudManager.h"
#include "sly/tuning/GameTuning.h"
#include "sly/tuning/RemoteItemTuning.h"
#include "sly/objects/VehiclePhysics.h"

#include <algorithm>
#include <utility>
#include <vector>

namespace sly {
namespace gameplay {

namespace {
// HUD element hidden when the minigame ends. NOTE: name unknown.
constexpr uint32_t kHud_ShooterOverlay = 0xA9A7866Cu;
// Size of one pooled node of `nodes`.
constexpr size_t kNodeSize = 0x14;
// Ship states during which the pause menu stays closed.
constexpr int32_t kShipState_3 = 3;
constexpr int32_t kShipState_5 = 5;
// Flag word bit of the base: the minigame's alter ego is Bentley (see
// Minigame::field_105).
constexpr uint32_t kFlag_BentleyAlterEgo = 0x20u;
// The engine colour white (0x01164CA0).
constexpr ape::xml::Color8 kWhite{0xFF, 0xFF, 0xFF, 0xFF};
// HUD element of the paused overlay. NOTE: name unknown.
constexpr uint32_t kHud_PauseOverlay = 0x2508CAD1u;

// TODO(0x003EDC30 DrawEnemyMarker) draws the target marker of one enemy
// with the shooter's sprite materials at `scale` times the base size.
void DrawEnemyMarker(const HackShooterFormation& formation, const HackShooterEnemy& enemy, float scale)
{
    (void)formation;
    (void)enemy;
    (void)scale;
}
} // namespace

// TODO(0x003EE968 HackShooterWave::Setup)
void HackShooterWave::Setup(const HackShooterWaveDesc& desc)
{
    (void)desc;
}

// @func 0x003EE1F0 HackShooterFormation::DrawMarkers
void HackShooterFormation::DrawMarkers() const
{
    if (hidden)
        return;

    // The camera looks down its -Z axis; without a game camera the world Z
    // axis stands in.
    ape::Vec3 cameraZ{0.0f, 0.0f, 1.0f, 0.0f};
    if (g_game->camera)
        cameraZ = g_game->mainView->camera.zAxis;

    std::vector<std::pair<float, HackShooterEnemy*>> byDepth;
    byDepth.reserve(enemies.Count());
    for (size_t i = 0; i < enemies.Count(); ++i) {
        HackShooterEnemy* enemy = enemies[i];
        const ape::Vec3& p = enemy->entity->Position();
        const float depth = -(p.x * cameraZ.x + p.y * cameraZ.y + p.z * cameraZ.z);
        byDepth.emplace_back(depth, enemy);
    }
    std::stable_sort(byDepth.begin(), byDepth.end(),
                     [](const auto& a, const auto& b) { return a.first < b.first; });

    const float count = float(enemies.Count());
    for (size_t i = 0; i < byDepth.size(); ++i)
        DrawEnemyMarker(*this, *byDepth[i].second, (1.0f - float(i) / count) * 2.0f);
}

// @func 0x003F0118 HackShooterScreenWindow::Update
bool HackShooterScreenWindow::Update(float now)
{
    if (!object)
        return false;
    // NOTE: the console projects the object's local translation.
    const ape::Vec3 screen = WorldToScreenPoint(object->GetLocal().translation);

    if (frozen)
        return firstSeen <= now && lastSeen >= now;

    const bool onScreen = screen.x > 0.0f && screen.x < 1.0f && screen.y > 0.0f && screen.y < 1.0f;
    if (onScreen) {
        if (firstSeen == -1.0f)
            firstSeen = now;
        if (now > lastSeen)
            lastSeen = now;
        return true;
    }
    // Off screen after having been seen: the window is complete.
    if (lastSeen > 0.0f && now > lastSeen)
        frozen = true;
    return false;
}

// @func 0x003F0264 MinigameB20748::ObjectPosition
ape::Vec3 MinigameB20748::ObjectPosition(const ape::world::ApeObj* object)
{
    if (!object)
        return {0.0f, 0.0f, 0.0f, 0.0f};
    return object->GetLocal().translation;
}

// @func 0x003F11F0 MinigameB20748::SharedId
uint32_t MinigameB20748::SharedId()
{
    if (s_sharedId == 0)
        s_sharedId = objects::NewCollisionGroup();
    return s_sharedId;
}

entity::CompoundEntity* MinigameB20748::s_ships[2] = {};
uint32_t MinigameB20748::s_sharedId = 0;
agl::AglMaterial* MinigameB20748::s_materials[2] = {};
uint32_t MinigameB20748::s_savedPartLevels[2] = {};
uint32_t MinigameB20748::s_savedA4 = 0;
float MinigameB20748::s_savedHudCollectLifetime = 0.0f;

// @func 0x003F02B8 MinigameB20748::MinigameB20748
MinigameB20748::MinigameB20748(SlyGame* gameIn, const Config* configIn, void* ownerIn)
    : Minigame(gameIn, 0, 0, ownerIn), config(*configIn)
{
    flags1C |= kFlag_BentleyAlterEgo;
}

// @func 0x003F0410 MinigameB20748::Slot11
bool MinigameB20748::Slot11()
{
    return true;
}

// @func 0x003F2B5C MinigameB20748::AllowsPause
bool MinigameB20748::AllowsPause(bool /*forPrompt*/)
{
    // NOTE: only the first ship is asked.
    const entity::CompoundEntity* ship = s_ships[0];
    if (!ship)
        return true;
    return ship->propState != kShipState_3 && ship->propState != kShipState_5;
}

// @func 0x003F0418 MinigameB20748::Slot18
void MinigameB20748::Slot18()
{
    game::CurrentProgress().field_158 = field_105;
}

// @func 0x003F3A98 MinigameB20748::Slot21
void MinigameB20748::Slot21()
{
    g_itemCollectHudCollectLifetimeMax.SetFloat(s_savedHudCollectLifetime);

    // The pause backdrop goes off at once.
    g_game->blur.Start(g_gamePauseScreenBlurIntensity.Get(), 0.0f, 0.0f,
                       uint32_t(g_gamePauseScreenBlurDepth.Get()), true);
    g_game->desaturation.Set(1.0f, 0.0f, 0.0f, g_gamePauseScreenDesatColor.Get(), kWhite, 2, 0, true,
                             backdropSlot);
    s_savedA4 = field_A4;

    // Delete the waves, last first.
    while (waves.Count() != 0) {
        const size_t last = waves.Count() - 1;
        delete waves[last];
        waves.RemoveAt(last);
    }

    // Take the shooter camera mode off the game camera when it is on top.
    if (GetGame()->players[0].character) {
        entity::GameCamera* camera = GetGame()->camera;
        if (camera && camera->TopMode() && camera->TopMode() == cameraMode)
            camera->RemoveMode(-1.0f, cameraMode);
    }
    cameraMode = nullptr;

    for (agl::AglMaterial*& material : s_materials) {
        if (material)
            material->Release();
        material = nullptr;
    }

    for (uint32_t i = 0; i < config.nodeCount; ++i)
        ape::BucketFree(nodes[i], kNodeSize);
    nodes.Clear();

    // The ships' part levels carry over to the next level of the job.
    if (g_game && g_game->levelParams) {
        for (int i = 0; i < 2; ++i) {
            if (s_ships[i])
                s_savedPartLevels[i] = s_ships[i]->partLevel;
        }
    }
    s_sharedId = 0;
    s_ships[0] = nullptr;
    s_ships[1] = nullptr;
    s_savedA4 = field_A4;
    hud::ShowByName(kHud_ShooterOverlay, false, true, false);
}

// @func 0x003F0448 MinigameB20748::Slot12
void MinigameB20748::Slot12()
{
    for (size_t i = 0; i < waves.Count(); ++i) {
        const HackShooterWave* wave = waves[i];
        if (!wave->active)
            continue;
        for (size_t j = 0; j < wave->formations.Count(); ++j)
            wave->formations[j]->DrawMarkers();
    }
}

// @func 0x003F2718 MinigameB20748::CloseOverlay
void MinigameB20748::CloseOverlay()
{
    if (overlayShown) {
        hud::ShowByName(kHud_PauseOverlay, false, true, false);
        for (size_t i = 0; i < overlayItems.Count(); ++i)
            overlayItems[i]->Close(true);
        overlayItems.Clear();

        const float outro = g_gamePauseScreenBlurOutroDuration.Get();
        g_game->blur.Start(g_gamePauseScreenBlurIntensity.Get(), 0.0f, outro,
                           uint32_t(g_gamePauseScreenBlurDepth.Get()), true);
        g_game->desaturation.Set(1.0f, 0.0f, outro, g_gamePauseScreenDesatColor.Get(), kWhite, 2, 0, true,
                                 backdropSlot);
    }
    overlayShown = false;
}

// @func 0x003F3F50 MinigameB20748::AddWave
void MinigameB20748::AddWave(HackShooterWaveDesc& desc)
{
    desc.used = true;
    auto* wave = new HackShooterWave();
    wave->Setup(desc);
    wave->active = true;

    // The wave waits at its point of the camera spline.
    if (auto* spline = ape::world::ApeTInstanceList<ape::world::ApeSplineInstance>::Find(config.cameraSpline))
        spline->EvaluatePosition(desc.splineParam, wave->position, false);
    waves.Add(wave);

    if (desc.setsSpeed)
        field_9C = desc.speed;
}

// @func 0x003F4118 MinigameB20748::ShipsDestroyed
bool MinigameB20748::ShipsDestroyed()
{
    const entity::CompoundEntity* ship = s_ships[0];
    return ship && ship->health <= 0.0f;
}

} // namespace gameplay
} // namespace sly

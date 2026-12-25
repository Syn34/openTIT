// openTIT - The System Cracker hacking game's state handling (SystemCrackerGame
// slot 9): figure set-up, play, pause overlay, high scores and leaving.
#include "sly/gameplay/MinigameClasses.h"

#include "ape/sys/ApeFrameClock.h"
#include "ape/core/ApeString.h"
#include "ape/math/ApeMath.h"
#include "ape/world/ApeDef.h"
#include "ape/world/ApeDefTypes.h"
#include "ape/world/ApeInstances.h"
#include "ape/world/ApeObj.h"
#include "sly/camera/CameraModes.h"
#include "sly/entity/CharacterHooks.h"
#include "sly/entity/Entity.h"
#include "sly/entity/GameCamera.h"
#include "sly/entity/PhysicsHooks.h"
#include "sly/entity/PropEntities.h"
#include "sly/game/AppRuntime.h"
#include "sly/game/GamePlayer.h"
#include "sly/game/GameScripts.h"
#include "sly/game/LevelParams.h"
#include "sly/game/ObjectHelpers.h"
#include "sly/game/SlyGame.h"
#include "sly/game/SpawnManager.h"
#include "sly/game/goals/JobManager.h"
#include "sly/game/hud/HudManager.h"
#include "sly/gameplay/BvpTuning.h"
#include "sly/gameplay/Sequencer.h"
#include "sly/tuning/RemoteItemTuning.h"
#include "sly/tuning/GameTuning.h"
#include "ape/world/ApeWorldHooks.h"
#include "ape/core/ApeSystem.h"
#include "sly/objects/VehiclePhysics.h"
#include "sly/physics/PhysicsWorld.h"
#include "sly/physics/PhysicsQuery.h"
#include "sly/entity/PhysicalEntity.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace sly {
namespace gameplay {

extern float g_value10854AC;

namespace {

enum State : uint8_t {
    kState_Setup = 0,
    kState_Start = 1,
    kState_Play = 2,
    kState_Lost = 3,
    kState_Paused = 4,
    kState_HighScore = 5,
    kState_Leave = 6,
    kState_GameOver = 7,
};

constexpr uint32_t kTypeBit_Figure = 8;                 // SystemCrackerShip
constexpr uint32_t kGoal_RoundEnded = 0x14FBCu;         // tracked goal name that ends the round
constexpr uint32_t kHud_Score = ape::NameHash("PointCounter");
constexpr uint32_t kHud_PauseOverlay = ape::NameHash("ScoreMenu");
constexpr uint32_t kScript_HighScore = ape::NameHash("SystemCrackerHighScore");
constexpr uint32_t kLevel_FrontEnd = ape::NameHash("FrontEnd");  // NOTE: exit level that returns to the front end
constexpr uint32_t kLevelFlag_Bit20 = 1u << 20;         // NOTE: attribute names unknown
constexpr uint32_t kLevelFlag_Arcade = 1u << 21;
constexpr uint32_t kLevelFlag_SplitScreen = 1u << 23;
constexpr uint32_t kPad_Quit = 0x40u;
constexpr uint32_t kPad_Resume = 0x80u;
constexpr float kNearPathDistance = 30.0f;
constexpr float kStartTime = 0.5f;
constexpr float kHighScoreDelay = 0.3f;
constexpr float kLeaveDelay = 0.1f;
constexpr float kDefaultFov = 45.0f;
constexpr int kTargetState_Celebrate = 8;   // NOTE: SystemCrackerShip state 8 spins the model
const uint8_t kNoTint[4] = {0, 0, 0, 0};    // 0x01164CA4

const LevelParams* Level()
{
    return g_game ? g_game->levelParams : nullptr;
}

bool LevelFlag(uint32_t flag)
{
    const LevelParams* level = Level();
    return level && (level->flags & flag) != 0;
}

bool PadPressed(const AppPlayer& pad, uint32_t button)
{
    return (pad.inputFlags & button) != 0 && (pad.inputMask & button) != 0;
}

bool CutsceneOrSequence()
{
    return g_game->cutsceneQueue.Count() != 0 || AnySequenceRunning();
}

// Local players that have a character and a connected pad.
uint32_t CountPlaying()
{
    uint32_t count = 0;
    for (int i = 0; i < g_game->localPlayerCount; ++i) {
        const GamePlayer& player = g_game->Player(i);
        if (player.character && player.Pad().IsPadConnected())
            ++count;
    }
    return count;
}

entity::SystemCrackerShip* FigureOf(entity::Entity* character)
{
    if (!character || !character->HasTypeBit(kTypeBit_Figure))
        return nullptr;
    return static_cast<entity::SystemCrackerShip*>(character);
}

// Starts the job of episode `name` and plays its first player goal.
void StartEpisode(uint32_t name)
{
    game::JobManager* jobs = game::GetJobManager();
    const uint32_t index = jobs->EpisodeIndex(name);
    if (index == uint32_t(-1))
        return;
    jobs->StartJob(index);
    if (goals::Goal* goal = game::PlayerGoalAt(0))
        jobs->PlayGoal(goal, true, false);
}

// @func 0x003E2B00 SystemCrackerCollisionFilter
// The pair test the System Cracker minigame installs on the physics world:
// figures (SystemCrackerShip) only collide with free targets, stacked targets ask
// SystemCrackerDrone::CollidesWith, and a few definitions are kept apart. Pairs
// without two owning entities always collide.
bool SystemCrackerPairFilter(const physics::WorldObject& objectA, const physics::WorldObject& objectB)
{
    // "HealthDynamic" is the wind module's
    // resource B, 0x961B6157 is let through stacked targets near their spawn.
    constexpr uint32_t kDef_SpawnGuest = ape::NameHash("EnemyGeneratorB");
    constexpr uint32_t kDef_HealthDynamic = ape::NameHash("HealthDynamic");
    constexpr uint32_t kDef_Projectile = ape::NameHash("SC_GemA");  // NOTE: name from use
    constexpr uint32_t kTypeBit_StackableTarget = 9;
    constexpr uint32_t kTypeBit_Physical = 13;
    constexpr uint32_t kProjectileTag_Ignored = 9;      // PhysicalEntity +0x25C

    entity::Entity* a = physics::OwnerEntity(&objectA);
    entity::Entity* b = physics::OwnerEntity(&objectB);
    if (!a || !b)
        return true;

    if (a->HasTypeBit(kTypeBit_Figure))
        return entity::SystemCrackerDrone::IsFreeTarget(b);
    if (b->HasTypeBit(kTypeBit_Figure))
        return entity::SystemCrackerDrone::IsFreeTarget(a);

    // The console looks at the second object's shape in both stacked cases.
    const bool bIsCylinder = objectB.GetShape().kind == physics::ShapeKind::Cylinder;
    if (a->HasTypeBit(kTypeBit_StackableTarget)) {
        if (b->DefNameHash() == kDef_SpawnGuest && !bIsCylinder)
            return true;
        return static_cast<entity::SystemCrackerDrone*>(a)->CollidesWith(b);
    }
    if (b->HasTypeBit(kTypeBit_StackableTarget)) {
        if (a->DefNameHash() == kDef_SpawnGuest && !bIsCylinder)
            return true;
        return static_cast<entity::SystemCrackerDrone*>(b)->CollidesWith(a);
    }

    const uint32_t defA = a->DefNameHash();
    const uint32_t defB = b->DefNameHash();
    if (defB == kDef_HealthDynamic)
        return defA != kDef_SpawnGuest;
    if (defA == kDef_HealthDynamic)
        return defB != kDef_SpawnGuest;

    // Projectiles tagged 9 pass through everything.
    auto ignoredProjectile = [&](entity::Entity* e, uint32_t def) {
        return def == kDef_Projectile && e->HasTypeBit(kTypeBit_Physical) &&
               static_cast<entity::PhysicalEntity*>(e)->ignoredTypeBit == kProjectileTag_Ignored;
    };
    if (defB == kDef_Projectile)
        return !ignoredProjectile(b, defB);
    return !ignoredProjectile(a, defA);
}

void InstallSystemCrackerFilter()
{
    if (physics::World* world = physics::CurrentWorld())
        world->SetPairFilter(SystemCrackerPairFilter);
}

} // namespace

camera::FixedCameraMode* SystemCrackerGame::MakeFigureCamera(entity::GameCamera* camera, entity::Entity* figureEntity)
{
    auto* figure = static_cast<entity::SystemCrackerShip*>(figureEntity);
    const float distance = g_mechanicSystemCrackerCameraDist.Get();
    ape::Matrix34 frame = {{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}, {0, 0, 0, 1}};   // console 0x01164BD0
    ape::Vec3 eye = figure->GroundOrPosition();
    float fov = kDefaultFov;
    if (cameraDef) {
        frame = cameraDef->m_transform;
        eye.x += frame.zAxis.x * distance;
        eye.y += frame.zAxis.y * distance;
        eye.z += frame.zAxis.z * distance;
        fov = cameraDef->m_fov;
    } else {
        eye.y += distance;
    }
    frame.translation = {eye.x, eye.y, eye.z, frame.translation.pad};
    return new camera::FixedCameraMode(camera, frame, fov, nullptr);
}

void SystemCrackerGame::ChooseViews(uint32_t playingCount, bool moveCameras)
{
    const bool split = g_game->localPlayerCount != 1 &&
                       (LevelFlag(kLevelFlag_SplitScreen) || g_mechanicSystemCrackerSplitScreen.Get()) &&
                       playingCount >= 2;
    g_game->SetSplitScreen(split ? playingCount : 0);
    if (!moveCameras)
        return;
    if (split)
        UpdateSplitCameras();
    else
        UpdateSharedCamera();
}

// @func 0x003DF818 SystemCrackerGame::EnterInitials
void SystemCrackerGame::EnterInitials(float dt)
{
    // Pad bits as in AlterEgoGame::EnterInitials (0x01/0x02 d-pad
    // down/up, 0x80/0x40 confirm/back).
    constexpr uint32_t kPadNext = 0x01;
    constexpr uint32_t kPadPrevious = 0x02;
    constexpr uint32_t kPadBack = 0x40;
    constexpr uint32_t kPadConfirm = 0x80;
    constexpr uint32_t kScript_Click = ape::NameHash("HighScoreButton");
    constexpr float kRepeatDelay = 0.4f;
    constexpr float kBlinkPeriod = 0.6f;
    constexpr int kLetters = 4;

    hud::HudObject* board = hud::Find(kHud_PauseOverlay);
    const AppPlayer& pad = GetGame()->Player(0).Pad();
    auto click = [board] {
        if (board)
            board->SetScriptState(kScript_Click);
    };
    const uint32_t scoreField = uint32_t(5 + highScoreRank * 3);
    const uint32_t initialsField = uint32_t(6 + highScoreRank * 3);
    // The row as entered, the cursor's blank letter shown as a dot.
    auto showEntry = [this, board, scoreField, initialsField] {
        char shown[5];
        std::memcpy(shown, initials, sizeof(shown));
        if (shown[initialsCursor] == ' ')
            shown[initialsCursor] = '.';
        if (board) {
            hud::SetFieldText(board, ape::TempFormat("%d", field_64), scoreField);
            hud::SetFieldText(board, shown, initialsField);
        }
    };

    if (PadPressed(pad, kPadConfirm)) {
        ++initialsCursor;
        click();
        if (initialsCursor == kLetters) {
            // Done: the figures' scores and the carried score are cleared and
            // the game leaves (state 6).
            SlyGame* game = GetGame();
            if (auto* second = static_cast<entity::SystemCrackerShip*>(game->Player(1).character))
                second->comboScore = 0;
            static_cast<entity::SystemCrackerShip*>(game->Player(0).character)->comboScore = 0;
            AlterEgoGame::s_savedA4 = 0;
            if (GetState(0) != kState_Leave)
                SetState(0, kState_Leave);
            return;
        }
        showEntry();
    }
    if (PadPressed(pad, kPadBack)) {
        click();
        if (initialsCursor != 0) {
            initials[initialsCursor] = ' ';
            --initialsCursor;
            showEntry();
        }
    }

    // The stick works as up/down with a repeat delay.
    const float stickY = pad.GetAnalog(1);
    float input = std::fabs(stickY);
    ape::Vec3 dir{};
    if (input >= 0.1f)
        dir.y = stickY > 0.0f ? -1.0f : 1.0f;
    else
        input = 0.0f;
    stickDir = dir;

    bool next = PadPressed(pad, kPadNext);
    if (input > 0.0f && dir.y > 0.0f && letterRepeat <= 0.0f) {
        letterRepeat = kRepeatDelay;
        next = true;
    }
    if (next) {
        input = 1.0f;
        click();
        char& letter = initials[initialsCursor];
        letter = letter == ' ' ? 'A' : letter == 'Z' ? ' ' : char(letter + 1);
        showEntry();
    }

    bool previous = PadPressed(pad, kPadPrevious);
    if (input > 0.0f && dir.y < 0.0f && letterRepeat <= 0.0f) {
        letterRepeat = kRepeatDelay;
        previous = true;
    }
    if (previous || (pad.inputFlags & kPadPrevious))
        input = 1.0f;
    letterRepeat -= dt;
    if (previous) {
        click();
        char& letter = initials[initialsCursor];
        letter = letter == ' ' ? 'Z' : letter == 'A' ? ' ' : char(letter - 1);
        showEntry();
    }

    // The row's score pulses.
    const float pulse = 1.0f + 0.2f * ape::FastSin(blinkTime * 2.0f * 3.1415f / kBlinkPeriod);
    const ape::Vec3 scale{rankFieldScale[0] * pulse, rankFieldScale[1] * pulse, 1.0f, 0.0f};
    hud::SetFieldScale(board, scale, scoreField);
    hud::SetFieldText(board, ape::TempFormat("%d", field_64), scoreField);

    // The cursor letter blinks off for the second half of the cycle while
    // nothing is pressed.
    blinkTime -= dt;
    if (blinkTime <= 0.0f)
        blinkTime = kBlinkPeriod;
    char shown[5];
    std::memcpy(shown, initials, sizeof(shown));
    if (blinkTime <= kBlinkPeriod * 0.5f) {
        if (input == 0.0f)
            shown[initialsCursor] = ' ';
    } else if (shown[initialsCursor] == ' ') {
        shown[initialsCursor] = '.';
    }
    hud::SetFieldText(board, shown, initialsField);

    // The table keeps the letters as they are entered.
    const LevelParams* level = g_game->levelParams;
    std::memcpy(game::CurrentProgress().arcade[level->field_15CC].initials[highScoreRank], initials, kLetters);
}
// @func 0x003E02A0 SystemCrackerGame::UpdateSplitCameras
void SystemCrackerGame::UpdateSplitCameras()
{
    const float followRate = ape::EasePerFrame(0.1f);   // share of the gap closed per frame
    const float distance = g_mechanicSystemCrackerCameraDist.Get() * field_60;
    int view = 0;
    for (int i = 0; i < g_game->localPlayerCount; ++i) {
        const GamePlayer& player = g_game->Player(i);
        if (!player.character || !player.Pad().IsPadConnected())
            continue;
        entity::SystemCrackerShip* figure = FigureOf(player.character);
        camera::FixedCameraMode* mode = viewCameras[view];
        if (!mode)
            continue;

        // Without a camera definition the view looks straight down with +z
        // up the screen (console constants 0x01164B50 / 0x01164B70; the
        // forward row 0x01164B90 is assumed to point down); with one, it
        // looks back along the definition's z axis.
        ape::Vec3 xAxis{1.0f, 0.0f, 0.0f, 0.0f};
        ape::Vec3 yAxis{0.0f, 0.0f, 1.0f, 0.0f};
        ape::Vec3 zAxis{0.0f, -1.0f, 0.0f, 0.0f};
        const auto* standing = static_cast<const entity::SystemCrackerShip*>(player.character);
        const ape::Vec3 at = standing->GroundOrPosition();
        ape::Vec3 eye = at;
        if (cameraDef) {
            const ape::Matrix34& def = cameraDef->m_transform;
            xAxis = {-def.xAxis.x, -def.xAxis.y, -def.xAxis.z, 0.0f};
            yAxis = {def.yAxis.x, def.yAxis.y, def.yAxis.z, 0.0f};
            zAxis = {-def.zAxis.x, -def.zAxis.y, -def.zAxis.z, 0.0f};
            eye.x -= zAxis.x * distance;
            eye.y -= zAxis.y * distance;
            eye.z -= zAxis.z * distance;
        } else {
            eye.y += distance;
        }
        // NOTE: the console also asks the figure for its velocity (slot 35)
        // and adds it scaled by zero.

        ape::Matrix34& frame = mode->transform;
        frame.xAxis = {xAxis.x, xAxis.y, xAxis.z, frame.xAxis.pad};
        frame.yAxis = {yAxis.x, yAxis.y, yAxis.z, frame.yAxis.pad};
        frame.zAxis = {zAxis.x, zAxis.y, zAxis.z, frame.zAxis.pad};
        ape::Vec3& pos = frame.translation;
        pos.x += (eye.x - pos.x) * followRate;
        pos.y += (eye.y - pos.y) * followRate;
        pos.z += (eye.z - pos.z) * followRate;

        // The figure aims in its own view's frame.
        if (figure) {
            figure->aimFrame.xAxis = {xAxis.x, xAxis.y, xAxis.z, figure->aimFrame.xAxis.pad};
            figure->aimFrame.yAxis = {yAxis.x, yAxis.y, yAxis.z, figure->aimFrame.yAxis.pad};
            figure->aimFrame.zAxis = {zAxis.x, zAxis.y, zAxis.z, figure->aimFrame.zAxis.pad};
            figure->aimFrame.translation = {pos.x, pos.y, pos.z, figure->aimFrame.translation.pad};
            figure->aiming = true;
        }
        ++view;
    }
}
// @func 0x003E0720 SystemCrackerGame::UpdateSharedCamera
void SystemCrackerGame::UpdateSharedCamera()
{
    const float zoomStep = 0.07f * ape::FrameShare();   // zoom change per frame at full push
    constexpr float kZoomOutFrom = 0.5f;    // screen spread that starts zooming out
    constexpr float kZoomInBelow = 0.4f;    // screen spread that starts zooming in
    constexpr float kMinZoomPush = 0.1f;
    constexpr float kZoomMin = 0.87f;
    constexpr float kZoomMax = 1.1f;
    const float groupFollow = ape::EasePerFrame(0.8f);    // with a camera definition, several figures
    const float topFollow = ape::EasePerFrame(0.1f);      // straight-down view
    constexpr int kMaxViews = 4;

    // Centre of the playing figures in the world and on screen.
    ape::Vec3 worldSum{0, 0, 0, 0};
    float screenSum[3] = {0, 0, 0};
    ape::Vec3 screen[kMaxViews] = {};
    int count = 0;
    entity::Entity* first = nullptr;
    for (int i = 0; i < g_game->localPlayerCount; ++i) {
        const GamePlayer& player = g_game->Player(i);
        if (!player.character || !player.Pad().IsPadConnected())
            continue;
        if (!first)
            first = player.character;
        const auto* standing = static_cast<const entity::SystemCrackerShip*>(player.character);
        const ape::Vec3 at = standing->GroundOrPosition();
        worldSum.x += at.x;
        worldSum.y += at.y;
        worldSum.z += at.z;
        const ape::Vec3 onScreen = WorldToScreenPoint(at);
        if (count < kMaxViews)
            screen[count] = onScreen;
        screenSum[0] += onScreen.x;
        screenSum[1] += onScreen.y;
        screenSum[2] += onScreen.z;
        // NOTE: the console also tracks the largest distance from the screen
        // centre here but never uses it.
        ++count;
    }
    entity::SystemCrackerShip* lead = FigureOf(first);
    if (!mainCamera || count < 1)
        return;

    const float inv = 1.0f / float(count);
    const ape::Vec3 centre{worldSum.x * inv, worldSum.y * inv, worldSum.z * inv, 0.0f};
    const float screenCentre[2] = {screenSum[0] * inv, screenSum[1] * inv};

    // Zoom: out while the figures spread over half the screen, in while they
    // are within 0.4 of each other.
    if (count > 1) {
        float spread = 0.0f;
        const int n = count < kMaxViews ? count : kMaxViews;
        for (int a = 0; a < n; ++a) {
            for (int b = 1; b < n; ++b) {
                const float dx = screen[a].x - screen[b].x;
                const float dy = screen[a].y - screen[b].y;
                const float dz = screen[a].z - screen[b].z;
                spread = std::fmax(spread, std::sqrt(dx * dx + dy * dy + dz * dz));
            }
        }
        if (spread >= kZoomOutFrom) {
            float push = std::fmin(std::fmax((spread - kZoomOutFrom) * 2.0f, 0.0f), 1.0f);
            push = std::fmax(push * push, kMinZoomPush);
            field_5C += push * zoomStep;
        }
        if (spread <= kZoomInBelow) {
            const float closeness = 1.0f - std::fmin(std::fmax(spread / kZoomInBelow, 0.0f), 1.0f);
            field_5C -= closeness * closeness * zoomStep;
        }
    } else {
        field_5C = 1.0f;
    }
    field_5C = std::fmin(std::fmax(field_5C, kZoomMin), kZoomMax);

    // Straight down with +z up the screen unless a camera definition says
    // otherwise (same assumption as UpdateSplitCameras).
    ape::Vec3 xAxis{1.0f, 0.0f, 0.0f, 0.0f};
    ape::Vec3 yAxis{0.0f, 0.0f, 1.0f, 0.0f};
    ape::Vec3 zAxis{0.0f, -1.0f, 0.0f, 0.0f};
    const float distance = g_mechanicSystemCrackerCameraDist.Get() * field_5C;
    ape::Matrix34& frame = mainCamera->transform;
    ape::Vec3& pos = frame.translation;
    ape::Vec3 eye{};
    // NOTE: the console also asks the lead figure for its velocity (slot 35)
    // and adds it scaled by zero.
    (void)lead;
    if (cameraDef) {
        const ape::Matrix34& def = cameraDef->m_transform;
        xAxis = {-def.xAxis.x, -def.xAxis.y, -def.xAxis.z, 0.0f};
        yAxis = {def.yAxis.x, def.yAxis.y, def.yAxis.z, 0.0f};
        zAxis = {-def.zAxis.x, -def.zAxis.y, -def.zAxis.z, 0.0f};
        // The point under the figures' screen centre at their mean height
        // (the figure itself when alone).
        ape::Vec3 focus = centre;
        if (count != 1) {
            const ape::Vec3 through = ScreenToWorldPoint(screenCentre, 1.0f);
            const ape::Vec3 base{through.x - zAxis.x, through.y - zAxis.y, through.z - zAxis.z, 0.0f};
            const float t = (centre.y - base.y) / zAxis.y;
            focus = {base.x + zAxis.x * t, base.y + zAxis.y * t, base.z + zAxis.z * t, 0.0f};
        }
        const float back = distance * field_60;
        eye = {focus.x - zAxis.x * back, focus.y - zAxis.y * back, focus.z - zAxis.z * back, 0.0f};
        if (count != 1)
            eye = {pos.x + (eye.x - pos.x) * groupFollow, pos.y + (eye.y - pos.y) * groupFollow,
                   pos.z + (eye.z - pos.z) * groupFollow, 0.0f};
    } else {
        const ape::Vec3 target{centre.x, centre.y + distance, centre.z, 0.0f};
        eye = {pos.x + (target.x - pos.x) * topFollow, pos.y + (target.y - pos.y) * topFollow,
               pos.z + (target.z - pos.z) * topFollow, 0.0f};
    }
    frame.xAxis = {xAxis.x, xAxis.y, xAxis.z, frame.xAxis.pad};
    frame.yAxis = {yAxis.x, yAxis.y, yAxis.z, frame.yAxis.pad};
    frame.zAxis = {zAxis.x, zAxis.y, zAxis.z, frame.zAxis.pad};
    pos = {eye.x, eye.y, eye.z, pos.pad};

    // Every figure aims in the shared camera's frame.
    for (int i = 0; i < g_game->localPlayerCount; ++i) {
        const GamePlayer& player = g_game->Player(i);
        if (!player.character || !player.Pad().IsPadConnected())
            continue;
        entity::SystemCrackerShip* figure = FigureOf(player.character);
        if (!figure)
            continue;
        figure->aimFrame.xAxis = {xAxis.x, xAxis.y, xAxis.z, figure->aimFrame.xAxis.pad};
        figure->aimFrame.yAxis = {yAxis.x, yAxis.y, yAxis.z, figure->aimFrame.yAxis.pad};
        figure->aimFrame.zAxis = {zAxis.x, zAxis.y, zAxis.z, figure->aimFrame.zAxis.pad};
        figure->aimFrame.translation = {eye.x, eye.y, eye.z, figure->aimFrame.translation.pad};
        figure->aiming = true;
    }
}

// @func 0x003E1020 SystemCrackerGame::OnMessage
bool SystemCrackerGame::OnMessage(const Message& message)
{
    if (message.type == kMsg_LateUpdate) {
        // Paths with a player figure close by.
        for (size_t i = 0;; ++i) {
            if (!g_spawnManager || i >= g_spawnManager->spawners.size())
                break;
            Spawner* spawner = g_spawnManager->SpawnerAt(i);
            SpawnerPath* path = spawner ? spawner->path : nullptr;
            if (!path || !path->spline)
                continue;
            path->playerNear = false;
            for (int p = 0; p < g_game->localPlayerCount; ++p) {
                entity::Entity* figure = GetGame()->Player(p).character;
                if (!figure || !figure->HasTypeBit(kTypeBit_Figure))
                    continue;
                const ape::Vec3& at = figure->Position();
                const float param = path->spline->FindClosestParam(at, nullptr, nullptr);
                ape::Vec3 onPath{};
                path->spline->EvaluatePosition(param, onPath, false);
                const float dx = at.x - onPath.x, dy = at.y - onPath.y, dz = at.z - onPath.z;
                if (std::sqrt(dx * dx + dy * dy + dz * dz) < kNearPathDistance) {
                    path->playerNear = true;
                    path->playerParam = param;
                }
            }
        }
        return true;
    }
    if (message.type != kMsg_Update)
        return true;

    // The tracked goal reporting the round's end decides how it ends.
    game::JobManager* jobs = game::GetJobManager();
    if (!field_8C && jobs->trackedGoal && jobs->trackedGoal->nameHash == kGoal_RoundEnded) {
        const LevelParams* level = Level();
        if (level && level->field_15C8 == 0 && EnterHighScore()) {
            field_8C = true;
            playing = false;
            initialsCursor = 0;
            blinkTime = 0.0f;
            SetState(0, kState_HighScore);
        } else if (LevelFlag(kLevelFlag_Arcade)) {
            field_8C = true;
            playing = false;
            ForgetFigures();
            SetState(0, kState_Leave);
        } else if (GetState(0) != kState_GameOver) {
            SetState(0, kState_GameOver);
        }
    }

    const float dt = message.dt;
    switch (GetState(0)) {
    case kState_Setup: {
        ForgetFigures();
        for (int i = 0; i < g_game->localPlayerCount; ++i) {
            entity::Entity* character = GetGame()->Player(i).character;
            entity::SystemCrackerShip* figure = FigureOf(character);
            if (!figure)
                continue;
            if (void* body = figure->GetRigidBody()) {
                entity::RigidBodySetGravityFactor(body, g_mechanicSystemCrackerGravity.Get());
                entity::RigidBodySetFilterInfo(body, physics::CalcFilterInfo(8, figure->GetRenderId(), 0, 0));
            }
            figure->comboScore = int32_t(field_64);

            ape::Matrix34 place = figure->object->GetWorld();
            ape::Vec3 at = figure->GroundOrPosition();
            crowd.Reset();
            if (i == 0)
                crowd.SetCentre(figure->Position());
            at.y += 0.7f;
            at.z += float(i) * 2.0f;
            place.translation = {at.x, at.y, at.z, place.translation.pad};
            figure->SetTransform(place);
            figure->object->SetLocalTransform(place);
            figure->object->SetWorldTransform(place);
            figure->SetRestoreTransform(place);

            if (!mainCamera) {
                cameraDef = ape::world::ApeTDefList<ape::world::ApeCameraDef>::Find(descWord);
                if (entity::GameCamera* camera = GetGame()->camera) {
                    mainCamera = MakeFigureCamera(camera, figure);
                    camera->PushMode(-1.0f, mainCamera, false);
                }
            }
            if (!viewCameras[i]) {
                if (entity::GameCamera* view = GetGame()->SplitCamera(i)) {
                    viewCameras[i] = MakeFigureCamera(view, figure);
                    view->PushMode(-1.0f, viewCameras[i], false);
                }
            }
        }
        SetState(0, kState_Start);
        return true;
    }

    case kState_Start: {
        if (TimeInState(0) > kStartTime) {
            const bool arcade = LevelFlag(kLevelFlag_Arcade) && !LevelFlag(kLevelFlag_Bit20);
            SetState(0, arcade ? kState_Paused : kState_Play);
            return true;
        }
        // The figures stand still under the game's gravity.
        for (int i = 0; i < g_game->localPlayerCount; ++i) {
            entity::SystemCrackerShip* figure = FigureOf(GetGame()->Player(i).character);
            if (!figure)
                continue;
            void* body = figure->GetRigidBody();
            if (!body || !entity::RigidBodyInWorld(body))
                continue;
            entity::RigidBodySetWorldGravity(body, -g_mechanicSystemCrackerGravity.Get());
            objects::BodySetLinearVelocity(static_cast<objects::PhysicsBody*>(body), ape::Vec3{0.0f, 0.0f, 0.0f, 0.0f});
        }
        return true;
    }

    case kState_Play: {
        g_value10854AC -= dt;
        if (g_value10854AC <= 0.0f)
            g_value10854AC = 0.0f;
        playing = true;

        uint32_t playingCount = 0;
        for (int i = 0; i < g_game->localPlayerCount; ++i) {
            const GamePlayer& player = g_game->Player(i);
            if (!player.character || !player.Pad().IsPadConnected())
                continue;
            if (playingCount == 0 && i == 0) {
                // Player 0's score on the HUD.
                const auto* figure = static_cast<const entity::SystemCrackerShip*>(player.character);
                const uint32_t score = uint32_t(figure->comboScore);
                if (score != field_64 && LevelFlag(kLevelFlag_Arcade))
                    hud::ShowTextByName(-1.0f, kHud_Score, ape::TempFormat("%05d", 0), true, false, nullptr, kNoTint);
                field_64 = score;
                if (hud::HudObject* counter = hud::Find(kHud_Score))
                    hud::SetFieldText(counter, ape::TempFormat("%05d", score), 0);
                crowd.SetCentre(figure->transform.translation);
            }
            ++playingCount;
        }
        crowd.Flip();
        ChooseViews(playingCount, true);
        if (playingCount < 1)
            return true;

        const auto* lead = static_cast<const entity::ScriptedEntity*>(g_game->Player(0).character);
        if (!lead || lead->health > 0.0f)
            return true;
        if (EnterHighScore()) {
            field_8C = false;
            playing = false;
            initialsCursor = 0;
            blinkTime = 0.0f;
            if (GetState(0) != kState_Leave && GetState(0) != kState_HighScore)
                SetState(0, kState_HighScore);
        } else if (LevelFlag(kLevelFlag_Arcade)) {
            ForgetFigures();
            if (GetState(0) != kState_Leave && GetState(0) != kState_HighScore)
                SetState(0, kState_Leave);
        } else {
            SetState(0, kState_Lost);
            ForgetFigures();
            GetGame()->ChangeState(1, 5);
        }
        return true;
    }

    case kState_Paused: {
        OpenOverlay();
        playing = false;
        const AppPlayer& pad = g_game->Player(0).Pad();
        if (PadPressed(pad, kPad_Resume)) {
            SetState(0, kState_Play);
            CloseOverlay();
            hud::ShowByName(kHud_PauseOverlay, false, true, false);
        }
        if (!PadPressed(pad, kPad_Quit)) {
            ChooseViews(CountPlaying(), true);
            return true;
        }
        const LevelParams* level = g_game->levelParams;
        const uint32_t retryJob = level->hashes158C[3];
        const uint32_t retryEpisode = level->hashes158C[2];
        if (retryJob && retryEpisode) {
            if (jobs->FindJobById(retryJob))
                StartEpisode(retryEpisode);
            return true;
        }
        const uint32_t exitLevel = level->hashes158C[4];
        if (!exitLevel)
            return true;
        jobs->EndJob(false);
        GetGame()->ChangeState(1, 5);
        if (exitLevel == kLevel_FrontEnd) {
            g_game->ChangeState(0, 0);
            g_game->ChangeState(1, 7);
        } else {
            g_game->RequestLevel(exitLevel, false);
        }
        return true;
    }

    case kState_HighScore: {
        if (hud::HudObject* board = hud::Find(kHud_PauseOverlay)) {
            hud::SetFieldText(board, "$STR_HIGHSCORE_PROMPT", 0x13);
            board->SetFieldVisible(false, 0x14);
        }
        if (!CutsceneOrSequence() && TimeInState(0) > kHighScoreDelay) {
            if (!overlayShown)
                StartObjectScript(kScript_HighScore, nullptr, 0, true);
            OpenOverlay();
            playing = false;
            if (field_8C) {
                for (int i = 0; i < g_game->localPlayerCount; ++i) {
                    if (entity::SystemCrackerShip* figure = FigureOf(g_game->Player(i).character))
                        figure->SetTargetState(kTargetState_Celebrate);
                }
            } else {
                EnterInitials(dt);
            }
        } else if (CutsceneOrSequence()) {
            SetTimeInState(0, 0.0f);
        }
        ChooseViews(CountPlaying(), false);
        return true;
    }

    case kState_Leave: {
        if (TimeInState(0) <= kLeaveDelay || leaving || g_game->cutsceneQueue.Count() != 0)
            return true;
        const LevelParams* level = g_game->levelParams;
        AlterEgoGame::s_savedA4 = 0;
        if (field_8C && level->hashes158C[1])
            StartEpisode(level->hashes158C[1]);
        else if (level->hashes158C[0])
            StartEpisode(level->hashes158C[0]);
        else
            GetGame()->ChangeState(1, 5);
        leaving = true;
        return true;
    }

    case kState_GameOver:
        ChooseViews(CountPlaying(), false);
        return true;

    default:
        return true;
    }
}

} // namespace gameplay
} // namespace sly

namespace sly {
namespace gameplay {

float SystemCrackerGame::s_savedHudCollectLifetime = 0.65f;

// @func 0x003DEE58 SystemCrackerGame::Reset
void SystemCrackerGame::Reset()
{
    SlyGame* sly = GetGame();
    g_value10854AC = 0.0f;
    overlayItems.Clear();
    s_savedHudCollectLifetime = g_itemCollectHudCollectLifetimeMax.Get();
    g_itemCollectHudCollectLifetimeMax.SetFloat(0.0f);
    figureHealth.clear();
    mainCamera = nullptr;
    SetState(0, kState_Setup);

    // The whole board stays lit: lights relink only far away.
    ape::world::g_lightNoRescanDist = 200.0f;
    ape::world::g_lightNoUpdateDist = 250.0f;
    ape::world::g_lightNoRescanDistSq = 200.0f * 200.0f;
    ape::world::g_lightNoUpdateDistSq = 250.0f * 250.0f;

    CloseOverlay();
    overlayShown = false;
    newHighScore = false;
    field_8C = false;
    playing = true;
    leaving = false;

    // Player 0 flies the ship, at full health.
    GamePlayer& player = sly->players[0];
    if (!player.character)
        sly->SwitchPlayerCharacter(player, ape::HashNameNoCase("SystemCracker_Ship"), nullptr, false, false, false,
                                   false, true);
    if (auto* ship = static_cast<entity::ScriptedEntity*>(player.character)) {
        ship->classBits |= 1;
        ship->health = std::max(ship->maxHealth, 0.0f);
    }

    if (LevelFlag(kLevelFlag_Arcade)) {
        const LevelParams* level = Level();
        auto& table = game::CurrentProgress().arcade[level->field_15CC];
        if (hud::HudObject* board = hud::Find(kHud_PauseOverlay)) {
            for (int row = 0; row < 5; ++row) {
                char shown[5] = {};
                std::memcpy(shown, table.initials[row], 4);
                hud::SetFieldText(board, ape::TempFormat("%d.", row + 1), uint32_t(4 + row * 3));
                hud::SetFieldText(board, ape::TempFormat("%d", table.scores[row]), uint32_t(5 + row * 3));
                hud::SetFieldText(board, shown, uint32_t(6 + row * 3));
            }
        }
        // The score carries over from the previous level only where the
        // level says so; the ship's own counter mirrors it.
        const int32_t carried = LevelFlag(kLevelFlag_Bit20) ? int32_t(AlterEgoGame::s_savedA4) : 0;
        if (!carried)
            AlterEgoGame::s_savedA4 = 0;
        field_64 = uint32_t(carried);
        entity::Entity* ship = player.character;
        if (ship && ship->HasTypeBit(kTypeBit_Figure))
            static_cast<entity::SystemCrackerShip*>(ship)->comboScore = carried;
    }

    crowd.Reset();
    InstallSystemCrackerFilter();

    if (hud::HudObject* board = hud::Find(kHud_PauseOverlay)) {
        board->SetFieldText("$BUTTON_X $ArcadePlay", 0x13);
        board->SetFieldVisible(true, 0x14);
    }
}

// @func 0x003DF4D0 SystemCrackerGame::CleanUp
void SystemCrackerGame::CleanUp()
{
    constexpr ape::xml::Color8 kWhite{0xFF, 0xFF, 0xFF, 0xFF};
    g_itemCollectHudCollectLifetimeMax.SetFloat(s_savedHudCollectLifetime);

    // The pause backdrop goes off at once.
    g_game->blur.Start(g_gamePauseScreenBlurIntensity.Get(), 0.0f, 0.0f, uint32_t(g_gamePauseScreenBlurDepth.Get()),
                       true);
    g_game->desaturation.Set(1.0f, 0.0f, 0.0f, g_gamePauseScreenDesatColor.Get(), kWhite, 2, 0, true, backdropSlot);
    AlterEgoGame::s_savedA4 = field_64;

    if (GetGame()->players[0].character) {
        entity::GameCamera* camera = GetGame()->camera;
        if (camera && mainCamera && camera->TopMode() == mainCamera)
            camera->RemoveMode(-1.0f, mainCamera);
    }

    // The level's own light distances come back.
    const float rescan = ape::g_engineConfig.lightNoRescanDist;
    const float update = ape::g_engineConfig.lightNoUpdateDist;
    ape::world::g_lightNoRescanDist = rescan;
    ape::world::g_lightNoUpdateDist = update;
    ape::world::g_lightNoRescanDistSq = rescan * rescan;
    ape::world::g_lightNoUpdateDistSq = update * update;

    hud::ShowByName(kHud_Score, false, true, false);
    // The console installs the same filter again on the way out.
    InstallSystemCrackerFilter();
}

} // namespace gameplay
} // namespace sly

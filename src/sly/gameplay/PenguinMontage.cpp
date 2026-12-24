// openTIT - The penguin montage (vtable 0x00B20C30): the penguin games of
// a run of rounds played one after another inside one minigame. Each round
// plays its games in a shuffled order at its own speed; a lost game of the
// last round is played again at the end, three lost games of a round lose
// the montage. The montage's camera follows the running game's camera.
#include "sly/gameplay/MinigameClasses.h"
#include "ape/core/ApeString.h"

#include "ape/math/ApeMath.h"
#include "sly/camera/CameraModes.h"
#include "sly/entity/Entity.h"
#include "sly/entity/GameCamera.h"
#include "sly/game/AppRuntime.h"
#include "sly/game/GameEvent.h"
#include "sly/game/SlyGame.h"
#include "sly/game/goals/Goal.h"
#include "sly/game/goals/GoalTypes.h"
#include "sly/game/hud/HudManager.h"
#include "sly/game/hud/HudPopup.h"
#include "sly/gameplay/GameplayWorld.h"
#include "sly/gameplay/Sequencer.h"
#include "sly/levels/ai/AIHooks.h"

#include <cstdio>
#include <utility>
#include <vector>

namespace sly {
namespace gameplay {

namespace {

// Cutscene scripts. NOTE: names unknown.
constexpr uint32_t kCutscene_Start = 0x0174DB61u;   // the start delay ran out
constexpr uint32_t kCutscene_Cue = ape::NameHash("WipeA");     // before a round's cutscene and after a lost game
constexpr uint32_t kCutscene_LostA = 0xFACB95AAu;   // a lost game (one of two at random)
constexpr uint32_t kCutscene_LostB = 0x10573548u;
// HUD elements. NOTE: names unknown.
constexpr uint32_t kHud_LossPopup = ape::NameHash("MontageCounter");    // popup counting the round's lost games
constexpr uint32_t kHud_GameCounter = 0xBB9F16F3u;  // field 0: games played, field 1: games of the round

constexpr float kStartDelay = 0.05f;
constexpr float kPopupDelay = 0.6f;
constexpr float kCameraBlend = 0.1f;
constexpr int32_t kLossesToLose = 3;
// Each game of a round appears this many times in the shuffled order.
constexpr int32_t kOrderRepeats = 10;

void SetTargeting(entity::Entity* entity, bool enabled)
{
    if (entity::EntityComponent* targeting = entity::EntityTargeting(entity))
        targeting->SetOption(enabled);
}

void SetBody(entity::Entity* entity, bool enabled)
{
    if (entity::EntityComponent* body = entity->GetComponent00())
        levels::ai::BodySetEnabled(body, enabled);
}

bool CutsceneOrSequenceRunning(SlyGame* game)
{
    return game->cutsceneQueue.Count() != 0 || AnySequenceRunning();
}

void SetCounterText(uint32_t element, int32_t value, uint32_t field)
{
    char text[16];
    std::snprintf(text, sizeof(text), "%d", value);
    if (hud::HudObject* object = hud::Find(element))
        object->SetFieldText(text, field);
}

bool GoalFailed(void* owner)
{
    return owner && static_cast<goals::Goal*>(owner)->status == goals::kGoal_Failed;
}

// The order of a round's games: each of the `kinds` games ten times, each
// block of `kinds` entries shuffled within itself so that no game follows
// itself (nor, outside the first round, the last game of the previous
// round, `previous`).
std::vector<int32_t> ShuffledOrder(int32_t kinds, bool firstRound, int32_t& previous)
{
    std::vector<int32_t> order;
    const int32_t count = kinds * kOrderRepeats;
    for (int32_t i = 0; i < count; ++i)
        order.push_back(i % kinds);
    for (int32_t i = 0; i < count; ++i) {
        const int32_t block = (i / kinds) * kinds;
        bool accepted = false;
        while (!accepted) {
            // The first entry stays where it is once placed.
            int32_t other = block + ape::RandomInt(ape::g_gameRandom, 0, kinds - 1);
            while (other == 0 && i != 0)
                other = block + ape::RandomInt(ape::g_gameRandom, 0, kinds - 1);
            std::swap(order[i], order[other]);
            if (i == 0)
                accepted = firstRound || order[0] != previous;
            else
                accepted = order[i] != order[i - 1];
        }
        previous = order[i];
    }
    return order;
}

// A game of the montage built by the goal `goal` for round `round`.
PenguinMinigame* BuildGame(goals::PenguinGameGoal* goal, int32_t slot, float speed, uint32_t round)
{
    auto* game = static_cast<PenguinMinigame*>(goal->BuildMinigame());
    game->inMontage = true;
    game->montageSpeed = speed;
    game->montageSlot = slot;
    game->montageRound = round;
    game->montageGoal = goal;
    return game;
}

// The game that ended last frame is ended and deleted.
void RetireFinished(PenguinMontageMinigame& montage)
{
    if (montage.current) {
        montage.current->Slot24();
        montage.current->CleanUp();
    }
    delete montage.finished;
    montage.finished = nullptr;
    montage.current = nullptr;
}

void HideMeter()
{
    if (hud::HudObject* meter = hud::Hud().meterB) {
        meter->SetEnabled(false, false);
        meter->SetActive(false);
    }
}

} // namespace

// @func 0x0077D61C PenguinMontageMinigame::Round::~Round
PenguinMontageMinigame::Round::~Round()
{
    for (PenguinMinigame* game : games) {
        game->Slot24();
        game->CleanUp();
        delete game;
    }
    games.Clear();
    cues.Clear();
}

// @func 0x0041F2C4 PenguinMontageMinigame::Reset
void PenguinMontageMinigame::Reset()
{
    popupDelay = 0.0f;
    shownLosses = 0;
    startDelay = kStartDelay;
    resultPosted = false;
    started = false;
    rounds.Clear();

    if (entity::Entity* player = GetGame()->PlayerCharacter()) {
        SetTargeting(player, false);
        player->AddRef();
        player->SetActive(true);
        SetBody(player, false);
        SetTargeting(player, false);
    }
    SetHudCounterVisible(true);

    // NOTE: the console reads the rounds through `desc`, which points into
    // the owner goal at +0xA14.
    const auto* goal = static_cast<const goals::GoalPenguinMontageGame*>(owner);
    int32_t previous = 0;
    for (int32_t r = 0; r < goal->roundCount; ++r) {
        const goals::GoalPenguinMontageGame::Round& source = goal->rounds[r];
        const std::vector<int32_t> order = ShuffledOrder(source.gameCount, r == 0, previous);

        auto* round = new Round;
        rounds.PushBack(round);
        round->speed = source.timeScale;
        gameCount = 0;
        gamesPlayed = 0;
        for (int32_t i = 0; i < source.field_38; ++i) {
            const int32_t slot = order[i];
            auto* builder = static_cast<goals::PenguinGameGoal*>(source.games[slot]->goal);
            round->games.PushBack(BuildGame(builder, slot, round->speed, rounds.Count()));
            ++gameCount;
            previous = slot;
        }
        for (const goals::GoalPenguinMontageGame::RoundEntry& entry : source.entries)
            round->cues.PushBack({int32_t(entry.weight), entry.name});
    }

    hud::HudObject* popup = hud::Find(kHud_LossPopup);
    lifePopup = (popup && (popup->typeFlags & hud::kHud_Popup)) ? popup : nullptr;
    if (lifePopup)
        lifePopup->SetEnabled(false, false);
    HideMeter();
}

// @func 0x004200E8 PenguinMontageMinigame::PlayCutscene
void PenguinMontageMinigame::PlayCutscene(uint32_t script)
{
    g_game->QueueCutscene(script, 0, false, nullptr, 0, 0, nullptr, false, false, false);
}

// Update: while a cutscene or sequence runs the front game is paused and
// the loss popup and game counter are refreshed. Otherwise the front game
// of the first round runs one frame at the round's speed; when it ends the
// round's counters and cutscenes advance, it is retired on the next frame
// and the next game is reset and started. A round without games is
// dropped; with no rounds left the montage is won.
// Late update: after the start delay the start cutscene is queued, the
// first game is reset and the montage's camera is pushed.
// @func 0x00420148 PenguinMontageMinigame::OnMessage
bool PenguinMontageMinigame::OnMessage(const Message& message)
{
    SlyGame* world = GetGame();
    if (!resultPosted && GoalFailed(owner))
        resultPosted = true;

    if (message.type == kMsg_LateUpdate) {
        if (CutsceneOrSequenceRunning(world) || started)
            return true;
        startDelay -= message.dt;
        if (startDelay > 0.0f)
            return true;
        started = true;
        PlayCutscene(kCutscene_Start);
        if (rounds.Count() == 0 || rounds[0]->games.Count() == 0)
            return true;
        PenguinMinigame* first = rounds[0]->games[0];
        first->Reset();
        if (cameraMode)
            return true;
        entity::GameCamera* camera = world->camera;
        if (!camera)
            return true;
        cameraMode = new camera::FixedCameraMode(camera, first->cameraMode->transform, -1.0f, nullptr);
        camera->PushMode(kCameraBlend, cameraMode, true);
        return true;
    }
    if (message.type != kMsg_Update)
        return true;

    HideMeter();
    if (TimeInState(0) == 0.0f)
        gameStarted = false;
    if (entity::Entity* player = world->PlayerCharacter()) {
        SetTargeting(player, false);
        player->SetActive(true);
        player->SetVisible(false, true, true, true);
    }

    if (CutsceneOrSequenceRunning(world)) {
        if (rounds.Count() != 0 && rounds[0]->games.Count() != 0) {
            rounds[0]->games[0]->Slot24();
            gameStarted = false;
        }
        if (!started)
            return true;
        if (lifePopup && popupDelay <= 0.0f) {
            if (rounds.Count() != 0 && rounds[0]->losses != shownLosses) {
                static_cast<hud::HudPopup*>(lifePopup)->SetActiveFlag(true);
                lifePopup->SetEnabled(true, false);
                penguin::SetPopupVariant(lifePopup, rounds[0]->losses);
                shownLosses = rounds[0]->losses;
            } else if (rounds.Count() == 0) {
                shownLosses = 0;
            }
        } else if (popupDelay > 0.0f) {
            popupDelay -= message.dt;
        }
        SetCounterText(kHud_GameCounter, gamesPlayed, 0);
        SetCounterText(kHud_GameCounter, gameCount, 1);
        return true;
    }

    if (!started)
        return true;
    if (!gameStarted) {
        gameStarted = true;
        if (lifePopup)
            lifePopup->SetEnabled(false, false);
        if (rounds.Count() != 0 && rounds[0]->games.Count() != 0)
            rounds[0]->games[0]->Slot23();
    }

    if (rounds.Count() == 0) {
        // NOTE: resultPosted is not set here; the win is posted every frame
        // until the goal reacts.
        if (!resultPosted) {
            GameEvent event;
            InitEvent0D(event, reinterpret_cast<uintptr_t>(this));
            world->RecordEvent(0, event);
        }
        return true;
    }
    Round* round = rounds[0];
    if (round->games.Count() == 0) {
        delete round;
        rounds.RemoveAt(0);
        return true;
    }

    RetireFinished(*this);
    PenguinMinigame* game = round->games[0];
    game->Slot28(message.dt * round->speed);
    if (cameraMode) {
        cameraMode->SetView(game->cameraMode->transform);
        if (world->camera)
            world->camera->fov = game->cameraMode->fov;
    }
    if (!game->Slot25())
        return true;

    ++gamesPlayed;
    if (!game->Slot27()) {
        ++round->wins;
        for (const Cue& cue : round->cues) {
            if (cue.atGame == round->losses + round->wins) {
                PlayCutscene(kCutscene_Cue);
                PlayCutscene(cue.cutscene);
            }
        }
    } else {
        ++round->losses;
        popupDelay = kPopupDelay;
        penguin::SetPopupVariant(lifePopup, round->losses);
        if (round->losses >= kLossesToLose && !resultPosted && owner && !GoalFailed(owner)) {
            resultPosted = true;
            GameEvent event;
            InitEvent0E(event, reinterpret_cast<uintptr_t>(this));
            world->RecordEvent(0, event);
        }
        const bool second = ape::RandomInt(ape::g_gameRandom, 0, 1) != 0;
        PlayCutscene(kCutscene_Cue);
        PlayCutscene(second ? kCutscene_LostB : kCutscene_LostA);
        if (!resultPosted) {
            const int32_t played = round->losses + round->wins;
            if (rounds.Count() == 1) {
                // The lost game is played again, so the later cutscenes move
                // one game on.
                for (Cue& cue : round->cues) {
                    if (cue.atGame >= played)
                        ++cue.atGame;
                }
            } else {
                for (const Cue& cue : round->cues) {
                    if (cue.atGame == played)
                        PlayCutscene(cue.cutscene);
                }
            }
        }
    }
    // NOTE: the console does not mask the pad index.
    GetAppRuntime().players[world->players[0].padIndex & 1].StopRumble();

    const bool replay = game->Slot27() && rounds.Count() == 1;
    RetireFinished(*this);
    current = game;
    if (replay)
        round->games.PushBack(BuildGame(game->montageGoal, game->montageSlot, game->montageSpeed, game->montageRound));
    finished = current;
    round->games.RemoveAt(0);
    if (round->games.Count() == 0) {
        delete round;
        rounds.RemoveAt(0);
    }
    if (rounds.Count() == 0)
        return true;
    PenguinMinigame* next = rounds[0]->games[0];
    next->Reset();
    next->Slot23();
    return true;
}

} // namespace gameplay
} // namespace sly

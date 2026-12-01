// openTIT - The game world's front end (main state 0) and movie states (2, 3).
#include "sly/game/SlyGameStates.h"

namespace sly {
namespace states {

bool UpdateFrontEnd(SlyGame& game, float dt, bool& skipSystems)
{
    (void)game;
    (void)dt;
    (void)skipSystems;
    return true;
}

void UpdateMovieState(SlyGame& game)
{
    (void)game;
}

void EnterFrontEndSubState(SlyGame& game)
{
    (void)game;
}

} // namespace states

// TODO(0x0047C8A0 SlyGame::EnterMainState)
void SlyGame::EnterMainState() {}
// TODO(0x0047E578 SlyGame::LeaveMainState)
void SlyGame::LeaveMainState() {}
// TODO(0x0048FCC0 SlyGame::UpdatePlay)
void SlyGame::UpdatePlay(float dt) { (void)dt; }
// TODO(0x0048CF08 SlyGame::UpdateLevelGate)
bool SlyGame::UpdateLevelGate(float dt) { (void)dt; return true; }
// TODO(0x0048A6B0 SlyGame::UpdateSpeakerDialog)
bool SlyGame::UpdateSpeakerDialog(float dt) { (void)dt; return true; }
// TODO(0x0048E6F0 SlyGame::StartModalPage)
void SlyGame::StartModalPage() {}
// TODO(0x00486854 SlyGame::SpawnPlayers)
void SlyGame::SpawnPlayers() {}
// TODO(0x0046B9F8 SlyGame::StartLevelEntities)
void SlyGame::StartLevelEntities() {}

} // namespace sly

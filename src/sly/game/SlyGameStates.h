// openTIT - Helpers shared by the game world's state machine files
// (SlyGameStates.cpp, SlyGameFrontEnd.cpp).
#pragma once

#include "ape/core/ApeString.h"
#include "sly/game/SlyGame.h"

namespace sly {
namespace hud { class HudObject; class HudScreen; class HudHideoutMenu; }

namespace states {

// HUD screens of the state changes (console globals 0x00F64D00, 0x00F64CF4,
// 0x00F64CF0, 0x00F64CFC). NOTE: their names are unknown.
constexpr uint32_t kScreen_Loading = ape::NameHash("HackingLevelWipe");
constexpr uint32_t kScreen_PlainLoading = ape::NameHash("LevelWipe");
constexpr uint32_t kScreen_Switch = ape::NameHash("DeathWipe");
constexpr uint32_t kScreen_Pause = ape::NameHash("HackingWipe");
// Title element of the front end menu (0x00F64D14). NOTE: name unknown.
constexpr uint32_t kFrontEndTitle = ape::NameHash("MainMenu");
// The mix state of the movies (0xE1AE04E4).
constexpr uint32_t kMix_Movie = ape::NameHash("StopMusicHack");

// HUD element states (animState >> 1).
bool HudGone(const hud::HudObject* element);       // 0x00787B6C (copies 0x00787950, 0x0078761C)
bool HudShown(const hud::HudObject* element);      // 0x00787D2C
bool HudShowing(const hud::HudObject* element);    // 0x00787648: intro running or shown
bool HudBusy(const hud::HudObject* element);       // 0x007875D0: intro, shown or outro
bool HudObjectVisible(const hud::HudObject* element); // 0x0074D8C0
// The "shown" request bit of an element (state flags bit 30).
bool HudShownFlag(const hud::HudObject* element);  // 0x0078784C
void SetHudShownFlag(hud::HudObject* element, bool on); // 0x00787864
// The hideout menu may open (+0x168 bit 31) (0x00787504).
bool HideoutMenuEnabled(const hud::HudHideoutMenu* menu);
// The minigame runs its update (flag word +0x34 bit 29) (0x007877AC).
bool MinigameActive(const gameplay::Minigame* minigame);
// Flag `bit` of the minigame's flag set (+0x1C) (0x0074DC34).
bool MinigameHasFlag(const gameplay::Minigame* minigame, uint32_t bit);

// Covers / uncovers the screen for a switch (the switch screen, or a fade
// to and from black) and whether that is done.
void CoverScreen(SlyGame& game, float fadeTime);
void UncoverScreen(SlyGame& game, float fadeTime);
bool ScreenCovered(SlyGame& game);
bool ScreenUncovered(SlyGame& game);
// Clears the switch screen's labels (0x004A82DC).
void ClearSwitchScreenLabels(hud::HudScreen* screen);
// Drops the profile's pending counter and writes its notification pair back.
void CommitProfileCounters(SlyGame& game);
// Starts a level script (by name, in the default library) and runs its first
// 1/60 s step.
void RunLevelScript(uint32_t name);

// Plays a GUI movie at `path` (null when it cannot play) (0x00466008) and
// stops it, keeping the movie GUI up when `more` follow (0x0046617C).
void* PlayGuiMovie(SlyGame& game, const char* path, int32_t voLanguage, int32_t volume);
void StopGuiMovie(SlyGame& game, void* movie, bool more);
// The screen is ready for a movie to start: no screen fade and no switch
// screen in its way (0x00465F98).
bool ReadyForMovie(SlyGame& game);

// Main-state handlers of SlyGameFrontEnd.cpp: the front end (state 0) and
// the movie states (2, 3). False ends the frame (the per-frame systems do
// not run).
bool UpdateFrontEnd(SlyGame& game, float dt, bool& skipSystems);
void UpdateMovieState(SlyGame& game);
// Front end sub state entry (the menu page of the sub state).
void EnterFrontEndSubState(SlyGame& game);

} // namespace states
} // namespace sly

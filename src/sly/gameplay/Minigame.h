// openTIT - The level's active game-mode object (game world +0x1281F4).
//
// Minigames such as the bartender game install themselves here; the HUD and
// the sequencer talk to whichever one is active. Only the members used by
// the gameplay code reconstructed so far are modelled.
#pragma once

#include "sly/gameplay/StateMachine.h"

#include <cstdint>

namespace ape { class ApeAnimScriptInstance; }

namespace sly {

class WorldObject;
class SlyGame;
namespace goals { struct GoalMarkerList; }

namespace gameplay {

// Base of every minigame (vtable 0x00B21AA0; constructor 0x0047C5D8 builds
// a state machine of four layers with 0x100 bytes of state data each).
// Slots 10-21 are the minigame interface; some of their names are
// guesses.
class Minigame : public StateMachine {
public:
    Minigame() : StateMachine(4, 0x100, 0) {}
    // A minigame of 'game' driven by the director script 'scriptName' of
    // library 'scriptLibrary'; 'owner' is the goal that created it.
    Minigame(SlyGame* game, uint32_t scriptLibrary, uint32_t scriptName, void* owner);

    // Bits of runFlags (+0x34).
    enum RunFlags : uint8_t {
        kRun_HudHidden = 0x20,   // SetHudHidden(true)
        kRun_Started   = 0x40,   // between Begin and Stop
        kRun_SavedFlag = 0x80,   // game byte +0x12828C before Begin
    };

    // Slot 2: enters the first state; the first time also starts the
    // minigame's director script, hides the HUD (when the minigame drives
    // it), resets the minigame and saves and clears the game byte +0x12828C.
    void Begin() override;
    // Slot 3: leaves the state; a started minigame shows the HUD again,
    // cleans up, ends its script and restores the game byte.
    void Stop() override;
    // Slot 9: messages are accepted and ignored by default.
    // @func 0x0077D8F8 Minigame::OnMessage
    bool OnMessage(const Message& message) override
    {
        (void)message;
        return true;
    }
    // Slot 10: the game pauses under a menu (or goes on).
    // @func 0x0077D8F4 Minigame::OnGamePaused
    virtual void OnGamePaused(bool paused) { (void)paused; }
    // @func 0x0077D900 Minigame::Slot11
    virtual bool Slot11() { return true; }
    // Slot 12: once a frame, before the views are drawn.
    // @func 0x0077D908 Minigame::PrepareRender
    virtual void PrepareRender() {}
    // Slot 13: adds the minigame's markers to a goal's marker list.
    // @func 0x0077D90C Minigame::CollectMarkers
    virtual void CollectMarkers(goals::GoalMarkerList* list) { (void)list; }
    // Slot 14: the minigame shows and hides the HUD itself.
    // @func 0x0077D910 Minigame::DrivesHud
    virtual bool DrivesHud() { return true; }
    // Slot 15: records the request and hides (or shows) every HUD element
    // when the minigame drives the HUD.
    virtual void SetHudHidden(bool hidden);
    // Slot 16: spawners may work while the minigame runs.
    // @func 0x0077D918 Minigame::AllowsSpawning
    virtual bool AllowsSpawning() { return true; }
    // Slot 17: whether the pause menu (or, with `forPrompt`, a prompt) may
    // open now. NOTE: name from the game world's use.
    // @func 0x0077D920 Minigame::AllowsPause
    virtual bool AllowsPause(bool forPrompt) { (void)forPrompt; return true; }
    // Slot 18: writes what is to be kept into the player's progress when the job is over.
    // @func 0x0077D928 Minigame::StoreProgress
    virtual void StoreProgress() {}
    // Slot 19: the game the minigame was built for (+0x30).
    // @func 0x0077D92C Minigame::GetGame
    virtual SlyGame* GetGame() const { return game; }
    // Slots 20/21 are pure on the console: start the minigame over, take everything down.
    virtual void Reset() {}
    virtual void CleanUp() {}

    ape::ApeAnimScriptInstance* script = nullptr;   // +0x20 running director script
    uint32_t scriptName = 0;           // +0x24 script name hash
    uint32_t scriptLibrary = 0;        // +0x28 library name hash
    void* owner = nullptr;             // +0x2C goal that created the minigame
    SlyGame* game = nullptr;           // +0x30
    uint8_t runFlags = 0;              // +0x34 RunFlags (top byte of a flag word)
    uint8_t field_36 = 0;              // +0x36 (see PenguinMinigame slots 29/30)

    // flags1C bit 6: the minigame accepts sequencer control (only the
    // bartender minigame sets it; SeqMinigameControlCommand).
    bool AcceptsScriptControl() const { return (flags1C & 0x40u) != 0; }

    uint32_t flags1C = 0;              // +0x1C
    // NOTE: cleared when the Bentley alter ego dies while flags1C bit 5 is set.
    uint8_t field_105 = 0;             // +0x105
};

} // namespace gameplay
} // namespace sly

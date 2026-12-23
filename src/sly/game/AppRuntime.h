// openTIT - Run-time state of the application object that SlyApp.h does not
// model yet: the per-frame scratch stack, the two local players' pads and
// cursors, and a few flags written by the game shell.
//
// On the console these live inside the SlyApp global (0x010B19E0) at the
// offsets given in the comments; they are kept separately here so SlyApp.h
// (owned by another module) does not have to change.
#pragma once

#include <cstdint>

#include "ape/level/ApeGui.h"
#include "ape/math/ApeMath.h"

namespace ape { class ApeMemStack; class ApeGuiObject; struct GuiPadInput; }
namespace ape::input { class ApePadDevice; }

namespace agl { struct AglTextureImage; }

namespace sly {

struct SlyApp;

constexpr int kLocalPlayerCount = 2;

// Recent motion sensor samples of a pad (one per frame, 360 kept). Each
// sample is written twice, 360 entries apart, so the newest `n` samples can
// be read back without wrapping.
struct PadMotionHistory {
    static constexpr uint32_t kSamples = 360;

    void Record(const ape::Vec3& sample);
    // Copies the samples of the last `seconds` (at least one frame, at most
    // the whole history), newest first, into `out` and reports how many were
    // written. False when fewer samples than asked for exist yet.
    bool Collect(float seconds, ape::Vec3* out, uint32_t* count) const;

    ape::Vec3 samples[kSamples * 2] = {};     // +0x00 (app player +0x50)
    uint32_t oldest = 0;                      // +0x2D00
    uint32_t next = 0;                        // +0x2D04 slot of the next sample
};

// A local player's input block (vtable 0x00B219C0, app +0xB0, stride
// 0x2EC0). Offsets below are relative to the app object.
struct AppPlayer {
    AppPlayer() = default;
    virtual ~AppPlayer();
    AppPlayer(const AppPlayer&) = delete;
    AppPlayer& operator=(const AppPlayer&) = delete;

    // Rumble on the player's pad (motor 0), if the pad allows rumble.
    void Rumble(float intensity, float duration);
    void StopRumble();
    void SetRumblePaused(bool paused);
    // NOTE: stores two words at +0xD0/+0xD4 (meaning unknown; the app
    // constructor initialises them from a global pair).
    void SetField_D0(const float value[2]);
    // Analog value `index` of the pad (0 without a pad, for an index the
    // player may not use, or past the last analog).
    float GetAnalog(uint32_t index) const;
    // PC: how the pad was held in the last quarter second: the averaged motion samples as a direction (x grows
    // with the right side down, z with the near side down). A pad without motion sensors reads nothing at all
    // (a lying one still has its weight on y): the left stick stands in for it then, and `sensed` is false.
    // False without a pad (`tilt` is zero then).
    bool Tilt(ape::Vec3& tilt, bool* sensed = nullptr) const;
    bool IsPadConnected() const;
    // The pause menu holds the pad (padFlags bit 15).
    void SetMenuHold(bool held);
    // Per-frame input update: copies the pad's buttons, maps the left stick
    // to the d-pad in menus (with key repeat), records the motion sensors
    // and moves the GUI pointer (from the pad's pointer, else the stick).
    void UpdateInput(float dt);
    // Buttons that went down this frame (held and changed).
    uint32_t ButtonsPressed() const { return inputFlags & inputMask; }

    uint8_t index = 0;                        // +0xB4 (stride 0x2EC0)
    // +0xB5 bit 7 (bit 23 of the word at +0xB4): the pointer position
    // (+0xD0) is valid for the GUI. NOTE: meaning inferred from the GUI pad
    // filter.
    uint8_t field_B5 = 0;
    // +0xB5 bits 0-6: key repeat stage of the stick d-pad (0..6).
    uint8_t repeatStage = 0;
    // +0xB6: low half of the word at +0xB4. Bit 15: the pause menu holds
    // the pad (set when a menu opens); the left stick then works as the
    // d-pad. Bit 14 selects the second delay of each key repeat stage.
    uint16_t padFlags = 0;
    uint32_t inputFlags = 0;                  // +0xB8 held buttons
    uint32_t inputMask = 0;                   // +0xBC buttons changed this frame
    uint32_t released = 0;                    // +0xC0
    uint32_t analogMask = 0xFFFFFFFFu;        // +0xC4 the pad's valid analog values
    float repeatTimer = 0.0f;                 // +0xC8
    ape::input::ApePadDevice* pad = nullptr;  // +0xCC
    float field_D0[2] = {};                   // +0xD0 GUI pointer position (-1..1)
    PadMotionHistory motion;                  // +0x100
};

struct AppRuntime {
    // Everything starts out cleared (the console also clears the whole block
    // once more after constructing the two players).
    // @func 0x00788594 AppRuntime::AppRuntime
    AppRuntime() = default;

    ape::ApeMemStack* frameStack = nullptr;   // +0xA0
    float frameTime = 0.0f;                   // +0xA4 1/60 from the application start-up on
    AppPlayer players[kLocalPlayerCount];
    ape::ApeGuiObject* cursors[kLocalPlayerCount] = {}; // +0x5E30
    bool loading = false;                     // +0x5E40 bit 7 (SetAppLoading)
};

AppRuntime& GetAppRuntime();
// The first local player's input block (app +0xB0).
// @func 0x00735E14 FirstAppPlayer
inline AppPlayer& FirstAppPlayer() { return GetAppRuntime().players[0]; }

// A GUI popup over the game (system notices): the object shown and what it
// replaced while it is up (0x010BB9E4..0x010BB9F5; the object is the app's
// word +0x04 on the console).
struct GuiPopupState {
    ape::GuiPadFilter savedPadFilter = nullptr;   // 0x010BB9E4
    void* savedPadUser = nullptr;                 // 0x010BB9E8
    ape::GuiFilter savedFilter = nullptr;         // 0x010BB9EC
    void* savedFilterUser = nullptr;              // 0x010BB9F0
    bool fadeWasVisible = false;                  // 0x010BB9F4
    bool loadingWasVisible = false;               // 0x010BB9F5
    ape::ApeGuiObject* object = nullptr;          // app +0x04
};
GuiPopupState& GetGuiPopup();
// Takes the popup down (0x004645AC).
void CloseGuiPopup();

// A system notice waiting to be shown over the game (0x010BA024..): while
// `pending` is set the app shows the "Common.System_Message" popup with
// `text`; kinds 0, 1 and 3 are dropped at the start of each frame.
// NOTE: the code that posts a notice is not identified.
struct SystemOverlay {
    int32_t pending = 0;          // 0x010BA024
    int32_t kind = 0;             // 0x010BA028
    char text[0x100] = {};        // 0x010BA02C
    // 0x010BA12C: whether a kind takes over the screen (set at start-up).
    bool showsPopup[4] = {};
};
SystemOverlay& GetSystemOverlay();

// GUI pad filter of the game: the held and changed buttons and the pointer
// of local player `pad` (false for other pads).
bool GuiPadFilterForPlayers(uint32_t pad, ape::GuiPadInput* input);

// Set when shutdown starts (0x010C5A45).
bool AppIsShuttingDown();
void SetAppShuttingDown(bool value);

// Shuts the application down and terminates the process.
[[noreturn]] void AppExit();

// The finished frame is copied into `target` after `delay` more frames
// (served by the main loop, SlyMain.cpp).
void AppRequestFrameCapture(uint8_t delay, agl::AglTextureImage* target);

// True if any local player holds the "skip" input (bit 6 of both the input
// flags and mask). Only checked while the gate flag (0x00F65C84) is set.
bool AnyPlayerRequestsSkip();
void SetSkipCheckEnabled(bool enabled);

} // namespace sly

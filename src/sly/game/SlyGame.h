// openTIT - The game world object (0x1286B0 bytes on PS3, global pointer at
// 0x00F65CA0; constructor 0x0045CC18, vtable 0x00B21A00).
//
// The game is a four-layer state machine (gameplay::StateMachine with 0x80
// bytes of state data per layer): layer 0 is the main state (front end,
// in-game, loading, ...), layer 1 the sub state of the main state (menus,
// cutscenes, save screens), layers 2 and 3 are scratch layers of the
// sub states. Main state changes are not immediate: RequestMainState() starts
// a transition (+0x32: fade out, switch, save, fade in) that the update runs;
// sub state requests made during a transition are held until it is over.
//
// The members are listed in console order with their offsets in comments.
#pragma once

#include "ape/level/ApeGui.h"
#include "ape/math/ApeMath.h"
#include "ape/memory/ApeTArray.h"
#include "ape/xml/ApeXml.h"
#include "sly/game/GamePlayer.h"
#include "sly/game/Upgrades.h"
#include "sly/game/goals/JobManager.h"
#include "sly/save/GameSettings.h"
#include "sly/gameplay/StateMachine.h"

#include <cstdint>
#include <cstring>
#include <vector>

namespace ape::file { class File; }

namespace sly {
// Local pads the GUI listens to (0x010B7830, bit per pad); the game update
// sets it from the active player each frame.
extern uint32_t g_guiPadMask;
} // namespace sly

namespace ape { struct ApeLevelWorld; class ApeGuiFile; }
namespace ape::world { class ApeScene; class ApeObj; }
namespace ape { struct GuiEvent; class ApeLevelDef; class StringTable; class ApeAnimScriptInstance; class ApeAnimScript; class ApeGuiObject; }
namespace agl { class AglRenderTarget; class AglMaterial; class AglTexture; class AglDrawList; }
namespace sly { struct FrameBufferPair; }

namespace sly {

class WorldObject;   // world entities, reconstructed by the world module
class SpawnManager;
namespace goals { class Goal; }
namespace gameplay { class Minigame; class ReturnTreasureMicrogame; class DebugNetServer; }
namespace entity { class Entity; class GameCamera; }
namespace audio { struct MixState; struct SoundName; }
namespace hud { class HudObject; }
namespace camera { class CameraMode; }
struct LevelParams;

// A deferred call queued on one of the world callback lists: the game
// calls function(owner, context) when it runs the list.
// NOTE: on the console 'function' is a function descriptor; the callers
// pass static functions of their modules.
struct WorldCallback {
    void* function = nullptr;
    void* context = nullptr;
    entity::Entity* owner = nullptr;
};

// Screen colour fade (+0x128290): blends the
// colour of the "Common.Fade" GUI object (g_fadeObject) from `from` to `to`
// over `duration` seconds.
struct ScreenFade {
    // Starts idle, fading from opaque black.
    // @func 0x007866CC ScreenFade::ScreenFade
    ScreenFade() = default;
    // Starts a fade (0x00468C40). Unless `force` is set, a fade to the colour
    // the object already shows (with the visibility the target alpha
    // implies) is applied at once.
    void Start(float duration, ape::xml::Color8 from, ape::xml::Color8 to, bool hideWhenDone, bool force);
    // Advances the fade (0x00469B90).
    void Update(float dt);
    // Ends the fade at once and hides the fade object (0x0078749C).
    void Stop();

    ape::xml::Color8 from{0, 0, 0, 0xFF};   // +0x00 (the engine's opaque black constant)
    ape::xml::Color8 to{0, 0, 0, 0};     // +0x04
    float duration = 0.0f;               // +0x08
    float elapsed = 0.0f;                // +0x0C
    bool hideWhenDone = false;           // +0x10 bit 31: hide the fade object once finished
    bool active = false;                 // +0x10 bit 30
};

// A value ramp (+0x1282A4 slow motion, +0x1282C0 audio rate; initialised
// by 0x00786724, updated by 0x00787070/0x00787190): `value` moves from
// `from` to `to` over `duration`.
struct ValueRamp {
    // Idle; from 1 to 0.25 (both ramps are constructed this way).
    // @func 0x00786724 ValueRamp::ValueRamp
    ValueRamp() = default;
    // Starts the ramp (0x0048EF50); without a duration the value jumps to
    // `to`.
    void Start(float fromValue, float toValue, float time, float blend);

    // Advances the ramp (the body of 0x00787070 / 0x00787190): the value
    // blends over `blendTime` and stays at `to` until `duration` has passed
    // (a negative duration runs until stopped), then the ramp ends.
    void Update(float dt);

    float from = 1.0f;           // +0x00
    float to = 0.25f;            // +0x04
    float value = 1.0f;          // +0x08
    float duration = 0.0f;       // +0x0C total run time (< 0: until stopped)
    float blendTime = 0.0f;      // +0x10 time the value takes from `from` to `to`
    float elapsed = 0.0f;        // +0x14
    bool active = false;         // +0x18 bit 31
};

// Depth of field animation (+0x1282DC, initialised by 0x00786758,
// updated by 0x004697D8). The DoF effect's focus distance either blends
// from focusStart to focusEnd or follows the distance of `target` to the
// camera; the range is blended the same way, the intensity always.
struct DofAnimation {
    // Every member starts at its declared default.
    // @func 0x00786758 DofAnimation::DofAnimation
    DofAnimation() = default;
    void Update(float dt);   // 0x004697D8
    // Starts an animation (0x0048EF9C).
    void Start(float intensityFrom, float intensityTo, float focusFrom, float focusTo, float rangeFrom,
               float rangeTo, float time, entity::Entity* focusTarget, uint8_t samples, bool disableAtEnd,
               bool nearBlurOn, bool holdAtEnd);

    entity::Entity* target = nullptr;   // +0x00 focus on this entity when set
    float intensityStart = 0.0f;        // +0x04
    float intensityEnd = 1.0f;          // +0x08
    float focusStart = 10.0f;           // +0x0C
    float focusEnd = 20.0f;             // +0x10
    float rangeStart = 10.0f;           // +0x14
    float rangeEnd = 40.0f;             // +0x18
    float duration = 1.0f;              // +0x1C
    uint8_t quality = 1;                // +0x20 1..4 (DoF sample count)
    float elapsed = 0.0f;               // +0x24
    bool disableWhenDone = false;       // +0x28 bit 31
    bool active = false;                // +0x28 bit 29
    bool nearBlur = false;              // +0x28 bit 30: the effect's near-blur switch
    bool hold = false;                  // +0x28 bit 28: keep running after the end
};

// Bloom noise pulse (+0x128308, updated by 0x004695A8): switches the bloom
// effect off and the bloom noise effect on, ramps the noise effect's pulse
// amount from `from` to `to` over `duration`, then switches both back.
// `steps` names the kind of each of the two steps; `step` counts them
// (0xFF: idle).
struct NoisePulse {
    void Update(float dt);   // 0x004695A8
    // Finishes any running pulse, then ramps the noise in from its current
    // amount to 1 over `time` (bloom settings copied to the noise effect)
    // (0x0048F008) / out to 0, restoring the bloom (0x0048F158).
    void FadeIn(float time);
    void FadeOut(float time);

    enum StepKind : int32_t { kStep_Start = 0, kStep_Ramp = 1, kStep_Restore = 2 };
    int32_t steps[2] = {};       // +0x00
    uint8_t step = 0xFF;         // +0x08
    bool bloomWasOn = false;     // +0x09
    float from = 0.0f;           // +0x0C
    float to = 0.0f;             // +0x10
    float duration = 0.0f;       // +0x14
    float elapsed = 0.0f;        // +0x18
};

// God ray fade (+0x128324): moves the god rays effect's strength of the
// main view by `rate` per second until it reaches 0 (effect switched off)
// or 1. NOTE: nothing in the game shell starts it; +0x128328 is not read.
struct GodRayFade {
    // Every member starts at its declared default.
    // @func 0x007867B0 GodRayFade::GodRayFade
    GodRayFade() = default;
    float amount = 0.0f;         // +0x00 0..1
    float field_04 = 0.0f;       // +0x04
    float rate = 0.0f;           // +0x08 per second (negative fades out)
    bool active = false;         // +0x0C
};

// One queued desaturation (+0x128334, 0x1C bytes, up to four, updated by
// 0x004691E8). The newest entry drives the desaturation effect; a finished
// entry stays (holding its end values) unless removeWhenDone is set.
struct DesaturationFade {
    uint8_t blendModeB = 0;      // +0x00 bits 28-31
    uint8_t blendModeA = 0;      // +0x00 bits 24-27
    bool removeWhenDone = false; // +0x00 bit 23
    uint8_t colorFrom[4] = {};   // +0x01 (channels 1-3 used: red, green, blue)
    uint8_t colorTo[4] = {};     // +0x05
    float amountFrom = 0.0f;     // +0x0C
    float amountTo = 0.0f;       // +0x10
    float duration = 0.0f;       // +0x14
    float elapsed = 0.0f;        // +0x18
};

// The queued desaturations (+0x128334, count +0x1283A4).
struct DesaturationQueue {
    static constexpr uint32_t kMaxFades = 4;
    void Update(float dt);   // 0x004691E8
    // Fills fade `slot` (a new one at the end for -1) and returns its index:
    // amounts, duration, the two colours (alpha unused), the effect's blend
    // modes and whether it leaves the queue when done (0x00787BAC).
    int Set(float amountFrom, float amountTo, float duration, ape::xml::Color8 colorFrom, ape::xml::Color8 colorTo,
            uint8_t modeB, uint8_t modeA, bool removeWhenDone, int slot);
    // Leaves a single finished fade that removes itself, so the effect goes
    // off at once (0x00787DC8).
    void Reset();

    DesaturationFade fades[kMaxFades];
    uint32_t count = 0;
};

// Blur animation (+0x1283A8, initialised by 0x007867C8, updated by
// 0x00468EF8): ramps the blur effect's amount between two values.
struct BlurAnimation {
    // Every member starts at its declared default.
    // @func 0x007867C8 BlurAnimation::BlurAnimation
    BlurAnimation() = default;
    void Update(float dt);   // 0x00468EF8
    // Starts a ramp (0x00470560).
    void Start(float fromAmount, float toAmount, float time, uint32_t passes, bool disableAtEnd);

    float from = 0.0f;           // +0x00
    float to = 1.0f;             // +0x04
    float duration = 1.0f;       // +0x08
    uint32_t quality = 1;        // +0x0C 1..5
    float elapsed = 0.0f;        // +0x10
    bool disableWhenDone = false;// +0x14 bit 31
    bool active = false;         // +0x14 bit 30
};

// A cutscene waiting in the game's queue (+0x12820C): its script, the
// variable bindings handed to the script instance and the sequence that
// must end with it.
struct QueuedCutscene {
    std::vector<TextField> bindings;            // +0x00 (an ApeTArray on the console)
    ape::ApeAnimScriptInstance* source = nullptr; // +0x14 instance `var` bindings copy from
    ape::ApeAnimScript* script = nullptr;       // +0x18
    ape::ApeAnimScriptInstance* instance = nullptr; // +0x1C
    float time = 0.0f;                          // +0x20
    float savedNearClip = 1.0f;                 // +0x24 main view near plane while it plays
    uint32_t sequence = 0;                      // +0x28 the script's name (its sequence has it too)
    int32_t field_2C = 0;                       // +0x2C caller's value. NOTE: a spawn point index for scripts
    // +0x30: bit 31 caller's flag, bit 30 player back to Sly, bit 29 finished.
    uint32_t flags = 0x80000000u;
};

// A speaker of the dialog (12 bytes on the console: name, entity, flags).
struct DialogSpeakerEntry {
    uint32_t nameHash = 0;
    void* entity = nullptr;     // NOTE: the sequence entity (WorldObject)
    uint8_t flags = 0;
};

// Speaker dialog block (+0x1283C0, initialised by 0x007867FC): the frozen
// screen of level sub state 8. A HUD element (a tracker list or a plain text
// element) shows two texts and the speakers; with an amount the element also
// counts it up (the monetary collect freeze screen) and the coins fly to the
// coin counter.
struct DialogState {
    // Room for six speakers; everything else cleared.
    // @func 0x007867FC DialogState::DialogState
    DialogState();

    char text[0x41] = {};                   // +0x00 fields 0/1
    char sound[0x43] = {};                  // +0x41 fields 2/3 (tracker lists). NOTE: name kept from the start code
    ape::ApeTArray<DialogSpeakerEntry> speakers;   // +0x84 six 12-byte entries
    uint16_t field_8C = 0;                  // +0x8C
    uint32_t field_98 = 0;                  // +0x98 caller's value: name of the HUD element
    hud::HudObject* tracker = nullptr;      // +0x9C the element when it is a tracker list (HudTracker)
    hud::HudObject* textElement = nullptr;  // +0xA0 the element otherwise (plain HUD object)
    float duration = 0.0f;                  // +0xA4 amount counted up (0: nothing to count)
    float counted = 0.0f;                   // +0xA8 amount shown so far
    float countRate = 0.0f;                 // +0xAC duration / "FreezeScreen.CountDuration"
    float finishDelay = 0.0f;               // +0xB0 time left before the coins fly off
    uint32_t flags = 0;                     // +0xB4 bit 30: busy, bit 31: caller's option, bit 29: count sound played
    const audio::MixState* mixState = nullptr;   // +0xB8 mix state pushed for the dialog
};

class SlyGame : public gameplay::StateMachine {
public:
    // Thirteen callback lists (+0x128480, 0x14-byte arrays). Lists 5..11
    // only live for one frame: they are emptied at the end of every render
    // frame.
    static constexpr int kCallbackListCount = 13;
    static constexpr int kFirstFrameList = 5;
    static constexpr int kFrameListCount = 7;
    static constexpr int kMaxPlayers = 9;
    static constexpr int kSplitViews = 4;

    // Main-state transition steps (+0x32). 0 means none; 1..11 are the
    // steps of a running transition (sub state requests are deferred).
    static constexpr uint8_t kTransition_None = 0;
    static constexpr uint8_t kTransition_Start = 1;
    static constexpr uint8_t kTransition_Last = 11;

    explicit SlyGame(uint8_t initialState = 0);
    ~SlyGame() override;

    // Slot 2 (0x004682C8): the game starts: trophies, physics memory,
    // settings, the GUI, the data lists (upgrades, awards, levels), audio,
    // the first state, the start options of the command line or the
    // tuning, and the gadget view targets.
    void Begin() override;
    // Slot 8: the requested main state while a transition is running,
    // otherwise the current state of the layer.
    uint8_t GetState(uint32_t layer) const override;
    // Slot 4: the frame of the game: post effects and ramps, the main-state
    // transition, the GUI pads and cursors, the clock (time source, frame
    // rate clamp, slow motion and time scales), the state machine update
    // (or the system dialogs and the HUD while time stands still), the HUD
    // screen and the audio listener (0x00469D98).
    bool Update(float dt) override;
    // Slot 9: state entry/exit and the per-state updates of the front end,
    // the level and the movie states, then the per-frame systems
    // (SlyGameStates.cpp, SlyGameFrontEnd.cpp).
    bool OnMessage(const Message& message) override;

    // -- state machine helpers ------------------------------------------------------
    // Entering main state `state` (0x0047C8A0: nothing for the movie states
    // 2 and 3; the front end (0) and the level (1) load their level, GUI,
    // streaming groups, game mode and player characters) and leaving one
    // (0x0047E578; nothing when leaving the movie states 2 and 3).
    void EnterMainState(int state);
    void LeaveMainState(int oldState);
    // Play logic of level sub state 2 (0x0048FCC0).
    void UpdatePlay(float dt);
    // Level update gate: false ends the frame (0x0048CF08).
    bool UpdateLevelGate(float dt);
    // Parts of UpdateLevelGate (SlyGameMenuGate.cpp): the item wheel page,
    // the pause menu's close, the extras' movie lists and the save, load,
    // autosave and settings pages.
    void UpdateItemWheelPage(float dt);
    bool ClosePauseMenu(float dt);
    void UpdateMenuMovies(float dt);
    void UpdateAutoSavePage();
    void UpdateLoadPage();
    // Pause menu pages 0x13/0x14: the progress is uploaded to / downloaded
    // from the online storage. `layered` runs the page's steps as states of
    // layer 2 (the front end's use) instead of the page step (+0x20).
    void UpdateCloudUploadPage(bool layered);     // 0x00475F70
    void UpdateCloudDownloadPage(bool layered);   // 0x00472470
    void UpdateSettingsPage();
    // Speaker dialog (level sub state 8): false while it holds the frame
    // (0x0048A6B0).
    bool UpdateSpeakerDialog(float dt);
    // Starts the modal box's current movie page (0x0048E6F0).
    void StartModalPage();
    // Spawns the playable companions of the tracked goal (as paused
    // entities) and places the local players' characters at level start
    // (0x00486854).
    void SpawnPlayers();
    // Readies the paused companion `slot` for the AI: its controller per the
    // level's player record, targeting and component 0x01 switched to
    // `enable` (0x004865EC).
    void ConfigureCompanion(int slot, bool enable);
    // Player `player` takes over the paused companion `slot` (its old
    // character becomes a companion again; the camera follows when the
    // kind of character stays) (0x00486FF4).
    void SwapToCompanion(uint32_t player, uint32_t slot);
    // The playable characters become those of `goal`'s checkpoints: their
    // packs load, existing companions of those definitions are kept, the
    // others spawn; the rest go away. Player 0 takes the first (0x00487670).
    void UseGoalCharacters(goals::Goal* goal);
    // Level start: the level's window silhouettes find their geometry,
    // material and camera, and spawn their characters hidden (0x0046B9F8).
    void SetUpWindowSilhouettes();

    // -- state requests -----------------------------------------------------
    bool InTransition() const { return transition != kTransition_None && transition <= kTransition_Last; }
    // Starts a transition to main state `state` (immediate when the game
    // has no main state yet).
    void RequestMainState(uint8_t state);
    // Sets the sub state, or keeps it for the end of the running transition.
    void RequestSubState(uint8_t state);
    // State change of any layer through the request rules (0x004665C0).
    bool ChangeState(uint32_t layer, uint8_t state);

    // Resets the per-frame lists filled during rendering.
    void ResetFrameLists();
    // Queues function(owner, context) on callback list 'list'.
    void AddCallback(int list, void* function, void* context, entity::Entity* owner);
    // Removes every entry of list 'list' with this context and owner.
    // NOTE: the console passes the function too but does not compare it.
    void RemoveCallback(int list, void* context, entity::Entity* owner);
    // Drops every callback owned by 'owner' from all the lists (entity
    // teardown).
    void ForgetEntity(entity::Entity* owner);
    // Calls every callback of list 'list' (in the order queued); with
    // 'clear' the list is emptied afterwards.
    void RunCallbacks(int list, float dt, bool clear);

    // -- the level's game mode (+0x1281F4) ------------------------------------
    // Stops and destroys the running minigame, then installs 'next' (may be
    // null). The new minigame is not started.
    void SetMinigame(gameplay::Minigame* next);
    // Stops and destroys the running minigame.
    void EndMinigame();
    // Shows or hides the HUD through the running minigame (if any).
    void SetMinigameHudVisible(bool visible);
    // Player meter of the HUD. NOTE: the console passes the player index;
    // the HUD keeps a single player meter, so it is unused.
    void SnapPlayerMeter(uint32_t player);
    void SetPlayerMeterState(uint32_t player, bool on);
    // Snaps the HUD meter that follows 'owner' to its current value.
    void SnapMeterOf(const entity::Entity* owner);
    // Requests a reload of the running level at the next update (state bit
    // 0x40); 'flag' goes to state bit 0x20. NOTE: the flag's meaning is not
    // known (the job manager and the level script command pass false).
    void RequestLevelRestart(bool flag);
    // Name of the running level ("" before a level is loaded).
    const char* CurrentLevelName() const;

    // Timestamp stamped into every game event: the raw bits of the time
    // spent in the current main state (the console reads the first word of
    // the state machine's timer array).
    uint32_t EventTime() const
    {
        const float t = TimeInState(0);
        uint32_t bits;
        std::memcpy(&bits, &t, sizeof bits);
        return bits;
    }

    // -- players ---------------------------------------------------------------
    GamePlayer& Player(int index) { return players[index]; }
    const GamePlayer& Player(int index) const { return players[index]; }
    // Character of a game player (null when the slot has none).
    entity::Entity* PlayerCharacter(int index = 0) const { return players[index].character; }
    // The player block of the active player (+0x1E).
    GamePlayer& ActivePlayer() { return players[activePlayer]; }

    // -- small accessors of the game update (0x00787830-0x00787D5C) ------------
    // Sets or clears bits of the world flags (+0x28; bit 1 HUD hidden, bit 2
    // input locked, see gameplay::WorldFlags).
    // @func 0x00787B80 SlyGame::SetWorldFlags
    void SetWorldFlags(uint32_t mask, bool on) { worldFlags = on ? (worldFlags | mask) : (worldFlags & ~mask); }
    // The sub-state word (+0x48) only counts while +0x2C bit 7 is set.
    // NOTE: names guessed from the update's use (values 0-3).
    // @func 0x00787914 SlyGame::SubState
    uint32_t SubState() const { return (stateFlags & 0x80) ? subState : 0; }
    // @func 0x00787938 SlyGame::SetSubState
    void SetSubState(uint32_t state)
    {
        if (stateFlags & 0x80)
            subState = state;
    }
    // Exposure ramp (+0x128290) is idle.
    // @func 0x00787830 SlyGame::Flag1282A0Clear
    bool Flag1282A0Clear() const { return !screenFade.active; }
    // Game speed: the two scales (+0x128588, +0x128594), with the slow-motion
    // ramp value (+0x1282AC) while it is active (+0x1282BC bit 31).
    // @func 0x007877D0 SlyGame::TimeScale
    float TimeScale() const
    {
        float scale = timeScaleA * timeScaleB;
        if (timeRamp.active)
            scale *= timeRamp.value;
        return scale;
    }
    // Sets game speed channel `channel` (0: +0x128588, 1: +0x128594): its
    // scale, the value it heads for and the byte after them. NOTE: the
    // combat update passes (slow-motion scale, duration, false), so the
    // second value is probably a duration rather than a target.
    // @func 0x00760B78 SlyGame::SetTimeScale
    void SetTimeScale(int channel, float scale, float target, bool flag)
    {
        if (channel == 0) {
            timeScaleA = scale;
            timeScaleATarget = target;
            field_128590 = flag;
        } else {
            timeScaleB = scale;
            timeScaleBTarget = target;
            field_12859C = flag;
        }
    }
    // @func 0x00787D44 SlyGame::EndSlowMotion
    void EndSlowMotion() { timeRamp.active = false; }
    // +0x1282D8 bit 31: the audio rate ramp.
    // @func 0x00787D5C SlyGame::ClearFlag1282D8
    void ClearFlag1282D8() { audioRamp.active = false; }
    // Queues a blur animation (+0x1283A8): amounts from/to, duration, the
    // quality word and the `flag` bit (disable when done); bit 30 marks the
    // request pending.
    // @func 0x00787CCC SlyGame::RequestBlend
    void RequestBlend(float a, float b, float c, uint32_t word, bool flag)
    {
        blur.Start(a, b, c, word, flag);
    }

    // -- post effects of the main view ----------------------------------------
    // Depth of field settings, ignored while a DoF animation runs. The
    // intensity is scaled by "Game.IGC.DOFIntensity" and switches the effect
    // on when positive; the range is clamped to 0.01..999.
    void SetDofIntensity(float intensity);
    void SetDofRange(float range);
    void SetDofFocus(float distance);
    void SetDofNearBlur(bool on);
    // The running level's depth of field ("dofEnable" ...), unless the game
    // camera applies its own post effects.
    void ApplyLevelDof();

    // -- options -----------------------------------------------------------------
    // Display gamma from the brightness option (0x0046C8D0).
    void ApplyBrightness() const;
    // Stereo 3D depth and switch from the display options, when the TV
    // supports 3D (0x0046C830).
    void ApplyStereoOptions() const;
    // The fourth volume option scaled to 0..32768 by the master volume.
    int32_t ScaledVolume3() const;
    // A queued cutscene plays `sequence` (+0x28 of the queue entries).
    bool IsSequenceQueued(uint32_t sequence) const;
    // Shows or hides the cutscene letterbox ("InGame.Cutscene.Letterbox").
    static void SetLetterbox(bool on);
    // Frame time of the game: the frame clock's (or the time source's while
    // one is installed), scaled by the slow-motion ramp while it runs.
    float FrameTime() const;
    // Weight of the camera in the audio listener position (0: the player,
    // 1: the camera), set at once or blended over `time` seconds along
    // `curve`.
    void SetListenerCameraWeight(float weight, float time, float curve);
    // Reads the level parameters from the level data document (the first
    // "LevelParams" element; once per level, not in the front end).
    void LoadLevelParams(ape::file::File& file);
    // The level parameters select the special mode 1.
    bool LevelParamsMode1() const;
    // The return-treasure microgame (each call does nothing without the
    // microgame object, the later ones also while it is not running).
    void StartReturnTreasure(float timeLimit, entity::Entity* carrier, entity::Entity* treasure,
                             uint32_t carrierPart, const ape::Vec3& offset, const ape::Vec4& rotation,
                             const ape::Vec3& scale);
    bool ReturnTreasureActive() const;
    void CompleteReturnTreasure();
    void UpdateReturnTreasurePlacement();
    void StopReturnTreasure(bool lost);
    void PauseReturnTreasure(bool paused);
    void RefreshReturnTreasureHud();
    void SetReturnTreasureHudActive(bool active);
    // A game event happened to `player`: during play (main state 1, sub state
    // 2 or 3, no queued cutscene) it goes to the player's event log and the
    // job manager; while cutscenes are queued it waits in player 0's
    // deferred log. Event 1 about the entity the time source tracks stops
    // the tracking.
    void RecordEvent(uint32_t player, const GameEvent& event);
    // The running job ended: the job manager records it, then the game
    // restarts the episode, shows the job-complete screen (sub state 7, the
    // completion in sub state data +0x48) or returns to play (sub state 2).
    bool OnJobFinished();
    // The level starts over: main state 3 with fresh main state data.
    void RestartLevelState();
    // Ends the running job and goes back to the front end (main state 0,
    // sub state 7), hiding the letterbox.
    void QuitToFrontEnd();
    // After skipping a cinematic: the "Audio.PostCinematicSkipMusic" track
    // (or silence) and the state flags of a skipped cutscene.
    void OnCinematicSkipped();
    // After the save data loaded: extras not earned are locked again, the
    // job the save was made in is started again (or the level of its save
    // point asked for, or the first job), and the "Audio.PostSaveDataLoadMusic"
    // track starts.
    void ResumeSavedGame();
    // Notes in the save data where play would resume: inside a job its
    // episode and the episode's hideout; otherwise the running job and the
    // tracked goal too, unless this is the game's last goal (0x00475E20).
    void RecordResumePoint();
    // The running episode is the last active one, it has at most one job
    // left, and the player's goals are all complete but at most one, which
    // does not hold back the next scripts (0x00475C28).
    bool OnFinalGoal() const;
    // Autosave at the end of a job. After the game's last goal the episode
    // is marked finished, its job complete, play resumes in its hideout and
    // its end movies unlock (the third only with every trophy) (0x0048888C).
    void AutoSaveAfterJob();
    // Frees the level's parameters unless the level stays loaded (+0x1C
    // bits 6-7) (0x0047E1D4).
    void ReleaseLevelParams();
    // Back to play from the pause menu: the "resume" message goes to its
    // listeners, the minigame's slot 10 runs, the HUD comes back, the menu
    // closes, the audio groups and binocucoms resume and rumble follows the
    // vibration option again (0x0047DFC8).
    void ResumeFromPause();
    // Follows the audio rate ramp: every voice plays at its rate, and while
    // it is slowed the music's low-pass cut-off fades down to
    // "Audio.SlowTimeMusicLPFFrequency" (back up to 23999 Hz at normal
    // speed) over "Audio.SlowTimeMusicLPFCrossfadeDuration" (0x00468A38).
    void UpdateSlowTimeAudio(float dt);
    // Walks the levels `level` includes, recursively. NOTE: nothing is done
    // with them on the console (the work was compiled out) (0x0047C68C).
    void VisitIncludedLevels(const ape::ApeLevelDef* level);
    // Fits the root GUI screens ("Common.Menus", "InGame.HUD", ...) to the
    // display: scaled by height / 720 ("UI.PlatformScale" for most), and
    // the full-screen ones sized to the whole display (0x00467610).
    void FitGuiRoots();
    // Loads the GUI: the string table of the language, the common GUI
    // scene, "UI_Common" and the screen set `screens` (0 front end, 1 in
    // game, -1 none; `devPaths` reads them from the development tree), then
    // fits the roots and installs the game's GUI filters (0x004678B8).
    void LoadGui(int screens, bool devPaths);
    // The game's handling of a GUI event (0x00479400).
    bool OnGuiEvent(const ape::GuiEvent& event);
    // Front end menus' events (0x004734E0) and the pause menu pages'
    // events (0x00476C70); true when handled.
    bool OnFrontEndMenuEvent(const ape::GuiEvent& event);
    bool OnPauseMenuEvent(const ape::GuiEvent& event);
    // Parts of OnPauseMenuEvent (0x00476C70), one per pause page.
    bool OnPauseOnlineEvent(const ape::GuiEvent& event);
    bool OnPauseMainEvent(const ape::GuiEvent& event);
    bool OnPauseExtrasEvent(const ape::GuiEvent& event);
    bool OnPauseExtrasListEvent(const ape::GuiEvent& event);
    bool OnPauseMoviesEvent(const ape::GuiEvent& event);
    bool OnPauseCostumeEvent(const ape::GuiEvent& event);
    bool OnPauseOptionsEvent(const ape::GuiEvent& event);
    bool OnPauseSettingsPageEvent(uint32_t page, const ape::GuiEvent& event);
    void RefreshPauseMenu(uint32_t pad);
    void BackToPauseOptions();
    // Parts of OnFrontEndMenuEvent (0x004734E0).
    bool OnFrontLanguageEvent(const ape::GuiEvent& event);
    bool OnFrontMainEvent(const ape::GuiEvent& event);
    bool OnFrontLevelPageEvent(uint8_t sub, const ape::GuiEvent& event);
    bool OnFrontSettingsPageEvent(uint8_t sub, const ape::GuiEvent& event);
    bool OnFrontMoviesEvent(const ape::GuiEvent& event);
    // The save slot page (PC only, SaveSlotsMenu.cpp): opens it to save or
    // to load; whether it is up; its events, its focus and its work.
    void OpenSaveSlots(bool saving);
    bool SaveSlotsOpen() const;
    bool OnSaveSlotsEvent(const ape::GuiEvent& event);
    void OnSaveSlotFocus(const ape::GuiEvent& event);
    bool CanFocusSaveSlot() const;
    void UpdateSaveSlots();
    // Parts of OnGuiEvent: the paged moves / movies lists.
    void OnMovesFocus(const ape::GuiEvent& event);
    void OnMoviesFocus(const ape::GuiEvent& event);
    bool CanFocusMove(const ape::GuiEvent& event);
    bool CanFocusMovie(const ape::GuiEvent& event);
    // Main state 0 (front end) with sub state `sub`.
    bool FrontEndSubStateIs(uint8_t sub) const { return GetState(0) == 0 && GetState(1) == sub; }
    // Up / down newly pressed in the last menu pad input.
    bool MenuUpPressed() const;
    bool MenuDownPressed() const;
    // Sends focus lost to the object in each GUI focus slot and clears it.
    void ReleaseGuiFocusSlots();
    // A player is down: meter B snaps and a running return-treasure
    // microgame loses the treasure if the player carried it.
    void OnPlayerDown(uint32_t player);
    // The menus' yes/no answer: sub state data byte 0 set, answer in
    // state flag bit 0. NOTE: name from use.
    void AnswerYes();
    void AnswerNo();
    // Moves a player's character to a transform: entity and world object
    // transforms, state reset, and for characters the settle/restore-point
    // updates.
    void PlacePlayer(GamePlayer& player, const ape::Matrix34& transform);
    void PlacePlayer(uint32_t player, const ape::Matrix34& transform);
    // Aims the physics of a player's character at a point (characters only).
    void SetPlayerPhysicsTarget(uint32_t player, const ape::Vec3& point);
    // The power meter of a player on the HUD (second bar of meter B).
    void ShowPlayerPower(uint32_t player) const;

    // -- level requests, menus and prompts (SlyGameMenus.cpp) -------------------
    // Asks for level `level`: main state 1 (loading) through a transition,
    // sub states 0. `flag` goes to state flag bit 1. NOTE: the meaning of
    // that bit is not known; nearly every caller passes false.
    void RequestLevel(uint32_t level, bool flag);
    // Opens pause menu page `menu` (0x00470750; the page names are in the
    // table 0x00F65E70). `arg` is kept in +0x21.
    void OpenMenu(int menu, uint8_t arg);
    void OpenMenu(int menu);
    // Parts of OpenMenu (inlined on the console): the blurred, tinted
    // backdrop of a menu and its removal over `duration`, and the pause of
    // the HUD, the pause listeners and the game mode.
    void BeginMenuBackdrop(float duration);
    void EndMenuBackdrop(float duration);
    void PauseUnderMenu();
    // Re-sends event 0x17 to the open menu. NOTE: name from use.
    void RefreshOpenMenu();
    // Whether a menu or a prompt (`forPrompt`) may open now: no time source,
    // no modal sub state, no updating HUD element, no cutscene, no job
    // transition, no blocking HUD element, (menus only) no screen fade, the
    // gadgets and the minigame allow it.
    bool CanOpenMenu(bool forPrompt) const;
    // Opens the pause menu when the active player presses start (pad
    // flags bit 14) and nothing blocks it. Always true.
    bool CheckPauseRequest();
    // Yes/no prompt for `player` (its pad becomes the active one): texts of
    // the prompt element's two fields, the answer callbacks with their user
    // data and two option flags. In game it opens as menu page 3; the front
    // end variant (ShowFrontEndPrompt) switches to sub state 7 then 0x1C.
    using PromptCallback = void (*)(void* user);
    bool ShowPrompt(entity::Entity* player, const char* text, const char* buttons, PromptCallback onYes,
                    void* yesUser, PromptCallback onNo, void* noUser, bool optionA, bool optionB);
    bool ShowFrontEndPrompt(entity::Entity* player, const char* text, const char* buttons, PromptCallback onYes,
                            void* yesUser, PromptCallback onNo, void* noUser, bool optionA, bool optionB);
    // Makes `player` the one whose pad drives the menus and opens menu
    // page 4 on the hideout menu's start page.
    void SetActivePlayer(uint8_t player);
    // After a prompt of the hideout menu: sub state 6 with its data byte 1
    // set, the menu GUI cleared.
    void ContinueAfterPrompt();
    // Sub state 2 (play), after telling the entity the travel dialog
    // targets (sub state data +0x5C) that it was declined.
    static void DeclineTravel();
    // Travel dialog accepted: ends the running job when the hideout of its
    // episode is the target, requests the level (sub state data +0x48), the
    // respawn point (+0x4C) and, when +0x58 is set, keeps the name of the
    // character's definition as the pending level name.
    static void AcceptTravel();
    // The front end volume value: option volume 3 scaled to 0..32768.
    // (declared above as ScaledVolume3)
    // Releases the entities the update borrowed for the split views
    // (+0x128610 records): hidden, released, killed when flagged.
    void ReleaseBorrowedEntities();
    // A player's HUD screen (`name`; the HUD keeps player 0's only), with
    // the contextual marker refreshed when `refreshMarker` is set.
    void ShowPlayerHudScreen(uint32_t player, const char* name, bool refreshMarker);
    // The contextual marker of player 0's character (its definition's
    // marker instance) is handed to every AI controller of type 0x1B.
    void RefreshContextualMarker(uint32_t player);
    // Every HUD element back to its start; player 0's gadget is put away.
    void ResetPlayerHud();
    // Meter B variant of a player; a character also tells its gadget
    // (variant on while it is not in the idle state 0/6 or a debug switch
    // forces it).
    void SetPlayerMeterVariant(uint32_t player, bool on);
    // The camera updates once more and re-applies its view; the player
    // camera mode (+0x128584) activates again.
    void RefreshCamera();
    // Throws or drops (`drop`) a player's character towards `target`.
    void ThrowPlayer(uint32_t player, const ape::Vec3& target, bool drop);
    // A player block switches to the character of definition `def` (0: the
    // block's own) at `transform` (default: where the old character stood).
    // The old character goes away; a paused companion of that definition is
    // taken over, otherwise one is spawned. `keepCamera`: the camera modes
    // follow the new character when it is of the old one's kind (else the
    // camera is attached afresh); `moveWatchers`: the triggers watching the
    // old character watch the new one; `keepHealth`: the health share
    // carries over; `snapToGround`: placed on the ground instead of being
    // settled; `refreshMarker`: the contextual marker is refreshed after the
    // HUD screen request (0x00484BE0).
    void SwitchPlayerCharacter(GamePlayer& player, uint32_t def, const ape::Matrix34* transform, bool keepCamera,
                               bool moveWatchers, bool keepHealth, bool snapToGround, bool refreshMarker = false);
    void SwitchPlayerCharacter(uint32_t player, uint32_t def, const ape::Matrix34* transform, bool a, bool b,
                               bool c, bool d);
    // The camera follows a player block's character: the camera modes are
    // cleared and a mode for the character is pushed (vehicles pick theirs
    // from their definition; "Camera.DefaultOrbit" selects the orbit mode
    // for characters) (0x00484858).
    void AttachCameraTo(GamePlayer& player);
    void AttachCameraToPlayer(uint32_t player);
    // Modal message box (sub state 0x0C) with one text, or a series of text
    // pages; both pause the audio. The pages take two colours, two options
    // and can fade the screen. Only while "Game.MoviesEnabled" is set.
    void ShowMessageBox(const char* text, const float position[2], const float size[2]);
    void ShowTextPages(const char (*pages)[0x80], int count, const float position[2], const float size[2],
                       bool fade, bool optionA, const uint8_t colorA[4], const uint8_t colorB[4], bool optionB);
    // Starts the speaker dialog (sub state 8, the frozen screen): speakers
    // (at most six), text and sound keys, the caller's value, how long it
    // stays and an option bit; its mix state is pushed. False while one runs.
    bool StartSpeakerDialog(const DialogSpeakerEntry* speakers, uint32_t count, const char* text,
                            const char* sound, uint32_t value, float duration, bool option);
    // Cutscene mode of the player and the world: time scales back to 1, the
    // player's gadget away and targeting off, AI sightings cleared, the
    // characters hidden, the subtitle cleared and the camera's depth of
    // field off (all reversed when `on` is false).
    void SetCutsceneMode(bool on);
    // Cutscene start/end for the HUD: cutscene mode, the return-treasure
    // microgame paused, the HUD reset (start) or re-enabled with the
    // letterbox shut down (end).
    void SetCutsceneHud(bool on);
    // Runs the queued cutscenes in order (each waits for the one before it
    // and for its sequence); finished ones leave the queue and, once it is
    // empty, the deferred game events go to the job manager and play
    // resumes (0x0048B810).
    void UpdateCutsceneQueue(float dt);
    // One step of the level world (only while it exists; a zero step counts
    // as 1/60 s): file streaming, the HUD, callback list 0 (emptied before
    // and after), the instance render lists, callback list 12 and the
    // world's own update (0x0047C2B8).
    void UpdateWorld(float dt);
    // Drops every queued cutscene (a modal box over one is told it ended,
    // the main view gets its near plane back) and clears the queue flags
    // (0x0047E3CC).
    void ClearCutsceneQueue();
    // Queues script `script` of library `library` as a cutscene (at most
    // four; only while "Game.CutSceneEnable" is set) with its variable
    // bindings and their source instance. `resume` (or a failing goal)
    // resumes play when the queue empties; `playing` marks a cutscene as
    // playing at once (0x0046C3B8).
    void QueueCutscene(uint32_t script, uint32_t library, bool flag, const TextField* bindings, size_t count,
                       int32_t value, ape::ApeAnimScriptInstance* source, bool resume, bool becomeSly, bool playing);
    // Pops every camera mode (followed targets dropped), deleting the
    // player camera mode (0x004845F0). NOTE: the console passes a player
    // block it does not use.
    void ClearCameraModes();
    // Leaves for the hideout of the current episode (ending the running
    // job), or for the level's default hideout outside episodes.
    static void ReturnToHideout();
    // Ends the dialog (the frozen screen with a speaker, +0x1283C0) when one
    // is up: sub state 2 (play), or 0x0B with `toFrontEnd`; its mix state
    // fades out and the block is cleared.
    void EndDialog(bool toFrontEnd);
    // The screen shows a held picture instead of the running game.
    bool HoldsFrame();
    bool MovieStateHasData() const;
    // 0x00458D6C: the object behind the held frame (null when none).
    void* HeldFrameObject();
    // Option menu pages: the labels and sliders of a page's "Menu" object
    // show the current settings (SlyGameOptionPages.cpp).
    void RefreshControlsPage(ape::ApeGuiObject* screen);
    // The movies page: labels "Move01".."Move08" under "Moves" show the
    // movies of the current page ("$STR_UNKNOWN" for a locked one); the
    // front end's extras (and menu 0x0E) list the cinematics, the pause menu
    // the other group (0x0046E438).
    void RefreshMoviesPage(ape::ApeGuiObject* screen);
    // Left / right on the movies page: back to its first page, the page is
    // refreshed and the focus moves to the first focusable object of the
    // event object's parent (0x00472DF8).
    void OnMoviesPageEvent(const ape::GuiEvent& event);
    // Accept on an "Extra<n>" item of the extras page: an earned extra is
    // switched on or off (the paragliders and the two cane replacements
    // exclude each other; the cane's damage type follows), otherwise the
    // refusal sound plays (0x00473228).
    void OnExtrasPageAccept(const ape::GuiEvent& event);
    // GUI events of the level statistics screen (sub state 9): "Exit" goes
    // back to the front end, "Restart" replays the level's job (or opens sub
    // state 6 without one); the show event fills the "Stats1"/"Stats2"
    // labels from player 0's event log (0x0047675C). True when handled.
    bool OnStatsPageEvent(const ape::GuiEvent& event);
    // The moves page: the category name in "Category.Msg" and the moves of
    // the current page of five in "Move01".."Move05" under "Moves"; an
    // ancestor's moves stay "$STR_UNKNOWN" until the job is started, a
    // costume's until its costume is unlocked (0x0046DFF0).
    void RefreshMovesPage(ape::ApeGuiObject* screen);
    void RefreshAudioPage(ape::ApeGuiObject* screen);
    // The extras page's labels: on/off (or unknown while not earned) under
    // "Menu", the mask costs and the collected/total masks under "Cost",
    // the names under "Data" (0x0046DB28).
    void RefreshExtrasPage(ape::ApeGuiObject* screen);
    // Input on the display page: the brightness and 3D strength sliders
    // (right/left), the 3D, radar, subtitles and AR server switches and the
    // language choice (0x0046FBD0).
    void OnDisplayPageEvent(const ape::GuiEvent& event);
    void RefreshDisplayPage(ape::ApeGuiObject* screen);
    // Accept on the controls page: the camera X/Y inversion or vibration
    // option of the chosen object toggles, the toggle sound plays and the
    // page is asked to refresh (GUI event 0x10).
    void OnControlsPageAccept(const ape::GuiEvent& event);
    // Moves page: left/right (GUI events 11/10) switch the move category
    // (wrapping over four), the page refreshes and the focus moves to the
    // first focusable object near the chosen one, the pointers with it.
    void OnMovesPageEvent(const ape::GuiEvent& event);
    // Audio page: left/right (GUI events 11/10) on a slider moves its volume
    // by one "UI.Slider.NumSteps" step (the effect/voice/music scales follow
    // at once), on a choice cycles the speaker format, centre speaker size or
    // dynamic range; the page refreshes.
    void OnAudioPageEvent(const ape::GuiEvent& event);
    // Shows the running level's headline (see SlyGameMenus.cpp).
    void ShowLevelHeadline(bool force);
    // Marks the running level visited for the all-levels trophy.
    void RecordLevelVisit();
    // Full screen vertical colour gradient behind everything.
    void DrawScreenGradient(agl::AglRenderTarget* view, const uint8_t top[4], const uint8_t bottom[4]);
    // Fills the screen with a textured quad of `material` tinted `color`, if
    // field_1068 is set (behind everything else: depth 0.9999).
    void DrawScreenQuad(agl::AglRenderTarget* view, agl::AglMaterial* material, const uint8_t color[4]);
    // Updates the HUD counter of a picked up item (pickup type hash and
    // amount from the item's definition, +0x1AC / +0x1B0) for `player`.
    void ShowPickup(uint32_t player, uint32_t pickupType, float amount);
    // `player` collects a pickup item (a CollectItem whose definition
    // names the reward kind and value): health, coins (up to
    // Game.Player.MaxMonetaryCount), job time, a mask, bombs, an ability or
    // power; then the HUD counters (unless `silent`) and a pickup event.
    void CollectPickup(uint32_t player, entity::Entity* pickup, bool silent);
    // Lays the split screen views out for 2-4 players (1 switches it off).
    void SetSplitScreen(uint32_t views);
    // Constructor parts (0x0045CC18).
    void CreateRenderTargets();
    void RegisterScriptPrototypes();
    void RegisterLevelLoaders();
    void CreateManagers();

    // -- data ------------------------------------------------------------------
    uint8_t flags1C = 0;                        // +0x1C bit 5: autosave allowed
    uint8_t localPlayerCount = 1;               // +0x1D
    uint8_t activePlayer = 0xFF;                // +0x1E player whose pad drives the menus
    uint8_t menu = 0;                           // +0x1F open pause menu page (0: none)
    uint8_t field_20 = 0;                       // +0x20 cleared when a menu page opens
    uint8_t menuArg = 0;                        // +0x21 argument of the open page
    uint8_t field_22 = 0;                       // +0x22 action the pause menu chose (UpdateLevelGate)
    uint8_t field_23 = 0;                       // +0x23 NOTE: cleared with +0x22
    ape::StringTable* strings = nullptr;        // +0x24 GUI/Strings_<language>.str
    uint32_t worldFlags = 0;                    // +0x28
    uint8_t stateFlags = 0;                     // +0x2C NOTE: bit 5/6 toggled by GUI code; bit 7 see SubState
    uint8_t flags2D = 0x29;                     // +0x2D bit 1: reset request, bit 2: cutscene queue, bit 5
    uint8_t flags2E = 0xC0;                     // +0x2E
    uint8_t previousMainState = 0;              // +0x2F state of layer 0 when the last request was made
    uint8_t requestedMainState = 0;             // +0x30
    uint8_t requestedSubState = 0;              // +0x31
    uint8_t transition = 0x0F;                  // +0x32
    uint8_t previousActivePlayer = 0xFF;        // +0x33
    uint8_t field_34 = 0xFF;                    // +0x34
    uint8_t field_35 = 0xFF;                    // +0x35
    float transitionTime = 0.0f;                // +0x38
    float autoSaveTimer = 0.0f;                 // +0x3C
    float wheelHoldTime = 0.0f;                 // +0x40 the item wheel button is held
    uint8_t field_44 = 1;                       // +0x44
    uint32_t subState = 0;                      // +0x48
    // +0x50..+0x1030: the save data ("save.dat"): the profile's progress
    // record (indexed by players[0].index on the console, stride 0xFD8) and
    // its pending counters.
    game::PlayerProgress progress;              // +0x50
    uint8_t pendingCounts[8] = {};              // +0x1028
    // Fresh save data: a new progress record, its pending counter cleared
    // and its notification pair reset.
    void ResetSaveData();
    GameSettings settings;                      // +0x1030 the options block
    uint8_t field_1054[4] = {};                 // +0x1054
    uint8_t field_1058 = 0;                     // +0x1058
    // The front end's Sony logo: its texture, the screen shown (-1 before the
    // first), the alpha it is drawn with and the material that draws it.
    agl::AglTexture* logoTextures[1] = {};      // +0x105C
    int32_t logoIndex = 0;                      // +0x1060
    uint8_t logoAlpha = 0;                      // +0x1064
    agl::AglMaterial* logoMaterial = nullptr;   // +0x1068
    GamePlayer players[kMaxPlayers];            // +0x1070
    entity::Entity* pausedEntities[kMaxPlayers] = {}; // +0x1280F0 NOTE: reactivated after cutscenes
    uint32_t pendingLevelHash = 0;              // +0x128114
    uint32_t pendingLevel = 0;                  // +0x128118
    char pendingLevelName[0x40] = {};           // +0x12811C
    uint32_t field_12815C = 0;                  // +0x12815C
    uint32_t field_128160 = 0;                  // +0x128160
    LevelParams* levelParams = nullptr;         // +0x128164
    agl::AglRenderTarget* mainView = nullptr;       // +0x128168 the game camera's render target
    agl::AglRenderTarget* hud3dView = nullptr;      // +0x12816C "HUD_3D"
    agl::AglRenderTarget* postHud3dView = nullptr;  // +0x128170 "PostHUD_3D"
    agl::AglRenderTarget* postHud2dView = nullptr;  // +0x128174 "PostHUD_2D"
    agl::AglRenderTarget* gadgetViews[2] = {};  // +0x128178 the binocucom's two views
    agl::AglRenderTarget* silhouetteView = nullptr; // +0x128180 "WindowSilhouette"
    agl::AglRenderTarget* splitViews[kSplitViews] = {}; // +0x128184 "SplitRender%d"
    // +0x128194 the gadget view textures: 512, the two 256 halves, 128.
    agl::AglTexture* gadgetTextures[4] = {};
    uint32_t splitScreenCount = 0;              // +0x1281A4 views of the split screen (0: off)
    ape::Vec3 hudCameraPos = {0.0f, 0.0f, 0.0f, 0.0f}; // +0x1281B0 UI.3D.CameraPos
    ape::ApeLevelDef* levelDef = nullptr;       // +0x1281C0 the running level
    ape::ApeLevelWorld* levelWorld = nullptr;   // +0x1281C4 the level's scene and cameras
    uint32_t field_1281C8[3] = {};              // +0x1281C8
    void* animStreamer = nullptr;               // +0x1281D4 the level's physics::ResourceManager (misnamed)
    uint32_t animStreamBytes = 0;               // +0x1281D8 its figures, kept at a reload
    uint32_t animStreamField118 = 0;            // +0x1281DC
    entity::GameCamera* camera = nullptr;       // +0x1281E0 the game camera
    entity::GameCamera* splitCameras[kSplitViews] = {}; // +0x1281E4 camera of each split view
    // @func 0x0077CE9C SlyGame::SplitCamera
    entity::GameCamera* SplitCamera(int view) const { return splitCameras[view]; }
    gameplay::Minigame* minigame = nullptr;     // +0x1281F4 the level's game mode
    void* trackPlayer = nullptr;                // +0x1281F8 the level's TrackPlayer
    ape::ApeGuiFile* guiCommon = nullptr;       // +0x1281FC UI_Common GUI resource
    ape::world::ApeScene* guiScene = nullptr;   // +0x128200 GUI/GUI_Common.san
    ape::ApeGuiFile* guiScreens = nullptr;      // +0x128204 front end / in-game GUI resource
    float field_128208 = 0.0f;                  // +0x128208
    ape::ApeTArray<QueuedCutscene*> cutsceneQueue; // +0x12820C queued cutscenes (count +0x128214)
    bool resumeAfterCutscenes = false;          // +0x128220
    bool cutscenePlaying = false;               // +0x128221
    bool cutsceneSkipRequested = false;         // +0x128222 NOTE: set when the first cutscene is queued (the HUD switches over)
    // +0x128224: an object that takes over the clock and the main view
    // while it runs (its own frame time +0x3C, camera transform +0x50 and
    // field of view +0x90) and may track an entity (+0x158..+0x160).
    // NOTE: class unknown (nothing in the game shell creates one); its
    // slot 4 is the update, false once it has finished.
    class TimeSource {
    public:
        virtual ~TimeSource() = default;
        virtual bool Update(float dt) = 0;
        // Sees GUI events before the game (console vtable +0x28; the slots
        // between are unknown); true when handled.
        virtual bool OnGuiEvent(const ape::GuiEvent& event) { (void)event; return false; }
        virtual void Draw() {}                  // slot 11, in the world pass

        uint8_t field_04[0x30];
        SlyGame* game;                          // +0x34
        uint8_t field_38[4];
        float deltaTime;                        // +0x3C
        uint8_t field_40[0x10];
        ape::Matrix34 transform;                // +0x50 camera to world
        float fov;                              // +0x90
        uint8_t field_94[0xC4];
        uint32_t field_158;                     // +0x158
        entity::Entity* trackedEntity;          // +0x15C
        bool tracking;                          // +0x160 bit 31
    };
    TimeSource* timeSource = nullptr;           // +0x128224
    // +0x128230: where the audio listener is: the main view's camera axes,
    // its position (+0x128260) blended between the player and the camera.
    ape::Matrix34 listener;
    float listenerCameraWeight = 1.0f;          // +0x128270
    float listenerWeightTarget = 0.0f;          // +0x128274
    float listenerWeightStart = 0.0f;           // +0x128278
    float listenerWeightProgress = 0.0f;        // +0x12827C 0..1
    float listenerWeightTime = 0.0f;            // +0x128280 0: no blend running
    float listenerWeightCurve = 0.0f;           // +0x128284
    float musicFilterCutoff = 23999.0f;         // +0x128288 slow-time music low-pass frequency
    // NOTE: saved and cleared while a minigame runs, restored when it stops.
    uint8_t field_12828C = 1;                   // +0x12828C
    uint8_t climbHighlightsEnabled = 1;                   // +0x12828D
    ScreenFade screenFade;                      // +0x128290
    ValueRamp timeRamp;                         // +0x1282A4
    ValueRamp audioRamp;                        // +0x1282C0
    DofAnimation dof;                           // +0x1282DC
    NoisePulse noisePulse;                      // +0x128308
    GodRayFade godRays;                         // +0x128324
    DesaturationQueue desaturation;             // +0x128334
    BlurAnimation blur;                         // +0x1283A8
    DialogState dialog;                         // +0x1283C0
    gameplay::ReturnTreasureMicrogame* returnTreasure = nullptr; // +0x12847C
    ape::ApeTArray<WorldCallback> callbackLists[kCallbackListCount]; // +0x128480
    camera::CameraMode* playerCameraMode = nullptr; // +0x128584 the camera mode following the player (owned)
    float timeScaleA = 1.0f;                    // +0x128588
    float timeScaleATarget = -1.0f;             // +0x12858C
    uint8_t field_128590 = 0;                   // +0x128590
    float timeScaleB = 1.0f;                    // +0x128594
    float timeScaleBTarget = -1.0f;             // +0x128598
    uint8_t field_12859C = 0;                   // +0x12859C
    uint32_t hudScreenHash = 0;                 // +0x1285A0 HUD screen of the current sub state
    uint8_t field_1285A4 = 0;                   // +0x1285A4
    bool cutsceneHudLocked = false;             // +0x1285A5 NOTE: cutscene HUD changes are skipped while set
    uint32_t finishedJobName = 0;               // +0x1285A8 name of the job that ended last
    ape::ApeGuiObject* menuFocus = nullptr;     // +0x1285AC GUI object with the menu focus
    // +0x1285B0: a menu focus saved for each of two players, taken over
    // when a screen opens while its flag (+0x1285B8) is set.
    ape::ApeGuiObject* savedFocus[2] = {};      // +0x1285B0
    uint32_t savedFocusPending[2] = {};         // +0x1285B8
    int32_t menuFocusPad = -1;                  // +0x1285C0 pad that has the menu focus
    uint8_t field_1285C4 = 0;                   // +0x1285C4
    uint8_t movesCategory = 0;                  // +0x1285C5 moves page: category (0..3)
    uint8_t movesPage = 0;                      // +0x1285C6 moves page: page of five moves
    uint8_t field_1285C7 = 0;                   // +0x1285C7
    uint8_t moviesPage = 0;                     // +0x1285C8 movies page: page of eight movies
    uint8_t field_1285C9 = 0;                   // +0x1285C9
    ape::GuiPadInput menuInput{nullptr};        // +0x1285CC the last pad input the GUI got
    // +0x1285E4: the three draw lists the frames rotate through (the
    // current one records the frame's views); +0x1285E8: the call buffers
    // while a render pass is open. Created by the constructor.
    struct FrameRing {
        // Three draw lists of `bytes` / `vertices`; the first is current.
        // @func 0x0078691C SlyGame::FrameRing::FrameRing
        FrameRing(size_t bytes, uint32_t vertices);
        agl::AglDrawList* lists[3] = {};
        agl::AglDrawList* current = nullptr;    // +0x0C
        agl::AglDrawList* previous = nullptr;   // +0x10
        uint8_t field_14 = 0;
        uint8_t index = 0;                      // +0x15
    };
    FrameRing* frameRing = nullptr;
    FrameBufferPair* openPassBuffers = nullptr;
    audio::SoundName* menuOpenSound = nullptr;  // +0x1285EC a front end menu page opens (with +0x1285FC)
    audio::SoundName* pauseSound = nullptr;     // +0x1285F0
    audio::SoundName* resumeSound = nullptr;    // +0x1285F4
    audio::SoundName* field_1285F8 = nullptr;   // +0x1285F8 the menu focus moved (pointer or list paging)
    audio::SoundName* menuPageSound = nullptr;  // +0x1285FC
    audio::SoundName* field_128600 = nullptr;   // +0x128600 NOTE: a sound of the menus, use unknown
    audio::SoundName* toggleSound = nullptr;    // +0x128604 menu option toggle sound
    audio::SoundName* sliderSound = nullptr;    // +0x128608 a slider moved
    audio::SoundName* sliderStopSound = nullptr; // +0x12860C a slider is already at its end
    // The level's window silhouettes set up at level start (+0x128610
    // count, 0x24-byte records from +0x128614): the window geometry, its
    // material, the camera, two background colours and up to four
    // characters spawned for it (hidden).
    struct BorrowedEntities {
        ape::world::ApeObj* geometry = nullptr;      // +0x00
        void* material = nullptr;                    // +0x04 live AglMaterial
        void* camera = nullptr;                      // +0x08 camera instance
        ape::xml::Color8 bgColor0{0, 0, 0, 0xFF};    // +0x0C
        ape::xml::Color8 bgColor1{0, 0, 0, 0xFF};    // +0x10
        entity::Entity* entities[4] = {};            // +0x14
    };
    uint8_t borrowedCount = 0;                  // +0x128610
    BorrowedEntities borrowed[4] = {};          // +0x128614 (the next member follows the fourth)
    gameplay::DebugNetServer* arServer = nullptr; // +0x1286A4 AR debug server, updated first every frame
    uint32_t field_1286A8 = 0;                  // +0x1286A8
    // +0x1286AC: while set, both GUI cursors sit on the centre of this GUI
    // object. NOTE: no writer found besides the constructor.
    ape::ApeGuiObject* cursorAnchor = nullptr;

    SpawnManager* spawnManager = nullptr;       // NOTE: owner of the spawner groups; slot unknown
};

// The single game world (0x00F65CA0).
extern SlyGame* g_game;
// Set at start-up when the pre-order unlock key file is present (0x010BB849;
// 0x00467E68 reads "/Preorder/UnlockKey.txt.edat").
extern bool g_preorderUnlocked;
// Forgets the game content directory and the pre-order state (shutdown).
void ClearGameContentDir();

// The HUD colour of a character (or of "Safe" / "Safehouse") by name hash:
// its "Game.Color.<name>" tuning value, `fallback` for other names
// (0x004883C0).
ape::xml::Color8 CharacterHudColor(uint32_t nameHash, ape::xml::Color8 fallback);

// The extras ("$EXTRA_PARAGLIDER_MONKEY" ... "$EXTRA_COLE_AMP", table
// 0x00AE6A60): each is earned with a number of masks (5, 10, ... 60); the
// pre-order ones (0, 1 and 4) come with the unlock key too.
constexpr int kExtraCount = 8;
struct ExtraDef {
    uint32_t masksNeeded;
    const char* name;
    const char* desc;
};
extern const ExtraDef kExtras[kExtraCount];
// Extra `index` is earned with `masks` masks of `needed` (0x0046C7E0).
bool ExtraEarned(int index, uint32_t masks, uint32_t needed);
// GUI of the active hideout menu (its +0x154), or null (0x0046E760).
ape::ApeGuiObject* ActiveHideoutMenuGui();
// The "Common.Fade" GUI object the screen fade drives (0x00F65C88).
extern ape::ApeGuiObject* g_fadeObject;

// GUI helpers of the menus (0x004704A8, 0x0046E7B0).
void ShowLanguageMenu(ape::ApeGuiObject* screen, bool visible);
ape::ApeGuiObject* FindFocusableGuiObject(ape::ApeGuiObject* object);
// The HUD uses its corrected (SD 4:3) layouts (0x0046C7B0).
bool IsSdHudLayout();
// The dark screen settings ("Game.DarkScreen.*") (0x0048C6EC).
void SetDarkScreen(float distance, float ramp, float minValue, bool enabled);
// The trophy communication id ("NPWR03581").
const char* TrophyCommId();
// The network passphrase of the communication id (128 bytes, 0x0048A680).
const uint8_t* NpCommunicationPassphrase();
// The player character plays a script (its animation driver component is
// in state 7, "playing script").
bool PlayerPlayingScript();
// Runs a script of the default library once, on its own (0x00491000).
void RunGlobalScript(uint32_t scriptHash);
// Contextual marker definition of a playable character (by the hash of its
// name, "Game.Contextual.<name>"); Sly's for any other.
uint32_t ContextualMarkerFor(uint32_t characterHash);

// The system's sign-in state changed (-1 signed out, 3 signed in) (0x0049AF38).
void OnSignInStateChanged(int state);
// Shows a time source's camera in the main view (0x00468760).
void ApplyTimeSourceView(SlyGame::TimeSource& source);
// 1 - t^power with the console's power approximation (0x00787408).
float InverseEase(float t, float power);

// Requests a plain reload of the running level.
void RequestLevelRestart();
// Level of detail weight of height differences (EngineConfig +0x3C): set
// directly, or from the running level's "lodYInfluence" (1 without a level).
void SetLodYInfluence(float influence);
void ApplyLevelLodYInfluence(const SlyGame& game);

} // namespace sly

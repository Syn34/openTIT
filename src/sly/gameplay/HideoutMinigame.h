// openTIT - The hideout minigame (vtable 0x00B20488, 0x660 bytes,
// constructor 0x003B835C): the game mode of a level whose mechanic is the
// hideout (SlyGame::EnterMainState). The gang's characters stand at their
// stations (the selectable characters of the current episode stage), and
// the player picks a character, a costume, a level (the job board), plays
// the arcade cabinet or looks at the collected treasures. The director
// script's object variables are the camera targets of those views.
//
// Layer 0 states: 0 opening (start movie), 1 a view takes input (the
// current view's update runs), 2 the ThiefNet shop (HUD 0x800), 3 the level
// board, 4 the episode select (HUD 0x1000), 5 the job list (HUD 0x2000),
// 6 / 7 NOTE: unidentified menus, 8 the costume select, 9 the treasure room,
// 10 the camera moves to another view (or to one of the menus: the state
// data's action runs when it arrives).
#pragma once

#include "ape/core/ApeString.h"
#include "sly/gameplay/Minigame.h"
#include "sly/game/LevelParams.h"
#include "ape/math/ApeMath.h"
#include "ape/memory/ApeTArray.h"

#include <cstdint>

namespace ape { class ApeAnimScriptInstance; }
namespace ape::world { class ApeObj; }
namespace sly {
struct AppPlayer;
namespace audio { struct SoundName; }
namespace camera { class CameraMode; }
namespace entity { class Entity; }
namespace game { struct Episode; }
namespace gameplay {

class HideoutMinigame : public Minigame {
public:
    using Mechanic = LevelParams::HideoutMechanic;
    using StationConfig = LevelParams::HideoutStation;

    // 0x003B835C: the hideout of `levelParams` (its mechanic block is
    // `config`); the director script is the mechanic's +0x04 script.
    HideoutMinigame(SlyGame* game, const LevelParams* levelParams, const Mechanic* config, void* owner);
    ~HideoutMinigame() override;

    // Slot 10 (0x003CB1BC): the treasure shown at +0x4BC is hidden while
    // the game is paused under a menu and shown again after.
    void OnGamePaused(bool paused) override;
    // Slot 20 (0x003B9ED8): the hideout opens: the running job is selected
    // again, the stations are spawned, the costume and arcade cabinets set
    // up, the director script's view objects are placed at their camera
    // points and the HUD hints are shown.
    void Reset() override;
    // Slot 21 (0x003BB420): the hideout closes: the sub game, the script
    // bindings, the stations and their markers, the HUD, the sounds, the
    // arcade camera and the upgrade marker go.
    void CleanUp() override;

    // A station of the hideout: a character standing at its point (0x80
    // bytes, up to ten).
    struct Station {
        // States (+0x00). NOTE: names unknown; the second marks a character
        // the current stage does not let the player pick.
        static constexpr uint32_t kState_Selectable = ape::NameHash("Hideout_Idle");
        static constexpr uint32_t kState_Unavailable = ape::NameHash("Hideout_Unselectable_Idle");
        // Flags (+0x68).
        static constexpr uint8_t kFlag_PlayState = 0x80;   // the state's clip plays at the next update

        uint32_t state = kState_Selectable;         // +0x00 the character's clip (name hash)
        uint32_t field_04[3] = {};
        ape::Vec4 rotation{0.0f, 0.0f, 0.0f, 1.0f};   // +0x10 rotation of the entity when placed
        ape::Vec4 targetRotation{0.0f, 0.0f, 0.0f, 1.0f};   // +0x20
        ape::Vec3 position{};                       // +0x30 position of the entity when placed
        ape::Vec3 targetPosition{};                 // +0x40
        entity::Entity* entity = nullptr;           // +0x50 the character (holds a reference)
        // +0x54..+0x64: the station's point instances (configuration
        // fields +0xCC, +0xD0, +0xD4, +0xD8, +0xDC). NOTE: purposes unknown.
        ape::world::ApeObj* points[5] = {};
        uint8_t flags = 0;                          // +0x68
        const StationConfig* config = nullptr;      // +0x6C
        // +0x70: the copy of the configuration's marker geometry (+0xE8)
        // shown at its marker point (+0xE0) while the current stage uses
        // the character.
        ape::world::ApeObj* marker = nullptr;
        // +0x74 / +0x78: the selected station's marker bobs: the time into
        // the current half (0.35 s each) and the half (0: down, 1: up).
        float markerTime = 0.0f;
        int32_t markerPhase = 0;
        uint32_t field_7C = 0;
    };

    // A camera target of one of the views: where the director script's view
    // object was put and where it goes (+0x00 / +0x10).
    struct ViewTarget {
        ape::Vec3 position{};
        ape::Vec3 target{};
        float time = 0.0f;   // +0x20 time since the move started
    };

    // One of the five costumes' presentation records (0x30 bytes).
    struct CostumeSlot {
        ape::Vec4 rotation{0.0f, 0.0f, 0.0f, 1.0f};   // +0x00 the costume entity's rotation
        ape::Vec4 targetRotation{0.0f, 0.0f, 0.0f, 1.0f};   // +0x10
        // +0x20: the costume entity while it turns from `rotation` to
        // `targetRotation` (cleared when the turn ends), +0x24 its sound.
        entity::Entity* turning = nullptr;
        uint32_t voice = 0;                                // +0x24 audio::VoiceId
        audio::SoundName* sound = nullptr;                 // +0x28 sound 0x97DD65BB
    };

    // The hideout's inputs (+0x5F0 / +0x5FC). Each is one pad button (see
    // kInputButtons); the last two are read straight from the pad without
    // latching. NOTE: names unknown.
    enum HideoutInput {
        kInput_0, kInput_1, kInput_2, kInput_3, kInput_4, kInput_5, kInput_6,
        kInput_7,   // button 0x10, only with the second pad connected
        kInput_8, kInput_9,
        kInput_RawButton80,   // +0x5FA
        kInput_RawButton10,   // +0x5FB (second pad only)
        kInputCount
    };

    // 0x003BE554: latches the presses of this frame (the latched inputs
    // stay set until ReadInput takes them).
    void LatchInput(const AppPlayer& pad);
    // 0x003C6900: the inputs of this frame: none while the input delay
    // runs, else the latched and new presses; any input restarts the delay
    // (Mechanic.Hideout.InputDelayTime). The latches are cleared.
    void ReadInput(const AppPlayer& pad, float dt);
    // 0x003BB8AC: every station character but `except` gets a new target
    // for `view` (0 / 1: its first / second point; 2: the level select,
    // its third point, or the fourth for Sly and Bentley in view mode 3 with
    // flag 24; 3: the fourth point, Murray stays while no job is open and
    // Sly and Bentley stay without flag 24; 4: the fifth point; others: the
    // origin); the move starts from where the character stands now and takes
    // the mechanic's +0x00 time.
    void PlaceStations(int view, entity::Entity* except);
    // The hideout's views (+0x608 is the current one; the view blocks of
    // the mechanic are in this order). NOTE: names from the hideout tunables
    // that switch views 2 and 3 (Van, Arcade); view 4 is assumed to be the
    // ThiefNet laptop.
    enum View : int32_t {
        kView_Character = 0, kView_Costume = 1, kView_Van = 2, kView_Arcade = 3, kView_ThiefNet = 4,
    };
    // Layer 0 state data while the view changes (state 10).
    struct ViewChange {
        uint32_t scriptState;      // +0x00 the director script state played first
        int32_t nextView;          // +0x04 the view the camera goes to
        int32_t action;            // +0x08 Action run when the camera arrives (0: enter nextView)
        game::Episode* job;        // +0x0C kAction_StartJob: the job to start
        bool reenter;              // +0x10 the view is entered again (from one of its menus)
    };
    ViewChange& ChangeData() { return *reinterpret_cast<ViewChange*>(StateData(0)); }
    int32_t NextView() { return ChangeData().nextView; }
    // What happens when the camera arrives (0x003BDD28 RunAction).
    enum Action : int32_t {
        kAction_None = 0,
        kAction_Travel = 1,         // the travel dialog for the level's DestLevel
        kAction_StartJob = 2,       // ViewChange::job starts
        kAction_Shop = 3,           // the ThiefNet shop (state 2)
        kAction_LevelBoard = 4,     // state 3
        kAction_EpisodeSelect = 5,  // state 4
        kAction_JobList = 6,        // state 5
        kAction_State6 = 7,
        kAction_State7 = 8,
        kAction_CostumeSelect = 9,  // state 8
        kAction_Treasures = 10,     // state 9
    };

    // Slot 9 (0x003C98F8): the hideout's update (see the layer 0 states).
    bool OnMessage(const Message& message) override;
    // The configuration block of a view (the director script states of
    // its transitions).
    const LevelParams::StationView& ViewConfig(int view) const;
    // 0x003C60C8: the view switches left / right (inputs 0 / 1, or forced
    // while flags618 bits 25..27 are set): the current view is left, the
    // camera moves (state 10). False when nothing switched.
    bool SwitchViews();
    // 0x003BDD28: runs an Action.
    void RunAction(int action);
    // Menu updates: 0x003C95A8 the ThiefNet shop (state 2), 0x003C9160 the
    // episode select (state 4), 0x003C8CD8 the job list (state 5). Back
    // (input 8) closes the menu; once its element is hidden the camera
    // returns to the level board (or flips to the other page). True when the
    // state changed.
    bool UpdateShop();
    bool UpdateEpisodeSelect();
    bool UpdateJobList();
    // View updates while the view takes input (state 1) and the states
    // that share them.
    // 0x003C3810 view 0: the character view object eases to its target (it
    // shows, fading, only over a character the current stage does not
    // play; over one it does the station's marker bobs instead), the open
    // prompt (promptKind) takes yes / no, and without one left / right pick
    // another selectable station, triangle opens the ThiefNet page and X
    // picks the character (a "start as Sly", "no hub" or "job available"
    // prompt first where that applies; then the camera leaves to start the
    // character's job or to travel).
    void UpdateCharacterView(float dt);
    // Part of 0x003C3810: the selected character is taken: the markers and
    // view objects hide and the camera leaves (state 10) to start the
    // character's job of the current stage, or to travel.
    void LeaveWithCharacter();
    // 0x003C25C8 view 1, state 8: the costume view object eases to its
    // target (growing / shrinking); left / right pick another unlocked
    // costume (while examining, the camera moves to it); X examines the
    // costume (the camera closes in, the stick turns it), back returns.
    // True when the state changed.
    bool UpdateCostumeView(float dt);
    bool UpdateLevelView(float dt);          // 0x003C1820 view 2, state 3
    void UpdateArcadeView(float dt);         // 0x003C0CE8 view 3
    // 0x003BEDA0 view 4, state 9: the treasure room. X moves the camera to
    // the selected treasure; there X takes a copy of it in front of the
    // camera (the stick turns it); the d-pad picks the neighbouring
    // treasure; back returns. True when the state changed.
    bool UpdateTreasureView(float dt);
    // 0x003BE768: the d-pad (inputs 2 / 3 along a shelf, 4 / 5 between the
    // shelves) moves (group, index) to the next spawned treasure that way,
    // else to the nearest one on that side.
    void StepTreasureSelection(uint32_t& group, uint32_t& index) const;
    // Part of 0x003BEDA0: the camera starts moving from where it is to look
    // at `treasure` (from Mechanic.Hideout.TreasureCameraPos) over
    // `duration`, ending in treasureMode 2.
    void MoveTreasureCamera(const entity::Entity* treasure, float duration);
    bool UpdateState6(float dt);             // 0x003C7950
    bool UpdateArcadePrompt(SlyGame* owner); // part of 0x003C7950 (arcadeChoice 1)
    bool UpdateState7(float dt);             // 0x003C6EA8
    // Entering views 0 / 4 (0x003BD7D8 / 0x003BC0B8) and the character
    // select's selection (0x003BCB20).
    void ShowCharacterSelect();
    void ShowTreasureView();
    void SelectStation(uint32_t from, uint32_t to, int32_t fromPage, int32_t toPage);
    void ShowStationText(const Station& station, bool shortSelect);
    // Part of OnMessage: the camera came back to the character select from
    // one of its menus (hints, selection, pending notification prompts).
    void ReenterCharacterSelect();

    // Leaving a view (picked by the current view when the view changes):
    // 0x003C5588 the ThiefNet view (its camera mode +0x5EC goes; towards the
    // arcade the characters are marked 0xBA291C90 and Sly's 0xFE11127C part
    // is hidden), 0x003C5878 the arcade (its camera goes, Sly's part shows;
    // towards the van the gang is marked 0x32A3716C while no job is open),
    // 0x003C5B54 the van (towards the arcade the gang, or only Sly / Murray
    // without the board, is marked 0xBA291C90), 0x003C5E38 the costumes
    // (towards the van the gang but Bentley is marked 0x32A3716C). Entity
    // 0x155B95D2 plays its idle clip when leaving the costumes or ThiefNet;
    // with the board "TimeMachineWest" Bentley's station is marked 0xB6162705
    // towards the van.
    void LeaveThiefNetView();
    void LeaveArcadeView();
    void LeaveVanView();
    void LeaveCostumeView();
    // Marks every station character but `skip` with `state` (then the
    // selectable check of RefreshStationStates); `needEntity` skips the
    // stations without a character.
    void MarkStations(uint32_t state, entity::Entity* skip, bool needEntity);
    // Marks the station of `character` with `state`.
    void MarkStation(entity::Entity* character, uint32_t state);

    // 0x003B8980: game callback: with the SD HUD layout the camera takes
    // the 4:3 field of view (Mechanic.Hideout.43FOV).
    static void ApplySdFov(void* context, entity::Entity* owner);
    // 0x003B8AD0: ApeObj::ForEachInHierarchy visitor (`dt` points at the
    // frame time): an object with a procedural animation takes its animated
    // frame (the world frame when it follows a spline, else the local one).
    static bool AnimateObject(ape::world::ApeObj* object, void* dt);

    // 0x003BC718: the level select comes up: the board page's state plays,
    // the characters but Murray take their places, Bentley's station is
    // marked 0x32A3716C unless the board is the "TimeMachineWest" one, the status
    // element names the episode, and the time travel hint shows once.
    void ShowLevelSelect();
    // 0x003BC8F0: the costume select comes up: the stations' states are
    // refreshed, the characters take their places, the status element tells
    // whether costumes are available and the costume panel names the
    // selected costume.
    void ShowCostumeSelect();
    // The stations' selectable states (part of Reset and ShowCostumeSelect).
    void RefreshStationStates();
    // 0x003C1658: the level view object starts from where it is and heads
    // for the board point of the current page (the origin without one).
    void RetargetLevelView();
    // 0x003C1450: the 3D HUD element `hudName` is moved over the instance
    // `instanceName` as the main camera sees it (keeping its depth).
    static void PinHudToInstance(uint32_t hudName, uint32_t instanceName);
    // 0x003BC6A8: the director script plays the state of the level board
    // page `page` (0 and 1; others play nothing).
    void PlayLevelPageState(int previousPage, int page);
    // 0x003BC538: the treasure status element names the arcade (on while a
    // job waits, off without one, ping pong while playing it) and the arcade
    // view object shows.
    void ShowArcadeStatus();
    // 0x003C3784: the HUD element 0x8D2C4D64 plays its state 0x72BAA908 and
    // shows.
    static void ShowHint8D2C();

    // 0x003B8C50: binds the director script's camera variable and each
    // station's variable (+0xF4 of its configuration) to their entities,
    // which become active and always animated.
    void BindScriptObjects();
    // 0x003BB1AC: undoes BindScriptObjects.
    void UnbindScriptObjects();
    // 0x003B94C8: spawns the characters of the stations the current stage
    // offers (or all without a running job) and records them; `selected`
    // receives the station to start on (the character of the current job,
    // else the last one flagged as the default).
    void SpawnStations(const Mechanic& mechanic, uint32_t* selected);
    // 0x003B92D8: each costume cabinet's entity runs its unlocked or locked
    // script; `selected` is reset. Without costumes the costume view object
    // (if bound) is hidden unless the selected costume's job is flagged.
    void StartCostumeScripts(const decltype(Mechanic::costumeSelect)& costumes, uint32_t* selected);
    // 0x003B8F30: the arcade cabinet runs its idle or "new job" script and
    // shows its signs, and the high score table of the level's arcade game
    // is written into the HUD element 0x06016398.
    void SetUpArcade(const decltype(Mechanic::station9AF3)& arcade);

    const LevelParams* levelParams = nullptr;     // +0x38
    const Mechanic* config = nullptr;             // +0x3C
    // +0x40..+0x50: the views' configuration blocks (character select,
    // costumes, level select, arcade, treasures) and +0x54..+0x64 their
    // run-time blocks (+0x80, +0xC0, +0x210, +0x250, +0x330).
    ape::ApeTArray<Station> stations;             // +0x68 (capacity 10)
    // Character select (+0x80).
    uint32_t selectedStation = 0;                 // +0x80
    uint32_t field_84 = 0;
    uint32_t field_88 = 0;
    ViewTarget characterView;                     // +0x90 (+0xB0 is the blend time, 0.25)
    float characterBlend = 0.0f;                  // +0xB0
    ape::world::ApeObj* upgradeMarker = nullptr;  // +0xB4 copy of geometry 0x98A083BF (a new upgrade waits)
    // +0xB8: the prompt shown in the hint element 0x8D2C4D64 when the
    // character select was entered (2 ThiefNet, 3 replay, 4 time travel,
    // 6 arcade unlocked; 0 none). The views do not switch during prompt 6.
    int32_t promptKind = 0;
    // Costumes (+0xC0).
    uint32_t selectedCostume = 0;                 // +0xC0
    // +0xC4: 1 while the selected costume is examined (the camera is close
    // and the right stick turns it), else 0.
    int32_t costumeMode = 0;
    ViewTarget costumeView;                       // +0xD0 (+0xE0 target)
    float costumeScale = 1.0f;                    // +0xF0
    float costumeTargetScale = 1.0f;              // +0xF4
    float costumeTime = 0.0f;                     // +0xF8 time since the costume view started moving
    float costumeBlend = 0.25f;                   // +0xFC
    float field_100 = 0.0f;                       // +0x100 NOTE: copied from the console global 0x01164AFC
    float costumeSpin = 0.0f;                     // +0x104 turn rate of the examined costume (right stick, eased)
    CostumeSlot costumeSlots[5];                  // +0x110
    float costumeTurnTime = 0.0f;                 // +0x200 the costumes' turn (CostumeSlot::turning)
    float costumeTurnDuration = 0.0f;             // +0x204
    // Level select (+0x210).
    int32_t boardZoomed = 0;                      // +0x210 1 while the camera is on a board page
    int32_t levelPage = 0;                        // +0x214 -1 / 0 / 1: which board camera point
    ViewTarget levelView;                         // +0x220
    // Arcade (+0x250).
    // +0x250: what the arcade view points at: 0 the arcade cabinet (1 while
    // its game prompt is open), 2 the
    // ping pong table (offered with kFlag24: Sly and Bentley are there).
    int32_t arcadeChoice = 0;
    uint32_t field_254 = 0;
    camera::CameraMode* arcadeCamera = nullptr;   // +0x258
    // The arcade cabinet's orbit camera (UpdateState6): +0x260 the camera
    // frame when the orbit started, +0x2A0 that frame relative to a frame
    // looking from its position at the orbit centre (kept while orbiting),
    // +0x2E0 the centre (the cabinet, at the camera's height), +0x2F0 the
    // distance, +0x2F4 / +0x2F8 the orbit's pitch and yaw (radians).
    ape::Matrix34 arcadeCameraFrom{};             // +0x260 (identity)
    ape::Matrix34 arcadeLookOffset{};             // +0x2A0
    ape::Vec3 arcadeCentre{};                     // +0x2E0
    float arcadeRadius = 0.0f;                    // +0x2F0
    float arcadePitch = 0.0f;                     // +0x2F4
    float arcadeYaw = 0.0f;                       // +0x2F8
    ViewTarget arcadeView;                        // +0x300 (time: +0x320)
    // +0x324: the arcade game prompt (arcadeChoice 1) is being closed; the
    // orbit returns once its element is hidden.
    bool arcadePromptClosing = false;
    // Treasures (+0x330). NOTE: view 4 (kView_ThiefNet) is the treasure
    // room: its update is UpdateTreasureView and its camera +0x5EC.
    // +0x330: 0 the camera looks at the shelves, 1 it moves (to
    // treasureCamNextMode), 2 it is close to the selected treasure.
    int32_t treasureMode = 0;
    // +0x334 / +0x338: the treasure shown (group and index in `treasures`).
    uint32_t treasureGroup = 0;
    uint32_t treasureIndex = 0;
    // +0x33C: a move to pendingGroup / pendingIndex (+0x340 / +0x344) waits
    // until the camera or the held treasure is free.
    bool treasureMovePending = false;
    uint32_t pendingGroup = 0;
    uint32_t pendingIndex = 0;
    // +0x348: the first object of each treasure spawner of the
    // configuration (Mechanic::treasures), null where none was spawned.
    entity::Entity* treasures[Mechanic::kTreasureGroups][Mechanic::kTreasuresPerGroup] = {};
    bool selectLatched = false;                   // +0x488 X was pressed while the camera moved
    ViewTarget treasureView;                      // +0x490 the hidden view object over the treasure
    float treasureViewBlend = 0.0f;               // +0x4B0
    uint32_t field_4B4[2] = {};
    // +0x4BC: the copy of the selected treasure held in front of the camera
    // (under the HUD 3D view), and +0x4C0 its state: 0 none, 1 flying in,
    // 2 held (the right stick turns it), 3 flying back.
    ape::world::ApeObj* shownTreasure = nullptr;
    int32_t heldState = 0;
    ape::Matrix34 field_4D0{};                    // +0x4D0 where the copy started (over the shelf)
    ape::Vec3 heldFrom{};                         // +0x510 position the current flight starts from
    float heldScale = 0.0f;                       // +0x520 the copy's scale over the shelf
    ape::Vec4 heldFromRotation{0.0f, 0.0f, 0.0f, 1.0f};   // +0x530
    float heldTime = 0.0f;                        // +0x540 time into the flight
    float heldCurrentScale = 1.0f;                // +0x544
    // +0x548 / +0x54C / +0x550: scripts on the copy (held idle, flying in,
    // flying back), ended with state 0x00010CBB.
    ape::ApeAnimScriptInstance* heldIdleScript = nullptr;
    ape::ApeAnimScriptInstance* flyInScript = nullptr;
    ape::ApeAnimScriptInstance* flyBackScript = nullptr;
    float heldSpin[2] = {};                       // +0x554 pitch / yaw rates (right stick, eased)
    ape::Matrix34 field_560{};                    // +0x560 the camera frame before moving to a treasure
    // +0x5A0..+0x5E8: the treasure camera's move (position, rotation,
    // time, duration, the treasureMode reached at the end).
    ape::Vec3 treasureCamFrom{};
    ape::Vec3 treasureCamTo{};
    ape::Vec4 treasureCamFromRotation{0.0f, 0.0f, 0.0f, 1.0f};
    ape::Vec4 treasureCamToRotation{0.0f, 0.0f, 0.0f, 1.0f};
    float treasureCamTime = 0.0f;
    float treasureCamDuration = 0.0f;
    int32_t treasureCamNextMode = 0;
    camera::CameraMode* thiefNetCamera = nullptr;  // +0x5EC
    // +0x5F0: the hideout's inputs pressed this frame (HideoutInput), and
    // +0x5FC the presses latched since the last read.
    bool pressed[kInputCount] = {};
    bool latched[kInputCount] = {};
    int32_t view = kView_Character;               // +0x608 the current View
    float inputDelay = 0.0f;                      // +0x60C inputs are ignored until it runs out
    float stationBlendTime = 0.0f;                // +0x610 the mechanic's +0x00 time, set by PlaceStations
    audio::SoundName* hubSound = nullptr;                // +0x614 sound 0x0DF282B2
    // +0x618 flag word. Bit 24 is set by the constructor; bit 25: the
    // hideout opened during a job (bit 27: after a job ended, the progress
    // flag 0x149 was set); bit 23: the gang is not complete at the level
    // select (the van is not there); bits 25..28 are cleared on shutdown.
    // Bits 25..27 make the views switch by themselves (SwitchViews); bit 28:
    // entity 0xDBC6BC18 plays its talking clip (while dialogue plays);
    // bits 29..31: a menu was closed with one of its buttons and the camera
    // moves on once the menu's element is hidden.
    uint32_t flags618 = 0;
    // +0x61C..+0x628: the arcade configuration's four last hashes.
    uint32_t arcadeHashes[4] = {};
    entity::Entity* entity62C = nullptr;          // +0x62C entity 0xA1B86543
    entity::Entity* levelBoard = nullptr;         // +0x630 the level select's entity
    entity::Entity* entity634 = nullptr;          // +0x634 entity 0x155B95D2
    entity::Entity* treasureEntity = nullptr;     // +0x638 treasures: configuration +0x1520
    entity::Entity* treasureEntity2 = nullptr;    // +0x63C treasures: configuration +0x1524
    // +0x640..+0x648: the stations of Bentley (0x1D8C2817 / 0xEB11E650),
    // Murray (0x88397820) and Sly (0x00014120). NOTE: names from the hashes
    // of the station names.
    entity::Entity* bentleyStation = nullptr;
    entity::Entity* murrayStation = nullptr;
    entity::Entity* slyStation = nullptr;
    entity::Entity* entity64C = nullptr;          // +0x64C entity 0xDBC6BC18
    // +0x650: a sub game started from the hideout (deleted on shutdown).
    Minigame* subGame = nullptr;
};

} // namespace gameplay
} // namespace sly

// openTIT - The hideout minigame (vtable 0x00B20488, 0x660 bytes,
// constructor 0x003B835C): the game mode of a level whose mechanic is the
// hideout (SlyGame::EnterMainState). The gang's characters stand at their
// stations (the selectable characters of the current episode stage), and
// the player picks a character, a costume, a level (the job board), plays
// the arcade cabinet or looks at the collected treasures. The director
// script's object variables are the camera targets of those views.
//
// Ported so far: the constructor, the round set-up (Reset, slot 20) with its
// helpers, the shutdown (slot 21) and the pause hook (slot 10). The update
// (OnMessage 0x003C98F8) and its view handlers are not ported.
#pragma once

#include "sly/gameplay/Minigame.h"
#include "sly/game/LevelParams.h"
#include "ape/math/ApeMath.h"
#include "ape/memory/ApeTArray.h"

#include <cstdint>

namespace ape::world { class ApeObj; }
namespace sly {
namespace audio { struct SoundName; }
namespace camera { class CameraMode; }
namespace entity { class Entity; }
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
    void Slot10(bool paused) override;
    // Slot 20 (0x003B9ED8): the hideout opens: the running job is selected
    // again, the stations are spawned, the costume and arcade cabinets set
    // up, the director script's view objects are placed at their camera
    // points and the HUD hints are shown.
    void Reset() override;
    // Slot 21 (0x003BB420): the hideout closes: the sub game, the script
    // bindings, the stations and their markers, the HUD, the sounds, the
    // arcade camera and the upgrade marker go.
    void Slot21() override;

    // A station of the hideout: a character standing at its point (0x80
    // bytes, up to ten).
    struct Station {
        // States (+0x00). NOTE: names unknown; the second marks a character
        // the current stage does not let the player pick.
        static constexpr uint32_t kState_Selectable = 0xACC3FD87u;
        static constexpr uint32_t kState_Unavailable = 0x5F9B8391u;
        // Flags (+0x68).
        static constexpr uint8_t kFlag_Active = 0x80;   // set when the hideout opens

        uint32_t state = kState_Selectable;         // +0x00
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
        uint32_t field_74[3] = {};
    };

    // A camera target of one of the views: where the director script's view
    // object was put and where it goes (+0x00 / +0x10).
    struct ViewTarget {
        ape::Vec3 position{};
        ape::Vec3 target{};
        uint32_t field_20 = 0;
    };

    // One of the five costumes' presentation records (0x30 bytes).
    struct CostumeSlot {
        ape::Vec4 rotation{0.0f, 0.0f, 0.0f, 1.0f};   // +0x00 the costume entity's rotation
        ape::Vec4 targetRotation{0.0f, 0.0f, 0.0f, 1.0f};   // +0x10
        uint32_t field_20 = 0;
        uint16_t field_24 = 0;
        uint16_t field_26 = 0;
        audio::SoundName* sound = nullptr;                 // +0x28 sound 0x97DD65BB
    };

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
    float characterBlend = 0.25f;                 // +0xB0
    ape::world::ApeObj* upgradeMarker = nullptr;  // +0xB4 copy of geometry 0x98A083BF (a new upgrade waits)
    uint32_t field_B8 = 0;
    // Costumes (+0xC0).
    uint32_t selectedCostume = 0;                 // +0xC0
    uint32_t field_C4 = 0;
    ViewTarget costumeView;                       // +0xD0 (+0xE0 target)
    float costumeScale = 1.0f;                    // +0xF0
    float costumeTargetScale = 1.0f;              // +0xF4
    uint32_t field_F8 = 0;
    float costumeBlend = 0.25f;                   // +0xFC
    float field_100[2] = {};                      // +0x100 NOTE: copied from the console global 0x01164AFC
    CostumeSlot costumeSlots[5];                  // +0x110
    uint32_t field_200 = 0;
    uint32_t field_204 = 0;
    // Level select (+0x210).
    uint32_t field_210 = 0;
    int32_t levelPage = 0;                        // +0x214 -1 / 0 / 1: which board camera point
    ViewTarget levelView;                         // +0x220
    // Arcade (+0x250).
    uint32_t field_250 = 0;
    uint32_t field_254 = 0;
    camera::CameraMode* arcadeCamera = nullptr;   // +0x258
    ape::Matrix34 field_260{};                    // +0x260 (identity)
    ape::Vec3 field_2E0{};
    uint32_t field_2F0[3] = {};
    ViewTarget arcadeView;                        // +0x300
    bool field_324 = false;
    // Treasures (+0x330).
    uint32_t field_330[3] = {};
    bool field_33C = false;
    uint32_t field_340 = 0;
    uint32_t field_344 = 0;
    uint8_t field_348[0x140] = {};
    bool field_488 = false;
    ape::Vec3 field_490{};
    ape::Vec3 field_4A0{};
    uint32_t field_4B0[3] = {};
    ape::world::ApeObj* shownTreasure = nullptr;  // +0x4BC
    uint32_t field_4C0 = 0;
    ape::Matrix34 field_4D0{};
    ape::Vec3 field_510{};
    uint32_t field_520 = 0;
    ape::Vec4 field_530{0.0f, 0.0f, 0.0f, 1.0f};
    uint32_t field_540 = 0;
    float field_544 = 1.0f;
    uint32_t field_548[3] = {};
    float field_554[2] = {};
    ape::Matrix34 field_560{};
    ape::Vec3 field_5A0{};
    ape::Vec3 field_5B0{};
    ape::Vec4 field_5C0{0.0f, 0.0f, 0.0f, 1.0f};
    ape::Vec4 field_5D0{0.0f, 0.0f, 0.0f, 1.0f};
    uint32_t field_5E0 = 0;
    uint32_t field_5E8 = 0;
    uint32_t field_5EC = 0;
    uint8_t field_5F0[0x18] = {};
    uint32_t field_608[3] = {};
    audio::SoundName* hubSound = nullptr;                // +0x614 sound 0x0DF282B2
    // +0x618 flag word. Bit 24 is set by the constructor; bit 25: the
    // hideout opened during a job (bit 27: after a job ended, the progress
    // flag 0x149 was set); bit 23: the gang is not complete at the level
    // select (the van is not there); bits 25..28 are cleared on shutdown.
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

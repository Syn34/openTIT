// openTIT - Layouts of the game world's state data blocks (0x80 bytes per
// layer, see gameplay::StateMachine) that more than one file of the game
// shell reads. Offsets are the console's; pointers take 8 bytes on PC, so
// members after a pointer sit later than their comment says.
#pragma once

#include <cstdint>

namespace ape { class ApeGuiObject; }
namespace ape::world { class ApeObj; }
namespace sly::entity { class InteractionComponent; }

namespace sly {

namespace entity { class Entity; }
namespace game { struct MovieEntry; }

// Sub state data of the travel dialog (level sub state 7).
struct TravelDialogData {
    char levelName[0x44];         // +0x00 level name kept as the pending level name
    uint32_t spawnSlot;           // +0x44 player placed at this slot when the level stays
    uint32_t level;               // +0x48 level to go to
    uint32_t respawnPoint;        // +0x4C one-shot respawn point there
    uint32_t objectName;          // +0x50 name of that object
    const ape::world::ApeObj* spawnObject;   // +0x54 an object whose world transform places the player
    bool keepCharacterName;       // +0x58
    entity::InteractionComponent* interaction;   // +0x5C interaction that asked for the trip
};
static_assert(sizeof(TravelDialogData) <= 0x80, "fits the state data block");

// Sub state data of the job fail screen (level sub state 10).
struct FailScreenData {
    const char* message;          // +0x00 text shown, or null
    uint32_t player;              // +0x04 player that failed the job
};

// Sub state data of the modal box (level sub state 0x0C): a series of
// pages, each a GUI movie (with an optional subtitle GUI shown between two
// frames of it).
struct ModalBoxData {
    void* movie;                  // +0x00 GUI movie object of the page playing
    const char* pages[4];         // +0x04 (console: four words)
    int32_t pageCount;            // +0x14
    int32_t page;                 // +0x18 the page shown
    const game::MovieEntry* subtitle; // +0x1C the page's subtitle (shown between two frames)
    ape::ApeGuiObject* subtitleGui; // +0x20
    float position[2];            // +0x24
    float size[2];                // +0x2C
    uint8_t colorA[4];            // +0x34
    uint8_t colorB[4];            // +0x38
    // +0x3C: bit 30 skip requested, bit 29 opened from sub state 0x0B, bit 28
    // subtitle GUI shown, bit 27 fade back in at the end (bit 26: keep the
    // fade object), bit 25 the headline element was showing.
    uint32_t flags;
};
static_assert(sizeof(ModalBoxData) <= 0x80, "fits the state data block");

// Main state data of the movie states (2: a job's movies, 3: the end of an
// episode): up to three movies played in a row.
struct MovieStateData {
    void* movie;                  // +0x00 GUI movie object playing
    const char* paths[3];         // +0x04
    int32_t count;                // +0x10
    int32_t index;                // +0x14
    uint8_t field_18[0x14];
    uint32_t music;               // +0x2C music started after the episode's movies
    uint32_t flags;               // +0x30 bit 31: skip requested
};
static_assert(sizeof(MovieStateData) <= 0x80, "fits the state data block");

// The movie list of the pause menu's cinematics / chalk talk pages
// (0x010BBF58): the movie playing, the files to play and the one shown.
// NOTE: filled by the pages' menu handler (0x00476C70, not ported).
struct MenuMovieList {
    void* movie = nullptr;         // +0x00
    const char* files[4] = {};     // +0x04
    int32_t count = 0;             // +0x14
    int32_t index = 0;             // +0x18
};
extern MenuMovieList g_menuMovies;
// The dark screen switch kept while a movie list plays (0x010BA020).
extern bool g_darkScreenWasOn;

} // namespace sly

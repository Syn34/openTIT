// openTIT - candidate list of the climb highlights (the sparkles on attach
// splines near the player). A search pass (0x0012D3B0, SPU job or PPU,
// Entity.Character.ClimbHighlights.UseSPU) fills one half of a double
// buffered table; Character's highlight update (UpdateClimbHighlights in
// CharacterStates.cpp) reads it.
#pragma once

#include "ape/math/ApeMath.h"

#include <atomic>
#include <cstdint>

namespace ape::world { class ApeSplineInstance; }

namespace sly {
namespace entity {

// Highlight flags (candidate +0x20, copied to the character's records).
enum : uint32_t {
    kClimbHighlight_Super        = 0x01,   // super colour for every character
    kClimbHighlight_SuperSpecial = 0x02,   // super colour for characters with class bits 0x200/0x800
    kClimbHighlight_RayChecked   = 0x04,   // an occlusion ray was cast to it this frame
};

// One candidate (0x30 bytes on the console).
struct ClimbHighlightCandidate {
    ape::world::ApeSplineInstance* spline = nullptr;   // +0x00, null ends the list
    float t = 0.0f;                                    // +0x04 parameter of the nearest point
    float distance = 0.0f;                             // +0x08 from the character's body centre
    void* script = nullptr;                            // +0x0C highlight script when already shown
    ape::Vec3 position{};                              // +0x10 nearest point (occlusion ray target)
    uint32_t flags = 0;                                // +0x20 kClimbHighlight_*
    float screenDistSq = 0.0f;                         // +0x24 squared distance from the screen centre (-1: off)
    uint16_t kind = 0;                                 // +0x28 attach kind of the spline
    bool shown = false;                                // +0x2A the character already shows it
};

constexpr int kClimbHighlightCount = 8;

// 0x01039B00: two buffers of 8 candidates; 0x0103A080: the buffer the
// search wrote last; 0x0103A680: set while a search job writes it.
extern ClimbHighlightCandidate g_climbHighlightCandidates[2][kClimbHighlightCount];
extern uint32_t g_climbHighlightBuffer;
extern std::atomic<uint32_t> g_climbHighlightSearchBusy;

class Character;
// Fills the next half of the table for the character (0x0012D3B0).
void SearchClimbHighlights(Character* c);
// Updates the highlight sparkles from the newest half (0x0012EB80).
void UpdateClimbHighlights(Character* c);

} // namespace entity
} // namespace sly

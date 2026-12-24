// openTIT - The save slot page (PC only; the console opens its system's save
// browser instead). It is made of the pieces of the game's extras page: the
// autosave on top, the player's ten slots below it, and a description of the
// chosen one. The main menu loads with it, the pause menu saves and loads.
#pragma once

#include "ape/core/ApeString.h"
#include "sly/game/hud/HudManager.h"

#include <cstdint>

namespace sly {

// Name of the page's GUI frame and of its page in the hideout menu.
constexpr const char* kSaveSlotsGui = "Common.3DElements.SaveSlots";
constexpr uint32_t kSaveSlotsPage = ape::NameHash("SaveSlots");
// Its number as a pause menu page (OpenMenu) and as a front end sub state.
constexpr int kMenu_SaveSlots = 0x1C;
constexpr uint8_t kFront_SaveSlots = 0x24;

// Adds the page to a menu definition that has the extras page, building the
// page's GUI the first time.
void AddSaveSlotsPage(hud::HudObjectDef::MenuDef& menu);

} // namespace sly

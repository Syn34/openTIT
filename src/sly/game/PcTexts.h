// openTIT - Words of the PC version's own menu entries.
//
// The game's string tables have no text for what only exists on the PC, so these come with the program, in every
// language the game offers.
#pragma once

namespace sly {

enum class PcText {
    Resolution,
    ResolutionHelp,
    FpsHelp,
    SixaxisHelp,
    ExitToDesktop,
    EmptySlot,
    AskOverwrite,
    AskLoad,
    SaveFailed,
    Count,
};

// In the current language.
const char* GetPcText(PcText text);

} // namespace sly

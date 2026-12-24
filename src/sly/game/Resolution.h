// openTIT - The resolution the game is drawn in (PC only; the console always
// draws 1280x720). An entry of the game options page, kept in openTIT.ini.
#pragma once

namespace sly {

// Takes the saved resolution, or the monitor's when none was chosen yet.
void ApplySavedResolution();
// The next larger or smaller one; false at the end of the list.
bool StepResolution(bool up);
// The one that fits the monitor best.
void ResetResolution();
// The current one, "1920 x 1080".
const char* ResolutionName();

} // namespace sly

// openTIT - Frames a second (PC only; the console has 60 at most). An entry
// of the game options page, kept in openTIT.ini: a slider from 60 to 250
// with the number next to it, which can also be typed.
#pragma once

namespace ape { class ApeGuiObject; }

namespace sly {

// Takes the saved frame rate, 60 when none was chosen yet.
void ApplySavedFrameRate();
// A slider step up or down; false at the end of the slider.
bool StepFrameRate(bool up);
void ResetFrameRate();

// The entry of an options page: adds it under the resolution's (moving the
// ones below down), and shows the current value.
void BuildFrameRateLine(ape::ApeGuiObject* screen);
// Once a frame with the menu entry that has the focus: takes the number
// typed on the keyboard while that is the frame rate.
void UpdateFrameRateTyping(ape::ApeGuiObject* focus, float dt);

} // namespace sly

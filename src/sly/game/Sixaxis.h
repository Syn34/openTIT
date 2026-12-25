// openTIT - The "Sixaxis" entry of the controls page (PC only): off, the left stick stands in for the pad's motion
// sensors. Kept in openTIT.ini.
#pragma once

namespace ape { class ApeGuiObject; }

namespace sly {

void ApplySavedSixaxis();
void UseSixaxis(bool on);
bool UsesSixaxis();
// Adds the entry between "Vibration" and "Reset Defaults" and shows its setting.
void BuildSixaxisLine(ape::ApeGuiObject* screen);

} // namespace sly

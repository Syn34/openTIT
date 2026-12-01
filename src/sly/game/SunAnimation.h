// openTIT - The level light's snapshot and its animation (see
// SunAnimation.cpp).
#pragma once

namespace sly {

// Keeps the level light's settings at level start (0x0042A480).
void SaveSunLight();
// Puts them back with the default shadow set-up (0x0042A740).
void RestoreSunLight();
// The sun turn / intensity fade of the character state 7 (0x0042A8B0).
void UpdateSunAnimation(float dt);

} // namespace sly

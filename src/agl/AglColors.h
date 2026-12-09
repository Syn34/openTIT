// openTIT - the engine's named RGBA8 colours.
#pragma once

#include <cstdint>

namespace agl {

// The engine colour table (0x01164CA0..0x01164CCF), filled in by the static
// initialiser of the module at 0x0056B93C before main runs. Game and engine
// code copies these as defaults: white is the neutral tint / default object
// colour, clear the "no fog / no colour" value, and the rest are debug and
// marker colours.
inline constexpr uint8_t kColorWhite[4]    = { 0xFF, 0xFF, 0xFF, 0xFF };   // 0x01164CA0
inline constexpr uint8_t kColorClear[4]    = { 0x00, 0x00, 0x00, 0x00 };   // 0x01164CA4
inline constexpr uint8_t kColorBlack[4]    = { 0x00, 0x00, 0x00, 0xFF };   // 0x01164CA8
inline constexpr uint8_t kColorRed[4]      = { 0xFF, 0x00, 0x00, 0xFF };   // 0x01164CAC
inline constexpr uint8_t kColorGreen[4]    = { 0x00, 0xFF, 0x00, 0xFF };   // 0x01164CB0
inline constexpr uint8_t kColorBlue[4]     = { 0x00, 0x00, 0xFF, 0xFF };   // 0x01164CB4
inline constexpr uint8_t kColorPurple[4]   = { 0xA0, 0x20, 0xF0, 0xFF };   // 0x01164CB8
inline constexpr uint8_t kColorOrange[4]   = { 0xFF, 0xA5, 0x00, 0xFF };   // 0x01164CBC
inline constexpr uint8_t kColorDarkGrey[4] = { 0x40, 0x40, 0x40, 0xFF };   // 0x01164CC0
inline constexpr uint8_t kColorYellow[4]   = { 0xFF, 0xFF, 0x00, 0xFF };   // 0x01164CC4
inline constexpr uint8_t kColorPink[4]     = { 0xFF, 0xA0, 0xD7, 0xFF };   // 0x01164CC8
inline constexpr uint8_t kColorCyan[4]     = { 0x00, 0xFF, 0xFF, 0xFF };   // 0x01164CCC

} // namespace agl

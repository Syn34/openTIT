// Boomrang (brb) racks and plugin classes: the containers that hold a voice's DSP units.
#pragma once

#include <cstdint>

namespace snd::brb {

struct Rack {
    uint32_t field_0;
    uint32_t field_4;
    uint32_t field_8;
    char name_C[16];  // at most 15 characters
};

// Clears the rack and names it. Names longer than 15 characters are reported and cut
// (NOTE: the original cuts the caller's string in place). Always returns 0.
int32_t InitRack(Rack* rack, char* name);

struct PluginClass {
    uint8_t pad_0[8];
    char name_8[0x270 - 8];        // NOTE: name buffer length unknown
    uint32_t defaultWorkAreaSize_270;
};

constexpr uint32_t kMaxWorkAreaSize = 0xA00000;

// Work area size for a rack unit of this class: the requested override (rounded up to
// 128 bytes) when it lies between the class default and kMaxWorkAreaSize, otherwise the
// rounded class default (a bad override is logged).
uint32_t ResolveWorkAreaSize(const PluginClass* plugin, const char* rackUnitName, uint32_t requested);

}  // namespace snd::brb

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
    char name_8[0x220 - 8];        // NOTE: name buffer length unknown
    uint32_t sid_220;              // class id; the top byte is the class kind (< 4 = free slot)
    uint8_t pad_224[0x270 - 0x224];
    uint32_t defaultWorkAreaSize_270;
    uint8_t pad_274[0x284 - 0x274];
};

// Registry of plugin classes (brbPluginRegBase): class pointers and their SIDs.
struct PluginRegistry {
    int32_t count_0;
    uint32_t pad_4;
    const PluginClass* classes_8[128];
    uint32_t sids_208[128];
};
// brbPluginRegBase::RegisterPluginClass: stores the class in a free slot (or finds an
// identical registration) and reports the slot in *outSlot. 0, or -1 when the registry is
// full or the SID is taken by a different class.
int32_t RegisterPluginClass(PluginRegistry* reg, const PluginClass* cls, int32_t* outSlot);

constexpr uint32_t kMaxWorkAreaSize = 0xA00000;

// Work area size for a rack unit of this class: the requested override (rounded up to
// 128 bytes) when it lies between the class default and kMaxWorkAreaSize, otherwise the
// rounded class default (a bad override is logged).
uint32_t ResolveWorkAreaSize(const PluginClass* plugin, const char* rackUnitName, uint32_t requested);

}  // namespace snd::brb

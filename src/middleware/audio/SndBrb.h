// Boomrang (brb) racks and plugin classes: the containers that hold a voice's DSP units.
#pragma once

#include <atomic>
#include <cstdint>

#include "middleware/audio/SndRound13.h"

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


// Boomrang library globals (one block at 0x011D8D00, built by its TU static initializer).
// Only the parts the initializer touches are named; the rest keep their offsets.
struct UnitSlot {               // 0x2C bytes, 32 of them at +0x68C
    uint32_t field_0, field_4, field_8;
    uint8_t inUse_C;
    uint8_t pad_D[0x2C - 0xD];
};
struct RackSlot {               // 0x230 bytes, 4 of them at +0x1580
    uint32_t field_0, field_4, field_8;
    uint8_t pad_C[0x1C - 0xC];
    uint8_t active_1C;
    uint8_t pad_1D[3];
    uint32_t refCount_20;       // starts at 1
    uint32_t field_24, field_28, field_2C;
    uint8_t pad_30[0x230 - 0x30];
};
struct BrbGlobals {
    r13::DecodeState decode;                   // +0x000
    uint64_t maskA_1C0 = 0xFFFFFFFFull;        // NOTE: all-ones 32-bit masks
    uint64_t maskB_1C8 = 0xFFFFFFFFull;
    int32_t field_1E0 = -1, field_1E4 = -1;
    uint32_t field_1E8 = 0, field_1EC = 0, field_1F0 = 0, field_1F4 = 0;
    uint8_t flag_21C = 0;
    uint32_t field_280 = 0, field_284 = 0;
    UnitSlot units_68C[32] = {};
    uint32_t field_1510 = 0, field_1514 = 0;
    RackSlot racks_1580[4] = {};
    uint32_t field_1E40 = 0;
    uint32_t field_2980 = 0, field_2984 = 0, field_2988 = 0;
    uint32_t field_2A88 = 0, field_2ADC = 0;
    std::atomic<uint32_t> signals_2AE8[8] = {};  // 8-byte records; the original stores word +4 with a barrier
    uint32_t field_2B30 = 0, field_2B34 = 0, field_2B38 = 0, field_2B3C = 0;
    uint32_t field_2B40 = 0, field_2B44 = 0, field_2B48 = 0;
    // +0x2B4C is r13::g_brbReportFlags, kept as its own global.
    void Reset();
};
extern BrbGlobals g_brb;

}  // namespace snd::brb

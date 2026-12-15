// Boomrang racks and plugin classes.
#include "middleware/audio/SndBrb.h"

#include <cstring>

#include "middleware/audio/SndModules.h"

namespace snd::brb {

namespace {
constexpr uint32_t AlignTo128(uint32_t n) { return (n + 0x7F) & ~0x7Fu; }
}  // namespace

// @func 0x0070DBC8 InitRack
int32_t InitRack(Rack* rack, char* name) {
    rack->field_0 = rack->field_4 = rack->field_8 = 0;
    if (!name) {
        rack->name_C[0] = '\0';
        return 0;
    }
    if (std::strlen(name) > 15) {
        mod::BrbLog(3, "brbRack::SetName( %s ): Rack name too long! (max len: %d).", name, 15);
        name[15] = '\0';
    }
    std::strcpy(rack->name_C, name);
    return 0;
}

// @func 0x0070F210 ResolveWorkAreaSize
uint32_t ResolveWorkAreaSize(const PluginClass* plugin, const char* rackUnitName, uint32_t requested) {
    const uint32_t defaultSize = AlignTo128(plugin->defaultWorkAreaSize_270);
    if (defaultSize == 0 || requested == 0) return defaultSize;
    if (requested < defaultSize || requested > kMaxWorkAreaSize) {
        mod::BrbLog(1,
                        "\tRackUnit:   %s \n\tPluginClass:   %s \n\treason:   BAD WORK AREA SIZE "
                        "OVERRIDE! %d (min %d, max %d)\n",
                        rackUnitName, plugin->name_8, requested, defaultSize, kMaxWorkAreaSize);
        return defaultSize;
    }
    return AlignTo128(requested);
}

// @func 0x00715688 RegisterPluginClass
int32_t RegisterPluginClass(PluginRegistry* reg, const PluginClass* cls, int32_t* outSlot) {
    if (reg->count_0 == 128) {
        mod::BrbLog(1, "brbPluginRegBase::RegisterPluginClass(): Plugin registry full!");
        return -1;
    }
    if (reg->count_0 != 0) {
        for (int i = 0; i < 128; ++i) {
            if (reg->sids_208[i] != cls->sid_220) continue;
            const PluginClass* existing = reg->classes_8[i];
            if (std::memcmp(existing, cls, sizeof(PluginClass)) != 0) {
                mod::BrbLog(1, "brbPluginRegBase::RegisterPluginClass( %s ): ALREADY REGISTERED AS '%s'!", cls->name_8,
                            existing->name_8);
                return -1;
            }
            mod::BrbLog(2, "brbPluginRegBase::RegisterPluginClass( %s ): ALREADY REGISTERED!", cls->name_8);
            if (outSlot) {
                *outSlot = i;
                return 0;
            }
            break;  // no slot to report: register again in a free slot
        }
    }
    // FindFreeSlot: an empty slot, or one whose SID kind byte is below 4.
    int slot = -1;
    for (int i = 0; i < 128; ++i) {
        if (reg->sids_208[i] == 0 || (reg->sids_208[i] >> 24) >= 4) {
            slot = i;
            break;
        }
    }
    if (slot < 0) {
        mod::BrbLog(2, "brbPluginRegBase::FindFreeSlot(): No available slots!");
        return -1;  // NOTE: the original goes on to write slot -1
    }
    reg->classes_8[slot] = cls;
    reg->sids_208[slot] = cls->sid_220;
    ++reg->count_0;
    *outSlot = slot;
    return 0;
}

// Static initializer of the brb globals: resets the decoder state and every unit and rack
// slot, and clears the pending signals and report flags.
// @func 0x0070D74C BrbGlobals::Reset
void BrbGlobals::Reset() {
    decode.Reset();
    maskA_1C0 = maskB_1C8 = 0xFFFFFFFFull;
    field_1E0 = field_1E4 = -1;
    field_1E8 = field_1EC = field_1F0 = field_1F4 = 0;
    flag_21C = 0;
    field_280 = field_284 = 0;
    for (UnitSlot& u : units_68C) {
        u.field_0 = u.field_4 = u.field_8 = 0;
        u.inUse_C = 0;
    }
    field_1510 = field_1514 = 0;
    for (RackSlot& r : racks_1580) {
        r.field_0 = r.field_4 = r.field_8 = 0;
        r.active_1C = 0;
        r.refCount_20 = 1;
        r.field_24 = r.field_28 = r.field_2C = 0;
    }
    field_1E40 = 0;
    field_2980 = field_2984 = field_2988 = 0;
    field_2A88 = field_2ADC = 0;
    for (auto& sig : signals_2AE8) sig.store(0, std::memory_order_release);
    field_2B30 = field_2B34 = field_2B38 = field_2B3C = 0;
    field_2B40 = field_2B44 = field_2B48 = 0;
    r13::g_brbReportFlags = 0;
}

BrbGlobals g_brb;
namespace {
const bool g_brbInit = (g_brb.Reset(), true);
}  // namespace

}  // namespace snd::brb

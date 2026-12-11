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

}  // namespace snd::brb

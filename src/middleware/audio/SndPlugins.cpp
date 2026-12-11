// 989snd plugin procedure dispatch.
#include "middleware/audio/SndPlugins.h"

#include "middleware/audio/SndLog.h"

namespace snd::plugin {

PluginProc* g_pluginProcs = nullptr;

// @func 0x006F6070 CallPluginProc
int32_t CallPluginProc(int32_t procId, int32_t index, int32_t handle, void* data, void* instance,
                       int32_t arg3, int32_t arg4) {
    PluginProc* proc = g_pluginProcs;
    while (proc && proc->id_0 != procId) proc = proc->next_8;
    if (!proc) {
        ErrorPrintf("%s(%d) : Proc ID %d not found for callback.\n", "src/common/989snd.cpp", 0xD3, procId);
        return 0;
    }
    if (index >= proc->callbackCount_4) {
        ErrorPrintf("%s(%d) : Proc ID %d callback index %d is invalid.\n", "src/common/989snd.cpp", 0xD9,
                    procId, index);
        return 0;
    }
    return proc->callbacks_10[index](handle, data, instance, arg3, arg4);
}

}  // namespace snd::plugin

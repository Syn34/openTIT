// 989snd plugin procedures (src/common/989snd.cpp): registered plugins expose tables of
// callbacks that sound grains can invoke by (proc id, callback index).
#pragma once

#include <cstdint>

namespace snd::plugin {

using PluginCallback = int32_t (*)(int32_t handle, void* data, void* instance, int32_t arg3, int32_t arg4);

struct PluginProc {
    int32_t id_0;
    int32_t callbackCount_4;
    PluginProc* next_8;
    uint32_t pad_C;
    PluginCallback callbacks_10[1];  // callbackCount_4 entries
};
extern PluginProc* g_pluginProcs;  // 0x00F8E940

// Calls callback `index` of plugin `procId`; returns 0 if the plugin or index is unknown.
int32_t CallPluginProc(int32_t procId, int32_t index, int32_t handle, void* data, void* instance,
                       int32_t arg3, int32_t arg4);

}  // namespace snd::plugin

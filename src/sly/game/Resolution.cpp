// openTIT - The resolution the game is drawn in, see Resolution.h.
#include "sly/game/Resolution.h"

#include "agl/gpu/Device.h"
#include "platform/Platform.h"
#include "platform/UserFiles.h"
#include "platform/Window.h"

#include <cstdio>
#include <string>

namespace sly {

namespace {

struct Resolution {
    int width;
    int height;
    const char* name;
};
// All of the console's shape: the menus and the scenes are made for 16:9.
constexpr Resolution kResolutions[] = {
    {640, 360, "640 x 360"},     {960, 540, "960 x 540"},     {1280, 720, "1280 x 720"},
    {1600, 900, "1600 x 900"},   {1920, 1080, "1920 x 1080"}, {2560, 1440, "2560 x 1440"},
    {3200, 1800, "3200 x 1800"}, {3840, 2160, "3840 x 2160"},
};
constexpr int kCount = int(sizeof(kResolutions) / sizeof(kResolutions[0]));
constexpr int kConsole = 2;   // 1280 x 720
constexpr const char* kSetting = "Resolution";

int g_current = kConsole;

// The largest one the monitor shows without shrinking it.
int MonitorResolution()
{
    int width = 0, height = 0;
    if (!plat::GetMonitorSize(&width, &height))
        return kConsole;
    int best = kConsole;
    for (int i = kConsole; i < kCount; ++i) {
        if (kResolutions[i].width <= width && kResolutions[i].height <= height)
            best = i;
    }
    return best;
}

void Use(int index)
{
    g_current = index;
    if (agl::gpu::Device* device = agl::gpu::GetDevice())
        device->SetRenderScale(float(kResolutions[index].height) / float(kResolutions[kConsole].height));
    plat::Log(plat::LogLevel::Info, "Resolution: %s\n", kResolutions[index].name);
}

} // namespace

void ApplySavedResolution()
{
    int width = 0, height = 0;
    if (std::sscanf(plat::ReadSetting(kSetting).c_str(), "%dx%d", &width, &height) == 2) {
        for (int i = 0; i < kCount; ++i) {
            if (kResolutions[i].width == width && kResolutions[i].height == height) {
                Use(i);
                return;
            }
        }
    }
    Use(MonitorResolution());
}

bool StepResolution(bool up)
{
    const int next = g_current + (up ? 1 : -1);
    if (next < 0 || next >= kCount)
        return false;
    Use(next);
    plat::WriteSetting(kSetting, std::to_string(kResolutions[next].width) + "x" +
                                     std::to_string(kResolutions[next].height));
    return true;
}

void ResetResolution()
{
    plat::WriteSetting(kSetting, "");
    Use(MonitorResolution());
}

const char* ResolutionName()
{
    return kResolutions[g_current].name;
}

} // namespace sly

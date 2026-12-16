// openTIT - the FIOS library's global objects as explicit init / shutdown.
#include "ape/file/FiosStatics.h"

#include "ape/file/Fios.h"
#include "ape/file/FiosPlatform.h"

#include <algorithm>
#include <chrono>
#include <ctime>

namespace ape::fios {

Statics& GetStatics()
{
    static Statics s_statics;
    return s_statics;
}

// @func 0x005F7074 fios::media::createMediaListLock
// The media list lock, created on first use (the console allocates it and
// publishes it with a compare-and-swap; here the statics' lazy construction
// does the same).
std::mutex& MediaListLock()
{
    return GetStatics().mediaListLock;
}

// @func 0x005F7054 fios::media statics (constructor)
void InitMediaStatics()
{
    Statics& s = GetStatics();
    std::lock_guard<std::mutex> guard(s.mediaListLock);
    s.mediaList.clear();
}

// @func 0x005F7064 fios::media statics (destructor)
void ShutdownMediaStatics()
{
    Statics& s = GetStatics();
    std::lock_guard<std::mutex> guard(s.mediaListLock);
    s.mediaList.clear();
}

void RegisterMedia(Media* media)
{
    Statics& s = GetStatics();
    std::lock_guard<std::mutex> guard(MediaListLock());
    if (std::find(s.mediaList.begin(), s.mediaList.end(), media) == s.mediaList.end())
        s.mediaList.push_back(media);
}

void UnregisterMedia(Media* media)
{
    Statics& s = GetStatics();
    std::lock_guard<std::mutex> guard(MediaListLock());
    s.mediaList.erase(std::remove(s.mediaList.begin(), s.mediaList.end(), media), s.mediaList.end());
}

// @func 0x005F8360 fios::op statics (constructor)
void InitOpWaitStatics()
{
    Statics& s = GetStatics();
    s.opWaitCond.reset();
    s.opWaitLock.reset();
}

// @func 0x005F912C fios::overlay statics (constructor)
void InitOverlayStatics()
{
    GetStatics().lastOverlayId = 0;
}

// @func 0x005FCF74 fios::scheduler statics (constructor)
void InitSchedulerStatics()
{
    Statics& s = GetStatics();
    s.schedulers[0] = nullptr;
    s.schedulers[1] = nullptr;
}

// @func 0x00606280 fios::ps3media statics (constructor)
void InitHddStatics()
{
    GetStatics().hddLock = std::make_unique<platform::Mutex>("ps3HDDLock");
}

// @func 0x00606270 fios::ps3media statics (destructor)
void ShutdownHddStatics()
{
    GetStatics().hddLock.reset();
}

// @func 0x0060A584 fios::time statics (constructor)
// The console reads the timebase frequency (sys_time_get_timebase_frequency)
// and works out the time zone as mktime(localtime(now)) - mktime(gmtime(now)).
void InitTimeStatics()
{
    Statics& s = GetStatics();
    using Clock = std::chrono::steady_clock;
    s.ticksPerSecond = double(Clock::period::den) / double(Clock::period::num);

    const std::time_t now = std::time(nullptr);
    std::tm local{};
    std::tm utc{};
#if defined(_WIN32)
    localtime_s(&local, &now);
    gmtime_s(&utc, &now);
#else
    localtime_r(&now, &local);
    gmtime_r(&now, &utc);
#endif
    local.tm_isdst = 0;
    utc.tm_isdst = 0;
    s.timeZoneOffset = int32_t(std::mktime(&local) - std::mktime(&utc));
}

// @func 0x005F84B0 fios::op::createWaitObjects
// The console creates both with compare-and-swap so concurrent first users
// agree on one pair; a function-local lock does the same here.
static void CreateOpWaitObjects()
{
    static std::mutex s_createLock;
    std::lock_guard<std::mutex> guard(s_createLock);
    Statics& s = GetStatics();
    if (!s.opWaitLock)
        s.opWaitLock = std::make_unique<platform::Mutex>("opWait");
    if (!s.opWaitCond)
        s.opWaitCond = std::make_unique<platform::Cond>(*s.opWaitLock, "opWait");
}

platform::Mutex& OpWaitLock()
{
    CreateOpWaitObjects();
    return *GetStatics().opWaitLock;
}

platform::Cond& OpWaitCond()
{
    CreateOpWaitObjects();
    return *GetStatics().opWaitCond;
}

// @func 0x0060B6C8 fios::platform::loadSystemModules
// The console loads the PRX modules FIOS needs (cellSysmoduleLoadModule for
// each id in a 0xFFFF-terminated table); the PC links everything statically.
static void LoadSystemModules()
{
}

// @func 0x005F6D54 FIOSInit
bool Initialize(const InitParams& params)
{
    Statics& s = GetStatics();
    if (s.initialized)
        return true;
    if (params.version != InitParams::kVersion || params.size != 0x44) {
        platform::Log("FIOSInit: invalid version/size in parameters! Header may not match the compiled library. "
                      "Initialization failed.\n");
        return false;
    }
    s.params = params;
    uint16_t& count = s.params.field_0C;
    if (uint16_t(count - 1) > 0xFF)
        count = 0x100;
    if (count & 1)
        ++count;
    LoadSystemModules();
    CreateOpWaitObjects();
    (void)Media::FirstRegistered();
    if (!s.params.silent)
        platform::Log("FIOS %s initialized\n", "1.3.2");
    s.initialized = true;
    return true;
}

// @func 0x005F69FC FIOSIsInitialized
bool IsInitialized()
{
    return GetStatics().initialized;
}

const InitParams& GetInitParams()
{
    return GetStatics().params;
}

void InitStatics()
{
    InitTimeStatics();
    InitMediaStatics();
    InitOpWaitStatics();
    InitOverlayStatics();
    InitSchedulerStatics();
    InitHddStatics();
}

void ShutdownStatics()
{
    ShutdownHddStatics();
    ShutdownMediaStatics();
}

} // namespace ape::fios

// openTIT - The machine the program runs on (see SystemInfo.h).
#include "platform/SystemInfo.h"

#include "platform/Platform.h"
#include "platform/UserFiles.h"

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>
#include <thread>

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#if !defined(NOMINMAX)
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <sys/utsname.h>
#endif

namespace plat {

namespace {

#if defined(_WIN32)

std::string Narrow(const wchar_t* wide)
{
    char text[512] = "";
    WideCharToMultiByte(CP_UTF8, 0, wide, -1, text, sizeof(text) - 1, nullptr, nullptr);
    return text;
}

std::string RegistryText(const wchar_t* key, const wchar_t* value)
{
    wchar_t text[256] = L"";
    DWORD size = sizeof(text) - sizeof(wchar_t);
    if (RegGetValueW(HKEY_LOCAL_MACHINE, key, value, RRF_RT_REG_SZ, nullptr, text, &size) != ERROR_SUCCESS)
        return std::string();
    return Narrow(text);
}

std::string OperatingSystem()
{
    const HMODULE ntdll = GetModuleHandleW(L"ntdll.dll");
    // GetVersionEx answers what the manifest asks for; this one the truth.
    RTL_OSVERSIONINFOW version = {};
    version.dwOSVersionInfoSize = sizeof(version);
    using GetVersionFunction = LONG(WINAPI*)(RTL_OSVERSIONINFOW*);
    if (const auto get = reinterpret_cast<GetVersionFunction>(reinterpret_cast<void*>(GetProcAddress(ntdll, "RtlGetVersion"))))
        get(&version);
    const wchar_t* const key = L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion";
    char text[256];
    std::snprintf(text, sizeof(text), "%s %s (%lu.%lu build %lu)", RegistryText(key, L"ProductName").c_str(),
                  RegistryText(key, L"DisplayVersion").c_str(), version.dwMajorVersion, version.dwMinorVersion,
                  version.dwBuildNumber);
    std::string os = text;
    using WineVersionFunction = const char*(__cdecl*)();
    if (const auto wine = reinterpret_cast<WineVersionFunction>(reinterpret_cast<void*>(GetProcAddress(ntdll, "wine_get_version"))))
        os += std::string(", Wine ") + wine();
    return os;
}

std::string Processor()
{
    return RegistryText(L"HARDWARE\\DESCRIPTION\\System\\CentralProcessor\\0", L"ProcessorNameString");
}

void LogGraphicsCards()
{
    DISPLAY_DEVICEW device = {};
    device.cb = sizeof(device);
    std::string last;
    for (DWORD i = 0; EnumDisplayDevicesW(nullptr, i, &device, 0); ++i) {
        const std::string name = Narrow(device.DeviceString);
        if (name != last)
            Log(LogLevel::Info, "Graphics card: %s%s\n", name.c_str(),
                (device.StateFlags & DISPLAY_DEVICE_PRIMARY_DEVICE) ? " (main display)" : "");
        last = name;
    }
}

#else

// The value of the first line of `file` that starts with `key`.
std::string FileValue(const char* file, const std::string& key, char separator)
{
    std::ifstream stream(file);
    for (std::string line; std::getline(stream, line);) {
        if (line.compare(0, key.size(), key) != 0)
            continue;
        size_t at = line.find(separator);
        if (at == std::string::npos)
            continue;
        at = line.find_first_not_of(" \"", at + 1);
        std::string value = at == std::string::npos ? std::string() : line.substr(at);
        while (!value.empty() && value.back() == '"')
            value.pop_back();
        return value;
    }
    return std::string();
}

std::string OperatingSystem()
{
    utsname system{};
    uname(&system);
    return FileValue("/etc/os-release", "PRETTY_NAME", '=') + " (" + system.sysname + " " + system.release + ")";
}

std::string Processor() { return FileValue("/proc/cpuinfo", "model name", ':'); }

void LogGraphicsCards() {}

#endif

} // namespace

void LogSystemInfo()
{
    const MemoryInfo memory = GetMemoryInfo();
    Log(LogLevel::Info, "System: %s\n", OperatingSystem().c_str());
    Log(LogLevel::Info, "Processor: %s, %u threads, %.1f GB memory (%.1f GB free)\n", Processor().c_str(),
        std::thread::hardware_concurrency(), double(memory.total) / (1 << 30), double(memory.available) / (1 << 30));
    LogGraphicsCards();
    std::error_code ec;
    const std::filesystem::space_info space = std::filesystem::space(HostPath(GetUserFolder()), ec);
    Log(LogLevel::Info, "Program folder: %s\n", GetProgramFolder().c_str());
    Log(LogLevel::Info, "Settings and saves: %s (%.1f GB free)\n", GetUserFolder().c_str(),
        ec ? 0.0 : double(space.available) / (1 << 30));
}

} // namespace plat

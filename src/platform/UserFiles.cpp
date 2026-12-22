// openTIT - The program's own files (see UserFiles.h).
#include "platform/UserFiles.h"

#include "platform/Platform.h"

#include <cstdlib>
#include <cwchar>
#include <vector>

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#if !defined(NOMINMAX)
#define NOMINMAX
#endif
#include <windows.h>
#include <shellapi.h>
#endif

namespace plat {

namespace fs = std::filesystem;

namespace {

const char* const kSettingsFile = "openTIT.ini";

#if defined(_WIN32)
std::wstring ToWide(const std::string& utf8)
{
    const int length = MultiByteToWideChar(CP_UTF8, 0, utf8.data(), int(utf8.size()), nullptr, 0);
    std::wstring wide(size_t(length), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, utf8.data(), int(utf8.size()), wide.data(), length);
    return wide;
}

std::string FromWide(const wchar_t* wide, size_t size)
{
    const int length = WideCharToMultiByte(CP_UTF8, 0, wide, int(size), nullptr, 0, nullptr, nullptr);
    std::string utf8(size_t(length), '\0');
    WideCharToMultiByte(CP_UTF8, 0, wide, int(size), utf8.data(), length, nullptr, nullptr);
    return utf8;
}
#endif

std::string WithSlash(std::string path)
{
    if (!path.empty() && path.back() != '/' && path.back() != '\\')
        path += '/';
    return path;
}

bool CanWriteTo(const std::string& folder)
{
    const std::string probe = folder + "opentit.tmp";
    std::FILE* file = OpenHostFile(probe, "wb");
    if (!file)
        return false;
    std::fclose(file);
    std::error_code ec;
    fs::remove(HostPath(probe), ec);
    return true;
}

std::string FindProgramFolder()
{
#if defined(_WIN32)
    std::wstring name(32768, L'\0');
    const DWORD length = GetModuleFileNameW(nullptr, name.data(), DWORD(name.size()));
    const fs::path program(std::wstring(name.data(), length));
#else
    std::error_code ec;
    const fs::path program = fs::read_symlink("/proc/self/exe", ec);
#endif
    return program.empty() ? std::string("./") : WithSlash(ToUtf8(program.parent_path()));
}

std::string FindUserFolder()
{
    std::string folder = WithSlash(GetEnvironment("OPENTIT_USER"));
    if (folder.empty()) {
        if (CanWriteTo(GetProgramFolder()))
            return GetProgramFolder();
#if defined(_WIN32)
        folder = WithSlash(GetEnvironment("APPDATA"));
#else
        folder = WithSlash(GetEnvironment("XDG_DATA_HOME"));
        if (folder.empty() && !GetEnvironment("HOME").empty())
            folder = WithSlash(GetEnvironment("HOME")) + ".local/share/";
#endif
        folder += "openTIT/";
    }
    std::error_code ec;
    fs::create_directories(HostPath(folder), ec);
    return folder;
}

struct Setting {
    std::string key;
    std::string value;
};

std::vector<Setting> LoadSettings()
{
    std::vector<Setting> settings;
    std::FILE* file = OpenHostFile(GetUserFolder() + kSettingsFile, "rb");
    if (!file)
        return settings;
    std::string text;
    char buffer[1024];
    while (const size_t got = std::fread(buffer, 1, sizeof(buffer), file))
        text.append(buffer, got);
    std::fclose(file);
    if (text.compare(0, 3, "\xEF\xBB\xBF") == 0)
        text.erase(0, 3);   // Notepad's byte order mark
    for (size_t start = 0; start < text.size();) {
        size_t end = text.find('\n', start);
        if (end == std::string::npos)
            end = text.size();
        std::string line = text.substr(start, end - start);
        while (!line.empty() && line.back() == '\r')
            line.pop_back();
        const size_t equals = line.find('=');
        if (equals != std::string::npos)
            settings.push_back({ line.substr(0, equals), line.substr(equals + 1) });
        start = end + 1;
    }
    return settings;
}

} // namespace

// --- host paths ---------------------------------------------------------------------

fs::path HostPath(const std::string& utf8)
{
#if defined(_WIN32)
    return fs::path(ToWide(utf8));
#else
    return fs::path(utf8);
#endif
}

std::string ToUtf8(const fs::path& path)
{
#if defined(_WIN32)
    const std::wstring wide = path.wstring();
    return FromWide(wide.data(), wide.size());
#else
    return path.string();
#endif
}

std::FILE* OpenHostFile(const std::string& utf8, const char* mode)
{
#if defined(_WIN32)
    return _wfopen(ToWide(utf8).c_str(), ToWide(mode).c_str());
#else
    return std::fopen(utf8.c_str(), mode);
#endif
}

std::string GetEnvironment(const char* name)
{
#if defined(_WIN32)
    const wchar_t* value = _wgetenv(ToWide(name).c_str());
    return value ? FromWide(value, std::wcslen(value)) : std::string();
#else
    const char* value = std::getenv(name);
    return value ? value : "";
#endif
}

void UseUtf8Arguments(int& argc, char**& argv)
{
#if defined(_WIN32)
    static std::vector<std::string> s_text;
    static std::vector<char*> s_pointers;
    int count = 0;
    wchar_t** wide = CommandLineToArgvW(GetCommandLineW(), &count);
    if (!wide)
        return;
    for (int i = 0; i < count; ++i)
        s_text.push_back(FromWide(wide[i], std::wcslen(wide[i])));
    LocalFree(wide);
    for (std::string& text : s_text)
        s_pointers.push_back(text.data());
    s_pointers.push_back(nullptr);
    argc = count;
    argv = s_pointers.data();
#else
    (void)argc;
    (void)argv;
#endif
}

// --- folders and settings -------------------------------------------------------------

const std::string& GetProgramFolder()
{
    static const std::string s_folder = FindProgramFolder();
    return s_folder;
}

const std::string& GetUserFolder()
{
    static const std::string s_folder = FindUserFolder();
    return s_folder;
}

std::string ReadSetting(const std::string& key)
{
    for (const Setting& setting : LoadSettings())
        if (setting.key == key)
            return setting.value;
    return std::string();
}

bool WriteSetting(const std::string& key, const std::string& value)
{
    std::vector<Setting> settings = LoadSettings();
    bool found = false;
    for (Setting& setting : settings) {
        if (setting.key == key) {
            setting.value = value;
            found = true;
        }
    }
    if (!found)
        settings.push_back({ key, value });
    std::FILE* file = OpenHostFile(GetUserFolder() + kSettingsFile, "wb");
    if (!file) {
        Log(LogLevel::Error, "Cannot write '%s%s'\n", GetUserFolder().c_str(), kSettingsFile);
        return false;
    }
    for (const Setting& setting : settings)
        std::fprintf(file, "%s=%s\n", setting.key.c_str(), setting.value.c_str());
    return std::fclose(file) == 0;
}

} // namespace plat

// openTIT - portable implementation of the platform layer (C++17 standard library only).
#include "platform/Platform.h"

#include "platform/CrashReport.h"
#include "platform/DiscImage.h"
#include "platform/LogFile.h"
#include "platform/UserFiles.h"
#include "platform/Window.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <deque>
#include <filesystem>
#include <thread>

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#if !defined(NOMINMAX)
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <unistd.h>
#if defined(__linux__)
#include <sys/resource.h>
#include <sys/syscall.h>
#endif
#endif

namespace plat {

// ---------------------------------------------------------------------------
// Logging
// ---------------------------------------------------------------------------
void LogV(LogLevel level, const char* fmt, va_list args)
{
    va_list again;
    va_copy(again, args);
    std::string whole(size_t(std::max(std::vsnprintf(nullptr, 0, fmt, args), 0)), '\0');
    std::vsnprintf(whole.data(), whole.size() + 1, fmt, again);
    va_end(again);
    const char* const text = whole.c_str();
#if !defined(_WIN32)
    // On Windows what is printed goes to the log anyway (LogFile.h).
    static std::mutex s_logMutex;
    std::lock_guard<std::mutex> lock(s_logMutex);
    FILE* out = (level == LogLevel::Info) ? stdout : stderr;
    std::fputs(level == LogLevel::Warning ? "[warn] " : level == LogLevel::Error ? "[error] " : "", out);
    std::fputs(text, out);
    std::fflush(out);
#endif
    WriteLogFile(level, fmt, text);
}

void Log(LogLevel level, const char* fmt, ...)
{
    va_list args;
    va_start(args, fmt);
    LogV(level, fmt, args);
    va_end(args);
}

// ---------------------------------------------------------------------------
// Time
// ---------------------------------------------------------------------------
namespace {
const auto g_clockStart = std::chrono::steady_clock::now();
}

uint64_t GetSystemTimeUsec()
{
    return (uint64_t)std::chrono::duration_cast<std::chrono::microseconds>(
        std::chrono::steady_clock::now() - g_clockStart).count();
}

uint64_t GetTimeBase()
{
    return (uint64_t)std::chrono::duration_cast<std::chrono::nanoseconds>(
        std::chrono::steady_clock::now() - g_clockStart).count();
}

uint64_t GetTimeBaseFrequency()
{
    return 1000000000ull;
}

#if defined(_WIN32)
namespace {
// Windows sleeps in steps of a millisecond at best, up to sixteen by default. Its high resolution
// timers (Windows 10 1803 and later) are good to about half a millisecond.
struct PreciseTimer {
    HANDLE handle = CreateWaitableTimerExW(nullptr, nullptr, 0x00000002 /* CREATE_WAITABLE_TIMER_HIGH_RESOLUTION */,
                                           TIMER_ALL_ACCESS);
    ~PreciseTimer()
    {
        if (handle)
            CloseHandle(handle);
    }
};
} // namespace

void SleepUsec(uint64_t usec)
{
    thread_local PreciseTimer timer;
    LARGE_INTEGER due;
    due.QuadPart = -int64_t(usec) * 10;   // negative: from now on, in 100 ns
    if (timer.handle && usec != 0 && SetWaitableTimer(timer.handle, &due, 0, nullptr, nullptr, FALSE))
        WaitForSingleObject(timer.handle, INFINITE);
    else
        std::this_thread::sleep_for(std::chrono::microseconds(usec));
}
#else
void SleepUsec(uint64_t usec)
{
    std::this_thread::sleep_for(std::chrono::microseconds(usec));
}
#endif

void WaitForZero(const std::atomic<uint32_t>& counter)
{
    // The jobs waited for are short: giving the time away is enough most of the time, and a sleep
    // costs more than it asks for.
    for (int i = 0; i < 200; ++i) {
        if (counter.load(std::memory_order_acquire) == 0)
            return;
        std::this_thread::yield();
    }
    while (counter.load(std::memory_order_acquire) != 0)
        SleepUsec(100);
}

void RaiseThreadPriority()
{
#if defined(_WIN32)
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_HIGHEST);
#elif defined(__linux__)
    setpriority(PRIO_PROCESS, id_t(syscall(SYS_gettid)), -10);   // needs the right to do so
#endif
}

// ---------------------------------------------------------------------------
// System events
// ---------------------------------------------------------------------------
namespace {
struct CallbackSlot {
    SystemEventCallback callback = nullptr;
    void* userdata = nullptr;
};
struct PendingEvent {
    uint32_t event;
    uint32_t param;
};
std::mutex g_eventMutex;
CallbackSlot g_callbackSlots[kNumSystemCallbackSlots];
std::deque<PendingEvent> g_pendingEvents;
}

bool RegisterSystemCallback(int slot, SystemEventCallback callback, void* userdata)
{
    if (slot < 0 || slot >= kNumSystemCallbackSlots || !callback)
        return false;
    std::lock_guard<std::mutex> lock(g_eventMutex);
    g_callbackSlots[slot] = { callback, userdata };
    return true;
}

bool UnregisterSystemCallback(int slot)
{
    if (slot < 0 || slot >= kNumSystemCallbackSlots)
        return false;
    std::lock_guard<std::mutex> lock(g_eventMutex);
    g_callbackSlots[slot] = {};
    return true;
}

void PostSystemEvent(uint32_t event, uint32_t param)
{
    std::lock_guard<std::mutex> lock(g_eventMutex);
    g_pendingEvents.push_back({ event, param });
}

namespace { void DispatchDialogAnswer(); }

void DispatchSystemCallbacks()
{
    Heartbeat();
    PumpWindowEvents();
    std::deque<PendingEvent> events;
    CallbackSlot slots[kNumSystemCallbackSlots];
    {
        std::lock_guard<std::mutex> lock(g_eventMutex);
        events.swap(g_pendingEvents);
        for (int i = 0; i < kNumSystemCallbackSlots; ++i)
            slots[i] = g_callbackSlots[i];
    }
    for (const PendingEvent& e : events)
        for (const CallbackSlot& s : slots)
            if (s.callback)
                s.callback(e.event, e.param, s.userdata);
    DispatchDialogAnswer();
}

// ---------------------------------------------------------------------------
// System message dialog
// ---------------------------------------------------------------------------
namespace {
struct MessageDialogState {
    bool open = false;
    bool asked = false;           // the box is up, or was
    bool answerPending = false;
    uint32_t number = 0;          // tells a dialog from the one opened after it
    int answer = kDialog_Other;
    std::string text;
    MessageDialogStyle style;
    MessageDialogCallback callback = nullptr;
    void* userdata = nullptr;
};
MessageDialogState g_dialog;
uint32_t g_dialogCount = 0;

// Gets the answer of the open dialog. No lock is held while the box is up: the other threads
// go on.
void AskDialog()
{
    std::string text;
    MessageDialogStyle style;
    uint32_t number = 0;
    {
        std::lock_guard<std::mutex> lock(g_eventMutex);
        if (!g_dialog.open || g_dialog.asked || g_dialog.style.buttons == DialogButtons::None)
            return;
        if (HasGameWindow() && !IsWindowThread())
            return;   // the window's thread will
        g_dialog.asked = true;
        text = g_dialog.text;
        style = g_dialog.style;
        number = g_dialog.number;
    }
    const bool yesNo = style.buttons == DialogButtons::YesNo;
    WatchPause pause;
    MessageAnswer answer = AskInWindow(text, yesNo, style.defaultNo);
    const bool shown = answer != MessageAnswer::Unavailable;
    if (!shown)
        answer = yesNo && style.defaultNo ? MessageAnswer::No : MessageAnswer::Yes;
    const bool yes = answer == MessageAnswer::Yes;
    Log(LogLevel::Info, "[dialog] answer: %s%s\n", yesNo ? (yes ? "yes" : "no") : "ok",
        shown ? "" : " (nobody was asked: there is no window)");
    std::lock_guard<std::mutex> lock(g_eventMutex);
    if (!g_dialog.open || g_dialog.number != number)
        return;   // taken down meanwhile
    g_dialog.answer = yes ? kDialog_Yes : kDialog_No;
    g_dialog.answerPending = true;
}

bool OpenDialog(const std::string& text, const MessageDialogStyle& style, MessageDialogCallback callback, void* userdata)
{
    {
        std::lock_guard<std::mutex> lock(g_eventMutex);
        if (g_dialog.open)
            return false;
        g_dialog = MessageDialogState{};
        g_dialog.open = true;
        g_dialog.number = ++g_dialogCount;
        g_dialog.text = text;
        g_dialog.style = style;
        g_dialog.callback = callback;
        g_dialog.userdata = userdata;
    }
    Log(LogLevel::Info, "[dialog] %s%s\n", style.buttons == DialogButtons::None ? "(notice) " : "", text.c_str());
    AskDialog();
    return true;
}

// Runs the answer of the open dialog, if there is one waiting.
void DispatchDialogAnswer()
{
    AskDialog();
    MessageDialogCallback callback = nullptr;
    void* userdata = nullptr;
    int answer = kDialog_Other;
    {
        std::lock_guard<std::mutex> lock(g_eventMutex);
        if (!g_dialog.open || !g_dialog.answerPending)
            return;
        callback = g_dialog.callback;
        userdata = g_dialog.userdata;
        answer = g_dialog.answer;
        g_dialog = MessageDialogState{};
    }
    if (callback)
        callback(answer, userdata);
}
} // namespace

bool OpenMessageDialog(const char* text, const MessageDialogStyle& style, MessageDialogCallback callback,
                       void* userdata)
{
    return OpenDialog(text ? text : "", style, callback, userdata);
}

bool OpenErrorDialog(uint32_t errorCode, MessageDialogCallback callback, void* userdata)
{
    char text[64];
    std::snprintf(text, sizeof(text), "The system reported an error (%08X).", errorCode);
    return OpenDialog(text, MessageDialogStyle{}, callback, userdata);
}

void CloseMessageDialog()
{
    std::lock_guard<std::mutex> lock(g_eventMutex);
    g_dialog = MessageDialogState{};
}

void AbortMessageDialog()
{
    std::lock_guard<std::mutex> lock(g_eventMutex);
    g_dialog = MessageDialogState{};
}

// ---------------------------------------------------------------------------
// Process
// ---------------------------------------------------------------------------
void ExitProcess(int code)
{
    FinishLogFile();
    std::fflush(nullptr);
    std::exit(code);
}

MemoryInfo GetMemoryInfo()
{
    MemoryInfo info;
#if defined(_WIN32)
    MEMORYSTATUSEX status = {};
    status.dwLength = sizeof(status);
    if (GlobalMemoryStatusEx(&status)) {
        info.total = status.ullTotalPhys;
        info.available = status.ullAvailPhys;
    }
#elif defined(_SC_PHYS_PAGES) && defined(_SC_PAGESIZE)
    const long pageSize = sysconf(_SC_PAGESIZE);
    const long pages = sysconf(_SC_PHYS_PAGES);
    if (pageSize > 0 && pages > 0)
        info.total = uint64_t(pages) * uint64_t(pageSize);
#if defined(_SC_AVPHYS_PAGES)
    const long freePages = sysconf(_SC_AVPHYS_PAGES);
    if (pageSize > 0 && freePages > 0)
        info.available = uint64_t(freePages) * uint64_t(pageSize);
#endif
#endif
    return info;
}

// ---------------------------------------------------------------------------
// Files
// ---------------------------------------------------------------------------
bool GetHostEntry(const std::string& hostPath, HostEntry& entry)
{
    if (IsInDiscImage(hostPath))
        return FindInDiscImage(hostPath, entry);
    std::error_code ec;
    const std::filesystem::path path = HostPath(hostPath);
    const std::filesystem::file_status status = std::filesystem::status(path, ec);
    if (ec || !std::filesystem::exists(status))
        return false;
    entry = HostEntry{};
    entry.name = ToUtf8(path.filename());
    entry.isDirectory = std::filesystem::is_directory(status);
    entry.readOnly = (status.permissions() & std::filesystem::perms::owner_write) == std::filesystem::perms::none;
    if (!entry.isDirectory) {
        const std::uintmax_t size = std::filesystem::file_size(path, ec);
        entry.size = ec ? 0 : size;
    }
    const auto writeTime = std::filesystem::last_write_time(path, ec);
    if (!ec) {
        // file_time_type's clock has no portable epoch: shift through "now".
        const auto asSystem = std::chrono::system_clock::now() +
                              std::chrono::duration_cast<std::chrono::system_clock::duration>(
                                  writeTime - std::filesystem::file_time_type::clock::now());
        entry.modified = std::max<int64_t>(
            0, std::chrono::duration_cast<std::chrono::seconds>(asSystem.time_since_epoch()).count());
    }
    return true;
}

bool HostPathExists(const std::string& hostPath)
{
    HostEntry entry;
    if (IsInDiscImage(hostPath))
        return FindInDiscImage(hostPath, entry);
    std::error_code ec;
    return std::filesystem::exists(HostPath(hostPath), ec);
}

bool ListHostFolder(const std::string& hostPath, std::vector<HostEntry>& entries)
{
    if (IsInDiscImage(hostPath)) {
        HostEntry folder;
        if (!FindInDiscImage(hostPath, folder) || !folder.isDirectory)
            return false;
        entries = ListDiscFolder(hostPath);
    } else {
        entries.clear();
        std::error_code ec;
        std::filesystem::directory_iterator it(HostPath(hostPath), ec);
        for (const std::filesystem::directory_iterator end; !ec && it != end; it.increment(ec)) {
            HostEntry entry;
            entry.name = ToUtf8(it->path().filename());
            std::error_code ignored;
            entry.isDirectory = it->is_directory(ignored);
            if (!entry.isDirectory) {
                const std::uintmax_t size = it->file_size(ignored);
                entry.size = ignored ? 0 : size;
            }
            entries.push_back(std::move(entry));
        }
        if (ec)
            return false;
    }
    // The order folders are read in is not the same everywhere.
    std::sort(entries.begin(), entries.end(), [](const HostEntry& a, const HostEntry& b) { return a.name < b.name; });
    return true;
}

namespace {
namespace fs = std::filesystem;

// Looks `name` up in `directory` without regard to case; empty when absent.
std::string FindNoCase(const std::string& directory, const std::string& name)
{
    auto lower = [](std::string text) {
        for (char& c : text)
            if (c >= 'A' && c <= 'Z')
                c = char(c - 'A' + 'a');
        return text;
    };
    const std::string wanted = lower(name);
    std::vector<HostEntry> entries;
    ListHostFolder(directory.empty() ? "." : directory, entries);
    for (const HostEntry& entry : entries)
        if (lower(entry.name) == wanted)
            return entry.name;
    return std::string();
}

// The game spells file names with varying case (its archives and disc do not care). Where
// the host's file system does, each component that is not there as written is replaced by
// one that differs in case only; the rest of the path stays as asked for.
std::string MatchPathCase(const std::string& root, const std::string& relative)
{
    if (relative.empty() || HostPathExists(root + relative))
        return root + relative;
    std::string path = root;
    size_t start = 0;
    while (start < relative.size()) {
        size_t end = relative.find('/', start);
        if (end == std::string::npos)
            end = relative.size();
        std::string part = relative.substr(start, end - start);
        if (!part.empty() && part != "." && part != ".." && !HostPathExists(path + part)) {
            const std::string found = FindNoCase(path, part);
            if (found.empty())
                return path + relative.substr(start);   // a new or a missing file
            part = found;
        }
        path += part;
        if (end < relative.size())
            path += '/';
        start = end + 1;
    }
    return path;
}

std::string WithSlash(std::string path)
{
    if (!path.empty() && path.back() != '/' && path.back() != '\\')
        path += '/';
    return path;
}

// OPENTIT_DATA should name PS3_GAME/USRDIR; the folder of a whole disc or of PS3_GAME is
// taken as well.
std::string FindDataRoot()
{
    const std::string env = GetEnvironment("OPENTIT_DATA");
    const std::string given = WithSlash(env.empty() ? "." : env);
    std::error_code ec;
    if (!fs::is_directory(HostPath(given), ec)) {
        Log(LogLevel::Error, "OPENTIT_DATA: '%s' is not a folder\n", given.c_str());
        return given;
    }
    if (!fs::exists(HostPath(MatchPathCase(given, "Sly4.psarc")), ec)) {
        for (const char* below : { "USRDIR/", "PS3_GAME/USRDIR/" }) {
            const std::string candidate = WithSlash(MatchPathCase(given, below));
            if (fs::exists(HostPath(MatchPathCase(candidate, "Sly4.psarc")), ec)) {
                Log(LogLevel::Info, "Game files found in '%s'\n", candidate.c_str());
                return candidate;
            }
        }
    }
    return given;
}

std::string& DataRoot()
{
    static std::string root = FindDataRoot();
    return root;
}

// A game path relative to the folder of the game's files.
std::string RelativeGamePath(const char* gamePath)
{
    std::string p = StripDataRoot(gamePath ? gamePath : "");
    // Strip console mount points; everything lives under the data root.
    static const char* const kMounts[] = { "/app_home/", "/dev_bdvd/PS3_GAME/USRDIR/", "/dev_hdd0/game/" };
    for (const char* m : kMounts) {
        size_t n = std::char_traits<char>::length(m);
        if (p.compare(0, n, m) == 0) { p.erase(0, n); break; }
    }
    while (!p.empty() && p.front() == '/')
        p.erase(0, 1);
    return p;
}

bool IsSaveData(const std::string& relative)
{
    return relative.compare(0, 8, "savedata") == 0 && (relative.size() == 8 || relative[8] == '/');
}
} // namespace

const std::string& GetDataRoot() { return DataRoot(); }

void SetDataRoot(const std::string& folder) { DataRoot() = WithSlash(folder); }

std::string StripDataRoot(std::string path)
{
    std::string root = GetDataRoot();
    for (std::string* text : { &path, &root })
        for (char& c : *text)
            if (c == '\\')
                c = '/';
    if (root != "./" && path.compare(0, root.size(), root) == 0)
        path.erase(0, root.size());
    return path;
}

std::string FindHostPath(const std::string& folder, const std::string& relative)
{
    return MatchPathCase(folder, relative);
}

std::string ToWritablePath(const char* gamePath)
{
    return MatchPathCase(GetUserFolder(), RelativeGamePath(gamePath));
}

std::string ToHostPath(const char* gamePath)
{
    const std::string relative = RelativeGamePath(gamePath);
    if (!relative.empty()) {
        // What the game wrote itself comes first.
        std::string written = MatchPathCase(GetUserFolder(), relative);
        std::error_code ec;
        if (IsSaveData(relative) || fs::is_regular_file(HostPath(written), ec))
            return written;
    }
    return MatchPathCase(GetDataRoot(), relative);
}

namespace {
class StdFile final : public File {
public:
    explicit StdFile(FILE* f) : m_file(f) {}
    ~StdFile() override { if (m_file) std::fclose(m_file); }
    size_t Read(void* dst, size_t bytes) override { return std::fread(dst, 1, bytes, m_file); }
    size_t Write(const void* src, size_t bytes) override { return std::fwrite(src, 1, bytes, m_file); }
    bool Seek(int64_t offset, int whence) override
    {
#if defined(_WIN32)
        return _fseeki64(m_file, offset, whence) == 0;
#else
        return fseeko(m_file, (off_t)offset, whence) == 0;
#endif
    }
    int64_t Tell() const override
    {
#if defined(_WIN32)
        return _ftelli64(m_file);
#else
        return (int64_t)ftello(m_file);
#endif
    }
    int64_t Size() const override
    {
        int64_t here = Tell();
        const_cast<StdFile*>(this)->Seek(0, SEEK_END);
        int64_t size = Tell();
        const_cast<StdFile*>(this)->Seek(here, SEEK_SET);
        return size;
    }
private:
    FILE* m_file;
};
}

std::unique_ptr<File> File::Open(const char* gamePath, Mode mode)
{
    if (mode == Mode::Read)
        return OpenHost(ToHostPath(gamePath), mode);
    const std::string host = ToWritablePath(gamePath);
    std::error_code ec;
    fs::create_directories(HostPath(host).parent_path(), ec);
    return OpenHost(host, mode);
}

std::unique_ptr<File> File::OpenHost(const std::string& hostPath, Mode mode)
{
    const char* fmode = mode == Mode::Read ? "rb" : mode == Mode::Write ? "wb" : "ab";
    if (IsInDiscImage(hostPath))
        return mode == Mode::Read ? OpenDiscFile(hostPath) : nullptr;
    std::error_code ec;
    if (fs::is_directory(HostPath(hostPath), ec))
        return nullptr;   // fopen() accepts folders on some systems
    FILE* f = OpenHostFile(hostPath, fmode);
    if (!f)
        return nullptr;
    return std::make_unique<StdFile>(f);
}

bool FileExists(const char* gamePath)
{
    HostEntry entry;
    return GetHostEntry(ToHostPath(gamePath), entry) && !entry.isDirectory;
}

} // namespace plat
